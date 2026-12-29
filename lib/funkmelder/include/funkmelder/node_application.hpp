#pragma once

#include "funkmelder/channel_agent.hpp"
#include "funkmelder/key_frame.hpp"
#include "funkmelder/node_controller.hpp"
#include "funkmelder/ports.hpp"
#include "funkmelder/power_cycle.hpp"

namespace funkmelder {

// RMEM2xM contact inputs. Channel 0 is K1.
constexpr int kContactGpios[kMaxChannels] = {4, 14, 12, 13};
constexpr int kConfigGpio = 0;
constexpr uint32_t kRemoteConfigWindowMs = 300000;

enum class NodeStep { Sampling, Listening, Config, Ota };

// One cooperative step. The firmware calls poll() from loop(). Listening means
// the radio is on and the caller should wait a few milliseconds, not light-sleep.
class NodeApplication {
public:
  NodeApplication(NodeConfig config, MacAddress self, const int channel_gpios[kMaxChannels],
                  IClock& clock, IInputSampler& inputs, ISupplyMonitor& supply, IRadioLink& radio,
                  IPowerManager& power);

  NodeStep poll();
  bool configRequested() const { return config_requested_; }
  bool otaRequested() const { return ota_requested_; }
  void clearOtaRequest() { ota_requested_ = false; }
  // 0 keeps the portal up until the user saves (GPIO0 or first boot). A remote
  // command uses a limited window and then returns to normal operation.
  uint32_t configTimeoutMs() const { return remote_config_ ? kRemoteConfigWindowMs : 0; }
  // True when gateway MAC, channel, installation id or channel count should be saved.
  bool takePersist(NodeConfig& out);
  const NodeController& controller() const { return controller_; }
  const ChannelAgent& channelAgent() const { return channel_; }
  void beginPowerCycle(uint8_t stored_count);
  bool takePowerCyclePersist(uint8_t& count_out);
  void tickPowerCycle(uint32_t uptime_ms);
  void enterAdoptMode(uint32_t now_ms);
  bool adoptModeActive() const { return adopt_mode_; }
  void cancelAdoptMode();

private:
  void handleAir(const uint8_t* data, std::size_t length, uint32_t now_ms);
  bool decodeKeyCommandAny(const uint8_t* data, std::size_t length, KeyCommand& out);
  bool acceptBeaconFrame(const DecodedFrame& frame, uint32_t now_ms);
  void applyKeySwitch(uint32_t now_ms);
  void revertKeySwitch();
  void maybeAdoptFromBeacon(const DecodedFrame& frame, uint32_t now_ms);
  void sendAdoptRequest(uint32_t now_ms);
  uint8_t nodeAirFlags() const;
  void stampFrameFlags(uint8_t* frame, std::size_t length) const;

  NodeConfig config_;
  MacAddress self_{};
  int gpios_[kMaxChannels];
  IClock& clock_;
  IInputSampler& inputs_;
  ISupplyMonitor& supply_;
  IRadioLink& radio_;
  IPowerManager& power_;
  NodeController controller_;
  ChannelAgent channel_;
  bool config_requested_ = false;
  bool ota_requested_ = false;
  bool pending_ota_ = false;
  char pending_ota_target_[12]{};
  bool remote_config_ = false;
  bool channel_dirty_ = false;
  bool identity_dirty_ = false;
  bool listening_ = false;
  uint32_t listen_started_ms_ = 0;
  uint32_t listen_for_ms_ = 0;
  uint32_t last_beacon_ms_ = 0;
  bool broadcast_send_mode_ = false;
  uint8_t unicast_fail_streak_ = 0;
  bool info_pending_ = true;
  PowerCycleDetector power_cycle_{};
  bool adopt_mode_ = false;
  uint32_t adopt_until_ms_ = 0;
  uint32_t adopt_started_ms_ = 0;
  uint32_t last_adopt_request_ms_ = 0;
  uint32_t last_info_wanted_ms_ = 0;
  bool adopt_old_gw_logged_ = false;
  bool key_pending_flag_ = false;
  bool key_switched_flag_ = false;
  uint32_t key_grace_until_ms_ = 0;
  uint32_t key_pending_until_ms_ = 0;
  bool handleSendFailure(uint32_t now_ms);
  void firmwareLabel(char* out, std::size_t cap) const;
};

}  // namespace funkmelder
