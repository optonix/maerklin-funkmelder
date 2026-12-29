#pragma once

#include "funkmelder/mac.hpp"

#include <cstdint>

namespace funkmelder {

// Time until the next absolute-state heartbeat. Reset whenever a packet is sent.
// Boot delay (0–3 s from MAC) and ±10 % interval jitter desynchronize nodes.
class HeartbeatSchedule {
public:
  explicit HeartbeatSchedule(uint32_t interval_ms = 30000);

  void setInterval(uint32_t interval_ms);
  void applyMacBootOffset(const MacAddress& self, uint32_t now_ms);
  void reset(uint32_t now_ms);
  bool due(uint32_t now_ms) const;
  uint32_t msRemaining(uint32_t now_ms) const;
  uint32_t effectiveIntervalMs() const { return effective_ms_; }
  uint32_t bootDelayMs() const { return boot_delay_ms_; }

private:
  void rollJitter(uint32_t salt);

  uint32_t interval_ms_ = 30000;
  uint32_t effective_ms_ = 30000;
  uint32_t next_due_ms_ = 0;
  uint32_t boot_delay_ms_ = 0;
  bool started_ = false;
  uint32_t jitter_salt_ = 0;
};

}  // namespace funkmelder