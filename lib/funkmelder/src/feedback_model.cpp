#include "funkmelder/feedback_model.hpp"

#include <cstring>

namespace funkmelder {

bool FeedbackModel::set(uint16_t address, bool occupied) {
  if (!valid(address)) {
    return false;
  }
  const uint16_t index = static_cast<uint16_t>(address - 1);
  const uint8_t module = static_cast<uint8_t>(index / kContactsPerModule);
  const uint8_t bit = static_cast<uint8_t>(1u << (index % kContactsPerModule));
  const uint8_t before = modules_[module];
  if (occupied) {
    modules_[module] = static_cast<uint8_t>(before | bit);
  } else {
    modules_[module] = static_cast<uint8_t>(before & static_cast<uint8_t>(~bit));
  }
  return modules_[module] != before;
}

bool FeedbackModel::get(uint16_t address) const {
  if (!valid(address)) {
    return false;
  }
  const uint16_t index = static_cast<uint16_t>(address - 1);
  const uint8_t module = static_cast<uint8_t>(index / kContactsPerModule);
  const uint8_t bit = static_cast<uint8_t>(1u << (index % kContactsPerModule));
  return (modules_[module] & bit) != 0;
}

void FeedbackModel::writeGroup(uint8_t group, uint8_t out[kModulesPerGroup]) const {
  if (out == nullptr || group >= kGroupCount) {
    return;
  }
  const uint8_t* src = modules_ + static_cast<unsigned>(group * kModulesPerGroup);
  std::memcpy(out, src, kModulesPerGroup);
}

uint8_t FeedbackModel::groupOf(uint16_t address) {
  if (!valid(address)) {
    return 0;
  }
  return static_cast<uint8_t>((address - 1) / (kModulesPerGroup * kContactsPerModule));
}

}  // namespace funkmelder
