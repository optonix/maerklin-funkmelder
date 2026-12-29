#pragma once

#include "funkmelder/mac.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

enum class LiveEventType : uint8_t { Occupancy, Presence };

struct LiveEvent {
  LiveEventType type = LiveEventType::Occupancy;
  MacAddress mac{};
  uint8_t mask = 0;
  int8_t rssi = 0;
  uint16_t vcc_mv = 0;
  bool online = true;
  uint32_t ts_ms = 0;
};

class LiveEventQueue {
public:
  bool push(const LiveEvent& event);
  bool pop(LiveEvent& out);

private:
  static constexpr std::size_t kCapacity = 24;
  LiveEvent events_[kCapacity]{};
  uint8_t head_ = 0;
  uint8_t tail_ = 0;
};

std::size_t writeLiveEventJson(const LiveEvent& event, char* out, std::size_t cap);

}  // namespace funkmelder