#include <unity.h>

#include "funkmelder/node_application.hpp"
#include "funkmelder/protocol.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

class FakeClock : public funkmelder::IClock {
public:
  uint32_t millis() const override { return now_; }
  void advance(uint32_t ms) { now_ += ms; }
  uint32_t now_ = 0;
};

class FakeInputs : public funkmelder::IInputSampler {
public:
  void read(bool level_high[funkmelder::kMaxChannels]) override {
    std::memcpy(level_high, levels_, sizeof(levels_));
  }
  bool levels_[funkmelder::kMaxChannels] = {true, true, true, true};
};

class FakeVcc : public funkmelder::ISupplyMonitor {
public:
  uint16_t millivolts() const override { return 3300; }
};

class FakeRadio : public funkmelder::IRadioLink {
public:
  bool start(uint8_t, bool) override {
    if (start_delay_ms_ > 0) {
      clock_->advance(start_delay_ms_);
    }
    return true;
  }
  void stop() override { listening_ = false; }
  bool send(const funkmelder::MacAddress& dest, const uint8_t* data, std::size_t length) override {
    last_dest_ = dest;
    const bool broadcast = dest.bytes[0] == 0xFF && dest.bytes[1] == 0xFF &&
                           dest.bytes[2] == 0xFF && dest.bytes[3] == 0xFF &&
                           dest.bytes[4] == 0xFF && dest.bytes[5] == 0xFF;
    funkmelder::DecodedFrame type_probe;
    if (data != nullptr && funkmelder::decodeFrame(data, length, type_probe) &&
        type_probe.type == funkmelder::PacketType::Probe) {
      last_.assign(data, data + length);
      history_.push_back(last_);
      ++sends_;
      ++probe_sends_;
      return true;
    }
    if (fail_unicast_ && !broadcast) {
      return false;
    }
    if (fail_) {
      return false;
    }
    last_.assign(data, data + length);
    history_.push_back(last_);
    ++sends_;
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(data, length, frame) &&
        (frame.type == funkmelder::PacketType::Occupancy ||
         frame.type == funkmelder::PacketType::Heartbeat)) {
      funkmelder::DecodedFrame ack;
      ack.type = funkmelder::PacketType::Ack;
      ack.node_id = frame.node_id;
      ack.sequence = frame.sequence;
      ack.wifi_channel = frame.wifi_channel == 0 ? 1 : frame.wifi_channel;
      uint8_t raw[funkmelder::kFrameSize];
      if (funkmelder::encodeFrame(ack, raw)) {
        inbox_.assign(raw, raw + sizeof(raw));
      }
    }
    return true;
  }
  bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length,
               funkmelder::MacAddress* from, int8_t* rssi) override {
    if (inbox_.empty() || capacity < inbox_.size()) {
      return false;
    }
    std::memcpy(buffer, inbox_.data(), inbox_.size());
    *out_length = inbox_.size();
    if (from != nullptr) {
      *from = from_;
    }
    if (rssi != nullptr) {
      *rssi = -30;
    }
    inbox_.clear();
    return true;
  }

  std::vector<uint8_t> last_;
  std::vector<std::vector<uint8_t>> history_;
  std::vector<uint8_t> inbox_;
  funkmelder::MacAddress from_{};
  funkmelder::MacAddress last_dest_{};
  int sends_ = 0;
  int probe_sends_ = 0;
  bool fail_ = false;
  bool fail_unicast_ = false;
  bool listening_ = false;
  FakeClock* clock_ = nullptr;
  uint32_t start_delay_ms_ = 0;
};

class FakePower : public funkmelder::IPowerManager {
public:
  explicit FakePower(FakeClock& clock) : clock_(clock) {}
  void lightSleep(uint32_t duration_ms, int wakeup_gpio, bool wakeup_level_high) override {
    last_ms_ = duration_ms;
    last_gpio_ = wakeup_gpio;
    last_high_ = wakeup_level_high;
    ++sleeps_;
    clock_.advance(duration_ms);
  }
  FakeClock& clock_;
  uint32_t last_ms_ = 0;
  int last_gpio_ = -2;
  bool last_high_ = false;
  int sleeps_ = 0;
};

struct Env {
  FakeClock clock;
  FakeInputs inputs;
  FakeVcc vcc;
  FakeRadio radio;
  FakePower power;
  funkmelder::NodeApplication app;

  Env(funkmelder::NodeConfig config, funkmelder::MacAddress self)
      : power(clock),
        app(config, self, funkmelder::kContactGpios, clock, inputs, vcc, radio, power) {
    radio.clock_ = &clock;
  }

  bool pump(int max_steps, int target_sends) {
    for (int i = 0; i < max_steps && radio.sends_ < target_sends; ++i) {
      const uint32_t before = clock.millis();
      app.poll();
      if (clock.millis() == before) {
        clock.advance(5);
      }
    }
    return radio.sends_ >= target_sends;
  }
};

funkmelder::NodeConfig testConfig() {
  funkmelder::NodeConfig cfg = funkmelder::defaultNodeConfig();
  cfg.channel_count = 4;
  cfg.gateway.bytes[5] = 0x42;
  cfg.debounce_ms = 30;
  cfg.release_delay_ms = 100;
  cfg.heartbeat_ms = 200;
  cfg.sample_period_ms = 25;
  cfg.rx_window_ms = 0;
  cfg.wifi_channel = 1;
  return cfg;
}

funkmelder::MacAddress selfMac() {
  funkmelder::MacAddress mac{};
  mac.bytes[0] = 0x18;
  mac.bytes[5] = 0x01;
  return mac;
}

bool lastReport(const FakeRadio& radio, funkmelder::DecodedFrame& frame) {
  for (std::size_t i = radio.history_.size(); i > 0; --i) {
    if (funkmelder::decodeFrame(radio.history_[i - 1].data(), radio.history_[i - 1].size(), frame) &&
        (frame.type == funkmelder::PacketType::Occupancy ||
         frame.type == funkmelder::PacketType::Heartbeat)) {
      return true;
    }
  }
  return false;
}

bool historyHasStatus(const FakeRadio& radio, funkmelder::DecodedFrame& frame) {
  for (std::size_t i = radio.history_.size(); i > 0; --i) {
    if (funkmelder::decodeFrame(radio.history_[i - 1].data(), radio.history_[i - 1].size(), frame) &&
        frame.type == funkmelder::PacketType::Status) {
      return true;
    }
  }
  return false;
}

}  // namespace

void test_initial_report_then_occupy_and_release_delay() {
  Env env(testConfig(), selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  funkmelder::DecodedFrame frame;
  TEST_ASSERT_TRUE(lastReport(env.radio, frame));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Occupancy),
                          static_cast<uint8_t>(frame.type));
  TEST_ASSERT_EQUAL_UINT8(0x00, frame.occupied_mask);
  funkmelder::DecodedFrame status;
  TEST_ASSERT_TRUE(historyHasStatus(env.radio, status));
  TEST_ASSERT_EQUAL_UINT8(0x00, status.raw_mask);

  env.inputs.levels_[0] = false;
  TEST_ASSERT_TRUE(env.pump(80, 4));
  TEST_ASSERT_TRUE(lastReport(env.radio, frame));
  TEST_ASSERT_EQUAL_UINT8(0x01, frame.occupied_mask);
  TEST_ASSERT_TRUE(historyHasStatus(env.radio, status));
  TEST_ASSERT_EQUAL_UINT8(0x01, status.raw_mask);
  TEST_ASSERT_TRUE(status.occupy_count >= 1);

  env.inputs.levels_[0] = true;
  const int sends_before_glitch = env.radio.sends_;
  env.clock.advance(40);
  env.app.poll();
  env.inputs.levels_[0] = false;
  env.pump(40, sends_before_glitch);
  TEST_ASSERT_EQUAL_INT(sends_before_glitch, env.radio.sends_);

  env.inputs.levels_[0] = true;
  bool released = false;
  for (int i = 0; i < 120 && !released; ++i) {
    const uint32_t before = env.clock.millis();
    env.app.poll();
    if (env.clock.millis() == before) {
      env.clock.advance(5);
    }
    if (lastReport(env.radio, frame) && frame.type == funkmelder::PacketType::Occupancy &&
        frame.occupied_mask == 0x00 && env.radio.sends_ >= sends_before_glitch + 2) {
      released = true;
    }
  }
  TEST_ASSERT_TRUE(released);
}

void test_initial_report_supports_all_valid_channel_counts() {
  for (uint8_t channels = 1; channels <= 4; ++channels) {
    funkmelder::NodeConfig cfg = testConfig();
    cfg.channel_count = channels;
    Env env(cfg, selfMac());
    TEST_ASSERT_TRUE(cfg.configured());
    TEST_ASSERT_TRUE(env.pump(80, 1));
    funkmelder::DecodedFrame frame;
    TEST_ASSERT_TRUE(lastReport(env.radio, frame));
    TEST_ASSERT_EQUAL_UINT8(channels, frame.channel_count);
  }
}

void test_release_clears_mask_while_raw_pin_is_free() {
  Env env(testConfig(), selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  env.inputs.levels_[0] = false;
  TEST_ASSERT_TRUE(env.pump(80, 4));
  funkmelder::DecodedFrame frame;
  TEST_ASSERT_TRUE(lastReport(env.radio, frame));
  TEST_ASSERT_EQUAL_UINT8(0x01, frame.occupied_mask);

  env.inputs.levels_[0] = true;
  bool released = false;
  for (int i = 0; i < 80 && !released; ++i) {
    env.app.poll();
    env.clock.advance(10);
    if (lastReport(env.radio, frame) && frame.occupied_mask == 0x00) {
      released = true;
    }
  }
  TEST_ASSERT_TRUE(released);
  funkmelder::DecodedFrame status;
  TEST_ASSERT_TRUE(historyHasStatus(env.radio, status));
  TEST_ASSERT_EQUAL_UINT8(0x00, status.raw_mask);
  TEST_ASSERT_TRUE(status.release_count >= 1);
}

void test_heartbeat_without_change() {
  Env env(testConfig(), selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  TEST_ASSERT_TRUE(env.pump(120, 4));
  funkmelder::DecodedFrame frame;
  TEST_ASSERT_TRUE(lastReport(env.radio, frame));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Heartbeat),
                          static_cast<uint8_t>(frame.type));
  TEST_ASSERT_EQUAL_UINT16(3300, frame.vcc_mv);
}

void test_unconfigured_node_discovers_gateway_before_portal() {
  funkmelder::NodeConfig cfg = testConfig();
  cfg.gateway = funkmelder::MacAddress{};
  Env env(cfg, selfMac());
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::NodeStep::Listening),
                    static_cast<int>(env.app.poll()));
  TEST_ASSERT_FALSE(env.app.configRequested());

  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id.bytes[5] = 0x42;
  beacon.wifi_channel = 6;
  beacon.uptime_ms = 0x99;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  env.app.poll();
  funkmelder::NodeConfig stored;
  TEST_ASSERT_TRUE(env.app.takePersist(stored));
  TEST_ASSERT_EQUAL_UINT8(0x42, stored.gateway.bytes[5]);
  TEST_ASSERT_EQUAL_UINT8(6, stored.wifi_channel);
  TEST_ASSERT_EQUAL_UINT32(0x99, stored.installation_id);
  TEST_ASSERT_FALSE(env.app.configRequested());
}

void test_delayed_beacon_still_locks_after_radio_start() {
  funkmelder::NodeConfig cfg = testConfig();
  cfg.gateway = funkmelder::MacAddress{};
  Env env(cfg, selfMac());
  env.radio.start_delay_ms_ = 80;
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::NodeStep::Listening),
                    static_cast<int>(env.app.poll()));
  env.clock.advance(90);
  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id.bytes[5] = 0x42;
  beacon.wifi_channel = 6;
  beacon.uptime_ms = 0x99;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  env.app.poll();
  funkmelder::NodeConfig stored;
  TEST_ASSERT_TRUE(env.app.takePersist(stored));
  TEST_ASSERT_EQUAL_UINT8(0x42, stored.gateway.bytes[5]);
  TEST_ASSERT_EQUAL_UINT8(6, stored.wifi_channel);
  TEST_ASSERT_FALSE(env.app.configRequested());
}

void test_default_secret_accepts_update_command() {
  funkmelder::NodeConfig cfg = testConfig();
  cfg.secret[0] = '\0';
  cfg.rx_window_ms = 80;
  cfg.heartbeat_ms = 10000;
  Env env(cfg, selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  funkmelder::AuthCommand command;
  command.target = selfMac();
  command.sequence = 1;
  command.command = funkmelder::kCommandUpdateFirmware;
  command.nonce = 3;
  uint8_t raw[funkmelder::kCommandFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(command, "", raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::NodeStep::Ota), static_cast<int>(env.app.poll()));
  TEST_ASSERT_TRUE(env.app.otaRequested());
}

void test_broadcast_fallback_when_beacons_heard() {
  funkmelder::NodeConfig cfg = testConfig();
  cfg.sample_period_ms = 5;
  cfg.heartbeat_ms = 5000;
  cfg.rx_window_ms = 0;
  Env env(cfg, selfMac());
  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id = cfg.gateway;
  beacon.wifi_channel = 1;
  beacon.uptime_ms = 1;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  TEST_ASSERT_TRUE(env.pump(80, 2));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  for (int i = 0; i < 60; ++i) {
    env.app.poll();
    env.clock.advance(5);
  }
  env.inputs.levels_[0] = false;
  env.radio.fail_unicast_ = true;
  bool saw_broadcast = false;
  for (int i = 0; i < 100; ++i) {
    env.radio.inbox_.assign(raw, raw + sizeof(raw));
    env.app.poll();
    const funkmelder::MacAddress& dest = env.radio.last_dest_;
  const bool bcast = dest.bytes[0] == 0xFF;
    if (bcast && env.radio.sends_ > 2) {
      saw_broadcast = true;
      break;
    }
    env.clock.advance(10);
  }
  TEST_ASSERT_TRUE(saw_broadcast);
  TEST_ASSERT_EQUAL_UINT8(1, env.app.channelAgent().channel());
  const auto mode = env.app.channelAgent().mode();
  TEST_ASSERT_TRUE(mode == funkmelder::ChannelMode::Locked ||
                   mode == funkmelder::ChannelMode::WaitAck);
}

void test_failed_unicast_send_starts_channel_scan_probes() {
  funkmelder::NodeConfig cfg = testConfig();
  cfg.wifi_channel = 6;
  cfg.sample_period_ms = 5;
  cfg.heartbeat_ms = 5000;
  cfg.rx_window_ms = 0;
  Env env(cfg, selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  for (int i = 0; i < 50; ++i) {
    env.app.poll();
    env.clock.advance(30);
  }
  TEST_ASSERT_EQUAL_UINT8(6, env.app.channelAgent().channel());
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::ChannelMode::Locked),
                          static_cast<uint8_t>(env.app.channelAgent().mode()));

  env.inputs.levels_[0] = false;
  env.radio.fail_unicast_ = true;
  bool left_lock = false;
  for (int i = 0; i < 120; ++i) {
    env.app.poll();
    const auto mode = env.app.channelAgent().mode();
    if (mode != funkmelder::ChannelMode::Locked) {
      left_lock = true;
    }
    if (env.radio.probe_sends_ >= 1) {
      break;
    }
    env.clock.advance(5);
  }
  TEST_ASSERT_TRUE(left_lock);
  TEST_ASSERT_GREATER_OR_EQUAL(1, env.radio.probe_sends_);
  funkmelder::DecodedFrame probe;
  TEST_ASSERT_TRUE(
      funkmelder::decodeFrame(env.radio.last_.data(), env.radio.last_.size(), probe));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Probe),
                          static_cast<uint8_t>(probe.type));
}

void test_signed_command_during_listen_opens_portal() {
  funkmelder::NodeConfig cfg = testConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "anlage");
  cfg.rx_window_ms = 80;
  cfg.heartbeat_ms = 10000;
  Env env(cfg, selfMac());
  TEST_ASSERT_TRUE(env.pump(80, 2));
  funkmelder::AuthCommand command;
  command.target = selfMac();
  command.sequence = 1;
  command.command = funkmelder::kCommandEnterConfig;
  command.nonce = 9;
  uint8_t raw[funkmelder::kCommandFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(command, "anlage", raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::NodeStep::Config),
                    static_cast<int>(env.app.poll()));
  TEST_ASSERT_TRUE(env.app.configRequested());
  TEST_ASSERT_EQUAL_UINT32(funkmelder::kRemoteConfigWindowMs, env.app.configTimeoutMs());
}

bool historyHasInfoSince(const FakeRadio& radio, std::size_t from_index) {
  for (std::size_t i = from_index; i < radio.history_.size(); ++i) {
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(radio.history_[i].data(), radio.history_[i].size(), frame) &&
        frame.type == funkmelder::PacketType::Info) {
      return true;
    }
  }
  return false;
}

void test_info_wanted_ack_sends_info_on_v031() {
  funkmelder::NodeConfig cfg = testConfig();
  std::snprintf(cfg.firmware, sizeof(cfg.firmware), "v0.3.1");
  Env env(cfg, selfMac());
  TEST_ASSERT_TRUE(env.pump(120, 2));
  TEST_ASSERT_TRUE(historyHasInfoSince(env.radio, 0));

  funkmelder::DecodedFrame ack;
  ack.type = funkmelder::PacketType::Ack;
  ack.node_id = selfMac();
  ack.sequence = 50;
  ack.wifi_channel = cfg.wifi_channel;
  ack.flags = funkmelder::kAckFlagInfoWanted;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(ack, raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  env.radio.from_ = cfg.gateway;
  const std::size_t history_before = env.radio.history_.size();
  TEST_ASSERT_TRUE(env.pump(120, env.radio.sends_ + 1));
  TEST_ASSERT_TRUE(historyHasInfoSince(env.radio, history_before));
}

void test_info_wanted_ack_ignored_on_v030() {
  funkmelder::NodeConfig cfg = testConfig();
  std::snprintf(cfg.firmware, sizeof(cfg.firmware), "v0.3.0");
  Env env(cfg, selfMac());
  TEST_ASSERT_TRUE(env.pump(120, 2));
  TEST_ASSERT_TRUE(historyHasInfoSince(env.radio, 0));

  funkmelder::DecodedFrame ack;
  ack.type = funkmelder::PacketType::Ack;
  ack.node_id = selfMac();
  ack.sequence = 50;
  ack.wifi_channel = cfg.wifi_channel;
  ack.flags = funkmelder::kAckFlagInfoWanted;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(ack, raw));
  env.radio.inbox_.assign(raw, raw + sizeof(raw));
  env.radio.from_ = cfg.gateway;
  const std::size_t history_before = env.radio.history_.size();
  TEST_ASSERT_TRUE(env.pump(120, env.radio.sends_ + 1));
  TEST_ASSERT_FALSE(historyHasInfoSince(env.radio, history_before));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_initial_report_then_occupy_and_release_delay);
  RUN_TEST(test_release_clears_mask_while_raw_pin_is_free);
  RUN_TEST(test_initial_report_supports_all_valid_channel_counts);
  RUN_TEST(test_heartbeat_without_change);
  RUN_TEST(test_unconfigured_node_discovers_gateway_before_portal);
  RUN_TEST(test_delayed_beacon_still_locks_after_radio_start);
  RUN_TEST(test_default_secret_accepts_update_command);
  RUN_TEST(test_broadcast_fallback_when_beacons_heard);
  RUN_TEST(test_failed_unicast_send_starts_channel_scan_probes);
  RUN_TEST(test_signed_command_during_listen_opens_portal);
  RUN_TEST(test_info_wanted_ack_sends_info_on_v031);
  RUN_TEST(test_info_wanted_ack_ignored_on_v030);
  return UNITY_END();
}

#ifdef ARDUINO
void setup() {
  runTests();
}
void loop() {}
#else
int main() {
  return runTests();
}
#endif
