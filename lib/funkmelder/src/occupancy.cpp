#include "funkmelder/occupancy.hpp"

#include "funkmelder/config.hpp"

namespace funkmelder {

void OccupancyState::setChannelCount(uint8_t count) {
  if (!validInputCount(count)) {
    count = 1;
  }
  count_ = count;
  const uint8_t keep = static_cast<uint8_t>((1u << count_) - 1u);
  mask_ = static_cast<uint8_t>(mask_ & keep);
}

void OccupancyState::setChannel(uint8_t index, bool occupied) {
  if (index >= count_) {
    return;
  }
  const uint8_t bit = static_cast<uint8_t>(1u << index);
  if (occupied) {
    mask_ = static_cast<uint8_t>(mask_ | bit);
  } else {
    mask_ = static_cast<uint8_t>(mask_ & static_cast<uint8_t>(~bit));
  }
}

bool OccupancyState::channel(uint8_t index) const {
  if (index >= count_) {
    return false;
  }
  return (mask_ & (1u << index)) != 0;
}

}  // namespace funkmelder
