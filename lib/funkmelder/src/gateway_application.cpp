#include "funkmelder/gateway_application.hpp"

namespace funkmelder {
namespace {

constexpr char kRegistryKey[] = "registry";

}  // namespace

GatewayApplication::GatewayApplication(GatewayConfig config, IClock& clock, IRadioLink& radio,
                                       IDatagramPort& udp, IConfigStore* store)
    : config_(config), clock_(clock), radio_(radio), udp_(udp), store_(store) {}

void GatewayApplication::loadRegistry() {
  if (store_ == nullptr) {
    return;
  }
  uint8_t buffer[kRegistryStoreBytes];
  std::size_t length = 0;
  if (!store_->loadBlob(kRegistryKey, buffer, sizeof(buffer), &length)) {
    return;
  }
  if (registry_.deserialize(buffer, length)) {
    registry_.restoreFeedback(feedback_);
  }
}

void GatewayApplication::persist() {
  if (store_ == nullptr || !registry_.dirty()) {
    return;
  }
  uint8_t buffer[kRegistryStoreBytes];
  const std::size_t length = registry_.serialize(buffer, sizeof(buffer));
  if (length > 0 && store_->saveBlob(kRegistryKey, buffer, length)) {
    registry_.clearDirty();
  }
}

void GatewayApplication::publish(uint8_t group_mask) {
  if (group_mask != 0) {
    server_.broadcastGroups(group_mask, feedback_);
  }
}

void GatewayApplication::clearRange(uint16_t base, uint8_t count, uint8_t& group_mask) {
  for (uint8_t i = 0; i < count; ++i) {
    const uint16_t address = static_cast<uint16_t>(base + i);
    if (feedback_.set(address, false)) {
      group_mask = static_cast<uint8_t>(group_mask | (1u << FeedbackModel::groupOf(address)));
    }
  }
}

void GatewayApplication::poll() {
  uint8_t buffer[512];
  uint32_t ipv4 = 0;
  uint16_t port = 0;
  for (;;) {
    const int n = udp_.recvFrom(buffer, sizeof(buffer), &ipv4, &port);
    if (n <= 0) {
      break;
    }
    server_.handleDatagram(ipv4, port, buffer, static_cast<std::size_t>(n), clock_.millis(),
                           feedback_);
  }
  server_.expire(clock_.millis());

  for (;;) {
    std::size_t length = 0;
    MacAddress from{};
    int8_t rssi = 0;
    if (!radio_.receive(buffer, kFrameSize, &length, &from, &rssi)) {
      break;
    }
    DecodedFrame frame;
    if (!decodeFrame(buffer, length, frame)) {
      continue;
    }
    const ApplyResult result = registry_.apply(frame, rssi, clock_.millis(), feedback_);
    publish(result.changed_groups);
  }

  Z21Outbound outbound;
  while (server_.popOutbound(outbound)) {
    udp_.sendTo(outbound.ipv4, outbound.port, outbound.data, outbound.length);
  }
  persist();
}

bool GatewayApplication::assignNode(const MacAddress& mac, uint16_t base_address,
                                    uint8_t channel_count, const char* name) {
  uint8_t groups = 0;
  uint8_t previous_mask = 0;
  uint8_t previous_count = 0;
  uint16_t previous_base = 0;
  const NodeRecord* existing = registry_.find(mac);
  if (existing != nullptr) {
    previous_mask = existing->last_mask;
    previous_count = existing->channel_count;
    previous_base = existing->base_address;
  }
  if (!registry_.assign(mac, base_address, channel_count, name)) {
    return false;
  }
  if (previous_count > 0) {
    clearRange(previous_base, previous_count, groups);
  }
  NodeRecord* node = registry_.findMutable(mac);
  if (node == nullptr) {
    return false;
  }
  uint8_t mask = 0;
  const uint8_t keep = previous_count < channel_count ? previous_count : channel_count;
  for (uint8_t i = 0; i < channel_count; ++i) {
    const bool occupied = i < keep && (previous_mask & (1u << i)) != 0;
    if (occupied) {
      mask = static_cast<uint8_t>(mask | (1u << i));
    }
    const uint16_t address = static_cast<uint16_t>(node->base_address + i);
    if (feedback_.set(address, occupied)) {
      groups = static_cast<uint8_t>(groups | (1u << FeedbackModel::groupOf(address)));
    }
  }
  node->last_mask = mask;
  publish(groups);
  persist();
  return true;
}

bool GatewayApplication::forgetNode(const MacAddress& mac) {
  const NodeRecord* existing = registry_.find(mac);
  if (existing == nullptr) {
    return false;
  }
  uint8_t groups = 0;
  clearRange(existing->base_address, existing->channel_count, groups);
  if (!registry_.remove(mac)) {
    return false;
  }
  publish(groups);
  persist();
  return true;
}

bool GatewayApplication::requestConfigMode(const MacAddress& node) {
  DecodedFrame frame;
  frame.type = PacketType::EnterConfig;
  frame.node_id = node;
  frame.sequence = ++config_sequence_;
  frame.wifi_channel = config_.espnow_channel;
  uint8_t bytes[kFrameSize];
  if (!encodeFrame(frame, bytes)) {
    return false;
  }
  return radio_.send(node, bytes, kFrameSize);
}

}  // namespace funkmelder
