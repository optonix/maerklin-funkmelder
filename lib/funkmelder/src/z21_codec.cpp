#include "funkmelder/z21_codec.hpp"

namespace funkmelder {
namespace {

void writeLe16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
}

void writeLe32(uint8_t* p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
  p[2] = static_cast<uint8_t>(value >> 16);
  p[3] = static_cast<uint8_t>(value >> 24);
}

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

}  // namespace

Z21Cursor::Z21Cursor(const uint8_t* data, std::size_t length) : data_(data), length_(length) {}

bool Z21Cursor::next(Z21View& out) {
  if (data_ == nullptr || offset_ + 4 > length_) {
    return false;
  }
  const uint16_t declared = readLe16(data_ + offset_);
  if (declared < 4 || offset_ + declared > length_) {
    return false;
  }
  out.length = declared;
  out.header = readLe16(data_ + offset_ + 2);
  out.data = data_ + offset_ + 4;
  out.data_len = static_cast<std::size_t>(declared - 4);
  offset_ += declared;
  return true;
}

uint8_t z21Xor(const uint8_t* data, std::size_t length_without_xor) {
  uint8_t x = 0;
  for (std::size_t i = 0; i < length_without_xor; ++i) {
    x = static_cast<uint8_t>(x ^ data[i]);
  }
  return x;
}

std::size_t z21Append(uint8_t* buffer, std::size_t cap, std::size_t offset, uint16_t header,
                      const uint8_t* data, std::size_t data_len) {
  if (buffer == nullptr || offset + 4 + data_len > cap) {
    return 0;
  }
  writeLe16(buffer + offset, static_cast<uint16_t>(4 + data_len));
  writeLe16(buffer + offset + 2, header);
  if (data_len > 0 && data != nullptr) {
    for (std::size_t i = 0; i < data_len; ++i) {
      buffer[offset + 4 + i] = data[i];
    }
  }
  return 4 + data_len;
}

std::size_t z21AppendXbus(uint8_t* buffer, std::size_t cap, std::size_t offset,
                          const uint8_t* payload, std::size_t payload_len) {
  if (payload == nullptr || offset + 4 + payload_len + 1 > cap) {
    return 0;
  }
  uint8_t tmp[16];
  if (payload_len > sizeof(tmp)) {
    return 0;
  }
  for (std::size_t i = 0; i < payload_len; ++i) {
    tmp[i] = payload[i];
  }
  tmp[payload_len] = z21Xor(payload, payload_len);
  return z21Append(buffer, cap, offset, kZ21HeaderX, tmp, payload_len + 1);
}

std::size_t z21AppendRmBus(uint8_t* buffer, std::size_t cap, std::size_t offset, uint8_t group,
                           const uint8_t status[10]) {
  uint8_t data[11];
  data[0] = group;
  for (int i = 0; i < 10; ++i) {
    data[1 + i] = status != nullptr ? status[i] : 0;
  }
  return z21Append(buffer, cap, offset, kZ21HeaderRmBusChanged, data, sizeof(data));
}

std::size_t z21AppendSerial(uint8_t* buffer, std::size_t cap, std::size_t offset) {
  uint8_t data[4];
  writeLe32(data, kZ21SerialNumber);
  return z21Append(buffer, cap, offset, kZ21HeaderSerial, data, sizeof(data));
}

std::size_t z21AppendHwInfo(uint8_t* buffer, std::size_t cap, std::size_t offset) {
  uint8_t data[8] = {0x01, 0x02, 0x00, 0x00, 0x40, 0x01, 0x00, 0x00};
  writeLe32(data, kZ21HwType);
  // Firmware 1.40 BCD, little endian: 0x40 0x01 0x00 0x00.
  data[4] = 0x40;
  data[5] = 0x01;
  data[6] = 0x00;
  data[7] = 0x00;
  return z21Append(buffer, cap, offset, kZ21HeaderHwInfo, data, sizeof(data));
}

std::size_t z21AppendFlags(uint8_t* buffer, std::size_t cap, std::size_t offset, uint32_t flags) {
  uint8_t data[4];
  writeLe32(data, flags);
  return z21Append(buffer, cap, offset, kZ21HeaderGetFlags, data, sizeof(data));
}

std::size_t z21AppendSystemState(uint8_t* buffer, std::size_t cap, std::size_t offset,
                                 uint8_t central_state) {
  uint8_t data[16] = {};
  data[12] = central_state;
  data[15] = kZ21CapabilityDetector;
  return z21Append(buffer, cap, offset, kZ21HeaderSystemState, data, sizeof(data));
}

bool z21XbusXorOk(const uint8_t* data, std::size_t data_len) {
  if (data == nullptr || data_len < 2) {
    return false;
  }
  return z21Xor(data, data_len - 1) == data[data_len - 1];
}

}  // namespace funkmelder
