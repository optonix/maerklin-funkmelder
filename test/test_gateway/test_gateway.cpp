#include <unity.h>

#include "funkmelder/channel_agent.hpp"
#include "funkmelder/gateway_application.hpp"
#include "funkmelder/live_event.hpp"
#include "funkmelder/protocol.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

class FakeClock : public funkmelder::IClock {
public:
  uint32_t millis() const override { return now_; }
  uint32_t now_ = 1000;
};

class FakeRadio : public funkmelder::IRadioLink {
public:
  bool start(uint8_t, bool) override { return true; }
  void stop() override {}
  bool send(const funkmelder::MacAddress& dest, const uint8_t* data, std::size_t length) override {
    dest_ = dest;
    sent_.assign(data, data + length);
    history_.push_back(sent_);
    dests_.push_back(dest);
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
      *rssi = rssi_;
    }
    inbox_.clear();
    return true;
  }
  std::vector<uint8_t> inbox_;
  std::vector<uint8_t> sent_;
  funkmelder::MacAddress from_{};
  funkmelder::MacAddress dest_{};
  int8_t rssi_ = -55;
  std::vector<std::vector<uint8_t>> history_;
  std::vector<funkmelder::MacAddress> dests_;
};

class FakeUdp : public funkmelder::IDatagramPort {
public:
  bool sendTo(uint32_t ipv4, uint16_t port, const uint8_t* data, std::size_t length) override {
    Packet packet;
    packet.ipv4 = ipv4;
    packet.port = port;
    packet.data.assign(data, data + length);
    sent_.push_back(packet);
    return true;
  }
  int recvFrom(uint8_t* buffer, std::size_t capacity, uint32_t* ipv4, uint16_t* port) override {
    if (inbox_.empty()) {
      return 0;
    }
    const Packet packet = inbox_.front();
    inbox_.erase(inbox_.begin());
    if (packet.data.size() > capacity) {
      return 0;
    }
    std::memcpy(buffer, packet.data.data(), packet.data.size());
    *ipv4 = packet.ipv4;
    *port = packet.port;
    return static_cast<int>(packet.data.size());
  }
  struct Packet {
    uint32_t ipv4 = 0;
    uint16_t port = 0;
    std::vector<uint8_t> data;
  };
  std::vector<Packet> inbox_;
  std::vector<Packet> sent_;
};

class FakeStore : public funkmelder::IConfigStore {
public:
  bool loadBlob(const char*, uint8_t* buffer, std::size_t capacity,
                std::size_t* out_length) override {
    if (!have_ || blob_.size() > capacity) {
      return false;
    }
    std::memcpy(buffer, blob_.data(), blob_.size());
    *out_length = blob_.size();
    return true;
  }
  bool saveBlob(const char*, const uint8_t* data, std::size_t length) override {
    blob_.assign(data, data + length);
    have_ = true;
    ++saves_;
    return true;
  }
  std::vector<uint8_t> blob_;
  bool have_ = false;
  int saves_ = 0;
};

}  // namespace

void test_radio_occupancy_reaches_subscribed_client() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  FakeStore store;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "anlage");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, &store);

  const uint8_t flags[] = {0x08, 0x00, 0x50, 0x00, 0x02, 0x00, 0x00, 0x00};
  udp.inbox_.push_back({0x0A000001, 50000, std::vector<uint8_t>(flags, flags + sizeof(flags))});

  funkmelder::DecodedFrame frame;
  frame.type = funkmelder::PacketType::Occupancy;
  frame.node_id.bytes[5] = 0x77;
  frame.sequence = 1;
  frame.channel_count = 4;
  frame.occupied_mask = 0x01;
  frame.wifi_channel = 1;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(frame, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));

  app.poll();
  TEST_ASSERT_EQUAL_UINT(1, app.registry().usedCount());
  TEST_ASSERT_TRUE(app.feedback().get(1));
  TEST_ASSERT_FALSE(udp.sent_.empty());
  TEST_ASSERT_EQUAL_HEX8(0x80, udp.sent_.back().data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, udp.sent_.back().data[5]);
  TEST_ASSERT_TRUE(store.saves_ >= 1);

  funkmelder::LiveEvent live{};
  TEST_ASSERT_TRUE(app.liveEvents().pop(live));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::LiveEventType::Occupancy),
                          static_cast<uint8_t>(live.type));
  TEST_ASSERT_EQUAL_UINT8(0x01, live.mask);

  funkmelder::MacAddress node = frame.node_id;
  TEST_ASSERT_TRUE(app.requestConfigMode(node));
  funkmelder::AuthCommand command;
  bool decoded = false;
  for (const std::vector<uint8_t>& packet : radio.history_) {
    if (funkmelder::decodeAuthCommand(packet.data(), packet.size(), "anlage", command)) {
      decoded = true;
      break;
    }
  }
  TEST_ASSERT_TRUE(decoded);
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandEnterConfig, command.command);
  TEST_ASSERT_TRUE(command.target == node);
}

void test_load_registry_store_v2_after_upgrade() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  FakeStore store;
  uint8_t blob[2 + 70];
  std::memset(blob, 0, sizeof(blob));
  blob[0] = 2;
  blob[1] = 1;
  blob[2 + 5] = 0x51;
  blob[2 + 6] = 17;
  blob[2 + 8] = 2;
  std::memcpy(blob + 2 + 9, "Hof", 3);
  std::memcpy(blob + 2 + 38, "R-BUS", 5);
  store.blob_.assign(blob, blob + sizeof(blob));
  store.have_ = true;

  funkmelder::GatewayApplication app(funkmelder::defaultGatewayConfig(), clock, radio, udp,
                                     &store);
  app.loadRegistry();
  TEST_ASSERT_EQUAL_UINT(1, app.registry().usedCount());
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 0x51;
  const funkmelder::NodeRecord* node = app.registry().find(mac);
  TEST_ASSERT_NOT_NULL(node);
  TEST_ASSERT_EQUAL_STRING("Hof", node->name);
  TEST_ASSERT_EQUAL_STRING("R-BUS", node->note);
  TEST_ASSERT_EQUAL_UINT16(17, node->base_address);
  TEST_ASSERT_EQUAL_UINT8(2, node->channel_count);
  TEST_ASSERT_EQUAL_STRING("", node->fw_version);
}

void test_registry_roundtrip_uses_store() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  FakeStore store;
  funkmelder::GatewayApplication writer(funkmelder::defaultGatewayConfig(), clock, radio, udp,
                                        &store);
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 9;
  TEST_ASSERT_TRUE(writer.assignNode(mac, 17, 2, "Hof"));
  TEST_ASSERT_TRUE(store.saves_ >= 1);
  TEST_ASSERT_EQUAL_UINT(2 + funkmelder::kRegistryRecordBytes, store.blob_.size());

  funkmelder::GatewayApplication reader(funkmelder::defaultGatewayConfig(), clock, radio, udp,
                                        &store);
  reader.loadRegistry();
  TEST_ASSERT_EQUAL_UINT(1, reader.registry().usedCount());
  const funkmelder::NodeRecord* node = reader.registry().find(mac);
  TEST_ASSERT_NOT_NULL(node);
  TEST_ASSERT_EQUAL_UINT16(17, node->base_address);
  TEST_ASSERT_EQUAL_UINT8(2, node->channel_count);
  TEST_ASSERT_EQUAL_STRING("Hof", node->name);
}

void test_manual_mapping_moves_bits() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayApplication app(funkmelder::defaultGatewayConfig(), clock, radio, udp,
                                     nullptr);
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 3;
  TEST_ASSERT_TRUE(app.assignNode(mac, 1, 2, "A"));
  app.registry().findMutable(mac)->last_mask = 0x01;
  app.feedback();
  TEST_ASSERT_TRUE(app.assignNode(mac, 81, 2, "A"));
  TEST_ASSERT_FALSE(app.feedback().get(1));
  TEST_ASSERT_TRUE(app.feedback().get(81));
  TEST_ASSERT_EQUAL_UINT16(81, app.registry().find(mac)->base_address);
}

bool historyHasFirmwareUpdateCommand(const FakeRadio& radio, const funkmelder::MacAddress& node,
                                     const char* secret) {
  for (std::size_t i = 0; i < radio.history_.size(); ++i) {
    if (!(radio.dests_[i] == node)) {
      continue;
    }
    funkmelder::AuthCommand command;
    if (!funkmelder::decodeAuthCommand(radio.history_[i].data(), radio.history_[i].size(), secret,
                                     command)) {
      continue;
    }
    if (command.command == funkmelder::kCommandUpdateFirmware && command.target == node) {
      return true;
    }
  }
  return false;
}

void test_heartbeat_delivers_firmware_update_same_poll() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "anlage");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  funkmelder::MacAddress node{};
  node.bytes[5] = 0x51;
  TEST_ASSERT_TRUE(app.assignNode(node, 10, 1, "nEA51"));
  std::snprintf(app.registry().findMutable(node)->fw_version,
                sizeof(app.registry().findMutable(node)->fw_version), "dev");
  app.firmwareQueue().setImageReady(true);
  app.firmwareQueue().setTargetVersion("v0.2.8");
  TEST_ASSERT_TRUE(app.requestNodeUpdate(node));

  funkmelder::DecodedFrame heartbeat;
  heartbeat.type = funkmelder::PacketType::Heartbeat;
  heartbeat.node_id = node;
  heartbeat.wifi_channel = 6;
  heartbeat.sequence = 4;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(heartbeat, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));
  radio.from_ = node;
  radio.history_.clear();
  radio.dests_.clear();
  app.poll();
  TEST_ASSERT_TRUE(historyHasFirmwareUpdateCommand(radio, node, cfg.secret));
}

void test_ack_sets_info_wanted_without_stored_version() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayApplication app(funkmelder::defaultGatewayConfig(), clock, radio, udp, nullptr);
  funkmelder::MacAddress node{};
  node.bytes[5] = 0x51;
  TEST_ASSERT_TRUE(app.assignNode(node, 1, 1, "nEA51"));
  app.loadRegistry();

  funkmelder::DecodedFrame heartbeat;
  heartbeat.type = funkmelder::PacketType::Heartbeat;
  heartbeat.node_id = node;
  heartbeat.wifi_channel = 6;
  heartbeat.sequence = 2;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(heartbeat, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));
  radio.from_ = node;
  radio.history_.clear();
  radio.dests_.clear();
  app.poll();

  bool saw_ack = false;
  for (std::size_t i = 0; i < radio.history_.size(); ++i) {
    funkmelder::DecodedFrame decoded;
    if (!funkmelder::decodeFrame(radio.history_[i].data(), radio.history_[i].size(), decoded)) {
      continue;
    }
    if (decoded.type == funkmelder::PacketType::Ack && decoded.node_id == node) {
      TEST_ASSERT_EQUAL_UINT8(funkmelder::kAckFlagInfoWanted, decoded.flags);
      saw_ack = true;
      break;
    }
  }
  TEST_ASSERT_TRUE(saw_ack);
}

void test_probe_gets_unicast_beacon_and_adopt_keeps_candidate() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "anlage");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  funkmelder::MacAddress self{};
  self.bytes[5] = 0x11;
  app.setIdentity(self);
  app.setSharedSecret(cfg.secret);
  app.observeChannel(6, clock.now_);
  app.startLearnWindow(clock.now_);

  funkmelder::MacAddress node{};
  node.bytes[0] = 0x84;
  node.bytes[5] = 0x51;
  funkmelder::DecodedFrame probe;
  probe.type = funkmelder::PacketType::Probe;
  probe.node_id = node;
  probe.wifi_channel = 6;
  probe.sequence = 1;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(probe, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));
  radio.from_ = node;
  radio.rssi_ = -67;
  app.poll();

  bool saw_beacon = false;
  funkmelder::DecodedFrame beacon;
  for (std::size_t i = 0; i < radio.history_.size(); ++i) {
    if (!(radio.dests_[i] == node)) {
      continue;
    }
    funkmelder::DecodedFrame decoded;
    if (!funkmelder::decodeFrame(radio.history_[i].data(), radio.history_[i].size(), decoded)) {
      continue;
    }
    if (decoded.type != funkmelder::PacketType::Beacon) {
      continue;
    }
    beacon = decoded;
    TEST_ASSERT_TRUE(beacon.node_id == self);
    TEST_ASSERT_EQUAL_UINT8(6, beacon.wifi_channel);
    saw_beacon = true;
    break;
  }
  TEST_ASSERT_TRUE(saw_beacon);

  funkmelder::GatewayApplication::Candidate seen[4];
  TEST_ASSERT_EQUAL_UINT(1, app.candidates(seen, 4));
  TEST_ASSERT_EQUAL_INT8(-67, seen[0].rssi);

  TEST_ASSERT_TRUE(app.adopt(node));
  const funkmelder::NodeRecord* stored = app.registry().find(node);
  TEST_ASSERT_NOT_NULL(stored);
  TEST_ASSERT_EQUAL_INT8(-67, stored->last_rssi);
  TEST_ASSERT_EQUAL_UINT8(6, stored->last_wifi_channel);
  TEST_ASSERT_TRUE(stored->last_seen_ms != 0);
  TEST_ASSERT_TRUE(stored->learned_ms != 0);
  TEST_ASSERT_EQUAL_UINT(0, app.candidates(seen, 4));
}

void test_status_frame_stores_raw_without_changing_mask() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.observeChannel(1, clock.now_);
  app.startLearnWindow(clock.now_);

  funkmelder::MacAddress node{};
  node.bytes[5] = 0x3C;
  funkmelder::DecodedFrame occupancy;
  occupancy.type = funkmelder::PacketType::Occupancy;
  occupancy.node_id = node;
  occupancy.sequence = 1;
  occupancy.channel_count = 1;
  occupancy.occupied_mask = 0x01;
  occupancy.wifi_channel = 1;
  occupancy.vcc_mv = 3200;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(occupancy, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));
  radio.from_ = node;
  radio.rssi_ = -55;
  app.poll();

  const funkmelder::NodeRecord* stored = app.registry().find(node);
  TEST_ASSERT_NOT_NULL(stored);
  TEST_ASSERT_EQUAL_UINT8(0x01, stored->last_mask);
  TEST_ASSERT_FALSE(stored->raw_valid);

  TEST_ASSERT_TRUE(funkmelder::encodeStatus(node, 1, 1, 0x00, 1, 2, 1, raw));
  radio.inbox_.assign(raw, raw + sizeof(raw));
  radio.from_ = node;
  radio.rssi_ = -54;
  clock.now_ += 20;
  app.poll();

  stored = app.registry().find(node);
  TEST_ASSERT_NOT_NULL(stored);
  TEST_ASSERT_EQUAL_UINT8(0x01, stored->last_mask);
  TEST_ASSERT_TRUE(stored->raw_valid);
  TEST_ASSERT_EQUAL_UINT8(0x00, stored->raw_mask);
  TEST_ASSERT_EQUAL_UINT16(2, stored->occupy_count);
  TEST_ASSERT_EQUAL_UINT16(1, stored->release_count);
  TEST_ASSERT_EQUAL_INT8(-54, stored->last_rssi);
}

void test_learn_force_on_expires_and_remaining_is_finite() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.forceLearn(true);
  TEST_ASSERT_TRUE(app.learnEnabled(clock.now_));
  TEST_ASSERT_TRUE(app.learnRemainingMs(clock.now_) <= funkmelder::LearnGate::kDefaultOpenMs);
  TEST_ASSERT_TRUE(app.learnRemainingMs(clock.now_) != 0xffffffffu);
  clock.now_ += funkmelder::LearnGate::kDefaultOpenMs;
  TEST_ASSERT_FALSE(app.learnEnabled(clock.now_));
  TEST_ASSERT_EQUAL_UINT32(0, app.learnRemainingMs(clock.now_));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_radio_occupancy_reaches_subscribed_client);
  RUN_TEST(test_load_registry_store_v2_after_upgrade);
  RUN_TEST(test_registry_roundtrip_uses_store);
  RUN_TEST(test_manual_mapping_moves_bits);
  RUN_TEST(test_heartbeat_delivers_firmware_update_same_poll);
  RUN_TEST(test_ack_sets_info_wanted_without_stored_version);
  RUN_TEST(test_probe_gets_unicast_beacon_and_adopt_keeps_candidate);
  RUN_TEST(test_status_frame_stores_raw_without_changing_mask);
  RUN_TEST(test_learn_force_on_expires_and_remaining_is_finite);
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
