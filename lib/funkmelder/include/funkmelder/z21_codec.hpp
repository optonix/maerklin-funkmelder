#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr uint16_t kZ21HeaderSerial = 0x0010;
constexpr uint16_t kZ21HeaderHwInfo = 0x001A;
constexpr uint16_t kZ21HeaderLogoff = 0x0030;
constexpr uint16_t kZ21HeaderX = 0x0040;
constexpr uint16_t kZ21HeaderSetFlags = 0x0050;
constexpr uint16_t kZ21HeaderGetFlags = 0x0051;
constexpr uint16_t kZ21HeaderRmBusChanged = 0x0080;
constexpr uint16_t kZ21HeaderRmBusGet = 0x0081;
constexpr uint16_t kZ21HeaderRmBusProgram = 0x0082;
constexpr uint16_t kZ21HeaderSystemState = 0x0084;
constexpr uint16_t kZ21HeaderSystemGet = 0x0085;

constexpr uint32_t kZ21FlagDrive = 0x00000001u;
constexpr uint32_t kZ21FlagRbus = 0x00000002u;
constexpr uint32_t kZ21FlagSystem = 0x00000100u;

constexpr uint32_t kZ21SerialNumber = 0x4B4E5546u;  // bytes 'F','U','N','K'
constexpr uint32_t kZ21HwType = 0x00000201u;        // black Z21, 2013 hardware id
constexpr uint8_t kZ21CentralTrackOff = 0x02;
constexpr uint8_t kZ21CentralEmergency = 0x01;
constexpr uint8_t kZ21CapabilityDetector = 0x40;

struct Z21View {
  uint16_t length = 0;
  uint16_t header = 0;
  const uint8_t* data = nullptr;
  std::size_t data_len = 0;
};

class Z21Cursor {
public:
  Z21Cursor(const uint8_t* data, std::size_t length);
  bool next(Z21View& out);

private:
  const uint8_t* data_ = nullptr;
  std::size_t length_ = 0;
  std::size_t offset_ = 0;
};

uint8_t z21Xor(const uint8_t* data, std::size_t length_without_xor);

// Appends one dataset. Returns the number of bytes written, or 0 if it does not fit.
std::size_t z21Append(uint8_t* buffer, std::size_t cap, std::size_t offset, uint16_t header,
                      const uint8_t* data, std::size_t data_len);

std::size_t z21AppendXbus(uint8_t* buffer, std::size_t cap, std::size_t offset,
                          const uint8_t* payload, std::size_t payload_len);

std::size_t z21AppendRmBus(uint8_t* buffer, std::size_t cap, std::size_t offset, uint8_t group,
                           const uint8_t status[10]);

std::size_t z21AppendSerial(uint8_t* buffer, std::size_t cap, std::size_t offset);
std::size_t z21AppendHwInfo(uint8_t* buffer, std::size_t cap, std::size_t offset);
std::size_t z21AppendFlags(uint8_t* buffer, std::size_t cap, std::size_t offset, uint32_t flags);
std::size_t z21AppendSystemState(uint8_t* buffer, std::size_t cap, std::size_t offset,
                                 uint8_t central_state);

bool z21XbusXorOk(const uint8_t* data, std::size_t data_len);

}  // namespace funkmelder
