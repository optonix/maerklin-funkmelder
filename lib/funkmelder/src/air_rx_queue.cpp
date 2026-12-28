#include "funkmelder/air_rx_queue.hpp"

#include "funkmelder/protocol.hpp"

#include <cstring>

namespace funkmelder {

bool AirRxQueue::push(const uint8_t* mac, const uint8_t* data, std::size_t length, int8_t rssi) {
  if (mac == nullptr || data == nullptr || length == 0 || length > kAirCapacity) {
    return false;
  }
  const uint8_t next = static_cast<uint8_t>((head_ + 1) % kSlots);
  if (next == tail_) {
    ++overflow_;
    return false;
  }
  std::memcpy(mac_[head_], mac, 6);
  std::memcpy(data_[head_], data, length);
  len_[head_] = static_cast<uint8_t>(length);
  rssi_[head_] = rssi;
  head_ = next;
  return true;
}

bool AirRxQueue::pop(uint8_t* buffer, std::size_t capacity, std::size_t* out_length,
                     MacAddress* from, int8_t* rssi) {
  if (buffer == nullptr || out_length == nullptr || tail_ == head_) {
    return false;
  }
  const uint8_t length = len_[tail_];
  if (length > capacity) {
    tail_ = static_cast<uint8_t>((tail_ + 1) % kSlots);
    return false;
  }
  std::memcpy(buffer, data_[tail_], length);
  if (from != nullptr) {
    std::memcpy(from->bytes, mac_[tail_], 6);
  }
  if (rssi != nullptr) {
    *rssi = rssi_[tail_];
  }
  tail_ = static_cast<uint8_t>((tail_ + 1) % kSlots);
  *out_length = length;
  return true;
}

void AirRxQueue::clear() {
  head_ = 0;
  tail_ = 0;
  overflow_ = 0;
}

uint8_t AirRxQueue::depth() const {
  if (head_ >= tail_) {
    return static_cast<uint8_t>(head_ - tail_);
  }
  return static_cast<uint8_t>(kSlots - tail_ + head_);
}

}  // namespace funkmelder