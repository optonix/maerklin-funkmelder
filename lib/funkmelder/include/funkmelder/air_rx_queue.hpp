#pragma once

#include "funkmelder/mac.hpp"
#include "funkmelder/protocol.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// Small fixed-size FIFO for ESP-NOW payloads. Not thread-safe; the radio driver
// must serialize push (ISR) and pop (main loop).
class AirRxQueue {
public:
  // One slot is left empty to distinguish full from empty.
  static constexpr uint8_t kSlots = 9;
  static constexpr uint8_t kCapacity = 8;

  bool push(const uint8_t* mac, const uint8_t* data, std::size_t length, int8_t rssi);
  bool pop(uint8_t* buffer, std::size_t capacity, std::size_t* out_length, MacAddress* from,
           int8_t* rssi);
  void clear();

  uint32_t overflowCount() const { return overflow_; }
  uint8_t depth() const;

private:
  uint8_t head_ = 0;
  uint8_t tail_ = 0;
  uint8_t len_[kSlots]{};
  int8_t rssi_[kSlots]{};
  uint8_t data_[kSlots][kAirCapacity]{};
  uint8_t mac_[kSlots][6]{};
  uint32_t overflow_ = 0;
};

}  // namespace funkmelder