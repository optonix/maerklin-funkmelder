#include "funkmelder/protocol.hpp"

#include "funkmelder/crc16.hpp"

#include <cstring>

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

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

bool encodeFrame(const DecodedFrame& frame, uint8_t out[kFrameSize]) {
  if (out == nullptr) {
    return false;
  }
  std::memset(out, 0, kFrameSize);
  out[0] = kProtocolMagic0;
  out[1] = kProtocolMagic1;
  out[2] = kProtocolVersion;
  out[3] = static_cast<uint8_t>(frame.type);
  std::memcpy(out + 4, frame.node_id.bytes, 6);
  writeLe16(out + 10, frame.sequence);
  out[12] = frame.channel_count;
  out[13] = frame.flags;
  out[14] = frame.occupied_mask;
  out[15] = frame.wifi_channel;
  writeLe16(out + 16, frame.vcc_mv);
  writeLe32(out + 18, frame.uptime_ms);
  writeLe16(out + 22, crc16CcittFalse(out, 22));
  return true;
}

bool decodeFrame(const uint8_t* data, std::size_t length, DecodedFrame& out) {
  if (data == nullptr || length != kFrameSize) {
    return false;
  }
  if (data[0] != kProtocolMagic0 || data[1] != kProtocolMagic1) {
    return false;
  }
  if (data[2] != kProtocolVersion) {
    return false;
  }
  const uint16_t expect = crc16CcittFalse(data, 22);
  if (readLe16(data + 22) != expect) {
    return false;
  }
  const uint8_t type = data[3];
  if (type != static_cast<uint8_t>(PacketType::Occupancy) &&
      type != static_cast<uint8_t>(PacketType::Heartbeat) &&
      type != static_cast<uint8_t>(PacketType::EnterConfig)) {
    return false;
  }
  out.type = static_cast<PacketType>(type);
  std::memcpy(out.node_id.bytes, data + 4, 6);
  out.sequence = readLe16(data + 10);
  out.channel_count = data[12];
  out.flags = data[13];
  out.occupied_mask = data[14];
  out.wifi_channel = data[15];
  out.vcc_mv = readLe16(data + 16);
  out.uptime_ms = readLe32(data + 18);
  return true;
}

}  // namespace funkmelder
