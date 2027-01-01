#include "funkmelder/protocol.hpp"

#include "funkmelder/crc16.hpp"
#include "funkmelder/sha256.hpp"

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
  const bool known = (type >= static_cast<uint8_t>(PacketType::Occupancy) &&
                      type <= static_cast<uint8_t>(PacketType::AdoptRequest) &&
                      type != static_cast<uint8_t>(PacketType::AuthCommand)) ||
                     type == static_cast<uint8_t>(PacketType::Status);
  if (!known) {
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
  out.info_text[0] = '\0';
  out.raw_mask = 0;
  out.occupy_count = 0;
  out.release_count = 0;
  if (out.type == PacketType::Status) {
    out.raw_mask = out.occupied_mask;
    out.occupy_count = out.vcc_mv;
    out.release_count = static_cast<uint16_t>(out.uptime_ms);
  }
  if (out.type == PacketType::Info) {
    std::size_t n = 0;
    while (n < 10 && data[12 + n] >= 32 && data[12 + n] < 127) {
      out.info_text[n] = static_cast<char>(data[12 + n]);
      ++n;
    }
    out.info_text[n] = '\0';
  }
  return true;
}

bool encodeInfo(const MacAddress& node, uint8_t wifi_channel, const char* text,
                uint8_t out[kFrameSize]) {
  DecodedFrame frame;
  frame.type = PacketType::Info;
  frame.node_id = node;
  frame.wifi_channel = wifi_channel;
  if (!encodeFrame(frame, out)) {
    return false;
  }
  std::memset(out + 12, 0, 10);
  if (text != nullptr) {
    std::size_t n = std::strlen(text);
    if (n > 10) {
      n = 10;
    }
    std::memcpy(out + 12, text, n);
  }
  writeLe16(out + 22, crc16CcittFalse(out, 22));
  return true;
}

bool encodeStatus(const MacAddress& node, uint16_t sequence, uint8_t channel_count,
                  uint8_t raw_mask, uint8_t wifi_channel, uint16_t occupy_count,
                  uint16_t release_count, uint8_t out[kFrameSize]) {
  DecodedFrame frame;
  frame.type = PacketType::Status;
  frame.node_id = node;
  frame.sequence = sequence;
  frame.channel_count = channel_count;
  frame.flags = kStatusFlagRawValid;
  frame.occupied_mask = raw_mask;
  frame.wifi_channel = wifi_channel;
  frame.vcc_mv = occupy_count;
  frame.uptime_ms = release_count;
  return encodeFrame(frame, out);
}

namespace {

bool secretBytes(const char* secret, const uint8_t** key, std::size_t* length) {
  const char* used = commandSecret(secret);
  if (used == nullptr || used[0] == '\0') {
    return false;
  }
  *key = reinterpret_cast<const uint8_t*>(used);
  *length = std::strlen(used);
  return true;
}

}  // namespace

bool encodeAuthCommand(const AuthCommand& command, const char* secret,
                       uint8_t out[kCommandFrameSize]) {
  const uint8_t* key = nullptr;
  std::size_t key_len = 0;
  if (out == nullptr || !secretBytes(secret, &key, &key_len)) {
    return false;
  }
  std::memset(out, 0, kCommandFrameSize);
  out[0] = kProtocolMagic0;
  out[1] = kProtocolMagic1;
  out[2] = kProtocolVersion;
  out[3] = static_cast<uint8_t>(PacketType::AuthCommand);
  std::memcpy(out + 4, command.target.bytes, 6);
  writeLe16(out + 10, command.sequence);
  out[12] = command.command;
  out[13] = command.argument;
  writeLe32(out + 14, command.nonce);
  if (command.command == kCommandUpdateFirmware && command.firmware_target[0] != '\0') {
    std::size_t n = std::strlen(command.firmware_target);
    if (n > 10) {
      n = 10;
    }
    std::memcpy(out + 34, command.firmware_target, n);
  }
  uint8_t mac[32];
  hmacSha256(key, key_len, out, 18, mac);
  std::memcpy(out + 18, mac, kCommandMacLength);
  writeLe16(out + 46, crc16CcittFalse(out, 46));
  return true;
}

bool decodeAuthCommand(const uint8_t* data, std::size_t length, const char* secret,
                       AuthCommand& out) {
  const uint8_t* key = nullptr;
  std::size_t key_len = 0;
  if (data == nullptr || length != kCommandFrameSize || !secretBytes(secret, &key, &key_len)) {
    return false;
  }
  if (data[0] != kProtocolMagic0 || data[1] != kProtocolMagic1 || data[2] != kProtocolVersion) {
    return false;
  }
  if (data[3] != static_cast<uint8_t>(PacketType::AuthCommand)) {
    return false;
  }
  if (readLe16(data + 46) != crc16CcittFalse(data, 46)) {
    return false;
  }
  uint8_t mac[32];
  hmacSha256(key, key_len, data, 18, mac);
  uint8_t diff = 0;
  for (std::size_t i = 0; i < kCommandMacLength; ++i) {
    diff = static_cast<uint8_t>(diff | (data[18 + i] ^ mac[i]));
  }
  if (diff != 0) {
    return false;
  }
  std::memcpy(out.target.bytes, data + 4, 6);
  out.sequence = readLe16(data + 10);
  out.command = data[12];
  out.argument = data[13];
  out.nonce = readLe32(data + 14);
  out.firmware_target[0] = '\0';
  if (out.command == kCommandUpdateFirmware) {
    std::size_t n = 0;
    while (n < 10 && data[34 + n] >= 32 && data[34 + n] < 127) {
      out.firmware_target[n] = static_cast<char>(data[34 + n]);
      ++n;
    }
    out.firmware_target[n] = '\0';
  }
  return true;
}

const char* commandSecret(const char* secret) {
  if (secret == nullptr || secret[0] == '\0') {
    return kDefaultCommandSecret;
  }
  return secret;
}

bool decodeAuthCommandForNode(const uint8_t* data, std::size_t length, const char* secret,
                              AuthCommand& out) {
  if (decodeAuthCommand(data, length, secret, out)) {
    return true;
  }
  if (secret != nullptr && secret[0] != '\0') {
    return false;
  }
  return decodeAuthCommand(data, length, kDefaultCommandSecret, out);
}

const char* packetTypeName(PacketType type) {
  switch (type) {
    case PacketType::Occupancy:
      return "Occupancy";
    case PacketType::Heartbeat:
      return "Heartbeat";
    case PacketType::EnterConfig:
      return "EnterConfig";
    case PacketType::Beacon:
      return "Beacon";
    case PacketType::Ack:
      return "Ack";
    case PacketType::Probe:
      return "Probe";
    case PacketType::AuthCommand:
      return "AuthCommand";
    case PacketType::Info:
      return "Info";
    case PacketType::AdoptRequest:
      return "AdoptRequest";
    case PacketType::Status:
      return "Status";
  }
  return "?";
}

}  // namespace funkmelder
