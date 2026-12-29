#include "funkmelder/firmware_version.hpp"

#include <cstring>

namespace funkmelder {

void normalizeFirmwareTag(const char* input, char* output, std::size_t output_cap) {
  if (output == nullptr || output_cap == 0) {
    return;
  }
  output[0] = '\0';
  if (input == nullptr) {
    return;
  }
  const char* suffix = std::strstr(input, "+bc");
  const std::size_t keep =
      suffix != nullptr ? static_cast<std::size_t>(suffix - input) : std::strlen(input);
  if (keep >= output_cap) {
    std::memcpy(output, input, output_cap - 1);
    output[output_cap - 1] = '\0';
    return;
  }
  std::memcpy(output, input, keep);
  output[keep] = '\0';
}

bool firmwareVersionsMatch(const char* installed, const char* target) {
  if (target == nullptr || target[0] == '\0' || installed == nullptr || installed[0] == '\0') {
    return false;
  }
  char a[16];
  char b[16];
  normalizeFirmwareTag(installed, a, sizeof(a));
  normalizeFirmwareTag(target, b, sizeof(b));
  return std::strcmp(a, b) == 0;
}

}  // namespace funkmelder