#include "funkmelder/live_event.hpp"

#include <cstdio>

namespace funkmelder {
namespace {

void formatMacJson(const MacAddress& mac, char* out, std::size_t cap) {
  std::snprintf(out, cap, "%02X:%02X:%02X:%02X:%02X:%02X", mac.bytes[0], mac.bytes[1],
                mac.bytes[2], mac.bytes[3], mac.bytes[4], mac.bytes[5]);
}

}  // namespace

bool LiveEventQueue::push(const LiveEvent& event) {
  const uint8_t next = static_cast<uint8_t>((head_ + 1) % kCapacity);
  if (next == tail_) {
    tail_ = static_cast<uint8_t>((tail_ + 1) % kCapacity);
  }
  events_[head_] = event;
  head_ = next;
  return true;
}

bool LiveEventQueue::pop(LiveEvent& out) {
  if (tail_ == head_) {
    return false;
  }
  out = events_[tail_];
  tail_ = static_cast<uint8_t>((tail_ + 1) % kCapacity);
  return true;
}

std::size_t writeLiveEventJson(const LiveEvent& event, char* out, std::size_t cap) {
  if (out == nullptr || cap < 48) {
    return 0;
  }
  char mac[20];
  formatMacJson(event.mac, mac, sizeof(mac));
  if (event.type == LiveEventType::Presence) {
    const int n = std::snprintf(out, cap,
                                "{\"type\":\"presence\",\"mac\":\"%s\",\"online\":%s,\"ts\":%lu}",
                                mac, event.online ? "true" : "false",
                                static_cast<unsigned long>(event.ts_ms));
    return n > 0 && static_cast<std::size_t>(n) < cap ? static_cast<std::size_t>(n) : 0;
  }
  const int n = std::snprintf(
      out, cap,
      "{\"type\":\"occupancy\",\"mac\":\"%s\",\"mask\":%u,\"rssi\":%d,\"vcc_mv\":%u,\"ts\":%lu}",
      mac, event.mask, static_cast<int>(event.rssi), static_cast<unsigned>(event.vcc_mv),
      static_cast<unsigned long>(event.ts_ms));
  return n > 0 && static_cast<std::size_t>(n) < cap ? static_cast<std::size_t>(n) : 0;
}

}  // namespace funkmelder