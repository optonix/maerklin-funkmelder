#pragma once

#include "funkmelder/mac.hpp"
#include "funkmelder/registry.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

enum class NodeUpdateState : uint8_t {
  Idle = 0,
  Queued = 1,
  Updating = 2,
  Done = 3,
  Error = 4,
};

enum class NodeOtaPhase : uint8_t {
  None = 0,
  Queued = 1,
  WaitContact = 2,
  AwaitingNode = 3,
  ApOpen = 4,
  NodeConnected = 5,
  Downloading = 6,
  DownloadDone = 7,
  Success = 8,
  Failed = 9,
  Canary = 10,
};

struct NodeUpdateSlot {
  MacAddress mac{};
  NodeUpdateState state = NodeUpdateState::Idle;
  uint32_t started_ms = 0;
  uint32_t phase_ms = 0;
  NodeOtaPhase ota_phase = NodeOtaPhase::None;
  uint16_t command_attempts = 0;
  uint16_t contact_misses = 0;
  char error[48]{};
  char station_ip[16]{};
  int64_t download_bytes = -1;
  int64_t download_total = -1;
  bool ota_ap_open = false;
  uint32_t finished_ms = 0;
  uint32_t finished_duration_ms = 0;
  char result_version[12]{};
};

// Sequential node firmware jobs. One radio/HTTP transfer at a time so a fleet
// update cannot flood the home WLAN.
class FirmwareQueue {
public:
  static constexpr uint32_t kContactTimeoutMs = 75000;
  static constexpr uint32_t kUpdateTimeoutMs = 180000;
  static constexpr uint32_t kDownloadTimeoutMs = 120000;
  static constexpr uint16_t kMaxCommandDeliveries = 3;
  static constexpr uint32_t kCanaryMs = 120000;
  static constexpr uint32_t kCanaryStaleMs = 45000;

  void setTargetVersion(const char* version);
  const char* targetVersion() const { return target_version_; }
  void setImageReady(bool ready) { image_ready_ = ready; }
  bool imageReady() const { return image_ready_; }

  bool enqueue(const MacAddress& mac, uint32_t now_ms);
  std::size_t enqueueOutdated(const NodeRegistry& registry, uint32_t now_ms);
  void setFleetCanary(bool enabled) { fleet_canary_ = enabled; }
  bool fleetCanary() const { return fleet_canary_; }
  const char* fleetStopReason() const { return fleet_stop_reason_; }
  uint16_t lastFleetSkippedUnknown() const { return last_fleet_skipped_unknown_; }
  void clearFinished();
  bool cancel(const MacAddress& mac);
  bool retry(const MacAddress& mac, uint32_t now_ms);

  // Starts the next queued job when idle. Returns true when a job is active.
  bool poll(uint32_t now_ms, const NodeRegistry& registry);
  bool activeMac(MacAddress& mac) const;
  bool wantsUpdate(const MacAddress& mac) const;
  void noteNodeContact(const MacAddress& mac, uint32_t now_ms);
  void noteCommandSent(const MacAddress& mac, uint32_t now_ms, bool send_ok);
  void noteOtaApOpen(uint32_t now_ms);
  void noteStationJoined(const MacAddress& mac, const char* ipv4, uint32_t now_ms);
  void noteDownloadProgress(int64_t bytes, int64_t total);
  void noteDownloadFinished(uint32_t now_ms);
  void noteNodeVersion(const MacAddress& mac, const char* version, uint32_t now_ms);
  void noteFailure(const MacAddress& mac, const char* reason);

  NodeUpdateState stateOf(const MacAddress& mac) const;
  NodeOtaPhase otaPhaseOf(const MacAddress& mac) const;
  const NodeUpdateSlot* slotAt(std::size_t index) const;
  const NodeUpdateSlot* find(const MacAddress& mac) const;
  std::size_t usedCount() const;
  bool busy() const { return active_; }
  std::size_t queuedCount() const;
  std::size_t doneCount() const;
  std::size_t errorCount() const;

private:
  NodeUpdateSlot* findSlot(const MacAddress& mac);
  const NodeUpdateSlot* findSlot(const MacAddress& mac) const;
  NodeUpdateSlot* allocateSlot(const MacAddress& mac);
  void startNext(uint32_t now_ms);
  void setPhase(NodeUpdateSlot& slot, NodeOtaPhase phase, uint32_t now_ms);
  void finishActive(const char* error_reason);

  NodeUpdateSlot slots_[kMaxNodes]{};
  char target_version_[12]{};
  bool image_ready_ = false;
  bool active_ = false;
  MacAddress active_mac_{};
  bool fleet_canary_ = false;
  bool canary_done_ = false;
  char fleet_stop_reason_[64]{};
  uint16_t last_fleet_skipped_unknown_ = 0;
  uint32_t canary_started_ms_ = 0;
  uint32_t canary_contact_ms_ = 0;
  void stopFleet(const char* reason);
};

const char* nodeUpdateStateName(NodeUpdateState state);

}  // namespace funkmelder