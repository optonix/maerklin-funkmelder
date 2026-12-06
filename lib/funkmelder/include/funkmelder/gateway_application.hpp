#pragma once

#include "funkmelder/channel_agent.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/feedback_model.hpp"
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

private:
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
  struct RadioOrder {
    bool used = false;
    MacAddress mac{};
    uint8_t command = 0;
    uint8_t argument = 0;
    uint32_t until_ms = 0;
  };
  RadioOrder orders_[8]{};

  bool replyToNode(const MacAddress& node, uint16_t sequence, uint32_t now_ms);
  bool enqueueOrder(const MacAddress& node, uint8_t command, uint8_t argument, uint32_t now_ms);
  bool sendOrder(const RadioOrder& order, uint16_t sequence, uint32_t nonce);
  void fillBeacon(DecodedFrame& beacon, uint16_t sequence) const;
};

}  // namespace funkmelder
