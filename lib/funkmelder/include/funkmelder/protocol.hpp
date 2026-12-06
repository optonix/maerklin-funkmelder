#pragma once

#include "funkmelder/mac.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// Wire layout (little-endian multi-byte fields), protocol version 1.
// Offset  Size  Field
// 0       1     magic0 (0xA5)
// 1       1     magic1 (0x5A)
// 2       1     version
// 3       1     type
// 4       6     node id (STA MAC)
// 10      2     sequence
// 12      1     channel_count (2 or 4; 0 for EnterConfig)
// 13      1     flags (reserved, send 0)
// 14      1     occupied_mask (bit0 = K1, 1 = occupied)
// 15      1     wifi_channel
// 16      2     vcc_mv
// 18      4     uptime_ms
// 22      2     crc16/ccitt-false over bytes [0, 22)
constexpr uint8_t kProtocolMagic0 = 0xA5;
constexpr uint8_t kProtocolMagic1 = 0x5A;
constexpr uint8_t kProtocolVersion = 1;
constexpr std::size_t kFrameSize = 24;

enum class PacketType : uint8_t {
  Occupancy = 1,
  Heartbeat = 2,
  EnterConfig = 3,
};

#pragma pack(push, 1)
struct RadioFrame {
  uint8_t magic0;
  uint8_t magic1;
  uint8_t version;
  uint8_t type;
  uint8_t node_id[6];
  uint16_t sequence_le;
  uint8_t channel_count;
  uint8_t flags;
  uint8_t occupied_mask;
  uint8_t wifi_channel;
  uint16_t vcc_mv_le;
  uint32_t uptime_ms_le;
  uint16_t crc_le;
};
#pragma pack(pop)

static_assert(sizeof(RadioFrame) == kFrameSize, "RadioFrame must stay a 24-byte packed frame");

struct DecodedFrame {
  PacketType type = PacketType::Occupancy;
  MacAddress node_id{};
  uint16_t sequence = 0;
  uint8_t channel_count = 0;
  uint8_t flags = 0;
  uint8_t occupied_mask = 0;
  uint8_t wifi_channel = 0;
  uint16_t vcc_mv = 0;
  uint32_t uptime_ms = 0;
};

bool encodeFrame(const DecodedFrame& frame, uint8_t out[kFrameSize]);
bool decodeFrame(const uint8_t* data, std::size_t length, DecodedFrame& out);

}  // namespace funkmelder
