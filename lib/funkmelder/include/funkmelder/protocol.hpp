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
// 12      1     channel_count (1..4; 0 on beacon/ack/probe)
// 13      1     flags (Ack: bit0 = info wanted; older nodes ignore)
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
  EnterConfig = 3,  // unsigned legacy; nodes ignore it
  Beacon = 4,
  Ack = 5,
  Probe = 6,
  AuthCommand = 7,
  Info = 8,  // short firmware tag in bytes 12..21
  AdoptRequest = 9,
  // Optional diagnostics. Same 24-byte frame. Older gateways drop unknown types.
  // occupied_mask is the raw (undebounced) occupied mask, bit0 = K1.
  // vcc_mv holds the occupy-transition count, uptime_ms the release-transition count.
  Status = 12,
};

constexpr uint8_t kStatusFlagRawValid = 0x80;

constexpr std::size_t kAirCapacity = 80;
constexpr std::size_t kCommandFrameSize = 48;
constexpr std::size_t kCommandMacLength = 16;
constexpr uint8_t kCommandEnterConfig = 1;
constexpr uint8_t kCommandSetChannels = 2;
constexpr uint8_t kCommandUpdateFirmware = 3;
// Used when a node has not stored an installation secret yet. The gateway
// signs a second copy of each command with this key so discovery-only nodes
// can still accept remote config and fleet OTA.
constexpr char kDefaultCommandSecret[] = "funkmelder";
constexpr uint8_t kAckFlagInfoWanted = 0x01;

struct AuthCommand {
  MacAddress target{};
  uint16_t sequence = 0;
  uint8_t command = kCommandEnterConfig;
  uint8_t argument = 0;
  uint32_t nonce = 0;
  // Populated for kCommandUpdateFirmware only (bytes 34..43 on wire, not MAC’d).
  char firmware_target[11]{};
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
  char info_text[11]{};
  uint8_t raw_mask = 0;
  uint16_t occupy_count = 0;
  uint16_t release_count = 0;
};

bool encodeFrame(const DecodedFrame& frame, uint8_t out[kFrameSize]);
bool encodeInfo(const MacAddress& node, uint8_t wifi_channel, const char* text,
                uint8_t out[kFrameSize]);
bool encodeStatus(const MacAddress& node, uint16_t sequence, uint8_t channel_count,
                  uint8_t raw_mask, uint8_t wifi_channel, uint16_t occupy_count,
                  uint16_t release_count, uint8_t out[kFrameSize]);
bool decodeFrame(const uint8_t* data, std::size_t length, DecodedFrame& out);

// Authenticated command. HMAC-SHA256 (first 16 bytes) over the header, keyed by
// the installation secret. An empty secret uses kDefaultCommandSecret.
bool encodeAuthCommand(const AuthCommand& command, const char* secret,
                       uint8_t out[kCommandFrameSize]);
bool decodeAuthCommand(const uint8_t* data, std::size_t length, const char* secret,
                       AuthCommand& out);
// Accepts the stored secret, or kDefaultCommandSecret when the node secret is empty.
bool decodeAuthCommandForNode(const uint8_t* data, std::size_t length, const char* secret,
                              AuthCommand& out);
const char* commandSecret(const char* secret);
const char* packetTypeName(PacketType type);

}  // namespace funkmelder
