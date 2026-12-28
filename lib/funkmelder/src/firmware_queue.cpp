#include "funkmelder/firmware_queue.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {

const char* nodeUpdateStateName(NodeUpdateState state) {
  switch (state) {
    case NodeUpdateState::Queued:
      return "queued";
    case NodeUpdateState::Updating:
      return "updating";
    case NodeUpdateState::Done:
      return "done";
    case NodeUpdateState::Error:
      return "error";
    case NodeUpdateState::Idle:
    default:
      return "idle";
  }
}

void FirmwareQueue::setTargetVersion(const char* version) {
  if (version == nullptr) {
    target_version_[0] = '\0';
    return;
  }
  std::snprintf(target_version_, sizeof(target_version_), "%s", version);
}

bool FirmwareQueue::versionMatches(const char* installed, const char* target) {
  if (target == nullptr || target[0] == '\0' || installed == nullptr || installed[0] == '\0') {
    return false;
  }
  return std::strcmp(installed, target) == 0;
}

NodeUpdateSlot* FirmwareQueue::findSlot(const MacAddress& mac) {
  for (NodeUpdateSlot& slot : slots_) {
    if (slot.state != NodeUpdateState::Idle && slot.mac == mac) {
      return &slot;
    }
  }
  return nullptr;
}

const NodeUpdateSlot* FirmwareQueue::findSlot(const MacAddress& mac) const {
  for (const NodeUpdateSlot& slot : slots_) {
    if (slot.state != NodeUpdateState::Idle && slot.mac == mac) {
      return &slot;
    }
  }
  return nullptr;
}

NodeUpdateSlot* FirmwareQueue::allocateSlot(const MacAddress& mac) {
  NodeUpdateSlot* existing = findSlot(mac);
  if (existing != nullptr) {
    return existing;
  }
  for (NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Idle) {
      slot = NodeUpdateSlot{};
      slot.mac = mac;
      return &slot;
    }
  }
  return nullptr;
}

bool FirmwareQueue::enqueue(const MacAddress& mac, uint32_t now_ms) {
  if (mac.isZero() || !image_ready_) {
    return false;
  }
  NodeUpdateSlot* slot = allocateSlot(mac);
  if (slot == nullptr) {
    return false;
  }
  if (slot->state == NodeUpdateState::Updating) {
    return true;
  }
  slot->state = NodeUpdateState::Queued;
  slot->started_ms = now_ms == 0 ? 1 : now_ms;
  slot->error[0] = '\0';
  return true;
}

std::size_t FirmwareQueue::enqueueOutdated(const NodeRegistry& registry, uint32_t now_ms) {
  std::size_t added = 0;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    if (versionMatches(node->fw_version, target_version_)) {
      continue;
    }
    if (enqueue(node->mac, now_ms)) {
      ++added;
    }
  }
  return added;
}

void FirmwareQueue::clearFinished() {
  for (NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Done || slot.state == NodeUpdateState::Error) {
      slot = NodeUpdateSlot{};
    }
  }
}

void FirmwareQueue::startNext(uint32_t now_ms) {
  if (active_) {
    return;
  }
  for (NodeUpdateSlot& slot : slots_) {
    if (slot.state != NodeUpdateState::Queued) {
      continue;
    }
    slot.state = NodeUpdateState::Updating;
    slot.started_ms = now_ms == 0 ? 1 : now_ms;
    active_ = true;
    active_mac_ = slot.mac;
    return;
  }
}

bool FirmwareQueue::poll(uint32_t now_ms) {
  if (active_) {
    NodeUpdateSlot* slot = findSlot(active_mac_);
    if (slot == nullptr) {
      active_ = false;
      active_mac_ = MacAddress{};
    } else {
      const uint32_t elapsed = static_cast<uint32_t>(now_ms - slot->started_ms);
      const uint32_t limit =
          slot->state == NodeUpdateState::Updating ? kUpdateTimeoutMs : kContactTimeoutMs;
      if (elapsed >= limit) {
        slot->state = NodeUpdateState::Error;
        std::snprintf(slot->error, sizeof(slot->error), "timeout");
        active_ = false;
        active_mac_ = MacAddress{};
      }
    }
  }
  startNext(now_ms);
  return active_;
}

bool FirmwareQueue::activeMac(MacAddress& mac) const {
  if (!active_) {
    return false;
  }
  mac = active_mac_;
  return true;
}

bool FirmwareQueue::wantsUpdate(const MacAddress& mac) const {
  return active_ && active_mac_ == mac;
}

void FirmwareQueue::noteCommandSent(const MacAddress& mac, uint32_t now_ms) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  slot->started_ms = now_ms == 0 ? 1 : now_ms;
}

void FirmwareQueue::noteNodeVersion(const MacAddress& mac, const char* version, uint32_t now_ms) {
  (void)now_ms;
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return;
  }
  if (slot->state != NodeUpdateState::Updating && slot->state != NodeUpdateState::Queued) {
    return;
  }
  if (!versionMatches(version, target_version_)) {
    return;
  }
  slot->state = NodeUpdateState::Done;
  slot->error[0] = '\0';
  if (active_ && active_mac_ == mac) {
    active_ = false;
    active_mac_ = MacAddress{};
  }
}

void FirmwareQueue::noteFailure(const MacAddress& mac, const char* reason) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return;
  }
  slot->state = NodeUpdateState::Error;
  std::snprintf(slot->error, sizeof(slot->error), "%s", reason == nullptr ? "error" : reason);
  if (active_ && active_mac_ == mac) {
    active_ = false;
    active_mac_ = MacAddress{};
  }
}

NodeUpdateState FirmwareQueue::stateOf(const MacAddress& mac) const {
  const NodeUpdateSlot* slot = findSlot(mac);
  return slot == nullptr ? NodeUpdateState::Idle : slot->state;
}

const NodeUpdateSlot* FirmwareQueue::slotAt(std::size_t index) const {
  return index < kMaxNodes ? &slots_[index] : nullptr;
}

std::size_t FirmwareQueue::usedCount() const {
  std::size_t n = 0;
  for (const NodeUpdateSlot& slot : slots_) {
    if (slot.state != NodeUpdateState::Idle) {
      ++n;
    }
  }
  return n;
}

std::size_t FirmwareQueue::queuedCount() const {
  std::size_t n = 0;
  for (const NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Queued) {
      ++n;
    }
  }
  return n;
}

std::size_t FirmwareQueue::doneCount() const {
  std::size_t n = 0;
  for (const NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Done) {
      ++n;
    }
  }
  return n;
}

std::size_t FirmwareQueue::errorCount() const {
  std::size_t n = 0;
  for (const NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Error) {
      ++n;
    }
  }
  return n;
}

}  // namespace funkmelder
