#include "funkmelder/heartbeat.hpp"

namespace funkmelder {
namespace {

uint32_t macBootDelayMs(const MacAddress& self) {
  const uint16_t mix =
      static_cast<uint16_t>(self.bytes[4]) ^ static_cast<uint16_t>(self.bytes[5]);
  return (static_cast<uint32_t>(mix) * 3000u) / 255u;
}

}  // namespace

HeartbeatSchedule::HeartbeatSchedule(uint32_t interval_ms) {
  setInterval(interval_ms);
}

void HeartbeatSchedule::setInterval(uint32_t interval_ms) {
  interval_ms_ = interval_ms == 0 ? 30000 : interval_ms;
  effective_ms_ = interval_ms_;
}

void HeartbeatSchedule::applyMacBootOffset(const MacAddress& self, uint32_t now_ms) {
  boot_delay_ms_ = macBootDelayMs(self);
  jitter_salt_ = static_cast<uint32_t>(self.bytes[3]) << 8 | self.bytes[2];
  rollJitter(now_ms);
  next_due_ms_ = now_ms + boot_delay_ms_;
  started_ = true;
}

void HeartbeatSchedule::rollJitter(uint32_t salt) {
  jitter_salt_ = jitter_salt_ * 1664525u + 1013904223u + salt;
  const uint32_t pct = 90u + (jitter_salt_ % 21u);
  effective_ms_ = (interval_ms_ * pct) / 100u;
  if (effective_ms_ < 1000u) {
    effective_ms_ = interval_ms_;
  }
}

void HeartbeatSchedule::reset(uint32_t now_ms) {
  started_ = true;
  rollJitter(now_ms);
  next_due_ms_ = now_ms + effective_ms_;
}

bool HeartbeatSchedule::due(uint32_t now_ms) const {
  if (!started_) {
    return true;
  }
  return now_ms >= next_due_ms_;
}

uint32_t HeartbeatSchedule::msRemaining(uint32_t now_ms) const {
  if (!started_) {
    return interval_ms_;
  }
  if (due(now_ms)) {
    return 0;
  }
  return next_due_ms_ - now_ms;
}

}  // namespace funkmelder