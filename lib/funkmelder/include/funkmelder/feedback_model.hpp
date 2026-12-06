#pragma once

#include <cstdint>

namespace funkmelder {

// R-BUS image: 20 modules x 8 contacts = 160 inputs, addresses 1..160.
// Bit 0 of a module byte is contact 1. Group 0 is modules 1..10, group 1 is 11..20.
class FeedbackModel {
public:
  static constexpr uint16_t kInputCount = 160;
  static constexpr uint8_t kModules = 20;
  static constexpr uint8_t kContactsPerModule = 8;
  static constexpr uint8_t kModulesPerGroup = 10;
  static constexpr uint8_t kGroupCount = 2;

  bool set(uint16_t address, bool occupied);
  bool get(uint16_t address) const;
  void writeGroup(uint8_t group, uint8_t out[kModulesPerGroup]) const;
  static uint8_t groupOf(uint16_t address);
  static bool valid(uint16_t address) { return address >= 1 && address <= kInputCount; }

private:
  uint8_t modules_[kModules]{};
};

}  // namespace funkmelder
