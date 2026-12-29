#include "funkmelder/key_frame.hpp"

#include "funkmelder/crc16.hpp"
#include "funkmelder/sha256.hpp"

#include <cstring>

namespace funkmelder {
namespace {

constexpr uint8_t kKeyCommandType = 11;
constexpr uint8_t kKeyOfferType = 10;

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

void hmacKeyCommand(const uint8_t frame[kKeyFrameSize], const char* signing_secret, uint8_t mac[32]) {
  uint8_t input[18 + 36];
  std::memcpy(input, frame, 18);
  std::memcpy(input + 18, frame + 34, 36);
  hmacSha256(reinterpret_cast<const uint8_t*>(commandSecret(signing_secret)),
             std::strlen(commandSecret(signing_secret)), input, sizeof(input), mac);
}

void keystreamXor(const char* secret, uint32_t nonce, uint8_t* payload, std::size_t len) {
  uint8_t mac[32];
  uint8_t block[8];
  writeLe32(block, nonce);
  writeLe32(block + 4, 0x4B455931u);  // 'KEY1'
  hmacSha256(reinterpret_cast<const uint8_t*>(commandSecret(secret)), std::strlen(commandSecret(secret)),
             block, sizeof(block), mac);
  for (std::size_t i = 0; i < len; ++i) {
    payload[i] = static_cast<uint8_t>(payload[i] ^ mac[i % 32]);
  }
}

void offerMask(const MacAddress& gateway, const MacAddress& node, uint8_t* payload,
               std::size_t len) {
  uint8_t seed[12];
  std::memcpy(seed, gateway.bytes, 6);
  std::memcpy(seed + 6, node.bytes, 6);
  uint8_t digest[32];
  sha256(seed, sizeof(seed), digest);
  for (std::size_t i = 0; i < len; ++i) {
    payload[i] = static_cast<uint8_t>(payload[i] ^ digest[i % 32]);
  }
}

}  // namespace

bool encodeKeyCommand(const KeyCommand& command, const char* signing_secret,
                      uint8_t out[kKeyFrameSize]) {
  if (out == nullptr || signing_secret == nullptr) {
    return false;
  }
  std::memset(out, 0, kKeyFrameSize);
  out[0] = kProtocolMagic0;
  out[1] = kProtocolMagic1;
  out[2] = kProtocolVersion;
  out[3] = kKeyCommandType;
  std::memcpy(out + 4, command.target.bytes, 6);
  writeLe16(out + 10, command.sequence);
  out[12] = command.command;
  out[13] = command.argument;
  writeLe32(out + 14, command.nonce);
  if (command.command == kCommandSetKeyPending) {
    const std::size_t n = std::strlen(command.new_secret);
    if (n == 0 || n >= sizeof(command.new_secret)) {
      return false;
    }
    out[34] = static_cast<uint8_t>(n);
    std::memcpy(out + 35, command.new_secret, n);
    keystreamXor(signing_secret, command.nonce, out + 35, n);
  }
  uint8_t mac[32];
  hmacKeyCommand(out, signing_secret, mac);
  std::memcpy(out + 18, mac, kCommandMacLength);
  writeLe16(out + 70, crc16CcittFalse(out, 70));
  return true;
}

bool decodeKeyCommand(const uint8_t* data, std::size_t length, const char* signing_secret,
                      KeyCommand& out) {
  if (data == nullptr || length != kKeyFrameSize || signing_secret == nullptr) {
    return false;
  }
  if (data[0] != kProtocolMagic0 || data[1] != kProtocolMagic1 || data[2] != kProtocolVersion) {
    return false;
  }
  if (data[3] != kKeyCommandType) {
    return false;
  }
  if (readLe16(data + 70) != crc16CcittFalse(data, 70)) {
    return false;
  }
  uint8_t mac[32];
  hmacKeyCommand(data, signing_secret, mac);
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
  out.new_secret[0] = '\0';
  if (out.command == kCommandSetKeyPending) {
    const uint8_t n = data[34];
    if (n == 0 || n >= sizeof(out.new_secret)) {
      return false;
    }
    std::memcpy(out.new_secret, data + 35, n);
    out.new_secret[n] = '\0';
    keystreamXor(signing_secret, out.nonce, reinterpret_cast<uint8_t*>(out.new_secret), n);
  }
  return true;
}

bool encodeKeyOffer(const KeyOffer& offer, uint8_t out[kKeyFrameSize]) {
  if (out == nullptr) {
    return false;
  }
  std::memset(out, 0, kKeyFrameSize);
  out[0] = kProtocolMagic0;
  out[1] = kProtocolMagic1;
  out[2] = kProtocolVersion;
  out[3] = kKeyOfferType;
  std::memcpy(out + 4, offer.gateway.bytes, 6);
  std::memcpy(out + 10, offer.node.bytes, 6);
  out[16] = offer.wifi_channel;
  const std::size_t n = std::strlen(offer.secret);
  if (n == 0 || n >= sizeof(offer.secret)) {
    return false;
  }
  out[17] = static_cast<uint8_t>(n);
  std::memcpy(out + 18, offer.secret, n);
  offerMask(offer.gateway, offer.node, out + 18, n);
  writeLe16(out + 70, crc16CcittFalse(out, 70));
  return true;
}

bool decodeKeyOffer(const uint8_t* data, std::size_t length, KeyOffer& out) {
  if (data == nullptr || length != kKeyFrameSize) {
    return false;
  }
  if (data[0] != kProtocolMagic0 || data[1] != kProtocolMagic1 || data[2] != kProtocolVersion) {
    return false;
  }
  if (data[3] != kKeyOfferType) {
    return false;
  }
  if (readLe16(data + 70) != crc16CcittFalse(data, 70)) {
    return false;
  }
  std::memcpy(out.gateway.bytes, data + 4, 6);
  std::memcpy(out.node.bytes, data + 10, 6);
  out.wifi_channel = data[16];
  const uint8_t n = data[17];
  if (n == 0 || n >= sizeof(out.secret)) {
    return false;
  }
  std::memcpy(out.secret, data + 18, n);
  out.secret[n] = '\0';
  offerMask(out.gateway, out.node, reinterpret_cast<uint8_t*>(out.secret), n);
  return true;
}

}  // namespace funkmelder