#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, xorout 0x0000, no reflection.
// Check value for ASCII "123456789" is 0x29B1.
uint16_t crc16CcittFalse(const uint8_t* data, std::size_t length);

}  // namespace funkmelder
