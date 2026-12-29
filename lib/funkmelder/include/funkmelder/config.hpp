#pragma once

#include "funkmelder/mac.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr uint16_t kDefaultDebounceMs = 30;
constexpr uint16_t kDefaultReleaseMs = 1500;
constexpr uint32_t kDefaultHeartbeatMs = 30000;
constexpr uint32_t kDefaultSampleMs = 25;
constexpr uint32_t kDefaultRxWindowMs = 80;
constexpr uint8_t kDefaultWifiChannel = 1;
constexpr uint16_t kZ21Port = 21105;

// ESP8266 forced light-sleep cannot be shorter than about 10 ms and the wake
// path costs a few milliseconds, so shorter waits stay awake and poll.
constexpr uint32_t kMinSleepMs = 15;

struct NodeConfig {
  char name[24]{};
  uint8_t channel_count = 1;
  MacAddress gateway{};
  uint8_t wifi_channel = kDefaultWifiChannel;
  uint16_t debounce_ms = kDefaultDebounceMs;
  uint16_t release_delay_ms = kDefaultReleaseMs;
  uint32_t heartbeat_ms = kDefaultHeartbeatMs;
  uint32_t sample_period_ms = kDefaultSampleMs;
  uint32_t rx_window_ms = kDefaultRxWindowMs;
  char secret[32]{};
  char pending_secret[32]{};
  char previous_secret[32]{};
  uint32_t installation_id = 0;
  uint32_t previous_installation_id = 0;
  uint16_t adopt_off_ms = 2000;
  char firmware[12] = {'d', 'e', 'v', '\0'};

  bool configured() const {
    return !gateway.isZero() && channel_count >= 1 && channel_count <= 4;
  }
};

struct GatewayConfig {
  uint8_t espnow_channel = kDefaultWifiChannel;
  bool wifi_fallback = false;
  char wifi_ssid[32]{};
  char wifi_psk[64]{};
  uint16_t udp_port = kZ21Port;
  char hostname[24] = {'f', 'u', 'n', 'k', 'm', 'e', 'l', 'd', 'e', 'r', '-', 'g', 'w', '\0'};
  char secret[32]{};
  char previous_secret[32]{};
  char pending_secret[32]{};
};

inline bool validInputCount(uint8_t count) {
  return count >= 1 && count <= 4;
}

NodeConfig defaultNodeConfig();
GatewayConfig defaultGatewayConfig();

// Line-oriented key=value text. Unknown keys are ignored. Returns false if a
// known key is present but illegal (channels not 2/4, bad MAC, channel 0).
bool parseNodeConfig(const char* text, NodeConfig& out);
bool writeNodeConfig(const NodeConfig& cfg, char* out, std::size_t cap);

bool parseGatewayConfig(const char* text, GatewayConfig& out);
bool writeGatewayConfig(const GatewayConfig& cfg, char* out, std::size_t cap);

}  // namespace funkmelder
