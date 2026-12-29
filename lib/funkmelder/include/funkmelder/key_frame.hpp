#pragma once

#include "funkmelder/mac.hpp"
#include "funkmelder/protocol.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr std::size_t kKeyFrameSize = 72;
constexpr uint8_t kCommandSetKeyPending = 4;
constexpr uint8_t kCommandConfirmKey = 5;

constexpr uint8_t kBeaconFlagLearnOpen = 0x01;
constexpr uint8_t kBeaconFlagAdoptOpen = 0x02;
constexpr uint8_t kNodeFlagAdopt = 0x01;
constexpr uint8_t kNodeFlagKeyPending = 0x02;
constexpr uint8_t kNodeFlagKeySwitched = 0x04;
constexpr uint8_t kCommandRevertKey = 6;
constexpr uint32_t kKeyPendingTimeoutMs = 600000;
constexpr uint32_t kAdoptWindowMs = 600000;

struct KeyCommand {
  MacAddress target{};
  uint16_t sequence = 0;
  uint8_t command = kCommandSetKeyPending;
  uint8_t argument = 0;
  uint32_t nonce = 0;
  char new_secret[32]{};
};

bool encodeKeyCommand(const KeyCommand& command, const char* signing_secret,
                      uint8_t out[kKeyFrameSize]);
bool decodeKeyCommand(const uint8_t* data, std::size_t length, const char* signing_secret,
                      KeyCommand& out);

struct KeyOffer {
  MacAddress gateway{};
  MacAddress node{};
  uint8_t wifi_channel = 0;
  char secret[32]{};
};

bool encodeKeyOffer(const KeyOffer& offer, uint8_t out[kKeyFrameSize]);
bool decodeKeyOffer(const uint8_t* data, std::size_t length, KeyOffer& out);

}  // namespace funkmelder