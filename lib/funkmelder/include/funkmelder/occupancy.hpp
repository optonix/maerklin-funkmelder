#pragma once

#include <cstdint>

namespace funkmelder {

constexpr uint8_t kMaxChannels = 4;

// Stable occupancy of one node. Bit 0 is K1.
class OccupancyState {
public:
  void setChannelCount(uint8_t count);
  uint8_t channelCount() const { return count_; }

  void setChannel(uint8_t index, bool occupied);
  bool channel(uint8_t index) const;
  uint8_t mask() const { return mask_; }

private:
  uint8_t count_ = 1;
  uint8_t mask_ = 0;
};

}  // namespace funkmelder
