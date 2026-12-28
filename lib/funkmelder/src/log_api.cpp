#include "funkmelder/log_api.hpp"

#include "funkmelder/mac.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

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
      return false;
    }
    out[w++] = static_cast<char>(c);
  }
  out[w] = '\0';
  return true;
}

bool append(char* out, std::size_t cap, std::size_t& used, const char* text) {
  if (text == nullptr || used >= cap) {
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

bool matchesSearch(const NodeRegistry* registry, const EventLogEntry& entry, const char* search) {
  if (search == nullptr || search[0] == '\0') {
    return true;
  }
  char mac_text[20];
  if (entry.has_mac && formatMac(entry.node_mac, mac_text, sizeof(mac_text))) {
    if (std::strstr(mac_text, search) != nullptr) {
      return true;
    }
    char lower[20];
    for (std::size_t i = 0; i < sizeof(lower) && mac_text[i] != '\0'; ++i) {
      lower[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(mac_text[i])));
    }
    if (std::strstr(lower, search) != nullptr) {
      return true;
    }
  }
  if (registry != nullptr && entry.has_mac) {
    const NodeRecord* node = registry->find(entry.node_mac);
    if (node != nullptr && node->name[0] != '\0') {
      char lower[32];
      for (std::size_t i = 0; i < sizeof(lower) && node->name[i] != '\0'; ++i) {
        lower[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(node->name[i])));
      }
      lower[sizeof(lower) - 1] = '\0';
      if (std::strstr(lower, search) != nullptr) {
        return true;
      }
    }
  }
  return false;
}

const char* findValue(const char* body, const char* key) {
  if (body == nullptr) {
    return nullptr;
  }
  char pattern[32];
  std::snprintf(pattern, sizeof(pattern), "%s=", key);
  const char* hit = std::strstr(body, pattern);
  if (hit != nullptr) {
    return hit + std::strlen(pattern);
  }
  char json_key[32];
  std::snprintf(json_key, sizeof(json_key), "\"%s\"", key);
  hit = std::strstr(body, json_key);
  if (hit == nullptr) {
    return nullptr;
  }
  hit += std::strlen(json_key);
  while (*hit == ' ' || *hit == ':' || *hit == '"') {
    ++hit;
  }
  return hit;
}

bool readToken(const char* at, char* out, std::size_t cap) {
  if (at == nullptr || out == nullptr || cap == 0) {
    return false;
  }
  std::size_t i = 0;
  while (at[i] != '\0' && at[i] != '&' && at[i] != '"' && at[i] != ',' && at[i] != '}' &&
         at[i] != '\n' && at[i] != '\r' && i + 1 < cap) {
    out[i] = at[i];
    ++i;
  }
  out[i] = '\0';
  return i > 0;
}

}  // namespace

bool parseLogConfigBody(const char* body, LogMode& mode, bool* melder_debug, bool& clear) {
  clear = false;
  const char* mode_at = findValue(body, "mode");
  if (mode_at != nullptr) {
    char token[24];
    if (readToken(mode_at, token, sizeof(token)) && !parseLogMode(token, mode)) {
      return false;
    }
  }
  const char* dbg = findValue(body, "melder_debug");
  if (melder_debug != nullptr && dbg != nullptr) {
    char token[8];
    if (readToken(dbg, token, sizeof(token))) {
      *melder_debug = token[0] == '1' || std::strcmp(token, "true") == 0;
    }
  }
  const char* clr = findValue(body, "clear");
  if (clr != nullptr) {
    char token[8];
    if (readToken(clr, token, sizeof(token))) {
      clear = token[0] == '1' || std::strcmp(token, "true") == 0;
    }
  }
  return true;
}

std::size_t writeLogConfigJson(const EventLog& log, uint32_t now_ms, char* out, std::size_t cap) {
  if (out == nullptr || cap < 64) {
    return 0;
  }
  const int n = std::snprintf(out, cap,
                              "{\"mode\":\"%s\",\"melder_debug\":%s,\"melder_debug_remaining_ms\":"
                              "%lu,\"latest_seq\":%lu}",
                              logModeName(log.mode()), log.melderDebug() ? "true" : "false",
                              static_cast<unsigned long>(log.melderDebugRemainingMs(now_ms)),
                              static_cast<unsigned long>(log.latestSeq()));
  if (n < 0 || static_cast<std::size_t>(n) >= cap) {
    return 0;
  }
  return static_cast<std::size_t>(n);
}

std::size_t writeLogsJson(const EventLog& log, const NodeRegistry* registry, const LogQuery& query,
                          uint32_t now_ms, char* out, std::size_t cap) {
  if (out == nullptr || cap < 256) {
    return 0;
  }
  std::size_t used = 0;
  char chunk[192];
  std::snprintf(
      chunk, sizeof(chunk),
      "{\"config\":{\"mode\":\"%s\",\"melder_debug\":%s,\"melder_debug_remaining_ms\":%lu,"
      "\"latest_seq\":%lu},\"entries\":[",
      logModeName(log.mode()), log.melderDebug() ? "true" : "false",
      static_cast<unsigned long>(log.melderDebugRemainingMs(now_ms)),
      static_cast<unsigned long>(log.latestSeq()));
  if (!append(out, cap, used, chunk)) {
    return 0;
  }
  bool first = true;
  char mac_text[20];
  char msg_esc[96];
  char line[256];
  const char* search =
      query.search[0] != '\0' ? query.search : nullptr;
  for (std::size_t i = 0; i < log.count(); ++i) {
    EventLogEntry entry;
    if (!log.entryAt(i, entry)) {
      continue;
    }
    if (entry.seq <= query.since_seq) {
      continue;
    }
    if (query.filter_by_source && entry.source != query.source_filter) {
      continue;
    }
    if (!matchesSearch(registry, entry, search)) {
      continue;
    }
    char mac_json[24] = "null";
    if (entry.has_mac && formatMac(entry.node_mac, mac_text, sizeof(mac_text))) {
      std::snprintf(mac_json, sizeof(mac_json), "\"%s\"", mac_text);
    }
    if (!jsonEscape(entry.message, msg_esc, sizeof(msg_esc))) {
      continue;
    }
    const int n = std::snprintf(
        line, sizeof(line),
        "%s{\"seq\":%lu,\"uptime_ms\":%lu,\"source\":\"%s\",\"mac\":%s,\"category\":\"%s\","
        "\"level\":\"%s\",\"message\":\"%s\"}",
        first ? "" : ",", static_cast<unsigned long>(entry.seq),
        static_cast<unsigned long>(entry.uptime_ms), logSourceName(entry.source), mac_json,
        logCategoryName(entry.category), logLevelName(entry.level), msg_esc);
    if (n < 0) {
      return 0;
    }
    if (!append(out, cap, used, line)) {
      return 0;
    }
    first = false;
  }
  if (!append(out, cap, used, "]}")) {
    return 0;
  }
  return used;
}

}  // namespace funkmelder