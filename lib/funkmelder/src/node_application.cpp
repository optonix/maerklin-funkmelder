#include "funkmelder/node_application.hpp"

#include "funkmelder/firmware_version.hpp"
#include "funkmelder/node_air_log.hpp"

#include <cstdio>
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
#if defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) && !defined(FUNKMELDER_NODE_UNICAST)
  broadcast_send_mode_ = true;
#endif
  info_pending_ = true;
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
      if (command.firmware_target[0] != '\0' &&
          firmwareVersionsMatch(config_.firmware, command.firmware_target)) {
        return;
      }
      if (info_pending_) {
        pending_ota_ = true;
        std::snprintf(pending_ota_target_, sizeof(pending_ota_target_), "%s",
                      command.firmware_target[0] != '\0' ? command.firmware_target : "");
        return;
      }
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
  } else if (frame.type == PacketType::Beacon) {
    if (acceptGatewayBeacon(config_.gateway, config_.installation_id, frame.node_id,
                            frame.uptime_ms)) {
      char gw[20];
      formatMac(frame.node_id, gw, sizeof(gw));
      NODE_AIR_LOG("beacon ok ch=%u gw=%s mode=%u", frame.wifi_channel, gw,
                   static_cast<unsigned>(channel_.mode()));
      last_beacon_ms_ = now_ms;
      if (frame.node_id != config_.gateway || frame.uptime_ms != config_.installation_id) {
        config_.gateway = frame.node_id;
        config_.installation_id = frame.uptime_ms;
        identity_dirty_ = true;
        controller_.setConfig(config_);
        info_pending_ = true;
      }
      channel_.noteBeacon(frame.wifi_channel, now_ms);
    } else {
      NODE_AIR_LOG("beacon reject ch=%u mode=%u", frame.wifi_channel,
                   static_cast<unsigned>(channel_.mode()));
    }
  }
}

void NodeApplication::firmwareLabel(char* out, std::size_t cap) const {
  if (out == nullptr || cap == 0) {
    return;
  }
  std::snprintf(out, cap, "%s", config_.firmware);
}

bool NodeApplication::handleSendFailure(uint32_t now_ms) {
  constexpr uint32_t kBeaconFreshMs = 8000;
  const bool beacon_fresh =
      last_beacon_ms_ != 0 && static_cast<uint32_t>(now_ms - last_beacon_ms_) < kBeaconFreshMs;
  if (beacon_fresh) {
    if (unicast_fail_streak_ < 255) {
      ++unicast_fail_streak_;
    }
    NODE_AIR_LOG("unicast fail miss=%u streak=%u bcast=%u", channel_.misses(),
                 unicast_fail_streak_, broadcast_send_mode_ ? 1u : 0u);
#if !defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) || defined(FUNKMELDER_NODE_UNICAST)
    if (!broadcast_send_mode_ && unicast_fail_streak_ >= 3) {
      broadcast_send_mode_ = true;
      NODE_AIR_LOG("air mode -> broadcast (beacons still heard)");
    }
#endif
    if (!broadcast_send_mode_) {
      controller_.forceSend();
      return true;
    }
    channel_.noteSendFailed(now_ms);
    NODE_AIR_LOG("broadcast send failed miss=%u", channel_.misses());
    controller_.forceSend();
    return false;
  }
  channel_.noteSendFailed(now_ms);
  NODE_AIR_LOG("send failed -> channel scan miss=%u", channel_.misses());
  controller_.forceSend();
  return false;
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
    info_pending_ = true;
  }
  if (config_.gateway.isZero() && channel_.failedScans() >= 2 &&
      step.mode == ChannelMode::ScanBackoff) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (step.send_probe) {
#if !defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) || defined(FUNKMELDER_NODE_UNICAST)
    broadcast_send_mode_ = false;
    unicast_fail_streak_ = 0;
#endif
    NODE_AIR_LOG("channel rescan probe ch=%u", step.channel);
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
    MacAddress dest = config_.gateway;
    if (broadcast_send_mode_) {
      dest = broadcastAddress();
    }
    radio_.start(channel_.channel(), false);
    if (info_pending_) {
      char fw_label[12];
      firmwareLabel(fw_label, sizeof(fw_label));
      uint8_t info[kFrameSize];
      if (encodeInfo(self_, channel_.channel(), fw_label, info)) {
        if (!radio_.send(dest, info, kFrameSize)) {
          handleSendFailure(now);
          radio_.stop();
          power_.lightSleep(config_.sample_period_ms, -1, false);
          return NodeStep::Sampling;
        }
      }
      info_pending_ = false;
      if (pending_ota_) {
        if (pending_ota_target_[0] == '\0' ||
            !firmwareVersionsMatch(config_.firmware, pending_ota_target_)) {
          ota_requested_ = true;
        }
        pending_ota_ = false;
        pending_ota_target_[0] = '\0';
      }
    }
    const bool sent = radio_.send(dest, decision.frame, kFrameSize);
    if (!sent) {
      if (!handleSendFailure(now)) {
        radio_.stop();
        power_.lightSleep(config_.sample_period_ms, -1, false);
        return NodeStep::Sampling;
      }
      radio_.stop();
      power_.lightSleep(config_.sample_period_ms, -1, false);
      return NodeStep::Sampling;
    }
    if (!broadcast_send_mode_) {
      unicast_fail_streak_ = 0;
    }
    radio_.start(channel_.channel(), true);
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
