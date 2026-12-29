#pragma once

#include "funkmelder/channel_agent.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/event_log.hpp"
#include "funkmelder/feedback_model.hpp"
#include "funkmelder/live_event.hpp"
#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/key_rollover.hpp"
#include "funkmelder/ports.hpp"
#include "funkmelder/registry.hpp"
#include "funkmelder/z21_server.hpp"

namespace funkmelder {

class GatewayApplication {
public:
  GatewayApplication(GatewayConfig config, IClock& clock, IRadioLink& radio, IDatagramPort& udp,
                     IConfigStore* store = nullptr);

  void loadRegistry();
  void poll();

  NodeRegistry& registry() { return registry_; }
  const NodeRegistry& registry() const { return registry_; }
  const FeedbackModel& feedback() const { return feedback_; }
  const GatewayConfig& config() const { return config_; }
  Z21Server& server() { return server_; }

  bool assignNode(const MacAddress& mac, uint16_t base_address, uint8_t channel_count,
                  const char* name);
  bool forgetNode(const MacAddress& mac);
  bool requestConfigMode(const MacAddress& node);
  bool setNodeChannels(const MacAddress& mac, uint8_t count);
  void setIdentity(const MacAddress& self) { self_ = self; }
  void setSharedSecret(const char* secret);
  void observeChannel(uint8_t channel, uint32_t now_ms);
  void startLearnWindow(uint32_t now_ms) { learn_.start(now_ms); }
  void forceLearn(bool enabled) { learn_.force(enabled); }
  bool learnEnabled(uint32_t now_ms) const { return learn_.enabled(now_ms); }
  uint32_t learnRemainingMs(uint32_t now_ms) const { return learn_.remainingMs(now_ms); }
  void startAdoptWindow(uint32_t now_ms);
  void stopAdoptWindow();
  bool adoptWindowEnabled(uint32_t now_ms) const { return adopt_.enabled(now_ms); }
  uint32_t adoptRemainingMs(uint32_t now_ms) const { return adopt_.remainingMs(now_ms); }
  bool completeKeyRollover();
  bool abortKeyRollover();
  uint8_t radioChannel() const { return beacons_.channel(); }
  struct Candidate {
    MacAddress mac{};
    int8_t rssi = 0;
    uint8_t channel = 0;
    uint32_t seen_ms = 0;
  };
  std::size_t candidates(Candidate* out, std::size_t cap) const;
  bool adopt(const MacAddress& mac);
  bool importMapping(const char* json, char* error, std::size_t error_cap);
  const char* importedSecret() const { return imported_secret_; }
  bool startKeyRollover(const char* new_secret);
  bool keyRolloverReady() const;
  KeyRolloverSession& keyRollover() { return rollover_; }
  const KeyRolloverSession& keyRollover() const { return rollover_; }
  bool secretIsDefault() const;
  void resumeKeyRollover();
  void persistGatewayConfig();
  FirmwareQueue& firmwareQueue() { return firmware_; }
  const FirmwareQueue& firmwareQueue() const { return firmware_; }
  bool requestNodeUpdate(const MacAddress& mac);
  std::size_t requestFleetUpdate();
  bool otaAccessPointWanted() const { return firmware_.busy() || firmware_.queuedCount() > 0; }
  bool setNodeMeta(const MacAddress& mac, const char* name, const char* note) {
    if (!registry_.setMeta(mac, name, note)) {
      return false;
    }
    persist();
    return true;
  }

  EventLog* eventLog() { return log_; }
  const EventLog* eventLog() const { return log_; }
  void setEventLog(EventLog* log) { log_ = log; }

  void noteEspNowTxResult(const MacAddress& dest, bool ok, uint32_t now_ms);
  void noteRxOverflow(uint32_t overflow_total, uint32_t now_ms);
  LiveEventQueue& liveEvents() { return live_events_; }
  const LiveEventQueue& liveEvents() const { return live_events_; }

private:
  void pushLiveOccupancy(const NodeRecord& node, int8_t rssi, uint32_t now_ms);
  void pushLivePresence(const MacAddress& mac, bool online, uint32_t now_ms);
  void pollLivePresence(uint32_t now_ms);
  std::size_t nodeSlot(const MacAddress& mac) const;
  void logFrame(const DecodedFrame& frame, int8_t rssi, bool outbound, bool send_ok);
  void logText(LogSource src, const MacAddress* mac, LogCategory cat, LogLevel lvl,
               const char* message);

  EventLog* log_ = nullptr;
  uint32_t last_rx_overflow_logged_ = 0;
  void publish(uint8_t group_mask);
  void persist();
  void clearRange(uint16_t base, uint8_t count, uint8_t& group_mask);

  GatewayConfig config_;
  IClock& clock_;
  IRadioLink& radio_;
  IDatagramPort& udp_;
  IConfigStore* store_;
  NodeRegistry registry_{};
  FeedbackModel feedback_{};
  Z21Server server_{};
  uint16_t config_sequence_ = 0;
  MacAddress self_{};
  BeaconScheduler beacons_{};
  LearnGate learn_{};
  LearnGate adopt_{};
  struct RadioOrder {
    bool used = false;
    MacAddress mac{};
    uint8_t command = 0;
    uint8_t argument = 0;
    uint32_t until_ms = 0;
    char firmware_target[11]{};
  };
  RadioOrder orders_[8]{};
  Candidate candidates_[12]{};
  FirmwareQueue firmware_{};
  KeyRolloverSession rollover_{};
  char imported_secret_[32]{};
  LiveEventQueue live_events_{};
  uint8_t presence_state_[kMaxNodes]{};
  // 2 + 160 * 70 = 11202 bytes. Keep this off the Arduino loopTask stack
  // (8 KB on ESP32); GatewayApplication itself is heap-allocated.
  uint8_t registry_blob_[kRegistryStoreBytes]{};
  bool request_info_after_boot_ = true;

  bool replyToNode(const MacAddress& node, uint16_t sequence, uint32_t now_ms);
  void rememberCandidate(const MacAddress& mac, int8_t rssi, uint8_t channel, uint32_t now_ms);
  bool enqueueOrder(const MacAddress& node, uint8_t command, uint8_t argument, uint32_t now_ms);
  bool sendOrder(const RadioOrder& order, uint16_t sequence, uint32_t nonce);
  bool sendOrderWithSecret(const RadioOrder& order, uint16_t sequence, uint32_t nonce,
                           const char* secret);
  void fillBeacon(DecodedFrame& beacon, uint16_t sequence) const;
  bool sendBeaconTo(const MacAddress& dest, uint16_t sequence);
  uint32_t alternateBeaconId() const;
  const char* beaconSecret() const;
  const char* signingSecretFor(const MacAddress& node) const;
  bool sendKeyCommand(const MacAddress& node, uint8_t command, uint16_t sequence, uint32_t nonce);
  void handleAdoptRequest(const DecodedFrame& frame, uint32_t now_ms);
  void finishRolloverIfReady();
};

}  // namespace funkmelder
