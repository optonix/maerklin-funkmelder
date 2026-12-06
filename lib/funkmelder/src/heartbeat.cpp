#include "funkmelder/heartbeat.hpp"

namespace funkmelder {

HeartbeatSchedule::HeartbeatSchedule(uint32_t interval_ms) {
  setInterval(interval_ms);
}

void HeartbeatSchedule::setInterval(uint32_t interval_ms) {
  interval_ms_ = interval_ms == 0 ? 30000 : interval_ms;
}

void HeartbeatSchedule::start(uint32_t now_ms) {
  reset(now_ms);
}

void HeartbeatSchedule::reset(uint32_t now_ms) {
  last_ms_ = now_ms;
  started_ = true;
}

bool HeartbeatSchedule::due(uint32_t now_ms) const {
  if (!started_) {
    return true;
  }
  return static_cast<uint32_t>(now_ms - last_ms_) >= interval_ms_;
}

uint32_t HeartbeatSchedule::msRemaining(uint32_t now_ms) const {
  if (!started_) {
    return interval_ms_;
  }
  if (due(now_ms)) {
    return 0;
  }
  return interval_ms_ - static_cast<uint32_t>(now_ms - last_ms_);
}

}  // namespace funkmelder
