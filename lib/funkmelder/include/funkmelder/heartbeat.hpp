#pragma once

#include <cstdint>

namespace funkmelder {

// Time until the next absolute-state heartbeat. Reset whenever a packet is sent.
class HeartbeatSchedule {
public:
  explicit HeartbeatSchedule(uint32_t interval_ms = 30000);

  void setInterval(uint32_t interval_ms);
  void start(uint32_t now_ms);
  void reset(uint32_t now_ms);
  bool due(uint32_t now_ms) const;
  uint32_t msRemaining(uint32_t now_ms) const;

private:
  uint32_t interval_ms_ = 30000;
  uint32_t last_ms_ = 0;
  bool started_ = false;
};

}  // namespace funkmelder
