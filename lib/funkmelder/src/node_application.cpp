#include "funkmelder/node_application.hpp"

namespace funkmelder {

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
      controller_(config, self) {
  for (uint8_t i = 0; i < kMaxChannels; ++i) {
    gpios_[i] = channel_gpios != nullptr ? channel_gpios[i] : kContactGpios[i];
  }
}

NodeStep NodeApplication::poll() {
  if (config_requested_) {
    return NodeStep::Config;
  }

  if (listening_) {
    uint8_t buffer[kFrameSize];
    std::size_t length = 0;
    MacAddress from{};
    int8_t rssi = 0;
    if (radio_.receive(buffer, sizeof(buffer), &length, &from, &rssi)) {
      DecodedFrame frame;
      if (decodeFrame(buffer, length, frame) && frame.type == PacketType::EnterConfig &&
          frame.node_id == self_) {
        radio_.stop();
        listening_ = false;
        config_requested_ = true;
        return NodeStep::Config;
      }
    }
    if (static_cast<uint32_t>(clock_.millis() - listen_started_ms_) >= listen_for_ms_) {
      radio_.stop();
      listening_ = false;
      return NodeStep::Sampling;
    }
    return NodeStep::Listening;
  }

  bool raw_high[kMaxChannels] = {true, true, true, true};
  inputs_.read(raw_high);
  const NodeDecision decision =
      controller_.tick(clock_.millis(), raw_high, false, supply_.millivolts());
  if (decision.enter_config) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (decision.has_packet) {
    const bool listening = decision.rx_window_ms > 0;
    radio_.start(config_.wifi_channel, listening);
    const bool sent = radio_.send(config_.gateway, decision.frame, kFrameSize);
    if (!sent) {
      controller_.forceSend();
      radio_.stop();
      power_.lightSleep(config_.sample_period_ms, -1, false);
      return NodeStep::Sampling;
    }
    if (listening) {
      listening_ = true;
      listen_started_ms_ = clock_.millis();
      listen_for_ms_ = decision.rx_window_ms;
      return NodeStep::Listening;
    }
    radio_.stop();
    return NodeStep::Sampling;
  }

  if (decision.sleep_ms > 0) {
    int gpio = -1;
    if (decision.wakeup_channel >= 0 && decision.wakeup_channel < static_cast<int>(kMaxChannels)) {
      gpio = gpios_[decision.wakeup_channel];
    }
    power_.lightSleep(decision.sleep_ms, gpio, decision.wakeup_level_high);
  }
  return NodeStep::Sampling;
}

}  // namespace funkmelder
