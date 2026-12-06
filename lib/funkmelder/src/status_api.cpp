#include "funkmelder/status_api.hpp"

#include "funkmelder/config.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace funkmelder {
namespace {

bool urlDecode(const char* in, char* out, std::size_t cap) {
  if (in == nullptr || out == nullptr || cap == 0) {
    return false;
  }
  std::size_t w = 0;
  for (std::size_t i = 0; in[i] != '\0' && in[i] != '&'; ++i) {
    char c = in[i];
    if (c == '+') {
      c = ' ';
    } else if (c == '%' && std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
               std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
      auto hex = [](char h) {
        if (h >= '0' && h <= '9') return h - '0';
        if (h >= 'a' && h <= 'f') return h - 'a' + 10;
        return h - 'A' + 10;
      };
      c = static_cast<char>((hex(in[i + 1]) << 4) | hex(in[i + 2]));
      i += 2;
    }
    if (w + 1 >= cap) {
      return false;
    }
    out[w++] = c;
  }
  out[w] = '\0';
  return true;
}

const char* findKey(const char* body, const char* key) {
  const std::size_t n = std::strlen(key);
  const char* p = body;
  while ((p = std::strstr(p, key)) != nullptr) {
    const bool boundary = p == body || p[-1] == '"' || p[-1] == '{' || p[-1] == ',' ||
                          p[-1] == '&' || p[-1] == '?' || p[-1] == ' ' || p[-1] == '\n';
    if (boundary && p[n] == '=') {
      return p + n + 1;
    }
    if (boundary && p[n] == '"') {
      const char* colon = std::strchr(p + n, ':');
      if (colon != nullptr && colon - (p + n) < 6) {
        const char* v = colon + 1;
        while (*v == ' ' || *v == '\t') {
          ++v;
        }
        return v;
      }
    }
    ++p;
  }
  return nullptr;
}

bool parseNumber(const char* p, uint32_t& out) {
  if (p == nullptr) {
    return false;
  }
  while (*p == ' ' || *p == '"') {
    ++p;
  }
  if (!std::isdigit(static_cast<unsigned char>(*p))) {
    return false;
  }
  char* end = nullptr;
  out = static_cast<uint32_t>(std::strtoul(p, &end, 10));
  return end != p;
}

bool parseMacField(const char* p, MacAddress& mac) {
  if (p == nullptr) {
    return false;
  }
  while (*p == ' ') {
    ++p;
  }
  char buf[32];
  if (*p == '"') {
    ++p;
    std::size_t n = 0;
    while (*p != '\0' && *p != '"' && n + 1 < sizeof(buf)) {
      buf[n++] = *p++;
    }
    buf[n] = '\0';
  } else if (!urlDecode(p, buf, sizeof(buf))) {
    return false;
  }
  return parseMac(buf, mac);
}

}  // namespace

bool parseAssignment(const char* body, NodeAssignment& out) {
  if (body == nullptr || body[0] == '\0') {
    return false;
  }
  NodeAssignment parsed{};
  if (!parseMacField(findKey(body, "mac"), parsed.mac)) {
    return false;
  }
  const char* forget = findKey(body, "forget");
  if (forget != nullptr) {
    while (*forget == ' ' || *forget == '"') {
      ++forget;
    }
    parsed.forget = *forget == '1' || *forget == 't' || *forget == 'T';
  }
  if (!parsed.forget) {
    uint32_t base = 0;
    uint32_t channels = 0;
    if (!parseNumber(findKey(body, "base"), base) || base < 1 ||
        base > FeedbackModel::kInputCount) {
      return false;
    }
    if (!parseNumber(findKey(body, "channels"), channels) ||
        !validInputCount(static_cast<uint8_t>(channels))) {
      return false;
    }
    parsed.base_address = static_cast<uint16_t>(base);
    parsed.channel_count = static_cast<uint8_t>(channels);
    const char* name = findKey(body, "name");
    if (name != nullptr) {
      char buf[24];
      if (*name == '"') {
        ++name;
        std::size_t n = 0;
        while (*name != '\0' && *name != '"' && n + 1 < sizeof(parsed.name)) {
          parsed.name[n++] = *name++;
        }
        parsed.name[n] = '\0';
      } else if (urlDecode(name, buf, sizeof(buf))) {
        std::snprintf(parsed.name, sizeof(parsed.name), "%s", buf);
      }
    }
  }
  out = parsed;
  return true;
}

std::size_t writeNodesJson(const NodeRegistry& registry, uint8_t gateway_channel, uint32_t now_ms,
                           char* out, std::size_t cap) {
  if (out == nullptr || cap < 32) {
    return 0;
  }
  int used = std::snprintf(out, cap, "{\"gateway_channel\":%u,\"nodes\":[", gateway_channel);
  if (used < 0 || static_cast<std::size_t>(used) >= cap) {
    return 0;
  }
  bool first = true;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    char mac[18];
    formatMac(node->mac, mac, sizeof(mac));
    const uint32_t age =
        node->last_seen_ms == 0 ? 0 : static_cast<uint32_t>(now_ms - node->last_seen_ms);
    const int mismatch = node->last_wifi_channel != 0 && node->last_wifi_channel != gateway_channel;
    char item[192];
    const int n = std::snprintf(
        item, sizeof(item),
        "%s{\"mac\":\"%s\",\"name\":\"%s\",\"base\":%u,\"channels\":%u,\"mask\":%u,\"rssi\":%d,"
        "\"gaps\":%u,\"vcc_mv\":%u,\"wifi_channel\":%u,\"channel_mismatch\":%s,\"age_ms\":%lu}",
        first ? "" : ",", mac, node->name, node->base_address, node->channel_count, node->last_mask,
        node->last_rssi, node->gap_count, node->vcc_mv, node->last_wifi_channel,
        mismatch ? "true" : "false", static_cast<unsigned long>(age));
    if (n < 0 || static_cast<std::size_t>(used) + static_cast<std::size_t>(n) + 3 >= cap) {
      return 0;
    }
    std::memcpy(out + used, item, static_cast<std::size_t>(n));
    used += n;
    first = false;
  }
  if (static_cast<std::size_t>(used) + 3 >= cap) {
    return 0;
  }
  out[used++] = ']';
  out[used++] = '}';
  out[used] = '\0';
  return static_cast<std::size_t>(used);
}

std::size_t writeFeedbackJson(const FeedbackModel& feedback, char* out, std::size_t cap) {
  if (out == nullptr || cap < 64) {
    return 0;
  }
  int used = std::snprintf(out, cap, "{\"modules\":[");
  if (used < 0) {
    return 0;
  }
  for (uint8_t module = 0; module < FeedbackModel::kModules; ++module) {
    uint8_t byte = 0;
    for (uint8_t contact = 0; contact < 8; ++contact) {
      if (feedback.get(static_cast<uint16_t>(module * 8 + contact + 1))) {
        byte = static_cast<uint8_t>(byte | (1u << contact));
      }
    }
    char item[8];
    const int n = std::snprintf(item, sizeof(item), "%s%u", module == 0 ? "" : ",", byte);
    if (n < 0 || static_cast<std::size_t>(used) + static_cast<std::size_t>(n) + 3 >= cap) {
      return 0;
    }
    std::memcpy(out + used, item, static_cast<std::size_t>(n));
    used += n;
  }
  if (static_cast<std::size_t>(used) + 3 >= cap) {
    return 0;
  }
  out[used++] = ']';
  out[used++] = '}';
  out[used] = '\0';
  return static_cast<std::size_t>(used);
}

}  // namespace funkmelder
