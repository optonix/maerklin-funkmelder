#pragma once

#include "funkmelder/mac.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

enum class LogMode : uint8_t { Off = 0, Compact = 1, Verbose = 2 };

enum class LogLevel : uint8_t { Error = 0, Warn = 1, Info = 2, Debug = 3 };

enum class LogCategory : uint8_t { System = 0, EspNow = 1, Occupancy = 2, Learn = 3, Firmware = 4 };

enum class LogSource : uint8_t { Gateway = 0, Node = 1 };

struct EventLogEntry {
  uint32_t seq = 0;
  uint32_t uptime_ms = 0;
  LogSource source = LogSource::Gateway;
  MacAddress node_mac{};
  bool has_mac = false;
  LogCategory category = LogCategory::System;
  LogLevel level = LogLevel::Info;
  char message[64]{};
};

class EventLog {
public:
  static constexpr std::size_t kCapacity = 140;
  static constexpr uint32_t kMelderDebugMs = 15u * 60u * 1000u;

  LogMode mode() const { return mode_; }
  void setMode(LogMode mode) { mode_ = mode; }

  bool melderDebug() const;
  uint32_t melderDebugRemainingMs(uint32_t now_ms) const;
  void setMelderDebug(bool enabled, uint32_t now_ms);

  void tick(uint32_t now_ms);

  bool shouldRecord(LogLevel level, LogCategory category, LogSource source) const;

  void add(uint32_t now_ms, LogSource source, const MacAddress* node_mac, LogCategory category,
           LogLevel level, const char* message);

  void clear();

  uint32_t latestSeq() const { return seq_; }
  std::size_t count() const { return count_; }
  bool entryAt(std::size_t index, EventLogEntry& out) const;

  // Persistence helpers (mode 0..2, melder debug as absolute deadline or 0).
  uint8_t persistedMode() const { return static_cast<uint8_t>(mode_); }
  uint32_t persistedMelderDebugUntil() const { return melder_debug_until_ms_; }
  void loadPersisted(uint8_t mode, uint32_t melder_debug_until_ms, uint32_t now_ms);

private:
  LogMode mode_ = LogMode::Compact;
  uint32_t melder_debug_until_ms_ = 0;
  uint32_t seq_ = 0;
  EventLogEntry ring_[kCapacity]{};
  std::size_t head_ = 0;
  std::size_t count_ = 0;
};

const char* logModeName(LogMode mode);
const char* logLevelName(LogLevel level);
const char* logCategoryName(LogCategory category);
const char* logSourceName(LogSource source);

bool parseLogMode(const char* text, LogMode& out);

}  // namespace funkmelder