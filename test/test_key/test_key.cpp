#include <unity.h>

#include "funkmelder/boot_counter.hpp"
#include "funkmelder/config.hpp"
#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/firmware_version.hpp"
#include "funkmelder/gateway_application.hpp"
#include "funkmelder/key_frame.hpp"
#include "funkmelder/key_rollover.hpp"
#include "funkmelder/node_application.hpp"
#include "funkmelder/power_cycle.hpp"
#include "funkmelder/protocol.hpp"
#include "funkmelder/registry.hpp"
#include "funkmelder/secret_util.hpp"
#include "funkmelder/sha256.hpp"
#include "funkmelder/status_api.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

uint32_t g_rng = 1;
uint32_t seqRng() {
  g_rng = g_rng * 1664525u + 1013904223u;
  return g_rng;
}

funkmelder::MacAddress macWith(uint8_t last) {
  funkmelder::MacAddress mac{};
  mac.bytes[0] = 0x02;
  mac.bytes[5] = last;
  return mac;
}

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
        push(raw, sizeof(raw));
      }
    }
    return true;
  }
  bool receive(uint8_t* buffer, std::size_t capacity, std::size_t* out_length,
               funkmelder::MacAddress* from, int8_t* rssi) override {
    if (inbox_.empty() || capacity < inbox_.front().size()) {
      return false;
    }
    const std::vector<uint8_t>& packet = inbox_.front();
    std::memcpy(buffer, packet.data(), packet.size());
    *out_length = packet.size();
    if (from != nullptr) {
      *from = from_;
    }
    if (rssi != nullptr) {
      *rssi = -50;
    }
    inbox_.erase(inbox_.begin());
    return true;
  }
  void push(const uint8_t* data, std::size_t length) {
    inbox_.push_back(std::vector<uint8_t>(data, data + length));
  }
  std::vector<std::vector<uint8_t>> inbox_;
  std::vector<uint8_t> sent_;
  std::vector<std::vector<uint8_t>> history_;
  std::vector<funkmelder::MacAddress> dests_;
  funkmelder::MacAddress dest_{};
  funkmelder::MacAddress from_{};
};

class FakeUdp : public funkmelder::IDatagramPort {
public:
  bool sendTo(uint32_t, uint16_t, const uint8_t*, std::size_t) override { return true; }
  int recvFrom(uint8_t*, std::size_t, uint32_t*, uint16_t*) override { return 0; }
};

class FakeInputs : public funkmelder::IInputSampler {
public:
  void read(bool level_high[funkmelder::kMaxChannels]) override {
    for (uint8_t i = 0; i < funkmelder::kMaxChannels; ++i) {
      level_high[i] = true;
    }
  }
};

class FakeVcc : public funkmelder::ISupplyMonitor {
public:
  uint16_t millivolts() const override { return 3300; }
};

class FakePower : public funkmelder::IPowerManager {
public:
  void lightSleep(uint32_t, int, bool) override {}
};

void pumpNode(funkmelder::NodeApplication& node, FakeClock& clock, int steps) {
  for (int i = 0; i < steps; ++i) {
    node.poll();
    clock.now_ += 20;
  }
}

void lockNodeToGateway(funkmelder::NodeApplication& node, FakeClock& clock, FakeRadio& radio,
                       const funkmelder::NodeConfig& cfg) {
  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id = cfg.gateway;
  beacon.wifi_channel = cfg.wifi_channel == 0 ? 1 : cfg.wifi_channel;
  beacon.uptime_ms = cfg.installation_id;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  radio.push(raw, sizeof(raw));
  pumpNode(node, clock, 40);
}

uint8_t simulateBoots(const uint32_t* on_ms, std::size_t n) {
  funkmelder::PowerCycleDetector det;
  uint8_t stored = 0;
  for (std::size_t i = 0; i < n; ++i) {
    det.setStoredCount(stored);
    det.onBoot();
    det.tick(on_ms[i]);
    uint8_t next = stored;
    if (det.takePersist(next)) {
      stored = next;
    }
    if (det.adoptTriggered()) {
      return 5;
    }
  }
  return stored;
}

}  // namespace

void test_secret_generation_and_legacy_default() {
  char a[32];
  char b[32];
  g_rng = 1;
  TEST_ASSERT_TRUE(funkmelder::generatePrintableSecret(a, sizeof(a), seqRng));
  TEST_ASSERT_EQUAL_UINT(funkmelder::kGeneratedSecretLen, std::strlen(a));
  g_rng = 99;
  TEST_ASSERT_TRUE(funkmelder::generatePrintableSecret(b, sizeof(b), seqRng));
  TEST_ASSERT_TRUE(std::strcmp(a, b) != 0);
  for (std::size_t i = 0; a[i] != '\0'; ++i) {
    TEST_ASSERT_TRUE(a[i] >= 33 && a[i] <= 126);
  }
  TEST_ASSERT_TRUE(funkmelder::secretIsLegacyDefault(""));
  TEST_ASSERT_TRUE(funkmelder::secretIsLegacyDefault("funkmelder"));
  TEST_ASSERT_FALSE(funkmelder::secretIsLegacyDefault(a));
  TEST_ASSERT_FALSE(funkmelder::generatePrintableSecret(a, 8, seqRng));
}

void test_legacy_gateway_config_without_key_rollover_fields() {
  const char* text =
      "espnow_channel=6\nwifi_fallback=0\nwifi_ssid=Anlage\nwifi_psk=secret\n"
      "udp_port=21105\nhostname=funkmelder\nsecret=OwnKeyOwnKeyOwn1\n";
  funkmelder::GatewayConfig parsed;
  TEST_ASSERT_TRUE(funkmelder::parseGatewayConfig(text, parsed));
  TEST_ASSERT_EQUAL_UINT8(6, parsed.espnow_channel);
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", parsed.secret);
  TEST_ASSERT_EQUAL_STRING("", parsed.previous_secret);
  TEST_ASSERT_EQUAL_STRING("", parsed.pending_secret);
}

void test_legacy_node_config_without_key_rollover_fields() {
  const char* text =
      "name=West\nchannels=2\ngateway=AA:BB:CC:DD:EE:01\nwifi_channel=6\n"
      "secret=funkmelder\ninstall_id=12345\n";
  funkmelder::NodeConfig parsed;
  TEST_ASSERT_TRUE(funkmelder::parseNodeConfig(text, parsed));
  TEST_ASSERT_EQUAL_STRING("West", parsed.name);
  TEST_ASSERT_EQUAL_UINT8(2, parsed.channel_count);
  TEST_ASSERT_EQUAL_STRING("", parsed.pending_secret);
  TEST_ASSERT_EQUAL_STRING("", parsed.previous_secret);
  TEST_ASSERT_EQUAL_UINT32(12345, parsed.installation_id);
}

void test_secret_persists_in_gateway_and_node_config() {
  funkmelder::GatewayConfig gw = funkmelder::defaultGatewayConfig();
  std::snprintf(gw.secret, sizeof(gw.secret), "OwnKeyOwnKeyOwn1");
  std::snprintf(gw.previous_secret, sizeof(gw.previous_secret), "funkmelder");
  std::snprintf(gw.pending_secret, sizeof(gw.pending_secret), "NextKeyNextKey12");
  char text[512];
  TEST_ASSERT_TRUE(funkmelder::writeGatewayConfig(gw, text, sizeof(text)));
  funkmelder::GatewayConfig parsed;
  TEST_ASSERT_TRUE(funkmelder::parseGatewayConfig(text, parsed));
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", parsed.secret);
  TEST_ASSERT_EQUAL_STRING("funkmelder", parsed.previous_secret);
  TEST_ASSERT_EQUAL_STRING("NextKeyNextKey12", parsed.pending_secret);

  funkmelder::NodeConfig node = funkmelder::defaultNodeConfig();
  std::snprintf(node.secret, sizeof(node.secret), "OwnKeyOwnKeyOwn1");
  std::snprintf(node.pending_secret, sizeof(node.pending_secret), "NextKeyNextKey12");
  node.adopt_off_ms = 2500;
  TEST_ASSERT_TRUE(funkmelder::writeNodeConfig(node, text, sizeof(text)));
  funkmelder::NodeConfig nparsed;
  TEST_ASSERT_TRUE(funkmelder::parseNodeConfig(text, nparsed));
  TEST_ASSERT_EQUAL_STRING("NextKeyNextKey12", nparsed.pending_secret);
  TEST_ASSERT_EQUAL_UINT16(2500, nparsed.adopt_off_ms);
}

void test_backup_roundtrip_with_secret_and_v1() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "Ost"));
  char backup[1024];
  TEST_ASSERT_TRUE(funkmelder::writeMappingBackup(registry, "OwnKeyOwnKeyOwn1", backup,
                                                 sizeof(backup)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(backup, "\"version\":2"));
  TEST_ASSERT_NOT_NULL(std::strstr(backup, "OwnKeyOwnKeyOwn1"));
  funkmelder::NodeRegistry restored;
  char error[40];
  char secret[32];
  TEST_ASSERT_TRUE(funkmelder::restoreMappingBackup(restored, backup, error, sizeof(error), secret,
                                                    sizeof(secret)));
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", secret);
  TEST_ASSERT_EQUAL_STRING("Ost", restored.find(macWith(1))->name);

  const char* v1 =
      "{\"version\":1,\"nodes\":[{\"mac\":\"02:00:00:00:00:01\",\"name\":\"Ost\",\"note\":\"\","
      "\"base\":1,\"channels\":1}]}";
  secret[0] = 'x';
  TEST_ASSERT_TRUE(
      funkmelder::restoreMappingBackup(restored, v1, error, sizeof(error), secret, sizeof(secret)));
  TEST_ASSERT_EQUAL_STRING("", secret);
}

void test_key_command_roundtrip_hides_payload() {
  funkmelder::KeyCommand in;
  in.target = macWith(3);
  in.sequence = 9;
  in.command = funkmelder::kCommandSetKeyPending;
  in.nonce = 42;
  std::snprintf(in.new_secret, sizeof(in.new_secret), "NextKeyNextKey12");
  uint8_t raw[funkmelder::kKeyFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeKeyCommand(in, "funkmelder", raw));
  TEST_ASSERT_NULL(std::strstr(reinterpret_cast<char*>(raw + 35), "NextKey"));
  funkmelder::KeyCommand out;
  TEST_ASSERT_TRUE(funkmelder::decodeKeyCommand(raw, sizeof(raw), "funkmelder", out));
  TEST_ASSERT_EQUAL_STRING("NextKeyNextKey12", out.new_secret);
  TEST_ASSERT_FALSE(funkmelder::decodeKeyCommand(raw, sizeof(raw), "other-key", out));
  raw[40] ^= 0x01;
  TEST_ASSERT_FALSE(funkmelder::decodeKeyCommand(raw, sizeof(raw), "funkmelder", out));
}

void test_key_offer_roundtrip() {
  funkmelder::KeyOffer in;
  in.gateway = macWith(9);
  in.node = macWith(3);
  in.wifi_channel = 6;
  std::snprintf(in.secret, sizeof(in.secret), "OwnKeyOwnKeyOwn1");
  uint8_t raw[funkmelder::kKeyFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeKeyOffer(in, raw));
  funkmelder::KeyOffer out;
  TEST_ASSERT_TRUE(funkmelder::decodeKeyOffer(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", out.secret);
  TEST_ASSERT_EQUAL_UINT8(6, out.wifi_channel);
}

void test_rollover_requires_v030_fleet() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  funkmelder::NodeRecord* node = registry.findMutable(macWith(1));
  std::snprintf(node->fw_version, sizeof(node->fw_version), "v0.2.10");
  funkmelder::KeyRolloverSession session;
  TEST_ASSERT_FALSE(session.fleetReady(registry));
  TEST_ASSERT_FALSE(session.start("old", "newsecretnewsecr", registry));
  std::snprintf(node->fw_version, sizeof(node->fw_version), "v0.3.0");
  TEST_ASSERT_TRUE(session.fleetReady(registry));
  TEST_ASSERT_TRUE(session.start("old", "newsecretnewsecr", registry));
}

void test_rollover_two_phase_and_lost_confirm() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  funkmelder::NodeRecord* node = registry.findMutable(macWith(1));
  std::snprintf(node->fw_version, sizeof(node->fw_version), "v0.3.0");
  funkmelder::KeyRolloverSession session;
  TEST_ASSERT_TRUE(session.start("old-key", "new-key-new-key", registry));
  uint8_t cmd = 0;
  TEST_ASSERT_TRUE(session.pollSend(macWith(1), 1000, cmd));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandSetKeyPending, cmd);
  TEST_ASSERT_FALSE(session.pollSend(macWith(1), 2000, cmd));
  session.noteNodeFlags(macWith(1), funkmelder::kNodeFlagKeyPending, 2500);
  TEST_ASSERT_TRUE(session.pollSend(macWith(1), 6000, cmd));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandConfirmKey, cmd);
  TEST_ASSERT_FALSE(session.allSwitched(registry));
  TEST_ASSERT_TRUE(session.pollSend(macWith(1), 10000, cmd));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandConfirmKey, cmd);
  session.noteNodeFlags(macWith(1), funkmelder::kNodeFlagKeySwitched, 11000);
  TEST_ASSERT_TRUE(session.allSwitched(registry));
}

void test_rollover_offline_node_no_lockout() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 2, 1, "B"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version, 12, "v0.3.0");
  std::snprintf(registry.findMutable(macWith(2))->fw_version, 12, "v0.3.0");
  funkmelder::KeyRolloverSession session;
  TEST_ASSERT_TRUE(session.start("old-key", "new-key-new-key", registry));
  session.noteNodeFlags(macWith(1), funkmelder::kNodeFlagKeySwitched, 1);
  session.noteNodeOffline(macWith(2));
  TEST_ASSERT_FALSE(session.allSwitched(registry));
  TEST_ASSERT_EQUAL_STRING("old-key", session.previousSecret());
  session.noteNodeOnline(macWith(2));
  uint8_t cmd = 0;
  TEST_ASSERT_TRUE(session.pollSend(macWith(2), 5000, cmd));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandSetKeyPending, cmd);
}

void test_power_cycle_valid_and_invalid() {
  const uint32_t good[] = {2000, 2000, 2000, 2000, 2000};
  TEST_ASSERT_EQUAL_UINT8(5, simulateBoots(good, 5));

  const uint32_t too_short[] = {400, 400, 400, 400, 400};
  TEST_ASSERT_EQUAL_UINT8(0, simulateBoots(too_short, 5));

  funkmelder::PowerCycleDetector det;
  det.setStoredCount(3);
  det.onBoot();
  det.tick(1500);
  uint8_t stored = 0;
  TEST_ASSERT_TRUE(det.takePersist(stored));
  TEST_ASSERT_EQUAL_UINT8(4, stored);
  det.tick(4500);
  TEST_ASSERT_TRUE(det.takePersist(stored));
  TEST_ASSERT_EQUAL_UINT8(0, stored);
  TEST_ASSERT_FALSE(det.adoptTriggered());

  const uint32_t mixed[] = {2000, 2000, 8000, 2000, 2000};
  TEST_ASSERT_TRUE(simulateBoots(mixed, 5) < 5);

  const uint32_t shorts[] = {200, 200, 200, 200, 200, 200, 200, 200};
  TEST_ASSERT_EQUAL_UINT8(0, simulateBoots(shorts, 8));
}

void test_adopt_only_when_old_gateway_absent() {
  FakeClock clock;
  FakeRadio radio;
  FakeInputs inputs;
  FakeVcc vcc;
  FakePower power;
  funkmelder::NodeConfig cfg = funkmelder::defaultNodeConfig();
  cfg.gateway = macWith(9);
  cfg.wifi_channel = 1;
  std::snprintf(cfg.secret, sizeof(cfg.secret), "old-secret");
  cfg.installation_id = funkmelder::installationId(cfg.secret);
  cfg.channel_count = 1;
  funkmelder::NodeApplication node(cfg, macWith(1), nullptr, clock, inputs, vcc, radio, power);
  node.beginPowerCycle(4);
  clock.now_ = 1500;
  node.tickPowerCycle(clock.now_);
  TEST_ASSERT_TRUE(node.adoptModeActive());

  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id = macWith(9);
  beacon.wifi_channel = 1;
  beacon.uptime_ms = cfg.installation_id;
  beacon.flags = funkmelder::kBeaconFlagAdoptOpen;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));

  radio.push(raw, sizeof(raw));
  for (int i = 0; i < 8; ++i) {
    node.poll();
  }
  bool saw_adopt = false;
  for (const auto& packet : radio.history_) {
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(packet.data(), packet.size(), frame) &&
        frame.type == funkmelder::PacketType::AdoptRequest) {
      saw_adopt = true;
    }
  }
  TEST_ASSERT_FALSE(saw_adopt);

  radio.history_.clear();
  clock.now_ = 40000;
  beacon.node_id = macWith(8);
  beacon.uptime_ms = funkmelder::installationId("new-secret");
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  radio.push(raw, sizeof(raw));
  for (int i = 0; i < 12; ++i) {
    node.poll();
    clock.now_ += 20;
  }
  saw_adopt = false;
  for (const auto& packet : radio.history_) {
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(packet.data(), packet.size(), frame) &&
        frame.type == funkmelder::PacketType::AdoptRequest) {
      saw_adopt = true;
    }
  }
  TEST_ASSERT_TRUE(saw_adopt);
}

void test_mixed_version_frames_and_ota_command() {
  TEST_ASSERT_FALSE(funkmelder::firmwareVersionAtLeast("v0.2.10", 0, 3, 0));
  TEST_ASSERT_TRUE(funkmelder::firmwareVersionAtLeast("v0.3.0", 0, 3, 0));
  TEST_ASSERT_TRUE(funkmelder::firmwareVersionAtLeast("dev", 0, 3, 0));

  funkmelder::DecodedFrame adopt;
  adopt.type = funkmelder::PacketType::AdoptRequest;
  adopt.node_id = macWith(1);
  uint8_t raw24[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(adopt, raw24));
  funkmelder::DecodedFrame decoded;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw24, sizeof(raw24), decoded));

  funkmelder::AuthCommand ota;
  ota.target = macWith(1);
  ota.command = funkmelder::kCommandUpdateFirmware;
  ota.sequence = 3;
  ota.nonce = 7;
  std::snprintf(ota.firmware_target, sizeof(ota.firmware_target), "v0.3.0");
  uint8_t cmd[funkmelder::kCommandFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(ota, "funkmelder", cmd));
  funkmelder::AuthCommand back;
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommand(cmd, sizeof(cmd), "funkmelder", back));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandUpdateFirmware, back.command);

  funkmelder::DecodedFrame legacy;
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(cmd, funkmelder::kKeyFrameSize, legacy));
}

void test_gateway_adopt_uses_imported_mapping() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "OwnKeyOwnKeyOwn1");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.setIdentity(macWith(9));
  app.startAdoptWindow(clock.now_);
  const char* backup =
      "{\"version\":2,\"secret\":\"OwnKeyOwnKeyOwn1\",\"nodes\":[{\"mac\":\"02:00:00:00:00:01\","
      "\"name\":\"Ost\",\"note\":\"Gleis 3\",\"base\":12,\"channels\":1}]}";
  char error[40];
  TEST_ASSERT_TRUE(app.importMapping(backup, error, sizeof(error)));
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", app.importedSecret());
  TEST_ASSERT_EQUAL_UINT16(12, app.registry().find(macWith(1))->base_address);

  funkmelder::DecodedFrame req;
  req.type = funkmelder::PacketType::AdoptRequest;
  req.node_id = macWith(1);
  req.flags = funkmelder::kNodeFlagAdopt;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(req, raw));
  radio.push(raw, sizeof(raw));
  app.poll();
  TEST_ASSERT_EQUAL_UINT16(12, app.registry().find(macWith(1))->base_address);
  TEST_ASSERT_EQUAL_STRING("Ost", app.registry().find(macWith(1))->name);
  bool offered = false;
  for (const auto& packet : radio.history_) {
    funkmelder::KeyOffer offer;
    if (funkmelder::decodeKeyOffer(packet.data(), packet.size(), offer)) {
      offered = true;
      TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", offer.secret);
    }
  }
  TEST_ASSERT_TRUE(offered);
}

void test_gateway_beacon_keeps_old_id_during_rollover() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "old-secret");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.setIdentity(macWith(9));
  TEST_ASSERT_TRUE(app.registry().assign(macWith(1), 1, 1, "A"));
  std::snprintf(app.registry().findMutable(macWith(1))->fw_version, 12, "v0.3.0");
  TEST_ASSERT_TRUE(app.startKeyRollover("new-secret-0001"));
  clock.now_ = 5000;
  app.poll();
  bool saw_old = false;
  for (const auto& packet : radio.history_) {
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(packet.data(), packet.size(), frame) &&
        frame.type == funkmelder::PacketType::Beacon) {
      TEST_ASSERT_EQUAL_UINT32(funkmelder::installationId("old-secret"), frame.uptime_ms);
      saw_old = true;
    }
  }
  TEST_ASSERT_TRUE(saw_old);
}

void test_boot_counter_crc_and_image_header() {
  uint8_t raw[funkmelder::kBootCounterBytes];
  TEST_ASSERT_TRUE(funkmelder::encodeBootCounter(4, raw));
  uint8_t count = 0;
  TEST_ASSERT_TRUE(funkmelder::decodeBootCounter(raw, sizeof(raw), count));
  TEST_ASSERT_EQUAL_UINT8(4, count);
  raw[2] ^= 0x01;
  TEST_ASSERT_FALSE(funkmelder::decodeBootCounter(raw, sizeof(raw), count));
  uint8_t img[8] = {0xE9, 1, 2, 3, 4, 5, 6, 7};
  TEST_ASSERT_TRUE(funkmelder::nodeImageHeaderOk(img, sizeof(img), 400000));
  img[0] = 0x00;
  TEST_ASSERT_FALSE(funkmelder::nodeImageHeaderOk(img, sizeof(img), 400000));
  img[0] = 0xE9;
  TEST_ASSERT_FALSE(funkmelder::nodeImageHeaderOk(img, sizeof(img), 100));
}

void test_learn_window_does_not_adopt() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "OwnKeyOwnKeyOwn1");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.setIdentity(macWith(9));
  app.startLearnWindow(clock.now_);
  funkmelder::DecodedFrame req;
  req.type = funkmelder::PacketType::AdoptRequest;
  req.node_id = macWith(1);
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(req, raw));
  radio.push(raw, sizeof(raw));
  app.poll();
  TEST_ASSERT_NULL(app.registry().find(macWith(1)));
  for (const auto& packet : radio.history_) {
    funkmelder::KeyOffer offer;
    TEST_ASSERT_FALSE(funkmelder::decodeKeyOffer(packet.data(), packet.size(), offer));
  }
}

void test_pending_timeout_keeps_old_key() {
  FakeClock clock;
  FakeRadio radio;
  FakeInputs inputs;
  FakeVcc vcc;
  FakePower power;
  funkmelder::NodeConfig cfg = funkmelder::defaultNodeConfig();
  cfg.gateway = macWith(9);
  cfg.wifi_channel = 1;
  cfg.heartbeat_ms = 200;
  cfg.sample_period_ms = 25;
  cfg.rx_window_ms = 80;
  std::snprintf(cfg.secret, sizeof(cfg.secret), "old-secret");
  cfg.installation_id = funkmelder::installationId(cfg.secret);
  funkmelder::NodeApplication node(cfg, macWith(1), nullptr, clock, inputs, vcc, radio, power);
  lockNodeToGateway(node, clock, radio, cfg);
  funkmelder::KeyCommand cmd;
  cmd.target = macWith(1);
  cmd.command = funkmelder::kCommandSetKeyPending;
  cmd.sequence = 1;
  cmd.nonce = 3;
  std::snprintf(cmd.new_secret, sizeof(cmd.new_secret), "new-secret-0001");
  uint8_t raw[funkmelder::kKeyFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeKeyCommand(cmd, "old-secret", raw));
  radio.push(raw, sizeof(raw));
  pumpNode(node, clock, 40);
  funkmelder::NodeConfig stored;
  TEST_ASSERT_TRUE(node.takePersist(stored));
  TEST_ASSERT_EQUAL_STRING("old-secret", stored.secret);
  TEST_ASSERT_EQUAL_STRING("new-secret-0001", stored.pending_secret);
  clock.now_ = clock.now_ + funkmelder::kKeyPendingTimeoutMs + 10;
  node.tickPowerCycle(clock.now_);
  TEST_ASSERT_TRUE(node.takePersist(stored));
  TEST_ASSERT_EQUAL_STRING("old-secret", stored.secret);
  TEST_ASSERT_EQUAL_STRING("", stored.pending_secret);
}

void test_rollover_complete_and_abort() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "Ost"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version, 12, "v0.3.0");
  funkmelder::KeyRolloverSession session;
  TEST_ASSERT_TRUE(session.start("old-key", "new-key-new-key", registry));
  session.markFinishedIfComplete(registry);
  char next[32];
  TEST_ASSERT_FALSE(session.takeFinished(next, sizeof(next)));
  TEST_ASSERT_EQUAL_UINT(1, session.missingCount(registry));
  TEST_ASSERT_TRUE(session.requestAbort());
  TEST_ASSERT_TRUE(session.aborting());
  session.cancel();
  TEST_ASSERT_FALSE(session.active());
  TEST_ASSERT_TRUE(session.start("old-key", "new-key-new-key", registry));
  TEST_ASSERT_TRUE(session.requestComplete());
  TEST_ASSERT_TRUE(session.takeFinished(next, sizeof(next)));
  TEST_ASSERT_EQUAL_STRING("new-key-new-key", next);
}

void test_adopt_window_opens_and_boot_learn_has_no_adopt_flag() {
  FakeClock clock;
  FakeRadio radio;
  FakeUdp udp;
  funkmelder::GatewayConfig cfg = funkmelder::defaultGatewayConfig();
  std::snprintf(cfg.secret, sizeof(cfg.secret), "OwnKeyOwnKeyOwn1");
  funkmelder::GatewayApplication app(cfg, clock, radio, udp, nullptr);
  app.setIdentity(macWith(9));
  TEST_ASSERT_FALSE(app.adoptWindowEnabled(clock.now_));
  clock.now_ = 5000;
  app.poll();
  bool saw_learn = false;
  bool saw_adopt_flag = false;
  for (const auto& packet : radio.history_) {
    funkmelder::DecodedFrame frame;
    if (funkmelder::decodeFrame(packet.data(), packet.size(), frame) &&
        frame.type == funkmelder::PacketType::Beacon) {
      if ((frame.flags & funkmelder::kBeaconFlagLearnOpen) != 0) {
        saw_learn = true;
      }
      if ((frame.flags & funkmelder::kBeaconFlagAdoptOpen) != 0) {
        saw_adopt_flag = true;
      }
    }
  }
  TEST_ASSERT_TRUE(saw_learn);
  TEST_ASSERT_FALSE(saw_adopt_flag);

  radio.history_.clear();
  app.startAdoptWindow(clock.now_);
  TEST_ASSERT_TRUE(app.adoptWindowEnabled(clock.now_));
  TEST_ASSERT_TRUE(app.adoptRemainingMs(clock.now_) > 0);
  funkmelder::DecodedFrame req;
  req.type = funkmelder::PacketType::AdoptRequest;
  req.node_id = macWith(1);
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(req, raw));
  radio.push(raw, sizeof(raw));
  app.poll();
  bool offered = false;
  for (const auto& packet : radio.history_) {
    funkmelder::KeyOffer offer;
    if (funkmelder::decodeKeyOffer(packet.data(), packet.size(), offer)) {
      offered = true;
    }
  }
  TEST_ASSERT_TRUE(offered);
  app.stopAdoptWindow();
  TEST_ASSERT_FALSE(app.adoptWindowEnabled(clock.now_));
}

void test_abort_reverts_switched_node() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "Ost"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version, 12, "v0.3.0");
  funkmelder::KeyRolloverSession session;
  TEST_ASSERT_TRUE(session.start("old-key", "new-key-new-key", registry));
  session.noteNodeFlags(macWith(1), funkmelder::kNodeFlagKeySwitched, 1);
  TEST_ASSERT_TRUE(session.requestAbort());
  uint8_t cmd = 0;
  TEST_ASSERT_TRUE(session.pollSend(macWith(1), 10, cmd));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandRevertKey, cmd);

  FakeClock clock;
  FakeRadio radio;
  FakeInputs inputs;
  FakeVcc vcc;
  FakePower power;
  funkmelder::NodeConfig cfg = funkmelder::defaultNodeConfig();
  cfg.gateway = macWith(9);
  cfg.wifi_channel = 1;
  cfg.heartbeat_ms = 200;
  cfg.sample_period_ms = 25;
  cfg.rx_window_ms = 80;
  std::snprintf(cfg.secret, sizeof(cfg.secret), "new-key-new-key");
  std::snprintf(cfg.previous_secret, sizeof(cfg.previous_secret), "old-key");
  cfg.installation_id = funkmelder::installationId(cfg.secret);
  cfg.previous_installation_id = funkmelder::installationId(cfg.previous_secret);
  funkmelder::NodeApplication node(cfg, macWith(1), nullptr, clock, inputs, vcc, radio, power);
  lockNodeToGateway(node, clock, radio, cfg);
  funkmelder::KeyCommand revert;
  revert.target = macWith(1);
  revert.command = funkmelder::kCommandRevertKey;
  revert.sequence = 2;
  revert.nonce = 4;
  uint8_t raw[funkmelder::kKeyFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeKeyCommand(revert, "new-key-new-key", raw));
  radio.push(raw, sizeof(raw));
  pumpNode(node, clock, 40);
  funkmelder::NodeConfig stored;
  TEST_ASSERT_TRUE(node.takePersist(stored));
  TEST_ASSERT_EQUAL_STRING("old-key", stored.secret);
}

void test_fleet_second_node_skips_canary_wait() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 2, 1, "B"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version, 12, "v0.2.10");
  std::snprintf(registry.findMutable(macWith(2))->fw_version, 12, "v0.2.10");
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.3.0");
  TEST_ASSERT_EQUAL_UINT(2, queue.enqueueOutdated(registry, 1000));
  queue.poll(1000, registry);
  funkmelder::MacAddress first{};
  TEST_ASSERT_TRUE(queue.activeMac(first));
  queue.noteNodeVersion(first, "v0.3.0", 2000);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::Canary),
                          static_cast<uint8_t>(queue.otaPhaseOf(first)));
  queue.noteNodeContact(first, 2000 + funkmelder::FirmwareQueue::kCanaryMs);
  TEST_ASSERT_TRUE(queue.poll(2000 + funkmelder::FirmwareQueue::kCanaryMs, registry));
  funkmelder::MacAddress second{};
  TEST_ASSERT_TRUE(queue.activeMac(second));
  TEST_ASSERT_TRUE(second != first);
  queue.noteNodeVersion(second, "v0.3.0", 2000 + funkmelder::FirmwareQueue::kCanaryMs + 10);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Done),
                          static_cast<uint8_t>(queue.stateOf(second)));
}

void test_fleet_canary_stops_on_failure() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 2, 1, "B"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version, 12, "v0.2.10");
  std::snprintf(registry.findMutable(macWith(2))->fw_version, 12, "v0.2.10");
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.3.0");
  TEST_ASSERT_EQUAL_UINT(2, queue.enqueueOutdated(registry, 1000));
  TEST_ASSERT_TRUE(queue.fleetCanary());
  queue.poll(1000, registry);
  funkmelder::MacAddress active{};
  TEST_ASSERT_TRUE(queue.activeMac(active));
  queue.noteFailure(active, "Download abgebrochen");
  TEST_ASSERT_FALSE(queue.fleetCanary());
  TEST_ASSERT_TRUE(queue.fleetStopReason()[0] != '\0');
  const funkmelder::MacAddress other = active.bytes[5] == 1 ? macWith(2) : macWith(1);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Error),
                          static_cast<uint8_t>(queue.stateOf(other)));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_secret_generation_and_legacy_default);
  RUN_TEST(test_legacy_gateway_config_without_key_rollover_fields);
  RUN_TEST(test_legacy_node_config_without_key_rollover_fields);
  RUN_TEST(test_secret_persists_in_gateway_and_node_config);
  RUN_TEST(test_backup_roundtrip_with_secret_and_v1);
  RUN_TEST(test_key_command_roundtrip_hides_payload);
  RUN_TEST(test_key_offer_roundtrip);
  RUN_TEST(test_rollover_requires_v030_fleet);
  RUN_TEST(test_rollover_two_phase_and_lost_confirm);
  RUN_TEST(test_rollover_offline_node_no_lockout);
  RUN_TEST(test_power_cycle_valid_and_invalid);
  RUN_TEST(test_adopt_only_when_old_gateway_absent);
  RUN_TEST(test_mixed_version_frames_and_ota_command);
  RUN_TEST(test_gateway_adopt_uses_imported_mapping);
  RUN_TEST(test_gateway_beacon_keeps_old_id_during_rollover);
  RUN_TEST(test_boot_counter_crc_and_image_header);
  RUN_TEST(test_learn_window_does_not_adopt);
  RUN_TEST(test_pending_timeout_keeps_old_key);
  RUN_TEST(test_rollover_complete_and_abort);
  RUN_TEST(test_adopt_window_opens_and_boot_learn_has_no_adopt_flag);
  RUN_TEST(test_abort_reverts_switched_node);
  RUN_TEST(test_fleet_second_node_skips_canary_wait);
  RUN_TEST(test_fleet_canary_stops_on_failure);
  return UNITY_END();
}

#ifdef ARDUINO
void setup() { runTests(); }
void loop() {}
#else
int main() { return runTests(); }
#endif
