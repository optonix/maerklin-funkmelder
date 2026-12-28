#include "funkmelder/event_log.hpp"

#include <cstdio>
#include <cctype>
#include <cstring>

namespace funkmelder {

namespace {

void copyMessage(char* dest, std::size_t cap, const char* message) {
  if (dest == nullptr || cap == 0) {
    return;
  }
  if (message == nullptr) {
    dest[0] = '\0';
    return;
  }
  std::snprintf(dest, cap, "%s", message);
}

}  // namespace

bool EventLog::melderDebug() const {
  return melder_debug_until_ms_ != 0;
}

uint32_t EventLog::melderDebugRemainingMs(uint32_t now_ms) const {
  if (melder_debug_until_ms_ == 0 || now_ms >= melder_debug_until_ms_) {
    return 0;
  }
  return melder_debug_until_ms_ - now_ms;
}

void EventLog::setMelderDebug(bool enabled, uint32_t now_ms) {
  if (!enabled) {
    melder_debug_until_ms_ = 0;
    return;
  }
  melder_debug_until_ms_ = now_ms + kMelderDebugMs;
}

void EventLog::tick(uint32_t now_ms) {
  if (melder_debug_until_ms_ != 0 && now_ms >= melder_debug_until_ms_) {
    melder_debug_until_ms_ = 0;
  }
}

bool EventLog::shouldRecord(LogLevel level, LogCategory category, LogSource source) const {
  if (mode_ == LogMode::Off) {
    return false;
  }
  const bool melder = melder_debug_until_ms_ != 0;
  if (melder && source == LogSource::Node && level <= LogLevel::Debug) {
    return true;
  }
  if (level <= LogLevel::Warn) {
    return true;
  }
  if (mode_ == LogMode::Verbose) {
    return true;
  }
  // Compact: info-level state changes, no per-packet spam.
  if (level == LogLevel::Debug) {
    return false;
  }
  switch (category) {
    case LogCategory::Occupancy:
    case LogCategory::Learn:
    case LogCategory::Firmware:
    case LogCategory::System:
      return true;
    case LogCategory::EspNow:
      return false;
  }
  return false;
}

void EventLog::add(uint32_t now_ms, LogSource source, const MacAddress* node_mac,
                   LogCategory category, LogLevel level, const char* message) {
  if (!shouldRecord(level, category, source)) {
    return;
  }
  EventLogEntry& slot = ring_[head_];
  slot.seq = ++seq_;
  slot.uptime_ms = now_ms;
  slot.source = source;
  slot.category = category;
  slot.level = level;
  slot.has_mac = node_mac != nullptr;
  if (node_mac != nullptr) {
    slot.node_mac = *node_mac;
  } else {
    slot.node_mac = MacAddress{};
  }
  copyMessage(slot.message, sizeof(slot.message), message);
  head_ = (head_ + 1) % kCapacity;
  if (count_ < kCapacity) {
    ++count_;
  }
}

void EventLog::clear() {
  head_ = 0;
  count_ = 0;
}

bool EventLog::entryAt(std::size_t index, EventLogEntry& out) const {
  if (index >= count_) {
    return false;
  }
  const std::size_t start = count_ < kCapacity ? 0 : head_;
  const std::size_t pos = (start + index) % kCapacity;
  out = ring_[pos];
  return true;
}

void EventLog::loadPersisted(uint8_t mode, uint32_t melder_debug_until_ms, uint32_t now_ms) {
  if (mode <= static_cast<uint8_t>(LogMode::Verbose)) {
    mode_ = static_cast<LogMode>(mode);
  }
  melder_debug_until_ms_ = melder_debug_until_ms;
  if (melder_debug_until_ms_ != 0 && now_ms >= melder_debug_until_ms_) {
    melder_debug_until_ms_ = 0;
  }
}

const char* logModeName(LogMode mode) {
  switch (mode) {
    case LogMode::Off:
      return "off";
    case LogMode::Compact:
      return "compact";
    case LogMode::Verbose:
      return "verbose";
  }
  return "compact";
}

const char* logLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::Error:
      return "error";
    case LogLevel::Warn:
      return "warn";
    case LogLevel::Info:
      return "info";
    case LogLevel::Debug:
      return "debug";
  }
  return "info";
}

const char* logCategoryName(LogCategory category) {
  switch (category) {
    case LogCategory::System:
      return "system";
    case LogCategory::EspNow:
      return "espnow";
    case LogCategory::Occupancy:
      return "occupancy";
    case LogCategory::Learn:
      return "learn";
    case LogCategory::Firmware:
      return "firmware";
  }
  return "system";
}

const char* logSourceName(LogSource source) {
  return source == LogSource::Gateway ? "gateway" : "node";
}

bool parseLogMode(const char* text, LogMode& out) {
  if (text == nullptr) {
    return false;
  }
  if (std::strcmp(text, "off") == 0 || std::strcmp(text, "aus") == 0 || text[0] == '0') {
    out = LogMode::Off;
    return true;
  }
  if (std::strcmp(text, "compact") == 0 || std::strcmp(text, "kompakt") == 0 ||
      text[0] == '1') {
    out = LogMode::Compact;
    return true;
  }
  if (std::strcmp(text, "verbose") == 0 || std::strcmp(text, "ausführlich") == 0 ||
      std::strcmp(text, "ausfuehrlich") == 0 || text[0] == '2') {
    out = LogMode::Verbose;
    return true;
  }
  return false;
}

}  // namespace funkmelder