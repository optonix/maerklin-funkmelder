#pragma once

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/mac.hpp"
#include "funkmelder/protocol.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr std::size_t kMaxNodes = 160;
constexpr std::size_t kRegistryRecordBytes = 82;
constexpr std::size_t kRegistryStoreBytes = 2 + kMaxNodes * kRegistryRecordBytes;

struct NodeRecord {
  bool used = false;
  MacAddress mac{};
  uint16_t base_address = 0;
  uint8_t channel_count = 0;
  char name[24]{};
  char note[32]{};
  char fw_version[12]{};
  bool link_broadcast = false;  // runtime hint from ESP-NOW source MAC (not persisted)
  uint32_t learned_ms = 0;
  uint16_t last_sequence = 0;
  bool have_sequence = false;
  uint32_t last_seen_ms = 0;
  int8_t last_rssi = 0;
  uint8_t last_mask = 0;
  uint8_t last_wifi_channel = 0;
  uint16_t gap_count = 0;  // gaps in rolling 1h window (runtime)
  uint16_t gap_count_total = 0;
  uint8_t gap_hour_buckets[6]{};
  uint8_t gap_hour_bucket_idx = 0;
  uint32_t gap_hour_epoch_ms = 0;
  bool sequence_restart_hint = false;
  uint16_t vcc_mv = 0;
  bool info_seen_this_boot = false;  // runtime: Info received since gateway boot
  bool raw_valid = false;
  uint8_t raw_mask = 0;
  uint16_t occupy_count = 0;
  uint16_t release_count = 0;
};

struct ApplyResult {
  bool accepted = false;
  bool learned = false;
  bool duplicate = false;
  bool restarted = false;
  uint8_t changed_groups = 0;
};

class NodeRegistry {
public:
  ApplyResult apply(const DecodedFrame& frame, int8_t rssi, uint32_t now_ms,
                    FeedbackModel& feedback);

  // Manual mapping. Fails on an illegal or overlapping address block.
  // An existing MAC may move if the new block does not overlap other nodes.
  bool assign(const MacAddress& mac, uint16_t base_address, uint8_t channel_count,
              const char* name);
  bool remove(const MacAddress& mac);
  bool setMeta(const MacAddress& mac, const char* name, const char* note);
  bool fits(const MacAddress& mac, uint16_t base, uint8_t count) const;
  void setAutoLearn(bool enabled) { auto_learn_ = enabled; }
  bool autoLearn() const { return auto_learn_; }

  // Shrink keeps the base address and frees the tail.
  // Grow extends in place when the following addresses are free, otherwise
  // moves the node to the first free block. Overlap or a full bus rejects
  // and leaves the record unchanged.
  enum class Resize : uint8_t { Unchanged, Shrunk, Extended, Relocated, Rejected };
  struct ResizeOutcome {
    Resize result = Resize::Rejected;
    uint16_t old_base = 0;
    uint8_t old_count = 0;
    uint16_t new_base = 0;
    uint8_t new_count = 0;
  };
  ResizeOutcome resize(const MacAddress& mac, uint8_t new_count);

  const NodeRecord* find(const MacAddress& mac) const;
  NodeRecord* findMutable(const MacAddress& mac);
  void noteSequenceRestartHint(const MacAddress& mac);
  // Persists only when the normalized tag changes.
  bool setFirmwareVersion(const MacAddress& mac, const char* version);
  void noteInfoSeenThisBoot(const MacAddress& mac);
  // Presence from Info or Status. Does not change occupancy or sequence.
  void noteContact(const MacAddress& mac, int8_t rssi, uint32_t now_ms, uint8_t wifi_channel);
  void noteRawStatus(const MacAddress& mac, uint8_t raw_mask, uint16_t occupy_count,
                     uint16_t release_count);
  uint16_t gapCountHour(const NodeRecord& node, uint32_t now_ms) const;
  const NodeRecord* at(std::size_t index) const {
    return index < kMaxNodes ? &nodes_[index] : nullptr;
  }

  std::size_t usedCount() const;
  uint16_t findFreeBase(uint8_t channel_count, const NodeRecord* ignore = nullptr) const;

  void restoreFeedback(FeedbackModel& feedback) const;

  std::size_t serialize(uint8_t* out, std::size_t cap) const;
  bool deserialize(const uint8_t* data, std::size_t length);

  bool dirty() const { return dirty_; }
  void clearDirty() { dirty_ = false; }

private:
  void advanceGapWindow(NodeRecord& node, uint32_t now_ms) const;
  void recordGap(NodeRecord& node, uint32_t now_ms);
  bool overlaps(uint16_t base, uint8_t count, const NodeRecord* ignore) const;
  NodeRecord* findSlot(const MacAddress& mac);
  NodeRecord* allocateSlot();

  NodeRecord nodes_[kMaxNodes]{};
  bool dirty_ = false;
  bool auto_learn_ = true;
};

}  // namespace funkmelder
