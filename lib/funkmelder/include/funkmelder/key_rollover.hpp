#pragma once

#include "funkmelder/mac.hpp"
#include "funkmelder/registry.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

enum class KeyRolloverNodeState : uint8_t {
  Idle = 0,
  PendingSent,
  PendingAck,
  ConfirmSent,
  Switched,
  Offline,
};

struct KeyRolloverNodeSlot {
  MacAddress mac{};
  KeyRolloverNodeState state = KeyRolloverNodeState::Idle;
  uint8_t retries = 0;
  uint32_t last_send_ms = 0;
};

class KeyRolloverSession {
public:
  static constexpr uint32_t kRetryMs = 3000;
  static constexpr uint8_t kMaxRetries = 40;

  bool active() const { return active_; }
  const char* pendingSecret() const { return pending_secret_; }
  const char* previousSecret() const { return previous_secret_; }

  bool fleetReady(const NodeRegistry& registry) const;
  bool start(const char* current_secret, const char* new_secret, NodeRegistry& registry);
  void cancel();

  void noteNodeFlags(const MacAddress& mac, uint8_t flags, uint32_t now_ms);
  void noteNodeOffline(const MacAddress& mac);
  void noteNodeOnline(const MacAddress& mac);

  // Returns true when a key command should be sent to this node now.
  bool pollSend(const MacAddress& mac, uint32_t now_ms, uint8_t& command_out);

  bool allSwitched(const NodeRegistry& registry) const;
  KeyRolloverNodeState stateOf(const MacAddress& mac) const;
  std::size_t slotCount() const { return slot_count_; }
  const KeyRolloverNodeSlot* slotAt(std::size_t index) const;

  void markFinishedIfComplete(const NodeRegistry& registry);
  bool takeFinished(char* new_secret_out, std::size_t cap);
  bool requestComplete();
  bool requestAbort();
  bool aborting() const { return aborting_; }
  bool completeRequested() const { return complete_requested_; }
  std::size_t missingCount(const NodeRegistry& registry) const;

private:
  KeyRolloverNodeSlot* findSlot(const MacAddress& mac);
  const KeyRolloverNodeSlot* findSlot(const MacAddress& mac) const;

  bool active_ = false;
  char pending_secret_[32]{};
  char previous_secret_[32]{};
  KeyRolloverNodeSlot slots_[kMaxNodes]{};
  std::size_t slot_count_ = 0;
  bool finished_ = false;
  bool aborting_ = false;
  bool complete_requested_ = false;
};

const char* keyRolloverStateName(KeyRolloverNodeState state);

}  // namespace funkmelder