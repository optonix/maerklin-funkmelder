#include "funkmelder/firmware_version.hpp"

#include <cstdlib>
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

namespace {

bool parseSemver(const char* tag, int& major, int& minor, int& patch) {
  if (tag == nullptr || tag[0] == '\0') {
    return false;
  }
  const char* p = tag;
  if (*p == 'v' || *p == 'V') {
    ++p;
  }
  char* end = nullptr;
  const long maj = std::strtol(p, &end, 10);
  if (end == p || *end != '.') {
    return false;
  }
  p = end + 1;
  const long min = std::strtol(p, &end, 10);
  if (end == p || *end != '.') {
    return false;
  }
  p = end + 1;
  const long pat = std::strtol(p, &end, 10);
  if (end == p) {
    return false;
  }
  major = static_cast<int>(maj);
  minor = static_cast<int>(min);
  patch = static_cast<int>(pat);
  return true;
}

}  // namespace

bool firmwareVersionAtLeast(const char* installed, int major, int minor, int patch) {
  if (installed == nullptr || installed[0] == '\0') {
    return false;
  }
  if (std::strcmp(installed, "dev") == 0) {
    return true;
  }
  char normalized[16];
  normalizeFirmwareTag(installed, normalized, sizeof(normalized));
  int maj = 0;
  int min = 0;
  int pat = 0;
  if (!parseSemver(normalized, maj, min, pat)) {
    return false;
  }
  if (maj != major) {
    return maj > major;
  }
  if (min != minor) {
    return min > minor;
  }
  return pat >= patch;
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