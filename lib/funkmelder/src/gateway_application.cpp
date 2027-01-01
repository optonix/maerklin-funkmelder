#include "funkmelder/gateway_application.hpp"

#include "funkmelder/sha256.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/firmware_version.hpp"
#include "funkmelder/key_frame.hpp"
#include "funkmelder/secret_util.hpp"
#include "funkmelder/node_ota_status.hpp"
#include "funkmelder/protocol.hpp"
#include "funkmelder/status_api.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {
namespace {

constexpr char kRegistryKey[] = "registry";

bool isBroadcastMac(const MacAddress& mac) {
  return mac.bytes[0] == 0xFF && mac.bytes[1] == 0xFF && mac.bytes[2] == 0xFF &&
         mac.bytes[3] == 0xFF && mac.bytes[4] == 0xFF && mac.bytes[5] == 0xFF;
}

void logOtaPhase(EventLog* log, IClock& clock, const MacAddress& mac, NodeOtaPhase phase,
                 const char* text) {
  if (log == nullptr || text == nullptr) {
    return;
  }
  log->tick(clock.millis());
  log->add(clock.millis(), LogSource::Gateway, &mac, LogCategory::Firmware, LogLevel::Info, text);
  (void)phase;
}

}  // namespace

GatewayApplication::GatewayApplication(GatewayConfig config, IClock& clock, IRadioLink& radio,
                                       IDatagramPort& udp, IConfigStore* store)
    : config_(config), clock_(clock), radio_(radio), udp_(udp), store_(store) {
  beacons_.setChannel(config_.espnow_channel == 0 ? kDefaultWifiChannel : config_.espnow_channel,
                      0);
  learn_.start(0);
  adopt_.force(false);
}

void GatewayApplication::loadRegistry() {
  if (store_ != nullptr) {
    std::size_t length = 0;
    if (store_->loadBlob(kRegistryKey, registry_blob_, sizeof(registry_blob_), &length) &&
        registry_.deserialize(registry_blob_, length)) {
      registry_.restoreFeedback(feedback_);
    }
  }
  request_info_after_boot_ = true;
  resumeKeyRollover();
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

  MacAddress prev_active{};
  NodeOtaPhase prev_phase = NodeOtaPhase::None;
  if (firmware_.activeMac(prev_active)) {
    prev_phase = firmware_.otaPhaseOf(prev_active);
  }
  firmware_.poll(clock_.millis(), registry_);
  MacAddress active_after{};
  if (firmware_.activeMac(active_after) && log_ != nullptr) {
    const NodeOtaPhase after_phase = firmware_.otaPhaseOf(active_after);
    if (after_phase != prev_phase) {
      const NodeUpdateSlot* slot = firmware_.find(active_after);
      if (slot != nullptr) {
        char line[160];
        formatNodeOtaUiLine(registry_, *slot, clock_.millis(), line, sizeof(line));
        logOtaPhase(log_, clock_, active_after, slot->ota_phase, line);
      }
    }
  }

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
    if (frame.type == PacketType::AdoptRequest) {
      handleAdoptRequest(frame, clock_.millis());
      continue;
    }
    logFrame(frame, rssi, false, true);
    if (frame.type == PacketType::Info) {
      if (frame.sequence == 0) {
        registry_.noteSequenceRestartHint(frame.node_id);
      }
      NodeRecord* known = registry_.findMutable(frame.node_id);
      if (known != nullptr) {
        // Info overwrites the channel byte, so do not treat it as a channel report.
        registry_.noteContact(frame.node_id, rssi, clock_.millis(), 0);
        if (isBroadcastMac(from)) {
          known->link_broadcast = true;
        }
        registry_.noteInfoSeenThisBoot(frame.node_id);
        if (frame.info_text[0] != '\0' &&
            registry_.setFirmwareVersion(frame.node_id, frame.info_text)) {
          persist();
        }
        known = registry_.findMutable(frame.node_id);
        if (known != nullptr && known->fw_version[0] != '\0') {
          firmware_.noteNodeVersion(frame.node_id, known->fw_version, clock_.millis());
          char line[48];
          std::snprintf(line, sizeof(line), "Firmware %s", known->fw_version);
          logText(LogSource::Node, &frame.node_id, LogCategory::Firmware, LogLevel::Info, line);
        }
      }
      continue;
    }
    if (frame.type == PacketType::Status) {
      // Diagnostics only. Occupancy stays on the debounced mask from type 1/2.
      if ((frame.flags & kStatusFlagRawValid) != 0) {
        registry_.noteRawStatus(frame.node_id, frame.raw_mask, frame.occupy_count,
                                frame.release_count);
      }
      registry_.noteContact(frame.node_id, rssi, clock_.millis(), frame.wifi_channel);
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
        sendBeaconTo(frame.node_id, frame.sequence);
      }
      firmware_.noteNodeContact(frame.node_id, clock_.millis());
      replyToNode(frame.node_id, frame.sequence, clock_.millis());
      continue;
    }
    if (frame.type == PacketType::Occupancy || frame.type == PacketType::Heartbeat) {
      rollover_.noteNodeFlags(frame.node_id, frame.flags, clock_.millis());
      rollover_.noteNodeOnline(frame.node_id);
      NodeRecord* known = registry_.findMutable(frame.node_id);
      if (known != nullptr && isBroadcastMac(from)) {
        known->link_broadcast = true;
      }
      firmware_.noteNodeContact(frame.node_id, clock_.millis());
      replyToNode(frame.node_id, frame.sequence, clock_.millis());
      if (isBroadcastMac(from) && registry_.find(frame.node_id) == nullptr) {
        continue;
      }
    }
    const ApplyResult result = registry_.apply(frame, rssi, clock_.millis(), feedback_);
    if (result.restarted) {
      logText(LogSource::Node, &frame.node_id, LogCategory::Occupancy, LogLevel::Info,
              "Melder neu gestartet");
    }
    if (frame.type == PacketType::Occupancy && result.accepted) {
      char text[40];
      std::snprintf(text, sizeof(text), "Belegung 0x%02x", frame.occupied_mask);
      logText(LogSource::Node, &frame.node_id, LogCategory::Occupancy, LogLevel::Info, text);
    } else if (frame.type == PacketType::Heartbeat && result.accepted) {
      logText(LogSource::Node, &frame.node_id, LogCategory::Occupancy, LogLevel::Info, "Heartbeat");
    }
    publish(result.changed_groups);
    if (result.accepted && !result.duplicate) {
      const NodeRecord* node = registry_.find(frame.node_id);
      if (node != nullptr) {
        if (result.changed_groups != 0) {
          pushLiveOccupancy(*node, rssi, clock_.millis());
        }
        const std::size_t slot = nodeSlot(frame.node_id);
        if (slot < kMaxNodes && presence_state_[slot] != 1) {
          presence_state_[slot] = 1;
          pushLivePresence(frame.node_id, true, clock_.millis());
        }
      }
    }
  }

  pollLivePresence(clock_.millis());

  if (beacons_.due(clock_.millis())) {
    MacAddress broadcast{};
    std::memset(broadcast.bytes, 0xFF, 6);
    if (sendBeaconTo(broadcast, ++config_sequence_)) {
      beacons_.noteSent(clock_.millis());
    }
  }

  Z21Outbound outbound;
  while (server_.popOutbound(outbound)) {
    udp_.sendTo(outbound.ipv4, outbound.port, outbound.data, outbound.length);
  }
  persist();
  finishRolloverIfReady();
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
  const std::size_t slot = nodeSlot(mac);
  uint8_t groups = 0;
  clearRange(existing->base_address, existing->channel_count, groups);
  if (!registry_.remove(mac)) {
    return false;
  }
  if (slot < kMaxNodes) {
    presence_state_[slot] = 0;
  }
  publish(groups);
  persist();
  return true;
}

void GatewayApplication::setSharedSecret(const char* secret) {
  if (secret == nullptr) {
    config_.secret[0] = '\0';
    persistGatewayConfig();
    return;
  }
  std::snprintf(config_.secret, sizeof(config_.secret), "%s", secret);
  persistGatewayConfig();
}

void GatewayApplication::forceLearn(bool enabled) {
  if (enabled) {
    learn_.start(clock_.millis());
    return;
  }
  learn_.force(false);
}

void GatewayApplication::observeChannel(uint8_t channel, uint32_t now_ms) {
  beacons_.setChannel(channel, now_ms);
  config_.espnow_channel = beacons_.channel();
}

const char* GatewayApplication::beaconSecret() const {
  if (rollover_.active() && rollover_.previousSecret()[0] != '\0') {
    return rollover_.previousSecret();
  }
  return config_.secret;
}

void GatewayApplication::persistGatewayConfig() {
  if (store_ == nullptr) {
    return;
  }
  char text[512];
  if (writeGatewayConfig(config_, text, sizeof(text))) {
    store_->saveBlob("gateway.cfg", reinterpret_cast<const uint8_t*>(text), std::strlen(text));
  }
}

bool GatewayApplication::secretIsDefault() const {
  return secretIsLegacyDefault(config_.secret);
}

bool GatewayApplication::keyRolloverReady() const {
  return rollover_.fleetReady(registry_);
}

bool GatewayApplication::startKeyRollover(const char* new_secret) {
  if (new_secret == nullptr || new_secret[0] == '\0' || rollover_.active()) {
    return false;
  }
  if (registry_.usedCount() == 0) {
    setSharedSecret(new_secret);
    return true;
  }
  if (!rollover_.start(config_.secret, new_secret, registry_)) {
    return false;
  }
  std::snprintf(config_.previous_secret, sizeof(config_.previous_secret), "%s", config_.secret);
  std::snprintf(config_.pending_secret, sizeof(config_.pending_secret), "%s", new_secret);
  persistGatewayConfig();
  logText(LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
          "Schluesselwechsel gestartet");
  return true;
}

void GatewayApplication::resumeKeyRollover() {
  if (config_.pending_secret[0] == '\0' || registry_.usedCount() == 0) {
    return;
  }
  const char* current =
      config_.previous_secret[0] != '\0' ? config_.previous_secret : config_.secret;
  if (rollover_.start(current, config_.pending_secret, registry_)) {
    logText(LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
            "Schluesselwechsel fortgesetzt");
  }
}

void GatewayApplication::finishRolloverIfReady() {
  if (!rollover_.active()) {
    return;
  }
  if (rollover_.aborting()) {
    bool pending_revert = false;
    for (std::size_t i = 0; i < rollover_.slotCount(); ++i) {
      const KeyRolloverNodeSlot* slot = rollover_.slotAt(i);
      if (slot != nullptr && slot->state == KeyRolloverNodeState::Switched) {
        pending_revert = true;
      }
    }
    if (!pending_revert) {
      config_.pending_secret[0] = '\0';
      rollover_.cancel();
      persistGatewayConfig();
      logText(LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
              "Schluesselwechsel abgebrochen");
    }
    return;
  }
  rollover_.markFinishedIfComplete(registry_);
  char next[32];
  if (!rollover_.takeFinished(next, sizeof(next))) {
    return;
  }
  if (config_.previous_secret[0] == '\0') {
    std::snprintf(config_.previous_secret, sizeof(config_.previous_secret), "%s", config_.secret);
  }
  config_.pending_secret[0] = '\0';
  setSharedSecret(next);
  logText(LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
          "Schluesselwechsel abgeschlossen");
}

bool GatewayApplication::completeKeyRollover() {
  if (!rollover_.requestComplete()) {
    return false;
  }
  finishRolloverIfReady();
  return true;
}

bool GatewayApplication::abortKeyRollover() {
  return rollover_.requestAbort();
}

void GatewayApplication::startAdoptWindow(uint32_t now_ms) {
  adopt_.clearForce();
  adopt_.start(now_ms, kAdoptWindowMs);
}

void GatewayApplication::stopAdoptWindow() {
  adopt_.force(false);
}

void GatewayApplication::handleAdoptRequest(const DecodedFrame& frame, uint32_t now_ms) {
  if (!adopt_.enabled(now_ms) || frame.node_id.isZero()) {
    return;
  }
  if (registry_.find(frame.node_id) == nullptr) {
    rememberCandidate(frame.node_id, 0, beacons_.channel(), now_ms);
    if (!adopt(frame.node_id)) {
      return;
    }
  }
  KeyOffer offer;
  offer.gateway = self_;
  offer.node = frame.node_id;
  offer.wifi_channel = beacons_.channel();
  std::snprintf(offer.secret, sizeof(offer.secret), "%s",
                config_.secret[0] != '\0' ? config_.secret : kDefaultCommandSecret);
  uint8_t bytes[kKeyFrameSize];
  if (encodeKeyOffer(offer, bytes)) {
    radio_.send(frame.node_id, bytes, kKeyFrameSize);
    logText(LogSource::Gateway, &frame.node_id, LogCategory::Learn, LogLevel::Info,
            "Adopt-Anfrage angenommen");
  }
}

void GatewayApplication::fillBeacon(DecodedFrame& beacon, uint16_t sequence) const {
  beacon = DecodedFrame{};
  beacon.type = PacketType::Beacon;
  beacon.node_id = self_;
  beacon.wifi_channel = beacons_.channel();
  beacon.sequence = sequence;
  beacon.uptime_ms = installationId(beaconSecret());
  if (learn_.enabled(clock_.millis())) {
    beacon.flags = static_cast<uint8_t>(beacon.flags | kBeaconFlagLearnOpen);
  }
  if (adopt_.enabled(clock_.millis())) {
    beacon.flags = static_cast<uint8_t>(beacon.flags | kBeaconFlagAdoptOpen);
  }
}

uint32_t GatewayApplication::alternateBeaconId() const {
  if (rollover_.aborting() && rollover_.pendingSecret()[0] != '\0') {
    return installationId(rollover_.pendingSecret());
  }
  if (!rollover_.active() && config_.previous_secret[0] != '\0' &&
      std::strcmp(config_.previous_secret, config_.secret) != 0) {
    return installationId(config_.previous_secret);
  }
  return 0;
}

bool GatewayApplication::sendBeaconTo(const MacAddress& dest, uint16_t sequence) {
  DecodedFrame beacon;
  fillBeacon(beacon, sequence);
  uint8_t bytes[kFrameSize];
  bool sent = false;
  if (encodeFrame(beacon, bytes) && radio_.send(dest, bytes, kFrameSize)) {
    sent = true;
    logFrame(beacon, 0, true, true);
  }
  const uint32_t alt = alternateBeaconId();
  if (alt != 0 && alt != beacon.uptime_ms) {
    beacon.uptime_ms = alt;
    if (encodeFrame(beacon, bytes) && radio_.send(dest, bytes, kFrameSize)) {
      sent = true;
      logFrame(beacon, 0, true, true);
    }
  }
  return sent;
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
  if (order.command == kCommandUpdateFirmware) {
    std::snprintf(command.firmware_target, sizeof(command.firmware_target), "%s",
                  order.firmware_target[0] != '\0' ? order.firmware_target
                                                   : firmware_.targetVersion());
  }
  uint8_t bytes[kCommandFrameSize];
  if (!encodeAuthCommand(command, secret, bytes)) {
    return false;
  }
  return radio_.send(order.mac, bytes, kCommandFrameSize);
}

const char* GatewayApplication::signingSecretFor(const MacAddress& node) const {
  if (rollover_.active()) {
    const KeyRolloverNodeState st = rollover_.stateOf(node);
    if (rollover_.aborting() && st == KeyRolloverNodeState::Switched) {
      return rollover_.pendingSecret();
    }
    if (st != KeyRolloverNodeState::Switched) {
      return rollover_.previousSecret();
    }
  }
  return config_.secret;
}

bool GatewayApplication::sendKeyCommand(const MacAddress& node, uint8_t command, uint16_t sequence,
                                        uint32_t nonce) {
  KeyCommand key;
  key.target = node;
  key.sequence = sequence;
  key.command = command;
  key.nonce = nonce;
  if (command == kCommandSetKeyPending) {
    std::snprintf(key.new_secret, sizeof(key.new_secret), "%s", rollover_.pendingSecret());
  }
  uint8_t bytes[kKeyFrameSize];
  if (!encodeKeyCommand(key, signingSecretFor(node), bytes)) {
    return false;
  }
  return radio_.send(node, bytes, kKeyFrameSize);
}

bool GatewayApplication::sendOrder(const RadioOrder& order, uint16_t sequence, uint32_t nonce) {
  const char* secret = signingSecretFor(order.mac);
  const bool primary = sendOrderWithSecret(order, sequence, nonce, secret);
  if (secret[0] != '\0' && std::strcmp(secret, kDefaultCommandSecret) != 0) {
    sendOrderWithSecret(order, sequence, nonce, kDefaultCommandSecret);
  }
  if (config_.previous_secret[0] != '\0' &&
      std::strcmp(config_.previous_secret, secret) != 0) {
    sendOrderWithSecret(order, sequence, nonce, config_.previous_secret);
  }
  return primary;
}

bool GatewayApplication::replyToNode(const MacAddress& node, uint16_t sequence, uint32_t now_ms) {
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
  const NodeRecord* rec = registry_.find(node);
  if (rec != nullptr &&
      (rec->fw_version[0] == '\0' ||
       (request_info_after_boot_ && !rec->info_seen_this_boot))) {
    ack.flags = kAckFlagInfoWanted;
  }
  uint8_t bytes[kFrameSize];
  if (!encodeFrame(ack, bytes)) {
    return false;
  }
  bool sent = false;
  if (radio_.send(node, bytes, kFrameSize)) {
    sent = true;
    logFrame(ack, 0, true, true);
  }
  uint8_t key_cmd = 0;
  if (rollover_.pollSend(node, now_ms, key_cmd)) {
    sendKeyCommand(node, key_cmd, sequence, now_ms);
  }
  if (firmware_.wantsUpdate(node)) {
    RadioOrder update;
    update.used = true;
    update.mac = node;
    update.command = kCommandUpdateFirmware;
    std::snprintf(update.firmware_target, sizeof(update.firmware_target), "%s",
                  firmware_.targetVersion());
    const NodeUpdateSlot* before = firmware_.find(node);
    const uint16_t attempt_index =
        before == nullptr ? 1 : static_cast<uint16_t>(before->command_attempts + 1);
    const bool cmd_sent = sendOrder(update, sequence, now_ms);
    firmware_.noteCommandSent(node, now_ms, cmd_sent);
    if (log_ != nullptr) {
      const NodeRecord* rec = registry_.find(node);
      char label[48];
      if (rec != nullptr && rec->name[0] != '\0') {
        std::snprintf(label, sizeof(label), "%s", rec->name);
      } else {
        formatMac(node, label, sizeof(label));
      }
      char line[128];
      if (cmd_sent) {
        const NodeUpdateSlot* slot = firmware_.find(node);
        const unsigned sent_attempt =
            slot == nullptr ? static_cast<unsigned>(attempt_index)
                            : static_cast<unsigned>(slot->command_attempts);
        std::snprintf(line, sizeof(line), "Update-Befehl an %s gesendet (Versuch %u/%u)", label,
                      sent_attempt,
                      static_cast<unsigned>(FirmwareQueue::kMaxCommandDeliveries));
      } else {
        std::snprintf(line, sizeof(line), "Update-Befehl an %s fehlgeschlagen (Versuch %u/%u)",
                      label, static_cast<unsigned>(attempt_index),
                      static_cast<unsigned>(FirmwareQueue::kMaxCommandDeliveries));
      }
      const NodeOtaPhase phase =
          firmware_.find(node) == nullptr ? NodeOtaPhase::WaitContact : firmware_.otaPhaseOf(node);
      logOtaPhase(log_, clock_, node, phase, line);
    }
    if (cmd_sent) {
      sent = true;
    }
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
  imported_secret_[0] = '\0';
  if (!restoreMappingBackup(registry_, json, error, error_cap, imported_secret_,
                            sizeof(imported_secret_))) {
    return false;
  }
  for (uint16_t address = 1; address <= FeedbackModel::kInputCount; ++address) {
    feedback_.set(address, false);
  }
  registry_.restoreFeedback(feedback_);
  persist();
  return true;
}

std::size_t GatewayApplication::nodeSlot(const MacAddress& mac) const {
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry_.at(i);
    if (node != nullptr && node->used && node->mac == mac) {
      return i;
    }
  }
  return kMaxNodes;
}

void GatewayApplication::pushLiveOccupancy(const NodeRecord& node, int8_t rssi, uint32_t now_ms) {
  LiveEvent ev{};
  ev.type = LiveEventType::Occupancy;
  ev.mac = node.mac;
  ev.mask = node.last_mask;
  ev.rssi = rssi;
  ev.vcc_mv = node.vcc_mv;
  ev.ts_ms = now_ms;
  live_events_.push(ev);
}

void GatewayApplication::pushLivePresence(const MacAddress& mac, bool online, uint32_t now_ms) {
  LiveEvent ev{};
  ev.type = LiveEventType::Presence;
  ev.mac = mac;
  ev.online = online;
  ev.ts_ms = now_ms;
  live_events_.push(ev);
}

void GatewayApplication::pollLivePresence(uint32_t now_ms) {
  constexpr uint32_t kStaleMs = 120000;
  for (std::size_t i = 0; i < kMaxNodes; ++i) {
    const NodeRecord* node = registry_.at(i);
    if (node == nullptr || !node->used) {
      presence_state_[i] = 0;
      continue;
    }
    const bool stale = node->last_seen_ms == 0 ||
                       static_cast<uint32_t>(now_ms - node->last_seen_ms) > kStaleMs;
    if (stale && presence_state_[i] == 1) {
      presence_state_[i] = 2;
      rollover_.noteNodeOffline(node->mac);
      pushLivePresence(node->mac, false, now_ms);
    } else if (!stale && presence_state_[i] == 2) {
      presence_state_[i] = 1;
    }
  }
}

}  // namespace funkmelder
