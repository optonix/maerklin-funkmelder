#pragma once

#include <cstdint>

namespace funkmelder {

// Per-channel occupancy filter.
// Occupied is the logical level (already inverted from the active-low input).
// A rising edge (free -> occupied) must hold for `debounce_ms`.
// A falling edge (occupied -> free) must hold for `release_delay_ms`, so short
// axle-contact dropouts do not flicker the block free.
class Debouncer {
public:
  Debouncer() = default;
  Debouncer(uint16_t debounce_ms, uint16_t release_delay_ms);

  void setTimings(uint16_t debounce_ms, uint16_t release_delay_ms);
  void reset(bool stable_occupied = false);

  // Returns true when the stable level changes during this call.
  bool update(uint32_t now_ms, bool raw_occupied);

  bool stable() const { return stable_; }
  bool pending() const { return phase_ != Phase::Stable; }

  // Milliseconds until the pending edge commits, or UINT32_MAX if stable.
  uint32_t msUntilCommit(uint32_t now_ms) const;

private:
  enum class Phase : uint8_t { Stable, PendingOccupy, PendingRelease };

  uint16_t debounce_ms_ = 30;
  uint16_t release_delay_ms_ = 1500;
  bool stable_ = false;
  Phase phase_ = Phase::Stable;
  uint32_t since_ms_ = 0;
};

}  // namespace funkmelder
