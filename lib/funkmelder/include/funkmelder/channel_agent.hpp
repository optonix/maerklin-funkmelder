#pragma once

#include "funkmelder/mac.hpp"

#include <cstdint>

namespace funkmelder {

constexpr uint8_t kWifiChannelMin = 1;
constexpr uint8_t kWifiChannelMax = 13;
constexpr uint8_t kWifiChannelCount = 13;

struct ChannelPolicy {
  uint8_t ack_miss_limit = 3;
  // ESP8266 Wi-Fi bring-up plus the ESP32 gateway loop can exceed 40 ms, so
  // the node keeps the radio up long enough to hear the unicast beacon/ack.
  uint32_t ack_wait_ms = 120;
  uint32_t probe_wait_ms = 250;
  uint32_t scan_backoff_ms = 5000;
  uint32_t scan_backoff_max_ms = 300000;
};

enum class ChannelMode : uint8_t { Locked, WaitAck, ScanSend, ScanListen, ScanBackoff };

struct ChannelStep {
  ChannelMode mode = ChannelMode::Locked;
  uint8_t channel = 1;
  bool send_probe = false;
  bool persist = false;
  uint32_t wait_ms = 0;
};

// Decides when a node is locked to the gateway channel and when it should scan.
// A full scan is 13 probes. After a miss, the next scan waits longer, up to a cap.
class ChannelAgent {
public:
  ChannelAgent(uint8_t initial_channel, ChannelPolicy policy = {}, bool start_scanning = false);

  uint8_t channel() const { return channel_; }
  ChannelMode mode() const { return mode_; }
  uint8_t misses() const { return misses_; }
  uint8_t failedScans() const { return failed_scans_; }
  bool consumePersist() {
    const bool pending = persist_pending_;
    persist_pending_ = false;
    return pending;
  }

  void noteDataSent(uint16_t sequence, uint32_t now_ms);
  // ESP-NOW MAC-ACK failure or send rejection while locked — same as a missed air ack.
  void noteSendFailed(uint32_t now_ms);
  // Matching ack for the outstanding data frame. Locks `channel` (1..13).
  bool noteAck(uint16_t sequence, uint8_t channel, uint32_t now_ms);
  // Beacon or probe reply. Locks during a scan. While waiting for an ack it
  // only updates the channel when the router has moved.
  bool noteBeacon(uint8_t channel, uint32_t now_ms);
  ChannelStep poll(uint32_t now_ms);

private:
  void lock(uint8_t channel, bool from_scan);
  void beginScan();
  void advanceScan(uint32_t now_ms);
  uint8_t scanChannel() const;

  ChannelPolicy policy_{};
  uint8_t channel_ = 1;
  ChannelMode mode_ = ChannelMode::Locked;
  uint8_t misses_ = 0;
  uint16_t pending_sequence_ = 0;
  bool have_pending_ = false;
  uint32_t wait_since_ms_ = 0;
  uint8_t scan_pos_ = 0;
  uint32_t backoff_ms_ = 5000;
  bool persist_pending_ = false;
  uint8_t failed_scans_ = 0;
};

// Answers discovery only while open. Open for the first window after start,
// unless the user forces it on or off.
class LearnGate {
public:
  static constexpr uint32_t kDefaultOpenMs = 10 * 60 * 1000;
  void start(uint32_t now_ms, uint32_t open_ms = kDefaultOpenMs) {
    override_ = false;
    forced_on_ = false;
    started_ = true;
    start_ms_ = now_ms;
    open_ms_ = open_ms == 0 ? kDefaultOpenMs : open_ms;
  }
  void force(bool enabled) {
    override_ = true;
    forced_on_ = enabled;
  }
  void clearForce() { override_ = false; }
  bool forced() const { return override_; }
  bool enabled(uint32_t now_ms) const {
    if (override_) {
      return forced_on_;
    }
    if (!started_) {
      return false;
    }
    return static_cast<uint32_t>(now_ms - start_ms_) < open_ms_;
  }
  uint32_t remainingMs(uint32_t now_ms) const {
    if (override_) {
      return forced_on_ ? open_ms_ : 0;
    }
    if (!enabled(now_ms)) {
      return 0;
    }
    return open_ms_ - static_cast<uint32_t>(now_ms - start_ms_);
  }

private:
  uint32_t start_ms_ = 0;
  uint32_t open_ms_ = kDefaultOpenMs;
  bool started_ = false;
  bool override_ = false;
  bool forced_on_ = false;
};

// A node with no gateway yet accepts any beacon. A remembered installation id
// must match. Without an id, only the stored gateway MAC is accepted.
bool acceptGatewayBeacon(const MacAddress& known_gateway, uint32_t known_installation,
                         const MacAddress& seen_gateway, uint32_t seen_installation);

// Gateway side: send a beacon on a period, and immediately after the STA channel changes.
class BeaconScheduler {
public:
  explicit BeaconScheduler(uint32_t period_ms = 2000);
  void setChannel(uint8_t channel, uint32_t now_ms);
  bool due(uint32_t now_ms) const;
  void noteSent(uint32_t now_ms);
  uint8_t channel() const { return channel_; }

private:
  uint32_t period_ms_;
  uint8_t channel_ = 1;
  uint32_t last_sent_ms_ = 0;
  bool ever_sent_ = false;
  bool channel_dirty_ = true;
};

}  // namespace funkmelder
