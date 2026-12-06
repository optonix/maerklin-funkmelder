#include "funkmelder/mac.hpp"

#include <cctype>
#include <cstdio>

namespace funkmelder {
namespace {

int hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

}  // namespace

bool formatMac(const MacAddress& mac, char* out, std::size_t cap) {
  if (out == nullptr || cap < 18) {
    return false;
  }
  std::snprintf(out, cap, "%02X:%02X:%02X:%02X:%02X:%02X", mac.bytes[0], mac.bytes[1], mac.bytes[2],
                mac.bytes[3], mac.bytes[4], mac.bytes[5]);
  return true;
}

bool parseMac(const char* text, MacAddress& out) {
  if (text == nullptr) {
    return false;
  }
  MacAddress parsed{};
  const char* p = text;
  for (int i = 0; i < 6; ++i) {
    const int hi = hexValue(*p++);
    const int lo = hexValue(*p++);
    if (hi < 0 || lo < 0) {
      return false;
    }
    parsed.bytes[i] = static_cast<uint8_t>((hi << 4) | lo);
    if (i < 5) {
      if (*p != ':' && *p != '-') {
        return false;
      }
      ++p;
    }
  }
  if (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '&' && *p != '"') {
    return false;
  }
  out = parsed;
  return true;
}

}  // namespace funkmelder
