#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace funkmelder {

struct MacAddress {
  uint8_t bytes[6]{};

  bool isZero() const {
    for (uint8_t b : bytes) {
      if (b != 0) {
        return false;
      }
    }
    return true;
  }
};

inline bool operator==(const MacAddress& a, const MacAddress& b) {
  return std::memcmp(a.bytes, b.bytes, 6) == 0;
}

inline bool operator!=(const MacAddress& a, const MacAddress& b) {
  return !(a == b);
}

// Writes "AA:BB:CC:DD:EE:FF" plus a NUL. `cap` must be at least 18.
bool formatMac(const MacAddress& mac, char* out, std::size_t cap);

// Accepts "aa:bb:cc:dd:ee:ff" or "aa-bb-cc-dd-ee-ff".
bool parseMac(const char* text, MacAddress& out);

}  // namespace funkmelder
