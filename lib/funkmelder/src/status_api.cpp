#include "funkmelder/status_api.hpp"

#include "funkmelder/config.hpp"
#include "funkmelder/firmware_version.hpp"
#include "funkmelder/node_ota_status.hpp"

#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace funkmelder {
namespace {

bool jsonEscape(const char* in, char* out, std::size_t cap) {
  if (out == nullptr || cap == 0) {
    return false;
  }
  std::size_t w = 0;
  if (in == nullptr) {
    out[0] = '\0';
    return true;
  }
  for (std::size_t i = 0; in[i] != '\0'; ++i) {
    const unsigned char c = static_cast<unsigned char>(in[i]);
    const char* seq = nullptr;
    if (c == '"') {
      seq = "\\\"";
    } else if (c == '\\') {
      seq = "\\\\";
    } else if (c == '\n') {
      seq = "\\n";
    } else if (c == '\r') {
      seq = "\\r";
    } else if (c == '\t') {
      seq = "\\t";
    }
    if (seq != nullptr) {
      const std::size_t n = std::strlen(seq);
      if (w + n >= cap) {
        out[0] = '\0';
        return false;
      }
      std::memcpy(out + w, seq, n);
      w += n;
      continue;
    }
    if (c < 32) {
      continue;
    }
    if (w + 1 >= cap) {
      out[0] = '\0';
      return false;
    }
    out[w++] = static_cast<char>(c);
  }
  out[w] = '\0';
  return true;
}

bool appendRaw(char* out, std::size_t cap, std::size_t& used, const char* text) {
  if (out == nullptr || text == nullptr || used >= cap) {
    return false;
  }
  const std::size_t n = std::strlen(text);
  if (used + n >= cap) {
    return false;
  }
  std::memcpy(out + used, text, n);
  used += n;
  out[used] = '\0';
  return true;
}

bool appendEscaped(char* out, std::size_t cap, std::size_t& used, const char* text) {
  char escaped[160];
  if (!jsonEscape(text, escaped, sizeof(escaped))) {
    return false;
  }
  return appendRaw(out, cap, used, escaped);
}

bool snprintfFits(int n, std::size_t cap) {
  return n >= 0 && static_cast<std::size_t>(n) < cap;
}

const char* findToken(const char* p, const char* key) {
  char pattern[24];
  std::snprintf(pattern, sizeof(pattern), "\"%s\"", key);
  const char* hit = std::strstr(p, pattern);
  if (hit == nullptr) {
    return nullptr;
  }
  hit += std::strlen(pattern);
  while (*hit == ' ' || *hit == ':') {
    ++hit;
  }
  return hit;
}

bool readJsonString(const char* p, char* out, std::size_t cap) {
  if (p == nullptr || *p != '"') {
    return false;
  }
  ++p;
  std::size_t w = 0;
  while (*p != '\0' && *p != '"') {
    char c = *p++;
    if (c == '\\' && *p != '\0') {
      c = *p++;
    }
    if (w + 1 < cap) {
      out[w++] = c;
    }
  }
  if (cap > 0) {
    out[w < cap ? w : cap - 1] = '\0';
  }
  return true;
}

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
  errno = 0;
  const unsigned long value = std::strtoul(p, &end, 10);
  if (end == p || errno == ERANGE || value > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  if (*end == '"') {
    ++end;
  }
  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') {
    ++end;
  }
  if (*end != '\0' && *end != ',' && *end != '}' && *end != '&') {
    return false;
  }
  out = static_cast<uint32_t>(value);
  return true;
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

bool writeNodeArray(const NodeRegistry& registry, uint8_t gateway_channel, uint32_t now_ms,
                    char* out, std::size_t cap, std::size_t& used) {
  if (!appendRaw(out, cap, used, "[")) {
    return false;
  }
  bool first = true;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    char mac[18];
    formatMac(node->mac, mac, sizeof(mac));
    const bool seen = node->last_seen_ms != 0;
    const uint32_t age = seen ? static_cast<uint32_t>(now_ms - node->last_seen_ms) : 0;
    const bool gateway_channel_ok = gateway_channel >= 1 && gateway_channel <= 13;
    const bool node_channel_ok = node->last_wifi_channel >= 1 && node->last_wifi_channel <= 13;
    const int mismatch =
        gateway_channel_ok && node_channel_ok && node->last_wifi_channel != gateway_channel;
    char name[48];
    char note[64];
    char fw[24];
    if (!jsonEscape(node->name, name, sizeof(name)) ||
        !jsonEscape(node->note, note, sizeof(note)) ||
        !jsonEscape(node->fw_version, fw, sizeof(fw))) {
      return false;
    }
    const uint16_t gaps_hour = registry.gapCountHour(*node, now_ms);
    const NodeHealth health = nodeHealth(*node, now_ms, 120000, gaps_hour);
    const char* health_name = health == NodeHealth::Ok     ? "ok"
                              : health == NodeHealth::Gaps ? "gaps"
                                                           : "stale";
    const bool learned = node->learned_ms != 0;
    const uint32_t learned_age =
        learned ? static_cast<uint32_t>(now_ms - node->learned_ms) : 0;
    char item[640];
    const int n = std::snprintf(
        item, sizeof(item),
        "%s{\"mac\":\"%s\",\"name\":\"%s\",\"note\":\"%s\",\"fw\":\"%s\",\"base\":%u,\"channels\":%"
        "u,"
        "\"mask\":%u,\"raw\":%u,\"raw_valid\":%s,\"occupy_n\":%u,\"release_n\":%u,\"seen\":%s,"
        "\"rssi\":%d,\"gaps\":%u,\"gaps_total\":%u,\"vcc_mv\":%u,\"wifi_channel\":%u,"
        "\"channel_mismatch\":%s,\"age_ms\":%lu,\"learned\":%s,\"learned_age_ms\":%lu,\"health\":\"%"
        "s\"}",
        first ? "" : ",", mac, name, note, fw, node->base_address, node->channel_count,
        node->last_mask, node->raw_mask, node->raw_valid ? "true" : "false", node->occupy_count,
        node->release_count, seen ? "true" : "false", node->last_rssi, gaps_hour,
        node->gap_count_total, node->vcc_mv, node->last_wifi_channel, mismatch ? "true" : "false",
        static_cast<unsigned long>(age), learned ? "true" : "false",
        static_cast<unsigned long>(learned_age), health_name);
    if (!snprintfFits(n, sizeof(item)) || !appendRaw(out, cap, used, item)) {
      return false;
    }
    first = false;
  }
  return appendRaw(out, cap, used, "]");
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
    if (!parseNumber(findKey(body, "channels"), channels) || channels < 1 || channels > 4) {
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
  out[0] = '\0';
  std::size_t used = 0;
  char header[48];
  const int n =
      std::snprintf(header, sizeof(header), "{\"gateway_channel\":%u,\"nodes\":", gateway_channel);
  if (!snprintfFits(n, sizeof(header)) || !appendRaw(out, cap, used, header) ||
      !writeNodeArray(registry, gateway_channel, now_ms, out, cap, used) ||
      !appendRaw(out, cap, used, "}")) {
    return 0;
  }
  return used;
}

std::size_t writeFeedbackJson(const FeedbackModel& feedback, char* out, std::size_t cap) {
  if (out == nullptr || cap < 64) {
    return 0;
  }
  int used = std::snprintf(out, cap, "{\"modules\":[");
  if (!snprintfFits(used, cap)) {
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
    if (!snprintfFits(n, sizeof(item)) ||
        static_cast<std::size_t>(used) + static_cast<std::size_t>(n) + 3 >= cap) {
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

NodeHealth nodeHealth(const NodeRecord& node, uint32_t now_ms, uint32_t stale_after_ms,
                      uint16_t gaps_hour) {
  const uint16_t gaps =
      gaps_hour != UINT16_MAX ? gaps_hour : node.gap_count;
  if (gaps > 0) {
    return NodeHealth::Gaps;
  }
  if (node.last_seen_ms == 0 ||
      static_cast<uint32_t>(now_ms - node.last_seen_ms) > stale_after_ms) {
    return NodeHealth::Stale;
  }
  return NodeHealth::Ok;
}

std::size_t writeMappingBackup(const NodeRegistry& registry, char* out, std::size_t cap) {
  return writeMappingBackup(registry, nullptr, out, cap);
}

std::size_t writeMappingBackup(const NodeRegistry& registry, const char* secret, char* out,
                               std::size_t cap) {
  if (out == nullptr || cap < 32) {
    return 0;
  }
  int used = 0;
  if (secret != nullptr && secret[0] != '\0') {
    char escaped[80];
    if (!jsonEscape(secret, escaped, sizeof(escaped))) {
      return 0;
    }
    used = std::snprintf(out, cap, "{\"version\":2,\"secret\":\"%s\",\"nodes\":[", escaped);
  } else {
    used = std::snprintf(out, cap, "{\"version\":1,\"nodes\":[");
  }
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
    char name[48];
    char note[64];
    formatMac(node->mac, mac, sizeof(mac));
    if (!jsonEscape(node->name, name, sizeof(name)) ||
        !jsonEscape(node->note, note, sizeof(note))) {
      return 0;
    }
    char item[180];
    const int n = std::snprintf(
        item, sizeof(item),
        "%s{\"mac\":\"%s\",\"name\":\"%s\",\"note\":\"%s\",\"base\":%u,\"channels\":%u}",
        first ? "" : ",", mac, name, note, node->base_address, node->channel_count);
    if (!snprintfFits(n, sizeof(item)) ||
        static_cast<std::size_t>(used) + static_cast<std::size_t>(n) + 3 >= cap) {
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

bool restoreMappingBackup(NodeRegistry& registry, const char* json, char* error,
                          std::size_t error_cap) {
  return restoreMappingBackup(registry, json, error, error_cap, nullptr, 0);
}

bool restoreMappingBackup(NodeRegistry& registry, const char* json, char* error,
                          std::size_t error_cap, char* secret_out, std::size_t secret_cap) {
  if (secret_out != nullptr && secret_cap > 0) {
    secret_out[0] = '\0';
  }
  MappingNode* rows = nullptr;
  auto fail = [&](const char* text) {
    delete[] rows;
    rows = nullptr;
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "%s", text);
    }
    return false;
  };
  if (json == nullptr) {
    return fail("leer");
  }
  if (secret_out != nullptr && secret_cap > 0) {
    const char* secret_at = findToken(json, "secret");
    if (secret_at != nullptr && *secret_at == '"') {
      readJsonString(secret_at, secret_out, secret_cap);
    }
  }
  rows = new MappingNode[kMaxNodes];
  std::size_t count = 0;
  const char* p = json;
  while ((p = std::strstr(p, "\"mac\"")) != nullptr && count < kMaxNodes) {
    const char* end = std::strchr(p, '}');
    if (end == nullptr) {
      return fail("JSON unvollstaendig");
    }
    char object[240];
    const std::size_t span = static_cast<std::size_t>(end - p);
    if (span >= sizeof(object)) {
      return fail("Eintrag zu lang");
    }
    std::memcpy(object, p, span);
    object[span] = '\0';
    const char* mac_at = findToken(object, "mac");
    const char* name_at = findToken(object, "name");
    const char* note_at = findToken(object, "note");
    const char* base_at = findToken(object, "base");
    const char* ch_at = findToken(object, "channels");
    MappingNode row;
    char mac[18];
    if (!readJsonString(mac_at, mac, sizeof(mac)) || !parseMac(mac, row.mac)) {
      return fail("MAC ungueltig");
    }
    row.name[0] = '\0';
    row.note[0] = '\0';
    if (name_at != nullptr && *name_at == '"') {
      readJsonString(name_at, row.name, sizeof(row.name));
    }
    if (note_at != nullptr && *note_at == '"') {
      readJsonString(note_at, row.note, sizeof(row.note));
    }
    if (base_at == nullptr || ch_at == nullptr) {
      return fail("Adresse fehlt");
    }
    const unsigned long base = std::strtoul(base_at, nullptr, 10);
    const unsigned long channels = std::strtoul(ch_at, nullptr, 10);
    if (!validInputCount(static_cast<uint8_t>(channels)) || base == 0 || base > 160) {
      return fail("Kanalzahl oder Adresse ungueltig");
    }
    row.base = static_cast<uint16_t>(base);
    row.channels = static_cast<uint8_t>(channels);
    rows[count++] = row;
    p = end + 1;
  }
  NodeRegistry* fresh = new NodeRegistry();
  for (std::size_t i = 0; i < count; ++i) {
    if (!fresh->fits(rows[i].mac, rows[i].base, rows[i].channels) ||
        !fresh->assign(rows[i].mac, rows[i].base, rows[i].channels, rows[i].name)) {
      delete fresh;
      return fail("Adressen ueberlappen");
    }
    fresh->setMeta(rows[i].mac, nullptr, rows[i].note);
  }
  registry = *fresh;
  delete fresh;
  delete[] rows;
  return true;
}

std::size_t writeSnapshotJson(const NodeRegistry& registry, const SnapshotFields& fields,
                              const SnapshotCandidate* candidates, std::size_t candidate_count,
                              uint32_t now_ms, char* out, std::size_t cap) {
  if (out == nullptr || cap < 128) {
    return 0;
  }
  out[0] = '\0';
  std::size_t used = 0;
  char prefix[96];
  const int n = std::snprintf(
      prefix, sizeof(prefix),
      "{\"gateway_channel\":%u,\"learn\":%s,\"learn_remaining_ms\":%lu,\"firmware\":\"",
      fields.gateway_channel, fields.learn ? "true" : "false",
      static_cast<unsigned long>(fields.learn_remaining_ms));
  if (!snprintfFits(n, sizeof(prefix)) || !appendRaw(out, cap, used, prefix) ||
      !appendEscaped(out, cap, used, fields.firmware) ||
      !appendRaw(out, cap, used, "\",\"board\":\"") ||
      !appendEscaped(out, cap, used, fields.board) || !appendRaw(out, cap, used, "\",\"ip\":\"") ||
      !appendEscaped(out, cap, used, fields.ip) || !appendRaw(out, cap, used, "\",\"ssid\":\"") ||
      !appendEscaped(out, cap, used, fields.ssid)) {
    return 0;
  }
  char suffix[96];
  const int m = std::snprintf(
      suffix, sizeof(suffix),
      "\",\"z21_port\":%u,\"z21_clients\":%u,\"password_set\":%s,\"nodes\":", fields.z21_port,
      fields.z21_clients, fields.password_set ? "true" : "false");
  if (!snprintfFits(m, sizeof(suffix)) || !appendRaw(out, cap, used, suffix) ||
      !writeNodeArray(registry, fields.gateway_channel, now_ms, out, cap, used) ||
      !appendRaw(out, cap, used, ",\"candidates\":[")) {
    return 0;
  }
  if (candidates == nullptr) {
    candidate_count = 0;
  }
  for (std::size_t i = 0; i < candidate_count; ++i) {
    char mac[18];
    char item[96];
    formatMac(candidates[i].mac, mac, sizeof(mac));
    const int written = std::snprintf(
        item, sizeof(item), "%s{\"mac\":\"%s\",\"rssi\":%d,\"channel\":%u,\"age_ms\":%lu}",
        i == 0 ? "" : ",", mac, candidates[i].rssi, candidates[i].channel,
        static_cast<unsigned long>(candidates[i].age_ms));
    if (!snprintfFits(written, sizeof(item)) || !appendRaw(out, cap, used, item)) {
      return 0;
    }
  }
  if (!appendRaw(out, cap, used, "]}")) {
    return 0;
  }
  return used;
}

std::size_t writeFirmwareJson(const NodeRegistry& registry, const FirmwareQueue& queue,
                              const FirmwareJsonFields& fields, char* out, std::size_t cap) {
#if defined(FUNKMELDER_NODE) && !defined(FUNKMELDER_NATIVE)
  (void)registry;
  (void)queue;
  (void)fields;
  (void)out;
  (void)cap;
  return 0;
#else
  if (out == nullptr || cap < 128) {
    return 0;
  }
  out[0] = '\0';
  std::size_t used = 0;
  if (!appendRaw(out, cap, used, "{\"gateway_version\":\"") ||
      !appendEscaped(out, cap, used, fields.gateway_version) ||
      !appendRaw(out, cap, used, "\",\"board\":\"") ||
      !appendEscaped(out, cap, used, fields.board) ||
      !appendRaw(out, cap, used, "\",\"target_version\":\"") ||
      !appendEscaped(out, cap, used, fields.target_version) ||
      !appendRaw(out, cap, used, "\",\"image_ready\":") ||
      !appendRaw(out, cap, used, fields.image_ready ? "true" : "false") ||
      !appendRaw(out, cap, used, ",\"busy\":") ||
      !appendRaw(out, cap, used, fields.busy ? "true" : "false") ||
      !appendRaw(out, cap, used, ",\"nodes\":[")) {
    return 0;
  }
  bool first = true;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    char mac[18];
    char name[48];
    char fw[24];
    formatMac(node->mac, mac, sizeof(mac));
    char fw_norm[16];
    normalizeFirmwareTag(node->fw_version, fw_norm, sizeof(fw_norm));
    if (!jsonEscape(node->name, name, sizeof(name)) || !jsonEscape(fw_norm, fw, sizeof(fw))) {
      return 0;
    }
    const NodeUpdateState state = queue.stateOf(node->mac);
    const char* status = nodeUpdateStateName(state);
    if (state == NodeUpdateState::Idle) {
      if (fw_norm[0] == '\0') {
        status = "version-unknown";
      } else if (fields.target_version[0] != '\0' &&
                 firmwareVersionsMatch(fw_norm, fields.target_version)) {
        status = "up-to-date";
      } else if (fields.target_version[0] != '\0') {
        status = "update-available";
      } else {
        status = "unknown";
      }
    }
    char detail[160];
    detail[0] = '\0';
    const NodeUpdateSlot* slot = queue.find(node->mac);
    if (slot != nullptr && slot->state != NodeUpdateState::Idle) {
      formatNodeOtaUiLine(registry, *slot, fields.now_ms, detail, sizeof(detail));
    }
    char chunk[144];
    const int base_n = std::snprintf(
        chunk, sizeof(chunk), "%s{\"mac\":\"%s\",\"name\":\"%s\",\"fw\":\"%s\",\"status\":\"%s\","
                              "\"air_broadcast\":%s",
        first ? "" : ",", mac, name, fw, status, node->link_broadcast ? "true" : "false");
    if (!snprintfFits(base_n, sizeof(chunk)) || !appendRaw(out, cap, used, chunk)) {
      return 0;
    }
    if (detail[0] != '\0') {
      if (!appendRaw(out, cap, used, ",\"ota_detail\":\"") ||
          !appendEscaped(out, cap, used, detail) || !appendRaw(out, cap, used, "\"")) {
        return 0;
      }
    }
    if (slot != nullptr && slot->state != NodeUpdateState::Idle &&
        !appendNodeOtaJsonExtras(*slot, fields.now_ms, out, cap, used)) {
      return 0;
    }
    if (!appendRaw(out, cap, used, "}")) {
      return 0;
    }
    first = false;
  }
  if (!appendRaw(out, cap, used, "]")) {
    return 0;
  }
  if (fields.node_image != nullptr) {
    used = fields.node_image->appendJson(out, cap, used);
    if (used == 0) {
      return 0;
    }
  }
  if (!appendRaw(out, cap, used, ",\"fleet_stop\":\"") ||
      !appendEscaped(out, cap, used, queue.fleetStopReason()) ||
      !appendRaw(out, cap, used, "\",\"fleet_skip_unknown\":")) {
    return 0;
  }
  char skip_buf[8];
  const int skip_n = std::snprintf(skip_buf, sizeof(skip_buf), "%u",
                                   static_cast<unsigned>(queue.lastFleetSkippedUnknown()));
  if (!snprintfFits(skip_n, sizeof(skip_buf)) || !appendRaw(out, cap, used, skip_buf)) {
    return 0;
  }
  if (!appendRaw(out, cap, used, "}")) {
    return 0;
  }
  return used;
#endif
}

}  // namespace funkmelder
