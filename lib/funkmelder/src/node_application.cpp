#include "funkmelder/node_application.hpp"

#include <cstring>

namespace funkmelder {
namespace {

MacAddress broadcastAddress() {
  MacAddress mac{};
  std::memset(mac.bytes, 0xFF, sizeof(mac.bytes));
  return mac;
}

}  // namespace

NodeApplication::NodeApplication(NodeConfig config, MacAddress self,
                                 const int channel_gpios[kMaxChannels], IClock& clock,
                                 IInputSampler& inputs, ISupplyMonitor& supply, IRadioLink& radio,
                                 IPowerManager& power)
    : config_(config),
      self_(self),
      clock_(clock),
      inputs_(inputs),
      supply_(supply),
      radio_(radio),
      power_(power),
      controller_(config, self),
      channel_(config.wifi_channel, {}, config.gateway.isZero()) {
  for (uint8_t i = 0; i < kMaxChannels; ++i) {
    gpios_[i] = channel_gpios != nullptr ? channel_gpios[i] : kContactGpios[i];
  }
}

bool NodeApplication::takePersist(NodeConfig& out) {
  if (!identity_dirty_ && !channel_dirty_) {
    return false;
  }
  identity_dirty_ = false;
  channel_dirty_ = false;
  config_.wifi_channel = channel_.channel();
  out = config_;
  return true;
}

void NodeApplication::handleAir(const uint8_t* data, std::size_t length, uint32_t now_ms) {
  AuthCommand command;
  if (decodeAuthCommandForNode(data, length, config_.secret, command) && command.target == self_) {
    if (command.command == kCommandEnterConfig) {
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      remote_config_ = true;
      config_requested_ = true;
      return;
    }
    if (command.command == kCommandUpdateFirmware) {
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      ota_requested_ = true;
      return;
    }
    if (command.command == kCommandSetChannels && validInputCount(command.argument) &&
        command.argument != config_.channel_count) {
      config_.channel_count = command.argument;
      controller_.setConfig(config_);
      identity_dirty_ = true;
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      return;
    }
  }
  DecodedFrame frame;
  if (!decodeFrame(data, length, frame)) {
    return;
  }
  if (frame.type == PacketType::Ack && frame.node_id == self_) {
    channel_.noteAck(frame.sequence, frame.wifi_channel, now_ms);
  } else if (frame.type == PacketType::Beacon &&
             acceptGatewayBeacon(config_.gateway, config_.installation_id, frame.node_id,
                                 frame.uptime_ms)) {
    if (frame.node_id != config_.gateway || frame.uptime_ms != config_.installation_id) {
      config_.gateway = frame.node_id;
      config_.installation_id = frame.uptime_ms;
      identity_dirty_ = true;
      controller_.setConfig(config_);
    }
    channel_.noteBeacon(frame.wifi_channel, now_ms);
  }
}

NodeStep NodeApplication::poll() {
  if (ota_requested_) {
    radio_.stop();
    listening_ = false;
    return NodeStep::Ota;
  }
  if (config_requested_) {
    return NodeStep::Config;
  }
  const uint32_t now = clock_.millis();

  if (listening_) {
    uint8_t buffer[kAirCapacity];
    std::size_t length = 0;
    MacAddress from{};
    int8_t rssi = 0;
    while (radio_.receive(buffer, sizeof(buffer), &length, &from, &rssi)) {
      handleAir(buffer, length, clock_.millis());
      if (ota_requested_) {
        radio_.stop();
        listening_ = false;
        return NodeStep::Ota;
      }
      if (config_requested_) {
        radio_.stop();
        listening_ = false;
        return NodeStep::Config;
      }
    }
    if (static_cast<uint32_t>(clock_.millis() - listen_started_ms_) < listen_for_ms_) {
      return NodeStep::Listening;
    }
    // Keep the radio up across a channel scan so the next probe does not pay
    // another STA bring-up. After a lock the node still stops before sleep.
    if (channel_.mode() != ChannelMode::ScanListen && channel_.mode() != ChannelMode::ScanSend) {
      radio_.stop();
    }
    listening_ = false;
  }

  const ChannelStep step = channel_.poll(now);
  if (step.persist) {
    channel_dirty_ = true;
    config_.wifi_channel = channel_.channel();
  }
  if (config_.gateway.isZero() && channel_.failedScans() >= 2 &&
      step.mode == ChannelMode::ScanBackoff) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (step.send_probe) {
    DecodedFrame probe;
    probe.type = PacketType::Probe;
    probe.node_id = self_;
    probe.wifi_channel = step.channel;
    probe.sequence = 1;
    uint8_t bytes[kFrameSize];
    radio_.start(step.channel, true);
    if (encodeFrame(probe, bytes)) {
      radio_.send(broadcastAddress(), bytes, kFrameSize);
    }
    listening_ = true;
    listen_started_ms_ = clock_.millis();
    listen_for_ms_ = step.wait_ms == 0 ? 250 : step.wait_ms;
    return NodeStep::Listening;
  }

  if (step.mode == ChannelMode::ScanBackoff) {
    radio_.stop();
    const uint32_t pause =
        step.wait_ms > config_.sample_period_ms ? config_.sample_period_ms : step.wait_ms;
    if (pause >= kMinSleepMs) {
      power_.lightSleep(pause, -1, false);
    }
    return NodeStep::Sampling;
  }

  if (step.mode != ChannelMode::Locked && step.mode != ChannelMode::WaitAck) {
    return NodeStep::Sampling;
  }

  bool raw_high[kMaxChannels] = {true, true, true, true};
  inputs_.read(raw_high);
  const NodeDecision decision = controller_.tick(now, raw_high, false, supply_.millivolts());
  if (decision.enter_config) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (decision.has_packet) {
    radio_.start(channel_.channel(), true);
    uint8_t info[kFrameSize];
    if (encodeInfo(self_, channel_.channel(), config_.firmware, info)) {
      radio_.send(config_.gateway, info, kFrameSize);
    }
    const bool sent = radio_.send(config_.gateway, decision.frame, kFrameSize);
    if (!sent) {
      channel_.noteSendFailed(now);
      controller_.forceSend();
      radio_.stop();
      power_.lightSleep(config_.sample_period_ms, -1, false);
      return NodeStep::Sampling;
    }
    DecodedFrame sent_frame;
    if (decodeFrame(decision.frame, kFrameSize, sent_frame)) {
      channel_.noteDataSent(sent_frame.sequence, now);
    }
    listening_ = true;
    listen_started_ms_ = clock_.millis();
    listen_for_ms_ = decision.rx_window_ms > 120 ? decision.rx_window_ms : 120;
    return NodeStep::Listening;
  }

  if (decision.sleep_ms > 0) {
    radio_.stop();
    int gpio = -1;
    if (decision.wakeup_channel >= 0 && decision.wakeup_channel < static_cast<int>(kMaxChannels)) {
      gpio = gpios_[decision.wakeup_channel];
    }
    power_.lightSleep(decision.sleep_ms, gpio, decision.wakeup_level_high);
  }
  return NodeStep::Sampling;
}

}  // namespace funkmelder
