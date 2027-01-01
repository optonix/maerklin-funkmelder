#include "funkmelder/registry.hpp"

#include "funkmelder/config.hpp"
#include "funkmelder/firmware_version.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

constexpr uint8_t kStoreVersion = 3;
constexpr std::size_t kRecordV2 = 70;
constexpr std::size_t kRecordV1 = 38;
static_assert(kRegistryRecordBytes == kRecordV2 + 12, "registry record layout");

void writeLe16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
}

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

void defaultName(const MacAddress& mac, char* out, std::size_t cap) {
  std::snprintf(out, cap, "n%02X%02X", mac.bytes[4], mac.bytes[5]);
}

constexpr uint32_t kGapBucketMs = 600000;
constexpr uint8_t kGapBucketCount = 6;

bool sequenceIsExpected(uint16_t prev, uint16_t next) {
  return next == static_cast<uint16_t>(prev + 1);
}

bool sequenceLooksLikeRestart(uint16_t prev, uint16_t next, bool restart_hint) {
  if (restart_hint && next <= 3) {
    return true;
  }
  if (next <= 3 && prev >= 16) {
    return true;
  }
  if (next < prev && static_cast<uint16_t>(prev - next) > 64) {
    return true;
  }
  return false;
}

bool rangeOverlaps(const NodeRecord* nodes, std::size_t count, uint16_t base, uint8_t channels) {
  if (channels == 0 || base == 0) {
    return true;
  }
  const uint32_t end = static_cast<uint32_t>(base) + channels;
  if (end - 1 > FeedbackModel::kInputCount) {
    return true;
  }
  for (std::size_t i = 0; i < count; ++i) {
    if (!nodes[i].used) {
      continue;
    }
    const uint32_t other_end =
        static_cast<uint32_t>(nodes[i].base_address) + nodes[i].channel_count;
    if (base < other_end && nodes[i].base_address < end) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool NodeRegistry::overlaps(uint16_t base, uint8_t count, const NodeRecord* ignore) const {
  if (count == 0 || base == 0) {
    return true;
  }
  const uint32_t end = static_cast<uint32_t>(base) + count;
  if (end - 1 > FeedbackModel::kInputCount) {
    return true;
  }
  for (const NodeRecord& node : nodes_) {
    if (!node.used || &node == ignore) {
      continue;
    }
    const uint32_t other_end = static_cast<uint32_t>(node.base_address) + node.channel_count;
    if (base < other_end && node.base_address < end) {
      return true;
    }
  }
  return false;
}

NodeRecord* NodeRegistry::findSlot(const MacAddress& mac) {
  for (NodeRecord& node : nodes_) {
    if (node.used && node.mac == mac) {
      return &node;
    }
  }
  return nullptr;
}

const NodeRecord* NodeRegistry::find(const MacAddress& mac) const {
  for (const NodeRecord& node : nodes_) {
    if (node.used && node.mac == mac) {
      return &node;
    }
  }
  return nullptr;
}

NodeRecord* NodeRegistry::findMutable(const MacAddress& mac) {
  return findSlot(mac);
}

void NodeRegistry::noteSequenceRestartHint(const MacAddress& mac) {
  NodeRecord* node = findSlot(mac);
  if (node != nullptr) {
    node->sequence_restart_hint = true;
  }
}

bool NodeRegistry::setFirmwareVersion(const MacAddress& mac, const char* version) {
  NodeRecord* node = findSlot(mac);
  if (node == nullptr || version == nullptr || version[0] == '\0') {
    return false;
  }
  char normalized[12];
  normalizeFirmwareTag(version, normalized, sizeof(normalized));
  if (std::strncmp(node->fw_version, normalized, sizeof(node->fw_version)) == 0) {
    return false;
  }
  std::snprintf(node->fw_version, sizeof(node->fw_version), "%s", normalized);
  dirty_ = true;
  return true;
}

void NodeRegistry::noteInfoSeenThisBoot(const MacAddress& mac) {
  NodeRecord* node = findSlot(mac);
  if (node != nullptr) {
    node->info_seen_this_boot = true;
  }
}

void NodeRegistry::noteContact(const MacAddress& mac, int8_t rssi, uint32_t now_ms,
                               uint8_t wifi_channel) {
  NodeRecord* node = findSlot(mac);
  if (node == nullptr) {
    return;
  }
  node->last_seen_ms = now_ms == 0 ? 1 : now_ms;
  node->last_rssi = rssi;
  if (wifi_channel >= 1 && wifi_channel <= 13) {
    node->last_wifi_channel = wifi_channel;
  }
}

void NodeRegistry::noteRawStatus(const MacAddress& mac, uint8_t raw_mask, uint16_t occupy_count,
                                 uint16_t release_count) {
  NodeRecord* node = findSlot(mac);
  if (node == nullptr) {
    return;
  }
  node->raw_valid = true;
  node->raw_mask = raw_mask;
  node->occupy_count = occupy_count;
  node->release_count = release_count;
}

void NodeRegistry::advanceGapWindow(NodeRecord& node, uint32_t now_ms) const {
  if (node.gap_hour_epoch_ms == 0) {
    node.gap_hour_epoch_ms = now_ms;
    return;
  }
  while (static_cast<uint32_t>(now_ms - node.gap_hour_epoch_ms) >= kGapBucketMs) {
    node.gap_hour_epoch_ms += kGapBucketMs;
    node.gap_hour_bucket_idx =
        static_cast<uint8_t>((node.gap_hour_bucket_idx + 1) % kGapBucketCount);
    node.gap_hour_buckets[node.gap_hour_bucket_idx] = 0;
  }
}

void NodeRegistry::recordGap(NodeRecord& node, uint32_t now_ms) {
  advanceGapWindow(node, now_ms);
  if (node.gap_count_total < 0xFFFF) {
    ++node.gap_count_total;
  }
  uint8_t& bucket = node.gap_hour_buckets[node.gap_hour_bucket_idx];
  if (bucket < 0xFF) {
    ++bucket;
  }
}

uint16_t NodeRegistry::gapCountHour(const NodeRecord& node, uint32_t now_ms) const {
  NodeRecord scratch = node;
  advanceGapWindow(scratch, now_ms);
  uint16_t sum = 0;
  for (uint8_t bucket : scratch.gap_hour_buckets) {
    sum = static_cast<uint16_t>(sum + bucket);
  }
  return sum;
}

NodeRecord* NodeRegistry::allocateSlot() {
  for (NodeRecord& node : nodes_) {
    if (!node.used) {
      return &node;
    }
  }
  return nullptr;
}

std::size_t NodeRegistry::usedCount() const {
  std::size_t n = 0;
  for (const NodeRecord& node : nodes_) {
    if (node.used) {
      ++n;
    }
  }
  return n;
}

uint16_t NodeRegistry::findFreeBase(uint8_t channel_count, const NodeRecord* ignore) const {
  if (!validInputCount(channel_count)) {
    return 0;
  }
  for (uint16_t base = 1; base + channel_count - 1 <= FeedbackModel::kInputCount; ++base) {
    if (!overlaps(base, channel_count, ignore)) {
      return base;
    }
  }
  return 0;
}

ApplyResult NodeRegistry::apply(const DecodedFrame& frame, int8_t rssi, uint32_t now_ms,
                                FeedbackModel& feedback) {
  ApplyResult result;
  if (frame.type != PacketType::Occupancy && frame.type != PacketType::Heartbeat) {
    return result;
  }
  if (frame.node_id.isZero() || !validInputCount(frame.channel_count)) {
    return result;
  }

  NodeRecord* node = findSlot(frame.node_id);
  if (node == nullptr) {
    if (!auto_learn_) {
      return result;
    }
    const uint16_t base = findFreeBase(frame.channel_count);
    node = allocateSlot();
    if (base == 0 || node == nullptr) {
      return result;
    }
    *node = NodeRecord{};
    node->used = true;
    node->mac = frame.node_id;
    node->base_address = base;
    node->channel_count = frame.channel_count;
    defaultName(frame.node_id, node->name, sizeof(node->name));
    result.learned = true;
    node->learned_ms = now_ms == 0 ? 1 : now_ms;
    dirty_ = true;
  }

  node->last_seen_ms = now_ms == 0 ? 1 : now_ms;
  node->last_rssi = rssi;
  if (frame.wifi_channel >= 1 && frame.wifi_channel <= 13) {
    node->last_wifi_channel = frame.wifi_channel;
  }
  if (frame.vcc_mv != 0) {
    node->vcc_mv = frame.vcc_mv;
  }

  if (node->have_sequence && frame.sequence == node->last_sequence) {
    result.accepted = true;
    result.duplicate = true;
    return result;
  }
  if (node->have_sequence && !sequenceIsExpected(node->last_sequence, frame.sequence)) {
    if (sequenceLooksLikeRestart(node->last_sequence, frame.sequence,
                                 node->sequence_restart_hint)) {
      node->sequence_restart_hint = false;
      result.restarted = true;
    } else {
      recordGap(*node, now_ms);
    }
  } else {
    node->sequence_restart_hint = false;
  }
  node->have_sequence = true;
  node->last_sequence = frame.sequence;
  node->gap_count = gapCountHour(*node, now_ms);

  const uint8_t channels =
      node->channel_count < frame.channel_count ? node->channel_count : frame.channel_count;
  uint8_t mask = 0;
  for (uint8_t i = 0; i < channels; ++i) {
    const bool occupied = (frame.occupied_mask & (1u << i)) != 0;
    if (occupied) {
      mask = static_cast<uint8_t>(mask | (1u << i));
    }
    if (feedback.set(static_cast<uint16_t>(node->base_address + i), occupied)) {
      result.changed_groups = static_cast<uint8_t>(
          result.changed_groups | (1u << FeedbackModel::groupOf(node->base_address + i)));
    }
  }
  node->last_mask = mask;
  result.accepted = true;
  return result;
}

bool NodeRegistry::assign(const MacAddress& mac, uint16_t base_address, uint8_t channel_count,
                          const char* name) {
  if (mac.isZero() || !validInputCount(channel_count)) {
    return false;
  }
  NodeRecord* node = findSlot(mac);
  if (overlaps(base_address, channel_count, node)) {
    return false;
  }
  if (node == nullptr) {
    node = allocateSlot();
    if (node == nullptr) {
      return false;
    }
    *node = NodeRecord{};
    node->used = true;
    node->mac = mac;
  }
  node->base_address = base_address;
  node->channel_count = channel_count;
  if (name != nullptr && name[0] != '\0') {
    std::snprintf(node->name, sizeof(node->name), "%s", name);
  } else if (node->name[0] == '\0') {
    defaultName(mac, node->name, sizeof(node->name));
  }
  dirty_ = true;
  return true;
}

NodeRegistry::ResizeOutcome NodeRegistry::resize(const MacAddress& mac, uint8_t new_count) {
  ResizeOutcome out;
  NodeRecord* node = findSlot(mac);
  if (node == nullptr || !validInputCount(new_count)) {
    return out;
  }
  out.old_base = node->base_address;
  out.old_count = node->channel_count;
  out.new_base = node->base_address;
  out.new_count = node->channel_count;
  if (new_count == node->channel_count) {
    out.result = Resize::Unchanged;
    return out;
  }
  if (new_count < node->channel_count) {
    node->channel_count = new_count;
    node->last_mask = static_cast<uint8_t>(node->last_mask & ((1u << new_count) - 1u));
    out.new_count = new_count;
    out.result = Resize::Shrunk;
    dirty_ = true;
    return out;
  }
  const uint8_t extra = static_cast<uint8_t>(new_count - node->channel_count);
  const uint16_t tail = static_cast<uint16_t>(node->base_address + node->channel_count);
  if (!overlaps(tail, extra, node)) {
    node->channel_count = new_count;
    out.new_count = new_count;
    out.result = Resize::Extended;
    dirty_ = true;
    return out;
  }
  const uint16_t relocated = findFreeBase(new_count, node);
  if (relocated == 0) {
    return out;
  }
  node->base_address = relocated;
  node->channel_count = new_count;
  out.new_base = relocated;
  out.new_count = new_count;
  out.result = Resize::Relocated;
  dirty_ = true;
  return out;
}

bool NodeRegistry::remove(const MacAddress& mac) {
  NodeRecord* node = findSlot(mac);
  if (node == nullptr) {
    return false;
  }
  *node = NodeRecord{};
  dirty_ = true;
  return true;
}

void NodeRegistry::restoreFeedback(FeedbackModel& feedback) const {
  for (const NodeRecord& node : nodes_) {
    if (!node.used) {
      continue;
    }
    for (uint8_t i = 0; i < node.channel_count; ++i) {
      feedback.set(static_cast<uint16_t>(node.base_address + i), (node.last_mask & (1u << i)) != 0);
    }
  }
}

std::size_t NodeRegistry::serialize(uint8_t* out, std::size_t cap) const {
  const std::size_t need = 2 + usedCount() * kRegistryRecordBytes;
  if (out == nullptr || cap < need) {
    return 0;
  }
  out[0] = kStoreVersion;
  out[1] = static_cast<uint8_t>(usedCount());
  std::size_t offset = 2;
  for (const NodeRecord& node : nodes_) {
    if (!node.used) {
      continue;
    }
    std::memcpy(out + offset, node.mac.bytes, 6);
    writeLe16(out + offset + 6, node.base_address);
    out[offset + 8] = node.channel_count;
    std::memcpy(out + offset + 9, node.name, 24);
    writeLe16(out + offset + 33, node.last_sequence);
    out[offset + 35] = node.have_sequence ? 1 : 0;
    out[offset + 36] = node.last_mask;
    out[offset + 37] = node.last_wifi_channel;
    std::memcpy(out + offset + 38, node.note, 32);
    std::memcpy(out + offset + 70, node.fw_version, 12);
    offset += kRegistryRecordBytes;
  }
  return offset;
}

bool NodeRegistry::setMeta(const MacAddress& mac, const char* name, const char* note) {
  NodeRecord* node = findSlot(mac);
  if (node == nullptr) {
    return false;
  }
  if (name != nullptr) {
    std::snprintf(node->name, sizeof(node->name), "%s", name);
  }
  if (note != nullptr) {
    std::snprintf(node->note, sizeof(node->note), "%s", note);
  }
  dirty_ = true;
  return true;
}

bool NodeRegistry::fits(const MacAddress& mac, uint16_t base, uint8_t count) const {
  if (!validInputCount(count) || base == 0 ||
      static_cast<uint16_t>(base + count - 1) > FeedbackModel::kInputCount) {
    return false;
  }
  return !overlaps(base, count, find(mac));
}

bool NodeRegistry::deserialize(const uint8_t* data, std::size_t length) {
  if (data == nullptr || length < 2) {
    return false;
  }
  const uint8_t store_version = data[0];
  if (store_version != 1 && store_version != 2 && store_version != kStoreVersion) {
    return false;
  }
  const std::size_t record = store_version == 1 ? kRecordV1
                           : (store_version == 2 ? kRecordV2 : kRegistryRecordBytes);
  const uint8_t count = data[1];
  if (count > kMaxNodes || length < 2 + static_cast<std::size_t>(count) * record) {
    return false;
  }
  for (NodeRecord& node : nodes_) {
    node = NodeRecord{};
  }
  for (uint8_t i = 0; i < count; ++i) {
    const uint8_t* p = data + 2 + static_cast<std::size_t>(i) * record;
    NodeRecord& node = nodes_[i];
    node.used = true;
    std::memcpy(node.mac.bytes, p, 6);
    node.base_address = readLe16(p + 6);
    node.channel_count = p[8];
    std::memcpy(node.name, p + 9, 24);
    node.name[23] = '\0';
    node.last_sequence = readLe16(p + 33);
    node.have_sequence = p[35] != 0;
    node.last_mask = p[36];
    node.last_wifi_channel = p[37];
    if (record > kRecordV1) {
      std::memcpy(node.note, p + 38, 32);
      node.note[31] = '\0';
    }
    if (record > kRecordV2) {
      std::memcpy(node.fw_version, p + 70, 12);
      node.fw_version[11] = '\0';
    }
    if (node.mac.isZero() || !validInputCount(node.channel_count) ||
        rangeOverlaps(nodes_, i, node.base_address, node.channel_count)) {
      for (NodeRecord& cleared : nodes_) {
        cleared = NodeRecord{};
      }
      return false;
    }
  }
  dirty_ = false;
  return true;
}

}  // namespace funkmelder
