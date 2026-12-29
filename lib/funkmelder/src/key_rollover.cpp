#include "funkmelder/key_rollover.hpp"

#include "funkmelder/firmware_version.hpp"
#include "funkmelder/key_frame.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {

bool KeyRolloverSession::fleetReady(const NodeRegistry& registry) const {
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    if (node->fw_version[0] == '\0' ||
        !firmwareVersionAtLeast(node->fw_version, 0, 3, 0)) {
      return false;
    }
  }
  return registry.usedCount() > 0;
}

bool KeyRolloverSession::start(const char* current_secret, const char* new_secret,
                               NodeRegistry& registry) {
  if (active_ || current_secret == nullptr || new_secret == nullptr || new_secret[0] == '\0') {
    return false;
  }
  if (!fleetReady(registry)) {
    return false;
  }
  active_ = true;
  finished_ = false;
  aborting_ = false;
  complete_requested_ = false;
  std::snprintf(previous_secret_, sizeof(previous_secret_), "%s", current_secret);
  std::snprintf(pending_secret_, sizeof(pending_secret_), "%s", new_secret);
  slot_count_ = 0;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    KeyRolloverNodeSlot& slot = slots_[slot_count_++];
    slot = KeyRolloverNodeSlot{};
    slot.mac = node->mac;
    slot.state = KeyRolloverNodeState::PendingSent;
  }
  return slot_count_ > 0;
}

void KeyRolloverSession::cancel() {
  active_ = false;
  finished_ = false;
  aborting_ = false;
  complete_requested_ = false;
  slot_count_ = 0;
  pending_secret_[0] = '\0';
  previous_secret_[0] = '\0';
}

KeyRolloverNodeSlot* KeyRolloverSession::findSlot(const MacAddress& mac) {
  for (std::size_t i = 0; i < slot_count_; ++i) {
    if (slots_[i].mac == mac) {
      return &slots_[i];
    }
  }
  return nullptr;
}

const KeyRolloverNodeSlot* KeyRolloverSession::findSlot(const MacAddress& mac) const {
  for (std::size_t i = 0; i < slot_count_; ++i) {
    if (slots_[i].mac == mac) {
      return &slots_[i];
    }
  }
  return nullptr;
}

void KeyRolloverSession::noteNodeFlags(const MacAddress& mac, uint8_t flags, uint32_t now_ms) {
  if (!active_) {
    return;
  }
  KeyRolloverNodeSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return;
  }
  if (aborting_ && (flags & kNodeFlagKeySwitched) == 0) {
    slot->state = KeyRolloverNodeState::Idle;
    return;
  }
  if ((flags & kNodeFlagKeySwitched) != 0) {
    slot->state = KeyRolloverNodeState::Switched;
    return;
  }
  if ((flags & kNodeFlagKeyPending) != 0 &&
      slot->state != KeyRolloverNodeState::Switched) {
    slot->state = KeyRolloverNodeState::PendingAck;
    slot->last_send_ms = now_ms;
  }
}

void KeyRolloverSession::noteNodeOffline(const MacAddress& mac) {
  KeyRolloverNodeSlot* slot = findSlot(mac);
  if (slot != nullptr && slot->state != KeyRolloverNodeState::Switched) {
    slot->state = KeyRolloverNodeState::Offline;
  }
}

void KeyRolloverSession::noteNodeOnline(const MacAddress& mac) {
  KeyRolloverNodeSlot* slot = findSlot(mac);
  if (slot != nullptr && slot->state == KeyRolloverNodeState::Offline) {
    slot->state = KeyRolloverNodeState::PendingSent;
  }
}

bool KeyRolloverSession::pollSend(const MacAddress& mac, uint32_t now_ms, uint8_t& command_out) {
  if (!active_) {
    return false;
  }
  KeyRolloverNodeSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return false;
  }
  if (slot->state == KeyRolloverNodeState::Switched && !aborting_) {
    return false;
  }
  if (slot->last_send_ms != 0 &&
      static_cast<uint32_t>(now_ms - slot->last_send_ms) < kRetryMs) {
    return false;
  }
  if (slot->retries >= kMaxRetries) {
    return false;
  }
  if (aborting_) {
    if (slot->state == KeyRolloverNodeState::Switched ||
        slot->state == KeyRolloverNodeState::ConfirmSent) {
      command_out = kCommandRevertKey;
    } else {
      return false;
    }
  } else if (slot->state == KeyRolloverNodeState::PendingAck ||
             slot->state == KeyRolloverNodeState::ConfirmSent) {
    command_out = kCommandConfirmKey;
    slot->state = KeyRolloverNodeState::ConfirmSent;
  } else {
    command_out = kCommandSetKeyPending;
    slot->state = KeyRolloverNodeState::PendingSent;
  }
  slot->last_send_ms = now_ms;
  ++slot->retries;
  return true;
}

bool KeyRolloverSession::allSwitched(const NodeRegistry& registry) const {
  if (!active_) {
    return false;
  }
  for (std::size_t i = 0; i < slot_count_; ++i) {
    if (slots_[i].state != KeyRolloverNodeState::Switched) {
      const NodeRecord* node = registry.find(slots_[i].mac);
      if (node != nullptr) {
        return false;
      }
    }
  }
  return slot_count_ > 0;
}

KeyRolloverNodeState KeyRolloverSession::stateOf(const MacAddress& mac) const {
  const KeyRolloverNodeSlot* slot = findSlot(mac);
  return slot == nullptr ? KeyRolloverNodeState::Idle : slot->state;
}

const KeyRolloverNodeSlot* KeyRolloverSession::slotAt(std::size_t index) const {
  return index < slot_count_ ? &slots_[index] : nullptr;
}

void KeyRolloverSession::markFinishedIfComplete(const NodeRegistry& registry) {
  (void)registry;
  if (active_ && complete_requested_) {
    finished_ = true;
  }
}

bool KeyRolloverSession::requestComplete() {
  if (!active_ || aborting_) {
    return false;
  }
  complete_requested_ = true;
  finished_ = true;
  return true;
}

bool KeyRolloverSession::requestAbort() {
  if (!active_) {
    return false;
  }
  aborting_ = true;
  complete_requested_ = false;
  finished_ = false;
  for (std::size_t i = 0; i < slot_count_; ++i) {
    slots_[i].retries = 0;
    slots_[i].last_send_ms = 0;
  }
  return true;
}

std::size_t KeyRolloverSession::missingCount(const NodeRegistry& registry) const {
  std::size_t n = 0;
  for (std::size_t i = 0; i < slot_count_; ++i) {
    if (slots_[i].state != KeyRolloverNodeState::Switched &&
        registry.find(slots_[i].mac) != nullptr) {
      ++n;
    }
  }
  return n;
}

bool KeyRolloverSession::takeFinished(char* new_secret_out, std::size_t cap) {
  if (!finished_ || new_secret_out == nullptr || cap == 0) {
    return false;
  }
  std::snprintf(new_secret_out, cap, "%s", pending_secret_);
  finished_ = false;
  active_ = false;
  return true;
}

const char* keyRolloverStateName(KeyRolloverNodeState state) {
  switch (state) {
    case KeyRolloverNodeState::PendingSent:
      return "pending_sent";
    case KeyRolloverNodeState::PendingAck:
      return "pending_ack";
    case KeyRolloverNodeState::ConfirmSent:
      return "confirm_sent";
    case KeyRolloverNodeState::Switched:
      return "switched";
    case KeyRolloverNodeState::Offline:
      return "offline";
    default:
      return "idle";
  }
}

}  // namespace funkmelder