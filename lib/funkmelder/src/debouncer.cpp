#include "funkmelder/debouncer.hpp"

namespace funkmelder {

Debouncer::Debouncer(uint16_t debounce_ms, uint16_t release_delay_ms) {
  setTimings(debounce_ms, release_delay_ms);
}

void Debouncer::setTimings(uint16_t debounce_ms, uint16_t release_delay_ms) {
  debounce_ms_ = debounce_ms;
  release_delay_ms_ = release_delay_ms == 0 ? debounce_ms : release_delay_ms;
}

void Debouncer::reset(bool stable_occupied) {
  stable_ = stable_occupied;
  phase_ = Phase::Stable;
  since_ms_ = 0;
}

bool Debouncer::update(uint32_t now_ms, bool raw_occupied) {
  if (phase_ == Phase::Stable) {
    if (raw_occupied == stable_) {
      return false;
    }
    phase_ = raw_occupied ? Phase::PendingOccupy : Phase::PendingRelease;
    since_ms_ = now_ms;
    return false;
  }

  const bool want_occupied = phase_ == Phase::PendingOccupy;
  if (raw_occupied != want_occupied) {
    phase_ = Phase::Stable;
    return false;
  }

  const uint32_t need = want_occupied ? debounce_ms_ : release_delay_ms_;
  if (static_cast<uint32_t>(now_ms - since_ms_) < need) {
    return false;
  }
  stable_ = want_occupied;
  phase_ = Phase::Stable;
  return true;
}

uint32_t Debouncer::msUntilCommit(uint32_t now_ms) const {
  if (phase_ == Phase::Stable) {
    return UINT32_MAX;
  }
  const uint32_t need = phase_ == Phase::PendingOccupy ? debounce_ms_ : release_delay_ms_;
  const uint32_t elapsed = static_cast<uint32_t>(now_ms - since_ms_);
  if (elapsed >= need) {
    return 0;
  }
  return need - elapsed;
}

}  // namespace funkmelder
