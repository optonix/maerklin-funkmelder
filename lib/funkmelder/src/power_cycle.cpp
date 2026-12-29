#include "funkmelder/power_cycle.hpp"

namespace funkmelder {

bool PowerCycleDetector::onBoot() {
  boot_counted_ = false;
  cleared_after_run_ = false;
  pending_count_ = stored_count_;
  return false;
}

void PowerCycleDetector::tick(uint32_t uptime_ms) {
  if (!boot_counted_ && uptime_ms >= kMinOnMs) {
    boot_counted_ = true;
    if (uptime_ms <= kMaxOnMs) {
      if (pending_count_ < 255) {
        ++pending_count_;
      }
      persist_dirty_ = true;
      if (pending_count_ >= kTriggerCount) {
        adopt_triggered_ = true;
        pending_count_ = 0;
        persist_dirty_ = true;
      }
    }
  }
  if (!cleared_after_run_ && uptime_ms > kMaxOnMs) {
    cleared_after_run_ = true;
    if (pending_count_ != 0 || stored_count_ != 0) {
      pending_count_ = 0;
      persist_dirty_ = true;
    }
  }
}

bool PowerCycleDetector::takePersist(uint8_t& count_out) {
  if (!persist_dirty_) {
    return false;
  }
  persist_dirty_ = false;
  stored_count_ = pending_count_;
  count_out = stored_count_;
  return true;
}

}  // namespace funkmelder