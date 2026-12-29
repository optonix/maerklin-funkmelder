#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/firmware_version.hpp"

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

void FirmwareQueue::setPhase(NodeUpdateSlot& slot, NodeOtaPhase phase, uint32_t now_ms) {
  const uint32_t when = now_ms == 0 ? 1 : now_ms;
  const bool terminal = phase == NodeOtaPhase::Success || phase == NodeOtaPhase::Failed;
  if (terminal && slot.ota_phase != phase && slot.finished_ms == 0) {
    slot.finished_ms = when;
    if (slot.started_ms != 0 && when >= slot.started_ms) {
      slot.finished_duration_ms = when - slot.started_ms;
    }
  }
  slot.ota_phase = phase;
  slot.phase_ms = when;
}

namespace {

bool otaPhaseBlocksRequeue(NodeOtaPhase phase) {
  return phase == NodeOtaPhase::ApOpen || phase == NodeOtaPhase::NodeConnected ||
         phase == NodeOtaPhase::Downloading || phase == NodeOtaPhase::DownloadDone;
}

void recoverOrphanUpdatingSlots(NodeUpdateSlot* slots, bool& active, MacAddress& active_mac,
                                uint32_t now_ms) {
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    NodeUpdateSlot& slot = slots[i];
    if (slot.state != NodeUpdateState::Updating) {
      continue;
    }
    if (active && active_mac == slot.mac) {
      continue;
    }
    const uint32_t job_elapsed =
        slot.started_ms == 0 || now_ms < slot.started_ms
            ? 0
            : static_cast<uint32_t>(now_ms - slot.started_ms);
    if (job_elapsed < FirmwareQueue::kContactTimeoutMs) {
      continue;
    }
    slot.state = NodeUpdateState::Error;
    std::snprintf(slot.error, sizeof(slot.error), "Update unterbrochen");
    slot.ota_phase = NodeOtaPhase::Failed;
    slot.phase_ms = now_ms == 0 ? 1 : now_ms;
  }
}

}  // namespace

void FirmwareQueue::finishActive(const char* error_reason) {
  NodeUpdateSlot* slot = findSlot(active_mac_);
  if (slot != nullptr && error_reason != nullptr) {
    slot->state = NodeUpdateState::Error;
    std::snprintf(slot->error, sizeof(slot->error), "%s", error_reason);
    setPhase(*slot, NodeOtaPhase::Failed, slot->phase_ms);
  }
  active_ = false;
  active_mac_ = MacAddress{};
}

bool FirmwareQueue::enqueue(const MacAddress& mac, uint32_t now_ms) {
  if (mac.isZero() || !image_ready_) {
    return false;
  }
  NodeUpdateSlot* slot = allocateSlot(mac);
  if (slot == nullptr) {
    return false;
  }
  if (slot->state == NodeUpdateState::Updating && otaPhaseBlocksRequeue(slot->ota_phase)) {
    return true;
  }
  if (slot->state == NodeUpdateState::Updating && active_ && active_mac_ == mac) {
    active_ = false;
    active_mac_ = MacAddress{};
  }
  slot->state = NodeUpdateState::Queued;
  slot->started_ms = now_ms == 0 ? 1 : now_ms;
  slot->error[0] = '\0';
  slot->command_attempts = 0;
  slot->contact_misses = 0;
  slot->download_bytes = -1;
  slot->download_total = -1;
  slot->station_ip[0] = '\0';
  slot->ota_ap_open = false;
  setPhase(*slot, NodeOtaPhase::Queued, now_ms);
  startNext(now_ms);
  return true;
}

void FirmwareQueue::stopFleet(const char* reason) {
  std::snprintf(fleet_stop_reason_, sizeof(fleet_stop_reason_), "%s",
                reason == nullptr ? "Flotten-Update gestoppt" : reason);
  for (NodeUpdateSlot& slot : slots_) {
    if (slot.state == NodeUpdateState::Queued) {
      slot.state = NodeUpdateState::Error;
      std::snprintf(slot.error, sizeof(slot.error), "Flotte gestoppt");
      slot.ota_phase = NodeOtaPhase::Failed;
    }
  }
  fleet_canary_ = false;
}

std::size_t FirmwareQueue::enqueueOutdated(const NodeRegistry& registry, uint32_t now_ms) {
  fleet_canary_ = true;
  canary_done_ = false;
  fleet_stop_reason_[0] = '\0';
  last_fleet_skipped_unknown_ = 0;
  std::size_t added = 0;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry.at(i);
    if (node == nullptr || !node->used) {
      continue;
    }
    if (node->fw_version[0] == '\0') {
      ++last_fleet_skipped_unknown_;
      continue;
    }
    if (firmwareVersionsMatch(node->fw_version, target_version_)) {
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
    setPhase(slot, NodeOtaPhase::WaitContact, now_ms);
    active_ = true;
    active_mac_ = slot.mac;
    return;
  }
}

bool FirmwareQueue::poll(uint32_t now_ms, const NodeRegistry& registry) {
  recoverOrphanUpdatingSlots(slots_, active_, active_mac_, now_ms);
  if (active_) {
    NodeUpdateSlot* slot = findSlot(active_mac_);
    if (slot == nullptr) {
      active_ = false;
      active_mac_ = MacAddress{};
    } else {
      const uint32_t job_elapsed = static_cast<uint32_t>(now_ms - slot->started_ms);
      const uint32_t phase_elapsed = static_cast<uint32_t>(now_ms - slot->phase_ms);

      if (slot->ota_phase != NodeOtaPhase::Canary && job_elapsed >= kUpdateTimeoutMs) {
        slot->state = NodeUpdateState::Error;
        std::snprintf(slot->error, sizeof(slot->error), "Zeitüberschreitung Gesamtvorgang");
        setPhase(*slot, NodeOtaPhase::Failed, now_ms);
        active_ = false;
        active_mac_ = MacAddress{};
        if (fleet_canary_) {
          stopFleet("Zeitüberschreitung Gesamtvorgang");
        }
      } else if (slot->ota_phase == NodeOtaPhase::WaitContact &&
                 job_elapsed >= kContactTimeoutMs) {
        slot->state = NodeUpdateState::Error;
        std::snprintf(slot->error, sizeof(slot->error), "Knoten nicht erreichbar");
        setPhase(*slot, NodeOtaPhase::Failed, now_ms);
        active_ = false;
        active_mac_ = MacAddress{};
        if (fleet_canary_) {
          stopFleet("Knoten nicht erreichbar");
        }
      } else if (slot->ota_phase == NodeOtaPhase::AwaitingNode &&
                 phase_elapsed >= kContactTimeoutMs) {
        if (slot->command_attempts < kMaxCommandDeliveries) {
          setPhase(*slot, NodeOtaPhase::WaitContact, now_ms);
        } else {
          slot->state = NodeUpdateState::Error;
          std::snprintf(slot->error, sizeof(slot->error), "Max. Versuche erreicht");
          setPhase(*slot, NodeOtaPhase::Failed, now_ms);
          active_ = false;
          active_mac_ = MacAddress{};
          if (fleet_canary_) {
            stopFleet("Max. Versuche erreicht");
          }
        }
      } else if (slot->command_attempts > 0 &&
                 (slot->ota_phase == NodeOtaPhase::ApOpen ||
                  slot->ota_phase == NodeOtaPhase::AwaitingNode) &&
                 phase_elapsed >= kContactTimeoutMs + 30000u) {
        slot->state = NodeUpdateState::Error;
        std::snprintf(slot->error, sizeof(slot->error), "Knoten nicht am Zugangspunkt");
        setPhase(*slot, NodeOtaPhase::Failed, now_ms);
        active_ = false;
        active_mac_ = MacAddress{};
        if (fleet_canary_) {
          stopFleet("Knoten nicht am Zugangspunkt");
        }
      } else if (slot->ota_phase == NodeOtaPhase::Downloading &&
                 phase_elapsed >= kDownloadTimeoutMs) {
        slot->state = NodeUpdateState::Error;
        std::snprintf(slot->error, sizeof(slot->error), "Download abgebrochen");
        setPhase(*slot, NodeOtaPhase::Failed, now_ms);
        active_ = false;
        active_mac_ = MacAddress{};
        if (fleet_canary_) {
          stopFleet("Download abgebrochen");
        }
      } else if (slot->ota_phase == NodeOtaPhase::Canary) {
        if (static_cast<uint32_t>(now_ms - canary_contact_ms_) >= kCanaryStaleMs) {
          slot->state = NodeUpdateState::Error;
          std::snprintf(slot->error, sizeof(slot->error), "Kanarienvogel ohne Heartbeat");
          setPhase(*slot, NodeOtaPhase::Failed, now_ms);
          active_ = false;
          active_mac_ = MacAddress{};
          stopFleet("Kanarienvogel ohne Heartbeat");
        } else if (static_cast<uint32_t>(now_ms - canary_started_ms_) >= kCanaryMs) {
          slot->state = NodeUpdateState::Done;
          std::snprintf(slot->result_version, sizeof(slot->result_version), "%s",
                        target_version_);
          setPhase(*slot, NodeOtaPhase::Success, now_ms);
          active_ = false;
          active_mac_ = MacAddress{};
          canary_done_ = true;
        }
      } else if (slot->ota_phase == NodeOtaPhase::DownloadDone &&
                 phase_elapsed >= kContactTimeoutMs) {
        const NodeRecord* node = registry.find(active_mac_);
        if (node != nullptr && !firmwareVersionsMatch(node->fw_version, target_version_)) {
          slot->state = NodeUpdateState::Error;
          std::snprintf(slot->error, sizeof(slot->error), "Alte Version gemeldet");
          setPhase(*slot, NodeOtaPhase::Failed, now_ms);
          active_ = false;
          active_mac_ = MacAddress{};
          if (fleet_canary_) {
            stopFleet("Alte Version gemeldet");
          }
        }
      }
    }
  }
  startNext(now_ms);
  return active_;
}

bool FirmwareQueue::cancel(const MacAddress& mac) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return false;
  }
  slot->state = NodeUpdateState::Idle;
  slot->ota_phase = NodeOtaPhase::None;
  if (active_ && active_mac_ == mac) {
    active_ = false;
    active_mac_ = MacAddress{};
  }
  *slot = NodeUpdateSlot{};
  return true;
}

bool FirmwareQueue::retry(const MacAddress& mac, uint32_t now_ms) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr || slot->state != NodeUpdateState::Error) {
    return enqueue(mac, now_ms);
  }
  *slot = NodeUpdateSlot{};
  slot->mac = mac;
  return enqueue(mac, now_ms);
}

bool FirmwareQueue::activeMac(MacAddress& mac) const {
  if (!active_) {
    return false;
  }
  mac = active_mac_;
  return true;
}

bool FirmwareQueue::wantsUpdate(const MacAddress& mac) const {
  if (!active_ || active_mac_ != mac) {
    return false;
  }
  const NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return false;
  }
  if (slot->ota_phase != NodeOtaPhase::WaitContact) {
    return false;
  }
  return slot->command_attempts < kMaxCommandDeliveries;
}

void FirmwareQueue::noteNodeContact(const MacAddress& mac, uint32_t now_ms) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  if (slot->ota_phase == NodeOtaPhase::WaitContact) {
    slot->started_ms = now_ms == 0 ? 1 : now_ms;
  }
  if (slot->ota_phase == NodeOtaPhase::Canary) {
    canary_contact_ms_ = now_ms == 0 ? 1 : now_ms;
  }
}

void FirmwareQueue::noteCommandSent(const MacAddress& mac, uint32_t now_ms, bool send_ok) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  if (send_ok) {
    if (slot->command_attempts < 0xFFFF) {
      ++slot->command_attempts;
    }
    setPhase(*slot, NodeOtaPhase::AwaitingNode, now_ms);
    slot->contact_misses = 0;
  } else if (slot->ota_phase == NodeOtaPhase::AwaitingNode ||
             slot->ota_phase == NodeOtaPhase::WaitContact) {
    if (slot->contact_misses < 0xFFFF) {
      ++slot->contact_misses;
    }
  }
}

void FirmwareQueue::noteOtaApOpen(uint32_t now_ms) {
  if (!active_) {
    return;
  }
  NodeUpdateSlot* slot = findSlot(active_mac_);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  slot->ota_ap_open = true;
  if (slot->ota_phase == NodeOtaPhase::AwaitingNode || slot->ota_phase == NodeOtaPhase::ApOpen) {
    setPhase(*slot, NodeOtaPhase::ApOpen, now_ms);
  }
}

void FirmwareQueue::noteStationJoined(const MacAddress& mac, const char* ipv4, uint32_t now_ms) {
  if (!active_ || !(active_mac_ == mac)) {
    return;
  }
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  if (ipv4 != nullptr) {
    std::snprintf(slot->station_ip, sizeof(slot->station_ip), "%s", ipv4);
  }
  setPhase(*slot, NodeOtaPhase::NodeConnected, now_ms);
}

void FirmwareQueue::noteDownloadProgress(int64_t bytes, int64_t total) {
  if (!active_) {
    return;
  }
  NodeUpdateSlot* slot = findSlot(active_mac_);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  slot->download_bytes = bytes;
  slot->download_total = total;
  if (slot->ota_phase != NodeOtaPhase::Downloading) {
    setPhase(*slot, NodeOtaPhase::Downloading, slot->phase_ms == 0 ? 1 : slot->phase_ms);
  }
}

void FirmwareQueue::noteDownloadFinished(uint32_t now_ms) {
  if (!active_) {
    return;
  }
  NodeUpdateSlot* slot = findSlot(active_mac_);
  if (slot == nullptr || slot->state != NodeUpdateState::Updating) {
    return;
  }
  setPhase(*slot, NodeOtaPhase::DownloadDone, now_ms);
}

void FirmwareQueue::noteNodeVersion(const MacAddress& mac, const char* version, uint32_t now_ms) {
  NodeUpdateSlot* slot = findSlot(mac);
  if (slot == nullptr) {
    return;
  }
  if (slot->state != NodeUpdateState::Updating && slot->state != NodeUpdateState::Queued) {
    if (slot->state == NodeUpdateState::Done) {
      return;
    }
  }
  if (!firmwareVersionsMatch(version, target_version_)) {
    if (slot->state == NodeUpdateState::Updating &&
        (slot->ota_phase == NodeOtaPhase::DownloadDone ||
         slot->ota_phase == NodeOtaPhase::Downloading)) {
      slot->state = NodeUpdateState::Error;
      std::snprintf(slot->error, sizeof(slot->error), "Alte Version gemeldet");
      setPhase(*slot, NodeOtaPhase::Failed, now_ms);
      if (active_ && active_mac_ == mac) {
        active_ = false;
        active_mac_ = MacAddress{};
      }
      if (fleet_canary_) {
        stopFleet("Alte Version gemeldet");
      }
    }
    return;
  }
  if (fleet_canary_ && !canary_done_ && slot->ota_phase != NodeOtaPhase::Canary) {
    slot->state = NodeUpdateState::Updating;
    setPhase(*slot, NodeOtaPhase::Canary, now_ms);
    canary_started_ms_ = now_ms == 0 ? 1 : now_ms;
    canary_contact_ms_ = canary_started_ms_;
    return;
  }
  if (slot->ota_phase == NodeOtaPhase::Canary) {
    return;
  }
  slot->state = NodeUpdateState::Done;
  slot->error[0] = '\0';
  std::snprintf(slot->result_version, sizeof(slot->result_version), "%s", target_version_);
  setPhase(*slot, NodeOtaPhase::Success, now_ms);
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
  if (fleet_canary_) {
    stopFleet(slot->error);
  }
  setPhase(*slot, NodeOtaPhase::Failed, slot->phase_ms == 0 ? 1 : slot->phase_ms);
  if (active_ && active_mac_ == mac) {
    active_ = false;
    active_mac_ = MacAddress{};
  }
}

NodeUpdateState FirmwareQueue::stateOf(const MacAddress& mac) const {
  const NodeUpdateSlot* slot = findSlot(mac);
  return slot == nullptr ? NodeUpdateState::Idle : slot->state;
}

NodeOtaPhase FirmwareQueue::otaPhaseOf(const MacAddress& mac) const {
  const NodeUpdateSlot* slot = findSlot(mac);
  return slot == nullptr ? NodeOtaPhase::None : slot->ota_phase;
}

const NodeUpdateSlot* FirmwareQueue::slotAt(std::size_t index) const {
  return index < kMaxNodes ? &slots_[index] : nullptr;
}

const NodeUpdateSlot* FirmwareQueue::find(const MacAddress& mac) const {
  return findSlot(mac);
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