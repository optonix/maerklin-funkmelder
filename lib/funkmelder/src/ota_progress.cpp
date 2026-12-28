#include "funkmelder/ota_progress.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

std::size_t appendJsonString(char* out, std::size_t cap, std::size_t pos, const char* value) {
  if (pos >= cap) {
    return 0;
  }
  if (pos + 1 < cap) {
    out[pos++] = '"';
  }
  for (const char* p = value != nullptr ? value : ""; *p != '\0'; ++p) {
    if (pos + 2 >= cap) {
      return 0;
    }
    if (*p == '"' || *p == '\\') {
      out[pos++] = '\\';
    }
    out[pos++] = *p;
  }
  if (pos + 1 >= cap) {
    return 0;
  }
  out[pos++] = '"';
  out[pos] = '\0';
  return pos;
}

}  // namespace

std::size_t writeOtaProgressLine(char* out, std::size_t cap, const char* phase, int64_t bytes,
                                 int64_t total, const char* error, const char* version) {
  if (out == nullptr || cap < 24 || phase == nullptr || phase[0] == '\0') {
    return 0;
  }
  std::size_t pos = 0;
  pos += std::snprintf(out + pos, cap - pos, "{\"phase\":");
  pos = appendJsonString(out, cap, pos, phase);
  if (pos == 0) {
    return 0;
  }
  if (std::strcmp(phase, "downloading") == 0 && bytes >= 0 && total > 0) {
    pos += std::snprintf(out + pos, cap - pos, ",\"bytes\":%lld,\"total\":%lld",
                         static_cast<long long>(bytes), static_cast<long long>(total));
  }
  if (version != nullptr && version[0] != '\0') {
    pos += std::snprintf(out + pos, cap - pos, ",\"version\":");
    pos = appendJsonString(out, cap, pos, version);
    if (pos == 0) {
      return 0;
    }
  }
  if (error != nullptr && error[0] != '\0') {
    pos += std::snprintf(out + pos, cap - pos, ",\"error\":");
    pos = appendJsonString(out, cap, pos, error);
    if (pos == 0) {
      return 0;
    }
  }
  if (pos + 2 >= cap) {
    return 0;
  }
  out[pos++] = '}';
  out[pos] = '\0';
  return pos;
}

}  // namespace funkmelder