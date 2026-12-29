#include "funkmelder/boot_counter.hpp"

#include "funkmelder/crc16.hpp"

namespace funkmelder {

bool encodeBootCounter(uint8_t count, uint8_t out[kBootCounterBytes]) {
  if (out == nullptr) {
    return false;
  }
  out[0] = 'P';
  out[1] = 'C';
  out[2] = count;
  out[3] = 0;
  const uint16_t crc = crc16CcittFalse(out, 4);
  out[4] = static_cast<uint8_t>(crc);
  out[5] = static_cast<uint8_t>(crc >> 8);
  return true;
}

bool decodeBootCounter(const uint8_t* data, std::size_t length, uint8_t& count_out) {
  if (data == nullptr || length < kBootCounterBytes) {
    return false;
  }
  if (data[0] != 'P' || data[1] != 'C') {
    return false;
  }
  const uint16_t expect = crc16CcittFalse(data, 4);
  const uint16_t got = static_cast<uint16_t>(data[4] | (static_cast<uint16_t>(data[5]) << 8));
  if (got != expect) {
    return false;
  }
  count_out = data[2];
  return true;
}

bool nodeImageHeaderOk(const uint8_t* data, std::size_t length, std::size_t total_size) {
  if (data == nullptr || length < 1) {
    return false;
  }
  if (data[0] != 0xE9) {
    return false;
  }
  return total_size >= 4096 && total_size <= 1044464;
}

}  // namespace funkmelder
