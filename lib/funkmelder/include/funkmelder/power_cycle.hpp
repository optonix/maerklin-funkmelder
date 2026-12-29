#pragma once

#include <cstdint>

namespace funkmelder {

// Detects five intentional power cycles (ON 1–4 s each). OFF duration is not
// measurable after power loss; any reboot counts as OFF. See docs/handbuch.md, Kapitel 5.
class PowerCycleDetector {
public:
  static constexpr uint32_t kMinOnMs = 1000;
  static constexpr uint32_t kMaxOnMs = 4000;
  static constexpr uint8_t kTriggerCount = 5;

  void setStoredCount(uint8_t count) { stored_count_ = count; }
  uint8_t storedCount() const { return stored_count_; }

  // Call once per boot after reading flash. Returns true when adopt mode should start.
  bool onBoot();

  // Call from loop with uptime ms. May request flash writes via takePersist().
  void tick(uint32_t uptime_ms);

  bool takePersist(uint8_t& count_out);
  bool adoptTriggered() const { return adopt_triggered_; }
  void clearAdoptTrigger() { adopt_triggered_ = false; }

private:
  uint8_t stored_count_ = 0;
  uint8_t pending_count_ = 0;
  bool boot_counted_ = false;
  bool cleared_after_run_ = false;
  bool adopt_triggered_ = false;
  bool persist_dirty_ = false;
};

}  // namespace funkmelder