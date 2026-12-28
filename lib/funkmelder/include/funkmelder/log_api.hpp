#pragma once

#include "funkmelder/event_log.hpp"
#include "funkmelder/registry.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

struct LogQuery {
  uint32_t since_seq = 0;
  LogSource source_filter = LogSource::Gateway;  // used when filter_by_source
  bool filter_by_source = false;
  char search[24]{};  // MAC fragment or name substring (lower case match server-side)
};

bool parseLogConfigBody(const char* body, LogMode& mode, bool* melder_debug, bool& clear);

std::size_t writeLogConfigJson(const EventLog& log, uint32_t now_ms, char* out, std::size_t cap);

// entries + config in one response for GET /api/logs
std::size_t writeLogsJson(const EventLog& log, const NodeRegistry* registry, const LogQuery& query,
                          uint32_t now_ms, char* out, std::size_t cap);

}  // namespace funkmelder