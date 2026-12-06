#include "funkmelder/registry.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

constexpr uint8_t kStoreVersion = 1;
static_assert(kRegistryRecordBytes == 6 + 2 + 1 + 24 + 2 + 1 + 1 + 1, "registry record layout");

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

uint16_t NodeRegistry::findFreeBase(uint8_t channel_count) const {
  if (channel_count != 2 && channel_count != 4) {
    return 0;
  }
  for (uint16_t base = 1; base + channel_count - 1 <= FeedbackModel::kInputCount; ++base) {
    if (!overlaps(base, channel_count, nullptr)) {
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
  if (frame.node_id.isZero() || (frame.channel_count != 2 && frame.channel_count != 4)) {
    return result;
  }

  NodeRecord* node = findSlot(frame.node_id);
  if (node == nullptr) {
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
    dirty_ = true;
  }

  node->last_seen_ms = now_ms;
  node->last_rssi = rssi;
  node->last_wifi_channel = frame.wifi_channel;
  node->vcc_mv = frame.vcc_mv;

  if (node->have_sequence && frame.sequence == node->last_sequence) {
    result.accepted = true;
    result.duplicate = true;
    return result;
  }
  if (node->have_sequence && frame.sequence != static_cast<uint16_t>(node->last_sequence + 1)) {
    if (node->gap_count < 0xFFFF) {
      ++node->gap_count;
    }
  }
  node->have_sequence = true;
  node->last_sequence = frame.sequence;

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
  if (mac.isZero() || (channel_count != 2 && channel_count != 4)) {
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
    offset += kRegistryRecordBytes;
  }
  return offset;
}

bool NodeRegistry::deserialize(const uint8_t* data, std::size_t length) {
  if (data == nullptr || length < 2 || data[0] != kStoreVersion) {
    return false;
  }
  const uint8_t count = data[1];
  if (count > kMaxNodes || length < 2 + static_cast<std::size_t>(count) * kRegistryRecordBytes) {
    return false;
  }
  NodeRecord fresh[kMaxNodes]{};
  for (uint8_t i = 0; i < count; ++i) {
    const uint8_t* p = data + 2 + static_cast<std::size_t>(i) * kRegistryRecordBytes;
    NodeRecord& node = fresh[i];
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
    if (node.mac.isZero() || (node.channel_count != 2 && node.channel_count != 4) ||
        rangeOverlaps(fresh, i, node.base_address, node.channel_count)) {
      return false;
    }
  }
  std::memcpy(nodes_, fresh, sizeof(nodes_));
  dirty_ = false;
  return true;
}

}  // namespace funkmelder
