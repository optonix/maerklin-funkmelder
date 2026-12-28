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

struct NodeUpdateSlot {
  MacAddress mac{};
  NodeUpdateState state = NodeUpdateState::Idle;
  uint32_t started_ms = 0;
  char error[24]{};
};

// Sequential node firmware jobs. One radio/HTTP transfer at a time so a fleet
// update cannot flood the home WLAN.
class FirmwareQueue {
public:
  static constexpr uint32_t kContactTimeoutMs = 75000;
  static constexpr uint32_t kUpdateTimeoutMs = 180000;

  void setTargetVersion(const char* version);
  const char* targetVersion() const { return target_version_; }
  void setImageReady(bool ready) { image_ready_ = ready; }
  bool imageReady() const { return image_ready_; }

  bool enqueue(const MacAddress& mac, uint32_t now_ms);
  std::size_t enqueueOutdated(const NodeRegistry& registry, uint32_t now_ms);
  void clearFinished();

  // Starts the next queued job when idle. Returns true when a job is active.
  bool poll(uint32_t now_ms);
  bool activeMac(MacAddress& mac) const;
  bool wantsUpdate(const MacAddress& mac) const;
  void noteCommandSent(const MacAddress& mac, uint32_t now_ms);
  void noteNodeVersion(const MacAddress& mac, const char* version, uint32_t now_ms);
  void noteFailure(const MacAddress& mac, const char* reason);

  NodeUpdateState stateOf(const MacAddress& mac) const;
  const NodeUpdateSlot* slotAt(std::size_t index) const;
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
  static bool versionMatches(const char* installed, const char* target);

  NodeUpdateSlot slots_[kMaxNodes]{};
  char target_version_[12]{};
  bool image_ready_ = false;
  bool active_ = false;
  MacAddress active_mac_{};
};

const char* nodeUpdateStateName(NodeUpdateState state);

}  // namespace funkmelder
