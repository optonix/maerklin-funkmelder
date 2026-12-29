#include "boot_store.hpp"

#include "funkmelder/boot_counter.hpp"

#include <EEPROM.h>

namespace funkmelder {
namespace {

constexpr int kEepromSize = 16;
uint8_t g_last_saved = 0xFF;
bool g_ready = false;

}  // namespace

bool bootCounterBegin() {
  EEPROM.begin(kEepromSize);
  g_ready = true;
  return true;
}

uint8_t bootCounterLoad() {
  if (!g_ready) {
    bootCounterBegin();
  }
  uint8_t raw[kBootCounterBytes];
  for (std::size_t i = 0; i < kBootCounterBytes; ++i) {
    raw[i] = EEPROM.read(static_cast<int>(i));
  }
  uint8_t count = 0;
  if (!decodeBootCounter(raw, sizeof(raw), count)) {
    return 0;
  }
  g_last_saved = count;
  return count;
}

bool bootCounterSave(uint8_t count) {
  if (!g_ready) {
    bootCounterBegin();
  }
  if (count == g_last_saved) {
    return true;
  }
  uint8_t raw[kBootCounterBytes];
  if (!encodeBootCounter(count, raw)) {
    return false;
  }
  for (std::size_t i = 0; i < kBootCounterBytes; ++i) {
    EEPROM.write(static_cast<int>(i), raw[i]);
  }
  if (!EEPROM.commit()) {
    return false;
  }
  g_last_saved = count;
  return true;
}

}  // namespace funkmelder
