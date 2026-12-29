#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr std::size_t kBootCounterBytes = 6;

// Tiny record: magic 'P','C', count, reserved, CRC-16. Independent of LittleFS.
bool encodeBootCounter(uint8_t count, uint8_t out[kBootCounterBytes]);
bool decodeBootCounter(const uint8_t* data, std::size_t length, uint8_t& count_out);

// ESP8266 image: first byte 0xE9, size within flash budget.
bool nodeImageHeaderOk(const uint8_t* data, std::size_t length, std::size_t total_size);

}  // namespace funkmelder
