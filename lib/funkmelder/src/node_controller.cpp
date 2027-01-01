#include "funkmelder/node_controller.hpp"

namespace funkmelder {

NodeController::NodeController(NodeConfig config, MacAddress self) : self_(self) {
  setConfig(config);
}

void NodeController::setConfig(const NodeConfig& config) {
  config_ = config;
  if (!validInputCount(config_.channel_count)) {
    config_.channel_count = 1;
  }
  if (config_.sample_period_ms < kMinSleepMs) {
    config_.sample_period_ms = kDefaultSampleMs;
  }
  state_.setChannelCount(config_.channel_count);
  heartbeat_.setInterval(config_.heartbeat_ms);
  if (boot_marked_) {
    heartbeat_.applyMacBootOffset(self_, boot_ms_);
  }
  for (uint8_t i = 0; i < kMaxChannels; ++i) {
    channels_[i].setTimings(config_.debounce_ms, config_.release_delay_ms);
  }
}

bool NodeController::buildFrame(uint32_t now_ms, PacketType type, uint16_t vcc_mv,
                                NodeDecision& decision) {
  DecodedFrame frame;
  frame.type = type;
  frame.node_id = self_;
  frame.sequence = ++sequence_;
  frame.channel_count = config_.channel_count;
  frame.occupied_mask = state_.mask();
  frame.wifi_channel = config_.wifi_channel;
  frame.vcc_mv = vcc_mv;
  frame.uptime_ms = now_ms;
  if (!encodeFrame(frame, decision.frame)) {
    return false;
  }
  decision.has_packet = true;
  heartbeat_.reset(now_ms);
  force_send_ = false;
  last_sent_mask_ = state_.mask();
  announced_ = true;
  return true;
}

uint32_t NodeController::nextSleepMs(uint32_t now_ms) const {
  uint32_t wait = config_.sample_period_ms;
  const uint32_t heartbeat = heartbeat_.msRemaining(now_ms);
  if (heartbeat < wait) {
    wait = heartbeat;
  }
  for (uint8_t i = 0; i < config_.channel_count; ++i) {
    const uint32_t remain = channels_[i].msUntilCommit(now_ms);
    if (remain < wait) {
      wait = remain;
    }
  }
  if (wait < kMinSleepMs) {
    return 0;
  }
  return wait;
}

void NodeController::suggestWake(const bool raw_high[kMaxChannels], NodeDecision& decision) const {
  // ESP8266 can arm only one GPIO. The sample timer is what actually makes
  // the other inputs correct; this hint only shortens the wait for one pin.
  for (uint8_t i = 0; i < config_.channel_count; ++i) {
    if (raw_high[i]) {
      decision.wakeup_channel = static_cast<int>(i);
      decision.wakeup_level_high = false;
      return;
    }
  }
  if (config_.channel_count > 0) {
    decision.wakeup_channel = 0;
    decision.wakeup_level_high = true;
  }
}

NodeDecision NodeController::tick(uint32_t now_ms, const bool raw_high[kMaxChannels],
                                  bool magic_config, uint16_t vcc_mv) {
  NodeDecision decision;
  if (magic_config) {
    decision.enter_config = true;
    return decision;
  }
  if (!config_.configured()) {
    decision.sleep_ms = config_.sample_period_ms;
    return decision;
  }

  if (!boot_marked_) {
    boot_marked_ = true;
    boot_ms_ = now_ms;
    heartbeat_.applyMacBootOffset(self_, now_ms);
  }

  uint8_t raw_mask = 0;
  for (uint8_t i = 0; i < config_.channel_count; ++i) {
    const bool raw_occupied = !raw_high[i];
    if (raw_occupied) {
      raw_mask = static_cast<uint8_t>(raw_mask | (1u << i));
    }
    const bool was_occupied = channels_[i].stable();
    if (channels_[i].update(now_ms, raw_occupied)) {
      if (!was_occupied && channels_[i].stable()) {
        if (occupy_count_ < 0xFFFF) {
          ++occupy_count_;
        }
      } else if (was_occupied && !channels_[i].stable()) {
        if (release_count_ < 0xFFFF) {
          ++release_count_;
        }
      }
    }
    state_.setChannel(i, channels_[i].stable());
  }
  raw_mask_ = raw_mask;

  const bool boot_done = static_cast<uint32_t>(now_ms - boot_ms_) >= config_.debounce_ms;
  if (!boot_done) {
    decision.sleep_ms = nextSleepMs(now_ms);
    suggestWake(raw_high, decision);
    return decision;
  }

  const bool initial = !announced_;
  const bool changed = announced_ && state_.mask() != last_sent_mask_;
  const bool beat = heartbeat_.due(now_ms);
  if (initial || force_send_ || changed || beat) {
    const PacketType type =
        (initial || force_send_ || changed) ? PacketType::Occupancy : PacketType::Heartbeat;
    if (buildFrame(now_ms, type, vcc_mv, decision) && (initial || beat)) {
      decision.rx_window_ms = config_.rx_window_ms;
    }
    return decision;
  }

  decision.sleep_ms = nextSleepMs(now_ms);
  suggestWake(raw_high, decision);
  return decision;
}

}  // namespace funkmelder
