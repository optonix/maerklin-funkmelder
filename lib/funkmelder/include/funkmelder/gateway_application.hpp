#pragma once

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
};

}  // namespace funkmelder
