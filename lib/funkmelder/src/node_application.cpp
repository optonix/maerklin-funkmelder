#include "funkmelder/node_application.hpp"

#include "funkmelder/crc16.hpp"
#include "funkmelder/firmware_version.hpp"
#include "funkmelder/key_frame.hpp"
#include "funkmelder/node_air_log.hpp"
#include "funkmelder/sha256.hpp"

#include <cstdio>
#include <cstring>


namespace funkmelder {
namespace {

MacAddress broadcastAddress() {
  MacAddress mac{};
  std::memset(mac.bytes, 0xFF, sizeof(mac.bytes));
  return mac;
}

}  // namespace

NodeApplication::NodeApplication(NodeConfig config, MacAddress self,
                                 const int channel_gpios[kMaxChannels], IClock& clock,
                                 IInputSampler& inputs, ISupplyMonitor& supply, IRadioLink& radio,
                                 IPowerManager& power)
    : config_(config),
      self_(self),
      clock_(clock),
      inputs_(inputs),
      supply_(supply),
      radio_(radio),
      power_(power),
      controller_(config, self),
      channel_(config.wifi_channel, {}, config.gateway.isZero()) {
  for (uint8_t i = 0; i < kMaxChannels; ++i) {
    gpios_[i] = channel_gpios != nullptr ? channel_gpios[i] : kContactGpios[i];
  }
#if defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) && !defined(FUNKMELDER_NODE_UNICAST)
  broadcast_send_mode_ = true;
#endif
  info_pending_ = true;
  if (config_.pending_secret[0] != '\0') {
    key_pending_flag_ = true;
    key_pending_until_ms_ = kKeyPendingTimeoutMs;
  }
  if (config_.previous_secret[0] != '\0') {
    key_switched_flag_ = true;
    key_grace_until_ms_ = 600000u;
  }
}

bool NodeApplication::takePersist(NodeConfig& out) {
  if (!identity_dirty_ && !channel_dirty_) {
    return false;
  }
  identity_dirty_ = false;
  channel_dirty_ = false;
  config_.wifi_channel = channel_.channel();
  out = config_;
  return true;
}

void NodeApplication::beginPowerCycle(uint8_t stored_count) {
  power_cycle_.setStoredCount(stored_count);
  power_cycle_.onBoot();
}

bool NodeApplication::takePowerCyclePersist(uint8_t& count_out) {
  return power_cycle_.takePersist(count_out);
}

void NodeApplication::tickPowerCycle(uint32_t uptime_ms) {
  power_cycle_.tick(uptime_ms);
  if (power_cycle_.adoptTriggered()) {
    power_cycle_.clearAdoptTrigger();
    enterAdoptMode(uptime_ms);
  }
  if (adopt_mode_ && adopt_until_ms_ != 0 && uptime_ms >= adopt_until_ms_) {
    adopt_mode_ = false;
  }
  if (key_pending_until_ms_ != 0 && uptime_ms >= key_pending_until_ms_ &&
      config_.pending_secret[0] != '\0') {
    config_.pending_secret[0] = '\0';
    key_pending_flag_ = false;
    key_pending_until_ms_ = 0;
    identity_dirty_ = true;
  }
  if (key_grace_until_ms_ != 0 && uptime_ms >= key_grace_until_ms_) {
    config_.previous_secret[0] = '\0';
    config_.previous_installation_id = 0;
    key_grace_until_ms_ = 0;
    key_switched_flag_ = false;
    identity_dirty_ = true;
  }
}

uint8_t NodeApplication::nodeAirFlags() const {
  uint8_t flags = 0;
  if (adopt_mode_) {
    flags = static_cast<uint8_t>(flags | kNodeFlagAdopt);
  }
  if (key_pending_flag_) {
    flags = static_cast<uint8_t>(flags | kNodeFlagKeyPending);
  }
  if (key_switched_flag_) {
    flags = static_cast<uint8_t>(flags | kNodeFlagKeySwitched);
  }
  return flags;
}

void NodeApplication::stampFrameFlags(uint8_t* frame, std::size_t length) const {
  if (frame == nullptr || length != kFrameSize) {
    return;
  }
  frame[13] = nodeAirFlags();
  // Report the channel the radio is actually using, not a stale stored value.
  frame[15] = channel_.channel();
  const uint16_t crc = crc16CcittFalse(frame, 22);
  frame[22] = static_cast<uint8_t>(crc);
  frame[23] = static_cast<uint8_t>(crc >> 8);
}

bool NodeApplication::decodeKeyCommandAny(const uint8_t* data, std::size_t length, KeyCommand& out) {
  if (decodeKeyCommand(data, length, config_.secret, out)) {
    return true;
  }
  if (config_.previous_secret[0] != '\0' &&
      decodeKeyCommand(data, length, config_.previous_secret, out)) {
    return true;
  }
  if (config_.pending_secret[0] != '\0' &&
      decodeKeyCommand(data, length, config_.pending_secret, out)) {
    return true;
  }
  if (config_.secret[0] == '\0' && decodeKeyCommand(data, length, kDefaultCommandSecret, out)) {
    return true;
  }
  return false;
}

void NodeApplication::enterAdoptMode(uint32_t now_ms) {
  adopt_mode_ = true;
  adopt_started_ms_ = now_ms == 0 ? 1 : now_ms;
  adopt_until_ms_ = now_ms + kAdoptWindowMs;
  adopt_old_gw_logged_ = false;
  NODE_AIR_LOG("Notfallmodus ausgeloest");
}

void NodeApplication::cancelAdoptMode() {
  adopt_mode_ = false;
  adopt_until_ms_ = 0;
}

void NodeApplication::revertKeySwitch() {
  if (config_.previous_secret[0] == '\0') {
    return;
  }
  std::snprintf(config_.secret, sizeof(config_.secret), "%s", config_.previous_secret);
  config_.installation_id = config_.previous_installation_id != 0
                                ? config_.previous_installation_id
                                : installationId(config_.secret);
  config_.previous_secret[0] = '\0';
  config_.previous_installation_id = 0;
  config_.pending_secret[0] = '\0';
  key_pending_flag_ = false;
  key_switched_flag_ = false;
  key_grace_until_ms_ = 0;
  identity_dirty_ = true;
  controller_.setConfig(config_);
}

void NodeApplication::applyKeySwitch(uint32_t now_ms) {
  if (config_.pending_secret[0] == '\0') {
    return;
  }
  std::snprintf(config_.previous_secret, sizeof(config_.previous_secret), "%s", config_.secret);
  config_.previous_installation_id = config_.installation_id;
  std::snprintf(config_.secret, sizeof(config_.secret), "%s", config_.pending_secret);
  config_.pending_secret[0] = '\0';
  config_.installation_id = installationId(config_.secret);
  key_pending_flag_ = false;
  key_switched_flag_ = true;
  key_grace_until_ms_ = now_ms + 600000u;
  identity_dirty_ = true;
  controller_.setConfig(config_);
}

bool NodeApplication::acceptBeaconFrame(const DecodedFrame& frame, uint32_t now_ms) {
  if (acceptGatewayBeacon(config_.gateway, config_.installation_id, frame.node_id,
                          frame.uptime_ms)) {
    return true;
  }
  if (config_.previous_installation_id != 0 &&
      frame.uptime_ms == config_.previous_installation_id) {
    return true;
  }
  if (config_.pending_secret[0] != '\0' &&
      frame.uptime_ms == installationId(config_.pending_secret)) {
    return true;
  }
  (void)now_ms;
  return false;
}

void NodeApplication::sendAdoptRequest(uint32_t now_ms) {
  if (last_adopt_request_ms_ != 0 &&
      static_cast<uint32_t>(now_ms - last_adopt_request_ms_) < 2000) {
    return;
  }
  last_adopt_request_ms_ = now_ms;
  DecodedFrame req;
  req.type = PacketType::AdoptRequest;
  req.node_id = self_;
  req.wifi_channel = channel_.channel();
  req.flags = kNodeFlagAdopt;
  req.sequence = 1;
  uint8_t bytes[kFrameSize];
  if (encodeFrame(req, bytes)) {
    MacAddress broadcast{};
    std::memset(broadcast.bytes, 0xFF, 6);
    radio_.send(broadcast, bytes, kFrameSize);
  }
}

void NodeApplication::maybeAdoptFromBeacon(const DecodedFrame& frame, uint32_t now_ms) {
  if (!adopt_mode_) {
    return;
  }
  const bool waited =
      adopt_started_ms_ != 0 && static_cast<uint32_t>(now_ms - adopt_started_ms_) >= 30000u;
  const bool own_fresh =
      last_beacon_ms_ != 0 && static_cast<uint32_t>(now_ms - last_beacon_ms_) < 30000u;
  if (!waited || own_fresh) {
    if (own_fresh && !adopt_old_gw_logged_) {
      adopt_old_gw_logged_ = true;
      NODE_AIR_LOG("Notfallmodus ausgeloest, altes Gateway aktiv – keine Aenderung");
    }
    return;
  }
  if ((frame.flags & kBeaconFlagAdoptOpen) == 0) {
    return;
  }
  sendAdoptRequest(now_ms);
}

void NodeApplication::handleAir(const uint8_t* data, std::size_t length, uint32_t now_ms) {
  KeyOffer offer;
  if (adopt_mode_ && decodeKeyOffer(data, length, offer) && offer.node == self_) {
    std::snprintf(config_.secret, sizeof(config_.secret), "%s", offer.secret);
    config_.gateway = offer.gateway;
    config_.installation_id = installationId(config_.secret);
    config_.wifi_channel = offer.wifi_channel;
    identity_dirty_ = true;
    controller_.setConfig(config_);
    adopt_mode_ = false;
    info_pending_ = true;
    NODE_AIR_LOG("Adopt: neuer Schluessel uebernommen");
    return;
  }
  KeyCommand key_cmd;
  if (decodeKeyCommandAny(data, length, key_cmd) && key_cmd.target == self_) {
    if (key_cmd.command == kCommandSetKeyPending && key_cmd.new_secret[0] != '\0') {
      std::snprintf(config_.pending_secret, sizeof(config_.pending_secret), "%s",
                    key_cmd.new_secret);
      key_pending_flag_ = true;
      key_pending_until_ms_ = now_ms + kKeyPendingTimeoutMs;
      identity_dirty_ = true;
      channel_.noteAck(key_cmd.sequence, channel_.channel(), now_ms);
      return;
    }
    if (key_cmd.command == kCommandConfirmKey) {
      applyKeySwitch(now_ms);
      channel_.noteAck(key_cmd.sequence, channel_.channel(), now_ms);
      return;
    }
    if (key_cmd.command == kCommandRevertKey) {
      revertKeySwitch();
      channel_.noteAck(key_cmd.sequence, channel_.channel(), now_ms);
      return;
    }
  }
  AuthCommand command{};
  if (decodeAuthCommandForNode(data, length, config_.secret, command) && command.target == self_) {
    // fall through to existing command handling
  } else if (config_.previous_secret[0] != '\0' &&
             decodeAuthCommand(data, length, config_.previous_secret, command) &&
             command.target == self_) {
    // grace: accept commands signed with previous key
  } else {
    command.command = 0;
  }
  if (command.command != 0 && command.target == self_) {
    if (command.command == kCommandEnterConfig) {
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      remote_config_ = true;
      config_requested_ = true;
      return;
    }
    if (command.command == kCommandUpdateFirmware) {
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      if (command.firmware_target[0] != '\0' &&
          firmwareVersionsMatch(config_.firmware, command.firmware_target)) {
        return;
      }
      if (info_pending_) {
        pending_ota_ = true;
        std::snprintf(pending_ota_target_, sizeof(pending_ota_target_), "%s",
                      command.firmware_target[0] != '\0' ? command.firmware_target : "");
        return;
      }
      ota_requested_ = true;
      return;
    }
    if (command.command == kCommandSetChannels && validInputCount(command.argument) &&
        command.argument != config_.channel_count) {
      config_.channel_count = command.argument;
      controller_.setConfig(config_);
      identity_dirty_ = true;
      channel_.noteAck(command.sequence, channel_.channel(), now_ms);
      return;
    }
  }
  DecodedFrame frame;
  if (!decodeFrame(data, length, frame)) {
    return;
  }
  if (frame.type == PacketType::Ack && frame.node_id == self_) {
    channel_.noteAck(frame.sequence, frame.wifi_channel, now_ms);
    if ((frame.flags & kAckFlagInfoWanted) != 0 &&
        firmwareVersionAtLeast(config_.firmware, 0, 3, 1)) {
      constexpr uint32_t kInfoWantedMinMs = 30000;
      if (last_info_wanted_ms_ == 0 ||
          static_cast<uint32_t>(now_ms - last_info_wanted_ms_) >= kInfoWantedMinMs) {
        info_pending_ = true;
        last_info_wanted_ms_ = now_ms;
      }
    }
  } else if (frame.type == PacketType::Beacon) {
    maybeAdoptFromBeacon(frame, now_ms);
    if (acceptBeaconFrame(frame, now_ms)) {
      char gw[20];
      formatMac(frame.node_id, gw, sizeof(gw));
      NODE_AIR_LOG("beacon ok ch=%u gw=%s mode=%u", frame.wifi_channel, gw,
                   static_cast<unsigned>(channel_.mode()));
      last_beacon_ms_ = now_ms;
      const bool current_id = frame.uptime_ms == config_.installation_id ||
                              config_.installation_id == 0;
      if (current_id &&
          (frame.node_id != config_.gateway || frame.uptime_ms != config_.installation_id)) {
        config_.gateway = frame.node_id;
        config_.installation_id = frame.uptime_ms;
        identity_dirty_ = true;
        controller_.setConfig(config_);
        info_pending_ = true;
      }
      channel_.noteBeacon(frame.wifi_channel, now_ms);
    } else {
      NODE_AIR_LOG("beacon reject ch=%u mode=%u", frame.wifi_channel,
                   static_cast<unsigned>(channel_.mode()));
    }
  }
}

void NodeApplication::firmwareLabel(char* out, std::size_t cap) const {
  if (out == nullptr || cap == 0) {
    return;
  }
  std::snprintf(out, cap, "%s", config_.firmware);
}

bool NodeApplication::handleSendFailure(uint32_t now_ms) {
  constexpr uint32_t kBeaconFreshMs = 8000;
  const bool beacon_fresh =
      last_beacon_ms_ != 0 && static_cast<uint32_t>(now_ms - last_beacon_ms_) < kBeaconFreshMs;
  if (beacon_fresh) {
    if (unicast_fail_streak_ < 255) {
      ++unicast_fail_streak_;
    }
    NODE_AIR_LOG("unicast fail miss=%u streak=%u bcast=%u", channel_.misses(),
                 unicast_fail_streak_, broadcast_send_mode_ ? 1u : 0u);
#if !defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) || defined(FUNKMELDER_NODE_UNICAST)
    if (!broadcast_send_mode_ && unicast_fail_streak_ >= 3) {
      broadcast_send_mode_ = true;
      NODE_AIR_LOG("air mode -> broadcast (beacons still heard)");
    }
#endif
    if (!broadcast_send_mode_) {
      controller_.forceSend();
      return true;
    }
    channel_.noteSendFailed(now_ms);
    NODE_AIR_LOG("broadcast send failed miss=%u", channel_.misses());
    controller_.forceSend();
    return false;
  }
  channel_.noteSendFailed(now_ms);
  NODE_AIR_LOG("send failed -> channel scan miss=%u", channel_.misses());
  controller_.forceSend();
  return false;
}

NodeStep NodeApplication::poll() {
  if (ota_requested_) {
    radio_.stop();
    listening_ = false;
    return NodeStep::Ota;
  }
  if (config_requested_) {
    return NodeStep::Config;
  }
  const uint32_t now = clock_.millis();
  tickPowerCycle(now);
  // Boot-counter ticks also run from firmware setup/loop so a failed FS cannot skip them.

  if (listening_) {
    uint8_t buffer[kAirCapacity];
    std::size_t length = 0;
    MacAddress from{};
    int8_t rssi = 0;
    while (radio_.receive(buffer, sizeof(buffer), &length, &from, &rssi)) {
      handleAir(buffer, length, clock_.millis());
      if (ota_requested_) {
        radio_.stop();
        listening_ = false;
        return NodeStep::Ota;
      }
      if (config_requested_) {
        radio_.stop();
        listening_ = false;
        return NodeStep::Config;
      }
    }
    if (static_cast<uint32_t>(clock_.millis() - listen_started_ms_) < listen_for_ms_) {
      return NodeStep::Listening;
    }
    // Keep the radio up across a channel scan so the next probe does not pay
    // another STA bring-up. After a lock the node still stops before sleep.
    if (channel_.mode() != ChannelMode::ScanListen && channel_.mode() != ChannelMode::ScanSend) {
      radio_.stop();
    }
    listening_ = false;
  }

  const ChannelStep step = channel_.poll(now);
  if (step.persist) {
    channel_dirty_ = true;
    config_.wifi_channel = channel_.channel();
    info_pending_ = true;
  }
  if (config_.gateway.isZero() && channel_.failedScans() >= 2 &&
      step.mode == ChannelMode::ScanBackoff) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (step.send_probe) {
#if !defined(FUNKMELDER_NODE_BROADCAST_DEFAULT) || defined(FUNKMELDER_NODE_UNICAST)
    broadcast_send_mode_ = false;
    unicast_fail_streak_ = 0;
#endif
    NODE_AIR_LOG("channel rescan probe ch=%u", step.channel);
    DecodedFrame probe;
    probe.type = PacketType::Probe;
    probe.node_id = self_;
    probe.wifi_channel = step.channel;
    probe.sequence = 1;
    uint8_t bytes[kFrameSize];
    radio_.start(step.channel, true);
    if (encodeFrame(probe, bytes)) {
      radio_.send(broadcastAddress(), bytes, kFrameSize);
    }
    listening_ = true;
    listen_started_ms_ = clock_.millis();
    listen_for_ms_ = step.wait_ms == 0 ? 250 : step.wait_ms;
    return NodeStep::Listening;
  }

  if (step.mode == ChannelMode::ScanBackoff) {
    radio_.stop();
    const uint32_t pause =
        step.wait_ms > config_.sample_period_ms ? config_.sample_period_ms : step.wait_ms;
    if (pause >= kMinSleepMs) {
      power_.lightSleep(pause, -1, false);
    }
    return NodeStep::Sampling;
  }

  if (step.mode != ChannelMode::Locked && step.mode != ChannelMode::WaitAck) {
    return NodeStep::Sampling;
  }

  bool raw_high[kMaxChannels] = {true, true, true, true};
  inputs_.read(raw_high);
  const NodeDecision decision = controller_.tick(now, raw_high, false, supply_.millivolts());
  if (decision.enter_config) {
    config_requested_ = true;
    return NodeStep::Config;
  }

  if (decision.has_packet) {
    MacAddress dest = config_.gateway;
    if (broadcast_send_mode_) {
      dest = broadcastAddress();
    }
    radio_.start(channel_.channel(), false);
    if (info_pending_) {
      char fw_label[12];
      firmwareLabel(fw_label, sizeof(fw_label));
      uint8_t info[kFrameSize];
      if (encodeInfo(self_, channel_.channel(), fw_label, info)) {
        if (!radio_.send(dest, info, kFrameSize)) {
          handleSendFailure(now);
          radio_.stop();
          power_.lightSleep(config_.sample_period_ms, -1, false);
          return NodeStep::Sampling;
        }
      }
      info_pending_ = false;
      if (pending_ota_) {
        if (pending_ota_target_[0] == '\0' ||
            !firmwareVersionsMatch(config_.firmware, pending_ota_target_)) {
          ota_requested_ = true;
        }
        pending_ota_ = false;
        pending_ota_target_[0] = '\0';
      }
    }
    uint8_t stamped[kFrameSize];
    std::memcpy(stamped, decision.frame, kFrameSize);
    stampFrameFlags(stamped, kFrameSize);
    const bool sent = radio_.send(dest, stamped, kFrameSize);
    if (!sent) {
      if (!handleSendFailure(now)) {
        radio_.stop();
        power_.lightSleep(config_.sample_period_ms, -1, false);
        return NodeStep::Sampling;
      }
      radio_.stop();
      power_.lightSleep(config_.sample_period_ms, -1, false);
      return NodeStep::Sampling;
    }
    // Extra diagnostics frame. Older gateways drop type 12 and keep the
    // occupancy/heartbeat that was already sent. Reuse that sequence so the
    // status frame does not open a sequence gap.
    DecodedFrame sent_report;
    if (decodeFrame(stamped, kFrameSize, sent_report)) {
      uint8_t status[kFrameSize];
      if (encodeStatus(self_, sent_report.sequence, config_.channel_count,
                       controller_.rawOccupiedMask(), channel_.channel(),
                       controller_.occupyCount(), controller_.releaseCount(), status)) {
        (void)radio_.send(dest, status, kFrameSize);
      }
    }
    if (!broadcast_send_mode_) {
      unicast_fail_streak_ = 0;
    }
    radio_.start(channel_.channel(), true);
    DecodedFrame sent_frame;
    if (decodeFrame(stamped, kFrameSize, sent_frame)) {
      channel_.noteDataSent(sent_frame.sequence, now);
    }
    listening_ = true;
    listen_started_ms_ = clock_.millis();
    listen_for_ms_ = decision.rx_window_ms > 120 ? decision.rx_window_ms : 120;
    return NodeStep::Listening;
  }

  if (decision.sleep_ms > 0) {
    radio_.stop();
    int gpio = -1;
    if (decision.wakeup_channel >= 0 && decision.wakeup_channel < static_cast<int>(kMaxChannels)) {
      gpio = gpios_[decision.wakeup_channel];
    }
    power_.lightSleep(decision.sleep_ms, gpio, decision.wakeup_level_high);
  }
  return NodeStep::Sampling;
}

}  // namespace funkmelder
