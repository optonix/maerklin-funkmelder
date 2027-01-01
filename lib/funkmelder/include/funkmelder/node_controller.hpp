#pragma once

#include "funkmelder/config.hpp"
#include "funkmelder/debouncer.hpp"
#include "funkmelder/heartbeat.hpp"
#include "funkmelder/occupancy.hpp"
#include "funkmelder/protocol.hpp"

namespace funkmelder {

struct NodeDecision {
  bool enter_config = false;
  bool has_packet = false;
  uint8_t frame[kFrameSize]{};
  uint32_t rx_window_ms = 0;
  uint32_t sleep_ms = 0;
  int wakeup_channel = -1;
  bool wakeup_level_high = false;
};

// Hardware-free node policy: debounce, release delay, heartbeat, sleep hint.
class NodeController {
public:
  NodeController(NodeConfig config, MacAddress self);

  void setConfig(const NodeConfig& config);
  const NodeConfig& config() const { return config_; }
  const OccupancyState& state() const { return state_; }
  uint8_t rawOccupiedMask() const { return raw_mask_; }
  uint16_t occupyCount() const { return occupy_count_; }
  uint16_t releaseCount() const { return release_count_; }

  // `raw_high[i]` is the electrical GPIO level. true = HIGH = free.
  NodeDecision tick(uint32_t now_ms, const bool raw_high[kMaxChannels], bool magic_config,
                    uint16_t vcc_mv);

  void forceSend() { force_send_ = true; }

private:
  uint32_t nextSleepMs(uint32_t now_ms) const;
  void suggestWake(const bool raw_high[kMaxChannels], NodeDecision& decision) const;
  bool buildFrame(uint32_t now_ms, PacketType type, uint16_t vcc_mv, NodeDecision& decision);

  NodeConfig config_{};
  MacAddress self_{};
  Debouncer channels_[kMaxChannels];
  OccupancyState state_{};
  HeartbeatSchedule heartbeat_;
  uint16_t sequence_ = 0;
  uint8_t last_sent_mask_ = 0xFF;
  bool boot_marked_ = false;
  uint32_t boot_ms_ = 0;
  bool announced_ = false;
  bool force_send_ = false;
  uint8_t raw_mask_ = 0;
  uint16_t occupy_count_ = 0;
  uint16_t release_count_ = 0;
};

}  // namespace funkmelder
