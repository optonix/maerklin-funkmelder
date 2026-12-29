#include "funkmelder/gateway_application.hpp"

#include "funkmelder/sha256.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/protocol.hpp"
#include "funkmelder/status_api.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

constexpr char kRegistryKey[] = "registry";

}  // namespace

GatewayApplication::GatewayApplication(GatewayConfig config, IClock& clock, IRadioLink& radio,
                                       IDatagramPort& udp, IConfigStore* store)
    : config_(config), clock_(clock), radio_(radio), udp_(udp), store_(store) {
  beacons_.setChannel(config_.espnow_channel == 0 ? kDefaultWifiChannel : config_.espnow_channel,
                      0);
  learn_.start(0);
}

void GatewayApplication::loadRegistry() {
  if (store_ == nullptr) {
    return;
  }
  std::size_t length = 0;
  if (!store_->loadBlob(kRegistryKey, registry_blob_, sizeof(registry_blob_), &length)) {
    return;
  }
  if (registry_.deserialize(registry_blob_, length)) {
    registry_.restoreFeedback(feedback_);
  }
}

void GatewayApplication::logText(LogSource src, const MacAddress* mac, LogCategory cat,
                                 LogLevel lvl, const char* message) {
  if (log_ == nullptr) {
    return;
  }
  log_->tick(clock_.millis());
  log_->add(clock_.millis(), src, mac, cat, lvl, message);
}

void GatewayApplication::logFrame(const DecodedFrame& frame, int8_t rssi, bool outbound,
                                  bool send_ok) {
  char text[64];
  uint8_t log_channel = frame.wifi_channel;
  if (frame.type == PacketType::Info) {
    // Info firmware text overwrites byte 15; use the live ESP-NOW channel instead.
    log_channel = beacons_.channel();
  }
  std::snprintf(text, sizeof(text), "%s %s ch=%u seq=%u rssi=%d%s",
                outbound ? "TX" : "RX", packetTypeName(frame.type), log_channel, frame.sequence,
                static_cast<int>(rssi), outbound ? (send_ok ? " ok" : " fail") : "");
  logText(outbound ? LogSource::Gateway : LogSource::Node, &frame.node_id, LogCategory::EspNow,
          LogLevel::Debug, text);
}

void GatewayApplication::noteEspNowTxResult(const MacAddress& dest, bool ok, uint32_t now_ms) {
  if (log_ == nullptr) {
    return;
  }
  (void)now_ms;
  char text[48];
  char mac_text[20];
  formatMac(dest, mac_text, sizeof(mac_text));
  std::snprintf(text, sizeof(text), "esp_now_send %s %s", mac_text, ok ? "OK" : "FAIL");
  logText(LogSource::Gateway, nullptr, LogCategory::EspNow, ok ? LogLevel::Debug : LogLevel::Warn,
          text);
}

void GatewayApplication::noteRxOverflow(uint32_t overflow_total, uint32_t now_ms) {
  if (log_ == nullptr || overflow_total <= last_rx_overflow_logged_) {
    return;
  }
  last_rx_overflow_logged_ = overflow_total;
  char text[48];
  std::snprintf(text, sizeof(text), "ESP-NOW RX queue voll (%lu verworfen)",
                static_cast<unsigned long>(overflow_total));
  logText(LogSource::Gateway, nullptr, LogCategory::EspNow, LogLevel::Warn, text);
  (void)now_ms;
}

void GatewayApplication::persist() {
  if (store_ == nullptr || !registry_.dirty()) {
    return;
  }
  const std::size_t length = registry_.serialize(registry_blob_, sizeof(registry_blob_));
  if (length > 0 && store_->saveBlob(kRegistryKey, registry_blob_, length)) {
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
  registry_.setAutoLearn(learn_.enabled(clock_.millis()));

  for (;;) {
    std::size_t length = 0;
    MacAddress from{};
    int8_t rssi = 0;
    if (!radio_.receive(buffer, kAirCapacity, &length, &from, &rssi)) {
      break;
    }
    DecodedFrame frame;
    if (!decodeFrame(buffer, length, frame)) {
      logText(LogSource::Node, from.isZero() ? nullptr : &from, LogCategory::EspNow,
              LogLevel::Debug, "Frame entfernt");
      continue;
    }
    logFrame(frame, rssi, false, true);
    if (frame.type == PacketType::Info) {
      NodeRecord* known = registry_.findMutable(frame.node_id);
      if (known != nullptr && frame.info_text[0] != '\0') {
        const bool broadcast_mode = std::strstr(frame.info_text, "+bc") != nullptr;
        std::snprintf(known->fw_version, sizeof(known->fw_version), "%s", frame.info_text);
        firmware_.noteNodeVersion(frame.node_id, known->fw_version, clock_.millis());
        logText(LogSource::Node, &frame.node_id, LogCategory::Firmware, LogLevel::Info,
                frame.info_text);
        if (broadcast_mode) {
          logText(LogSource::Node, &frame.node_id, LogCategory::EspNow, LogLevel::Warn,
                  "Knoten sendet Broadcast-Fallback");
        }
      }
      continue;
    }
    if (frame.type == PacketType::Probe) {
      const bool known = registry_.find(frame.node_id) != nullptr;
      if (!known) {
        logText(LogSource::Node, &frame.node_id, LogCategory::Learn, LogLevel::Info, "Probe");
      }
      if (!known && learn_.enabled(clock_.millis())) {
        rememberCandidate(frame.node_id, rssi, beacons_.channel(), clock_.millis());
      }
      if (known || learn_.enabled(clock_.millis())) {
        DecodedFrame beacon;
        fillBeacon(beacon, frame.sequence);
        uint8_t bytes[kFrameSize];
        if (encodeFrame(beacon, bytes)) {
          radio_.send(frame.node_id, bytes, kFrameSize);
        }
      }
      if (firmware_.wantsUpdate(frame.node_id)) {
        RadioOrder order;
        order.used = true;
        order.mac = frame.node_id;
        order.command = kCommandUpdateFirmware;
        sendOrder(order, frame.sequence, clock_.millis());
        firmware_.noteCommandSent(frame.node_id, clock_.millis());
      }
      continue;
    }
    if (frame.type == PacketType::Occupancy || frame.type == PacketType::Heartbeat) {
      replyToNode(frame.node_id, frame.sequence, clock_.millis());
    }
    const ApplyResult result = registry_.apply(frame, rssi, clock_.millis(), feedback_);
    if (frame.type == PacketType::Occupancy && result.accepted) {
      char text[40];
      std::snprintf(text, sizeof(text), "Belegung 0x%02x", frame.occupied_mask);
      logText(LogSource::Node, &frame.node_id, LogCategory::Occupancy, LogLevel::Info, text);
    } else if (frame.type == PacketType::Heartbeat && result.accepted) {
      logText(LogSource::Node, &frame.node_id, LogCategory::Occupancy, LogLevel::Info, "Heartbeat");
    }
    publish(result.changed_groups);
  }

  if (beacons_.due(clock_.millis())) {
    DecodedFrame beacon;
    fillBeacon(beacon, ++config_sequence_);
    uint8_t bytes[kFrameSize];
    MacAddress broadcast{};
    std::memset(broadcast.bytes, 0xFF, 6);
    if (encodeFrame(beacon, bytes) && radio_.send(broadcast, bytes, kFrameSize)) {
      beacons_.noteSent(clock_.millis());
      logFrame(beacon, 0, true, true);
    }
  }

  Z21Outbound outbound;
  while (server_.popOutbound(outbound)) {
    udp_.sendTo(outbound.ipv4, outbound.port, outbound.data, outbound.length);
  }
  persist();
  firmware_.poll(clock_.millis());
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

void GatewayApplication::setSharedSecret(const char* secret) {
  if (secret == nullptr) {
    config_.secret[0] = '\0';
    return;
  }
  std::snprintf(config_.secret, sizeof(config_.secret), "%s", secret);
  if (store_ != nullptr) {
    char text[320];
    if (writeGatewayConfig(config_, text, sizeof(text))) {
      store_->saveBlob("gateway.cfg", reinterpret_cast<const uint8_t*>(text), std::strlen(text));
    }
  }
}

void GatewayApplication::observeChannel(uint8_t channel, uint32_t now_ms) {
  beacons_.setChannel(channel, now_ms);
  config_.espnow_channel = beacons_.channel();
}

void GatewayApplication::fillBeacon(DecodedFrame& beacon, uint16_t sequence) const {
  beacon = DecodedFrame{};
  beacon.type = PacketType::Beacon;
  beacon.node_id = self_;
  beacon.wifi_channel = beacons_.channel();
  beacon.sequence = sequence;
  beacon.uptime_ms = installationId(config_.secret);
}

bool GatewayApplication::enqueueOrder(const MacAddress& node, uint8_t command, uint8_t argument,
                                      uint32_t now_ms) {
  if (node.isZero()) {
    return false;
  }
  RadioOrder* slot = nullptr;
  for (RadioOrder& order : orders_) {
    if (order.used && order.mac == node) {
      slot = &order;
      break;
    }
    if (!order.used && slot == nullptr) {
      slot = &order;
    }
  }
  if (slot == nullptr) {
    slot = &orders_[0];
  }
  slot->used = true;
  slot->mac = node;
  slot->command = command;
  slot->argument = argument;
  slot->until_ms = now_ms + 180000u;
  return true;
}

bool GatewayApplication::sendOrderWithSecret(const RadioOrder& order, uint16_t sequence,
                                             uint32_t nonce, const char* secret) {
  AuthCommand command;
  command.target = order.mac;
  command.sequence = sequence;
  command.command = order.command;
  command.argument = order.argument;
  command.nonce = nonce;
  uint8_t bytes[kCommandFrameSize];
  if (!encodeAuthCommand(command, secret, bytes)) {
    return false;
  }
  return radio_.send(order.mac, bytes, kCommandFrameSize);
}

bool GatewayApplication::sendOrder(const RadioOrder& order, uint16_t sequence, uint32_t nonce) {
  const bool primary = sendOrderWithSecret(order, sequence, nonce, config_.secret);
  if (config_.secret[0] != '\0' && std::strcmp(config_.secret, kDefaultCommandSecret) != 0) {
    sendOrderWithSecret(order, sequence, nonce, kDefaultCommandSecret);
  }
  return primary;
}

bool GatewayApplication::replyToNode(const MacAddress& node, uint16_t sequence, uint32_t now_ms) {
  if (firmware_.wantsUpdate(node)) {
    RadioOrder update;
    update.used = true;
    update.mac = node;
    update.command = kCommandUpdateFirmware;
    if (sendOrder(update, sequence, now_ms)) {
      firmware_.noteCommandSent(node, now_ms);
      return true;
    }
  }
  for (RadioOrder& order : orders_) {
    if (!order.used || !(order.mac == node)) {
      continue;
    }
    if (now_ms >= order.until_ms) {
      order.used = false;
      break;
    }
    if (sendOrder(order, sequence, now_ms)) {
      order.used = false;
      return true;
    }
  }
  DecodedFrame ack;
  ack.type = PacketType::Ack;
  ack.node_id = node;
  ack.sequence = sequence;
  ack.wifi_channel = beacons_.channel();
  uint8_t bytes[kFrameSize];
  if (!encodeFrame(ack, bytes)) {
    return false;
  }
  const bool sent = radio_.send(node, bytes, kFrameSize);
  if (sent) {
    logFrame(ack, 0, true, true);
  }
  return sent;
}

bool GatewayApplication::requestNodeUpdate(const MacAddress& mac) {
  return firmware_.enqueue(mac, clock_.millis());
}

std::size_t GatewayApplication::requestFleetUpdate() {
  return firmware_.enqueueOutdated(registry_, clock_.millis());
}

bool GatewayApplication::requestConfigMode(const MacAddress& node) {
  const uint32_t now = clock_.millis();
  if (!enqueueOrder(node, kCommandEnterConfig, 0, now)) {
    return false;
  }
  for (const RadioOrder& order : orders_) {
    if (order.used && order.mac == node) {
      sendOrder(order, ++config_sequence_, now);
      return true;
    }
  }
  return false;
}

bool GatewayApplication::setNodeChannels(const MacAddress& mac, uint8_t count) {
  if (!validInputCount(count)) {
    return false;
  }
  const NodeRecord* existing = registry_.find(mac);
  if (existing == nullptr) {
    return false;
  }
  const uint8_t old_mask = existing->last_mask;
  const NodeRegistry::ResizeOutcome moved = registry_.resize(mac, count);
  if (moved.result == NodeRegistry::Resize::Rejected) {
    return false;
  }
  uint8_t groups = 0;
  clearRange(moved.old_base, moved.old_count, groups);
  NodeRecord* node = registry_.findMutable(mac);
  if (node == nullptr) {
    return false;
  }
  const uint8_t keep = static_cast<uint8_t>((1u << node->channel_count) - 1u);
  node->last_mask = static_cast<uint8_t>(old_mask & keep);
  for (uint8_t i = 0; i < node->channel_count; ++i) {
    const uint16_t address = static_cast<uint16_t>(node->base_address + i);
    if (feedback_.set(address, (node->last_mask & (1u << i)) != 0)) {
      groups = static_cast<uint8_t>(groups | (1u << FeedbackModel::groupOf(address)));
    }
  }
  publish(groups);
  persist();
  const uint32_t now = clock_.millis();
  if (!enqueueOrder(mac, kCommandSetChannels, count, now)) {
    return false;
  }
  for (const RadioOrder& order : orders_) {
    if (order.used && order.mac == mac) {
      sendOrder(order, ++config_sequence_, now);
      break;
    }
  }
  return true;
}

void GatewayApplication::rememberCandidate(const MacAddress& mac, int8_t rssi, uint8_t channel,
                                           uint32_t now_ms) {
  if (mac.isZero() || registry_.find(mac) != nullptr) {
    return;
  }
  Candidate* slot = nullptr;
  for (Candidate& item : candidates_) {
    if (item.seen_ms != 0 && item.mac == mac) {
      slot = &item;
      break;
    }
    if (item.seen_ms == 0 && slot == nullptr) {
      slot = &item;
    }
  }
  if (slot == nullptr) {
    slot = &candidates_[0];
  }
  slot->mac = mac;
  slot->rssi = rssi;
  slot->channel = channel;
  slot->seen_ms = now_ms == 0 ? 1 : now_ms;
}

std::size_t GatewayApplication::candidates(Candidate* out, std::size_t cap) const {
  std::size_t n = 0;
  if (out == nullptr) {
    return 0;
  }
  for (const Candidate& item : candidates_) {
    if (item.seen_ms == 0 || n >= cap) {
      continue;
    }
    out[n++] = item;
  }
  return n;
}

bool GatewayApplication::adopt(const MacAddress& mac) {
  const Candidate* found = nullptr;
  for (const Candidate& item : candidates_) {
    if (item.seen_ms != 0 && item.mac == mac) {
      found = &item;
      break;
    }
  }
  if (found == nullptr || registry_.find(mac) != nullptr) {
    return false;
  }
  const Candidate adopted = *found;
  const uint16_t base = registry_.findFreeBase(1);
  if (base == 0 || !assignNode(mac, base, 1, nullptr)) {
    return false;
  }
  NodeRecord* node = registry_.findMutable(mac);
  if (node != nullptr) {
    const uint32_t seen = adopted.seen_ms == 0 ? clock_.millis() : adopted.seen_ms;
    node->learned_ms = clock_.millis() == 0 ? 1 : clock_.millis();
    node->last_seen_ms = seen;
    node->last_rssi = adopted.rssi;
    node->last_wifi_channel = adopted.channel;
  }
  for (Candidate& item : candidates_) {
    if (item.mac == mac) {
      item = Candidate{};
    }
  }
  persist();
  logText(LogSource::Gateway, &mac, LogCategory::Learn, LogLevel::Info, "Knoten übernommen");
  return true;
}

bool GatewayApplication::importMapping(const char* json, char* error, std::size_t error_cap) {
  if (!restoreMappingBackup(registry_, json, error, error_cap)) {
    return false;
  }
  for (uint16_t address = 1; address <= FeedbackModel::kInputCount; ++address) {
    feedback_.set(address, false);
  }
  registry_.restoreFeedback(feedback_);
  persist();
  return true;
}

}  // namespace funkmelder
