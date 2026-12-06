#pragma once

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/mac.hpp"
#include "funkmelder/protocol.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

constexpr std::size_t kMaxNodes = 80;
constexpr std::size_t kRegistryRecordBytes = 38;
constexpr std::size_t kRegistryStoreBytes = 2 + kMaxNodes * kRegistryRecordBytes;

struct NodeRecord {
  bool used = false;
  MacAddress mac{};
  uint16_t base_address = 0;
  uint8_t channel_count = 0;
  char name[24]{};
  uint16_t last_sequence = 0;
  bool have_sequence = false;
  uint32_t last_seen_ms = 0;
  int8_t last_rssi = 0;
  uint8_t last_mask = 0;
  uint8_t last_wifi_channel = 0;
  uint16_t gap_count = 0;
  uint16_t vcc_mv = 0;
};

struct ApplyResult {
  bool accepted = false;
  bool learned = false;
  bool duplicate = false;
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

  const NodeRecord* find(const MacAddress& mac) const;
  NodeRecord* findMutable(const MacAddress& mac);
  const NodeRecord* at(std::size_t index) const {
    return index < kMaxNodes ? &nodes_[index] : nullptr;
  }

  std::size_t usedCount() const;
  uint16_t findFreeBase(uint8_t channel_count) const;

  void restoreFeedback(FeedbackModel& feedback) const;

  std::size_t serialize(uint8_t* out, std::size_t cap) const;
  bool deserialize(const uint8_t* data, std::size_t length);

  bool dirty() const { return dirty_; }
  void clearDirty() { dirty_ = false; }

private:
  bool overlaps(uint16_t base, uint8_t count, const NodeRecord* ignore) const;
  NodeRecord* findSlot(const MacAddress& mac);
  NodeRecord* allocateSlot();

  NodeRecord nodes_[kMaxNodes]{};
  bool dirty_ = false;
};

}  // namespace funkmelder
