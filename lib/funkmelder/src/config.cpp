#include "funkmelder/config.hpp"

#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace funkmelder {
namespace {

void copyText(char* dest, std::size_t cap, const char* src) {
  if (cap == 0) {
    return;
  }
  if (src == nullptr) {
    dest[0] = '\0';
    return;
  }
  std::snprintf(dest, cap, "%s", src);
}

const char* skipSpace(const char* p) {
  while (*p == ' ' || *p == '\t' || *p == '\r') {
    ++p;
  }
  return p;
}

bool keyEquals(const char* line, const char* key, const char** value_out) {
  const std::size_t n = std::strlen(key);
  if (std::strncmp(line, key, n) != 0 || line[n] != '=') {
    return false;
  }
  *value_out = skipSpace(line + n + 1);
  return true;
}

void trimEnd(char* s) {
  std::size_t n = std::strlen(s);
  while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) {
    s[--n] = '\0';
  }
}

bool parseU32(const char* text, uint32_t& out) {
  if (text == nullptr || *text == '\0' || !std::isdigit(static_cast<unsigned char>(*text))) {
    return false;
  }
  char* end = nullptr;
  errno = 0;
  const unsigned long value = std::strtoul(text, &end, 10);
  if (end == text || *end != '\0' || errno == ERANGE ||
      value > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  out = static_cast<uint32_t>(value);
  return true;
}

}  // namespace

NodeConfig defaultNodeConfig() {
  return NodeConfig{};
}

GatewayConfig defaultGatewayConfig() {
  return GatewayConfig{};
}

bool parseNodeConfig(const char* text, NodeConfig& out) {
  NodeConfig cfg = defaultNodeConfig();
  if (text == nullptr) {
    return false;
  }
  char line[128];
  const char* p = text;
  while (*p != '\0') {
    std::size_t n = 0;
    while (p[n] != '\0' && p[n] != '\n' && n + 1 < sizeof(line)) {
      line[n] = p[n];
      ++n;
    }
    line[n] = '\0';
    if (p[n] == '\n') {
      p += n + 1;
    } else {
      p += n;
    }
    trimEnd(line);
    const char* body = skipSpace(line);
    if (*body == '\0' || *body == '#') {
      continue;
    }
    const char* value = nullptr;
    if (keyEquals(body, "name", &value)) {
      copyText(cfg.name, sizeof(cfg.name), value);
    } else if (keyEquals(body, "channels", &value)) {
      uint32_t channels = 0;
      if (!parseU32(value, channels) || channels < 1 || channels > 4) {
        return false;
      }
      cfg.channel_count = static_cast<uint8_t>(channels);
    } else if (keyEquals(body, "gateway", &value)) {
      if (value[0] == '\0') {
        cfg.gateway = MacAddress{};
      } else if (!parseMac(value, cfg.gateway)) {
        return false;
      }
    } else if (keyEquals(body, "wifi_channel", &value)) {
      uint32_t channel = 0;
      if (!parseU32(value, channel) || channel < 1 || channel > 13) {
        return false;
      }
      cfg.wifi_channel = static_cast<uint8_t>(channel);
    } else if (keyEquals(body, "debounce_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms > 60000) {
        return false;
      }
      cfg.debounce_ms = static_cast<uint16_t>(ms);
    } else if (keyEquals(body, "release_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms > 60000) {
        return false;
      }
      cfg.release_delay_ms = static_cast<uint16_t>(ms);
    } else if (keyEquals(body, "heartbeat_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms < 1000) {
        return false;
      }
      cfg.heartbeat_ms = ms;
    } else if (keyEquals(body, "sample_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms < kMinSleepMs || ms > 1000) {
        return false;
      }
      cfg.sample_period_ms = ms;
    } else if (keyEquals(body, "rx_window_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms > 2000) {
        return false;
      }
      cfg.rx_window_ms = ms;
    } else if (keyEquals(body, "secret", &value)) {
      copyText(cfg.secret, sizeof(cfg.secret), value);
    } else if (keyEquals(body, "install_id", &value)) {
      uint32_t id = 0;
      if (!parseU32(value, id)) {
        return false;
      }
      cfg.installation_id = id;
    } else if (keyEquals(body, "pending_secret", &value)) {
      copyText(cfg.pending_secret, sizeof(cfg.pending_secret), value);
    } else if (keyEquals(body, "previous_secret", &value)) {
      copyText(cfg.previous_secret, sizeof(cfg.previous_secret), value);
    } else if (keyEquals(body, "prev_install_id", &value)) {
      uint32_t id = 0;
      if (!parseU32(value, id)) {
        return false;
      }
      cfg.previous_installation_id = id;
    } else if (keyEquals(body, "adopt_off_ms", &value)) {
      uint32_t ms = 0;
      if (!parseU32(value, ms) || ms < 500 || ms > 60000) {
        return false;
      }
      cfg.adopt_off_ms = static_cast<uint16_t>(ms);
    }
  }
  out = cfg;
  return true;
}

bool writeNodeConfig(const NodeConfig& cfg, char* out, std::size_t cap) {
  if (out == nullptr || cap < 128) {
    return false;
  }
  char mac[18];
  formatMac(cfg.gateway, mac, sizeof(mac));
  const int n = std::snprintf(
      out, cap,
      "name=%s\nchannels=%u\ngateway=%s\nwifi_channel=%u\ndebounce_ms=%u\nrelease_ms=%u\n"
      "heartbeat_ms=%lu\nsample_ms=%lu\nrx_window_ms=%lu\nsecret=%s\ninstall_id=%lu\n"
      "pending_secret=%s\nprevious_secret=%s\nprev_install_id=%lu\nadopt_off_ms=%u\n",
      cfg.name, cfg.channel_count, mac, cfg.wifi_channel, cfg.debounce_ms, cfg.release_delay_ms,
      static_cast<unsigned long>(cfg.heartbeat_ms),
      static_cast<unsigned long>(cfg.sample_period_ms),
      static_cast<unsigned long>(cfg.rx_window_ms), cfg.secret,
      static_cast<unsigned long>(cfg.installation_id), cfg.pending_secret, cfg.previous_secret,
      static_cast<unsigned long>(cfg.previous_installation_id),
      static_cast<unsigned>(cfg.adopt_off_ms));
  return n > 0 && static_cast<std::size_t>(n) < cap;
}

bool parseGatewayConfig(const char* text, GatewayConfig& out) {
  GatewayConfig cfg = defaultGatewayConfig();
  if (text == nullptr) {
    return false;
  }
  char line[128];
  const char* p = text;
  while (*p != '\0') {
    std::size_t n = 0;
    while (p[n] != '\0' && p[n] != '\n' && n + 1 < sizeof(line)) {
      line[n] = p[n];
      ++n;
    }
    line[n] = '\0';
    if (p[n] == '\n') {
      p += n + 1;
    } else {
      p += n;
    }
    trimEnd(line);
    const char* body = skipSpace(line);
    if (*body == '\0' || *body == '#') {
      continue;
    }
    const char* value = nullptr;
    if (keyEquals(body, "espnow_channel", &value)) {
      uint32_t channel = 0;
      if (!parseU32(value, channel) || channel < 1 || channel > 13) {
        return false;
      }
      cfg.espnow_channel = static_cast<uint8_t>(channel);
    } else if (keyEquals(body, "wifi_fallback", &value)) {
      uint32_t flag = 0;
      if (!parseU32(value, flag) || flag > 1) {
        return false;
      }
      cfg.wifi_fallback = flag == 1;
    } else if (keyEquals(body, "wifi_ssid", &value)) {
      copyText(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), value);
    } else if (keyEquals(body, "wifi_psk", &value)) {
      copyText(cfg.wifi_psk, sizeof(cfg.wifi_psk), value);
    } else if (keyEquals(body, "udp_port", &value)) {
      uint32_t port = 0;
      if (!parseU32(value, port) || port == 0 || port > 65535) {
        return false;
      }
      cfg.udp_port = static_cast<uint16_t>(port);
    } else if (keyEquals(body, "hostname", &value)) {
      copyText(cfg.hostname, sizeof(cfg.hostname), value);
    } else if (keyEquals(body, "secret", &value)) {
      copyText(cfg.secret, sizeof(cfg.secret), value);
    } else if (keyEquals(body, "previous_secret", &value)) {
      copyText(cfg.previous_secret, sizeof(cfg.previous_secret), value);
    } else if (keyEquals(body, "pending_secret", &value)) {
      copyText(cfg.pending_secret, sizeof(cfg.pending_secret), value);
    }
  }
  out = cfg;
  return true;
}

bool writeGatewayConfig(const GatewayConfig& cfg, char* out, std::size_t cap) {
  if (out == nullptr || cap < 64) {
    return false;
  }
  const int n = std::snprintf(
      out, cap,
      "espnow_channel=%u\nwifi_fallback=%u\nwifi_ssid=%s\nwifi_psk=%s\n"
      "udp_port=%u\nhostname=%s\nsecret=%s\nprevious_secret=%s\npending_secret=%s\n",
      cfg.espnow_channel, cfg.wifi_fallback ? 1 : 0, cfg.wifi_ssid, cfg.wifi_psk, cfg.udp_port,
      cfg.hostname, cfg.secret, cfg.previous_secret, cfg.pending_secret);
  return n > 0 && static_cast<std::size_t>(n) < cap;
}

}  // namespace funkmelder
