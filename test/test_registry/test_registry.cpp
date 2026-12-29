#include <unity.h>

#include "funkmelder/config.hpp"
#include "funkmelder/registry.hpp"
#include "funkmelder/status_api.hpp"

#include <cstring>

namespace {

constexpr std::size_t kLegacyRecordV1 = 38;
constexpr std::size_t kLegacyRecordV2 = 70;

void writeLe16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
}

void buildRegistryV1Blob(uint8_t* blob, std::size_t& out_len) {
  std::memset(blob, 0, 2 + kLegacyRecordV1);
  blob[0] = 1;
  blob[1] = 1;
  uint8_t* p = blob + 2;
  p[5] = 0x10;
  writeLe16(p + 6, 11);
  p[8] = 2;
  std::memcpy(p + 9, "West", 4);
  writeLe16(p + 33, 4);
  p[35] = 1;
  p[36] = 0x02;
  p[37] = 6;
  out_len = 2 + kLegacyRecordV1;
}

void buildRegistryV2Blob(uint8_t* blob, std::size_t& out_len) {
  std::memset(blob, 0, 2 + kLegacyRecordV2);
  blob[0] = 2;
  blob[1] = 1;
  uint8_t* p = blob + 2;
  p[5] = 0x51;
  writeLe16(p + 6, 17);
  p[8] = 3;
  std::memcpy(p + 9, "nEA51", 5);
  writeLe16(p + 33, 9);
  p[35] = 1;
  p[36] = 0x01;
  p[37] = 6;
  std::memcpy(p + 38, "Gleis 4", 7);
  out_len = 2 + kLegacyRecordV2;
}

funkmelder::DecodedFrame frameFor(uint8_t last, uint16_t sequence, uint8_t channels, uint8_t mask) {
  funkmelder::DecodedFrame frame;
  frame.type = funkmelder::PacketType::Occupancy;
  frame.node_id.bytes[5] = last;
  frame.sequence = sequence;
  frame.channel_count = channels;
  frame.occupied_mask = mask;
  frame.wifi_channel = 1;
  return frame;
}

}  // namespace

void test_auto_learn_does_not_overlap() {
  funkmelder::NodeRegistry registry;
  funkmelder::FeedbackModel feedback;
  const auto first = registry.apply(frameFor(1, 1, 4, 0x01), -40, 10, feedback);
  const auto second = registry.apply(frameFor(2, 1, 4, 0x00), -41, 11, feedback);
  TEST_ASSERT_TRUE(first.learned);
  TEST_ASSERT_TRUE(second.learned);
  TEST_ASSERT_EQUAL_UINT16(1, registry.find(frameFor(1, 0, 4, 0).node_id)->base_address);
  TEST_ASSERT_EQUAL_UINT16(5, registry.find(frameFor(2, 0, 4, 0).node_id)->base_address);
  TEST_ASSERT_TRUE(feedback.get(1));
  TEST_ASSERT_FALSE(feedback.get(2));
  TEST_ASSERT_EQUAL_UINT8(0x01, first.changed_groups);
}

void test_sequence_restart_is_not_counted_as_gap() {
  funkmelder::NodeRegistry registry;
  funkmelder::FeedbackModel feedback;
  auto mac_frame = frameFor(7, 1, 2, 0x01);
  for (uint16_t seq = 1; seq <= 40; ++seq) {
    mac_frame.sequence = seq;
    registry.apply(mac_frame, -10, seq, feedback);
  }
  mac_frame.sequence = 1;
  const auto restarted = registry.apply(mac_frame, -10, 50, feedback);
  TEST_ASSERT_TRUE(restarted.restarted);
  const funkmelder::NodeRecord* node = registry.find(mac_frame.node_id);
  TEST_ASSERT_EQUAL_UINT16(0, registry.gapCountHour(*node, 50));
  TEST_ASSERT_EQUAL_UINT16(0, node->gap_count_total);
}

void test_duplicate_sequence_and_gap() {
  funkmelder::NodeRegistry registry;
  funkmelder::FeedbackModel feedback;
  auto mac_frame = frameFor(9, 1, 2, 0x01);
  registry.apply(mac_frame, -20, 1, feedback);
  mac_frame.sequence = 1;
  mac_frame.occupied_mask = 0x03;
  const auto dup = registry.apply(mac_frame, -21, 2, feedback);
  TEST_ASSERT_TRUE(dup.duplicate);
  TEST_ASSERT_FALSE(feedback.get(2));

  mac_frame.sequence = 4;
  mac_frame.occupied_mask = 0x02;
  const auto gap = registry.apply(mac_frame, -22, 3, feedback);
  TEST_ASSERT_FALSE(gap.duplicate);
  TEST_ASSERT_EQUAL_UINT16(1, registry.find(mac_frame.node_id)->gap_count);
  TEST_ASSERT_TRUE(feedback.get(2));
  TEST_ASSERT_FALSE(feedback.get(1));
}

void test_manual_assign_rejects_overlap_and_persists() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress a{};
  funkmelder::MacAddress b{};
  a.bytes[5] = 1;
  b.bytes[5] = 2;
  TEST_ASSERT_TRUE(registry.assign(a, 1, 4, "alpha"));
  TEST_ASSERT_FALSE(registry.assign(b, 3, 4, "beta"));
  TEST_ASSERT_TRUE(registry.assign(b, 5, 2, "beta"));

  uint8_t blob[funkmelder::kRegistryStoreBytes];
  const std::size_t n = registry.serialize(blob, sizeof(blob));
  TEST_ASSERT_TRUE(n > 2);

  funkmelder::NodeRegistry restored;
  TEST_ASSERT_TRUE(restored.deserialize(blob, n));
  TEST_ASSERT_EQUAL_UINT(2, restored.usedCount());
  TEST_ASSERT_EQUAL_STRING("beta", restored.find(b)->name);
  TEST_ASSERT_EQUAL_UINT16(5, restored.find(b)->base_address);
}

void test_assignment_parser() {
  funkmelder::NodeAssignment json;
  TEST_ASSERT_TRUE(funkmelder::parseAssignment(
      "{\"mac\":\"AA:BB:CC:DD:EE:10\",\"base\":11,\"channels\":2,\"name\":\"West\"}", json));
  TEST_ASSERT_EQUAL_UINT16(11, json.base_address);
  TEST_ASSERT_EQUAL_UINT8(2, json.channel_count);
  TEST_ASSERT_EQUAL_STRING("West", json.name);
  TEST_ASSERT_EQUAL_HEX8(0x10, json.mac.bytes[5]);

  funkmelder::NodeAssignment form;
  TEST_ASSERT_TRUE(funkmelder::parseAssignment(
      "mac=AA%3ABB%3ACC%3ADD%3AEE%3A10&base=8&channels=4&name=Gleis+1", form));
  TEST_ASSERT_EQUAL_UINT16(8, form.base_address);
  TEST_ASSERT_EQUAL_STRING("Gleis 1", form.name);
}

void test_deserialize_registry_store_v1_blob() {
  uint8_t blob[2 + kLegacyRecordV1];
  std::size_t len = 0;
  buildRegistryV1Blob(blob, len);
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.deserialize(blob, len));
  TEST_ASSERT_EQUAL_UINT(1, registry.usedCount());
  const funkmelder::NodeRecord* node = registry.at(0);
  TEST_ASSERT_NOT_NULL(node);
  TEST_ASSERT_EQUAL_STRING("West", node->name);
  TEST_ASSERT_EQUAL_UINT16(11, node->base_address);
  TEST_ASSERT_EQUAL_UINT8(2, node->channel_count);
  TEST_ASSERT_EQUAL_STRING("", node->note);
  TEST_ASSERT_EQUAL_STRING("", node->fw_version);
}

void test_deserialize_registry_store_v2_blob() {
  uint8_t blob[2 + kLegacyRecordV2];
  std::size_t len = 0;
  buildRegistryV2Blob(blob, len);
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.deserialize(blob, len));
  TEST_ASSERT_EQUAL_UINT(1, registry.usedCount());
  const funkmelder::NodeRecord* node = registry.at(0);
  TEST_ASSERT_NOT_NULL(node);
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 0x51;
  TEST_ASSERT_TRUE(node->mac == mac);
  TEST_ASSERT_EQUAL_STRING("nEA51", node->name);
  TEST_ASSERT_EQUAL_STRING("Gleis 4", node->note);
  TEST_ASSERT_EQUAL_UINT16(17, node->base_address);
  TEST_ASSERT_EQUAL_UINT8(3, node->channel_count);
  TEST_ASSERT_EQUAL_STRING("", node->fw_version);
}

void test_firmware_version_persists_in_registry_v3() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 0x51;
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 2, "nEA51"));
  TEST_ASSERT_TRUE(registry.setFirmwareVersion(mac, "v0.3.0"));
  TEST_ASSERT_TRUE(registry.dirty());

  uint8_t blob[funkmelder::kRegistryStoreBytes];
  const std::size_t n = registry.serialize(blob, sizeof(blob));
  TEST_ASSERT_TRUE(n > 2);

  funkmelder::NodeRegistry restored;
  TEST_ASSERT_TRUE(restored.deserialize(blob, n));
  TEST_ASSERT_EQUAL_STRING("v0.3.0", restored.find(mac)->fw_version);
  restored.clearDirty();
  TEST_ASSERT_FALSE(restored.setFirmwareVersion(mac, "v0.3.0"));
  TEST_ASSERT_FALSE(restored.dirty());
  TEST_ASSERT_TRUE(restored.setFirmwareVersion(mac, "v0.3.1"));
  TEST_ASSERT_TRUE(restored.dirty());
}

void test_v031_registry_config_and_backup_formats_still_load() {
  // Gateway OTA from v0.3.1 keeps LittleFS files and NVS. Formats stay readable.
  uint8_t v2[2 + kLegacyRecordV2];
  std::size_t v2_len = 0;
  buildRegistryV2Blob(v2, v2_len);
  funkmelder::NodeRegistry from_v2;
  TEST_ASSERT_TRUE(from_v2.deserialize(v2, v2_len));
  TEST_ASSERT_EQUAL_STRING("nEA51", from_v2.at(0)->name);

  funkmelder::NodeRegistry current;
  funkmelder::MacAddress mac{};
  mac.bytes[5] = 0x51;
  TEST_ASSERT_TRUE(current.assign(mac, 17, 3, "nEA51"));
  TEST_ASSERT_TRUE(current.setMeta(mac, "nEA51", "Gleis 4"));
  TEST_ASSERT_TRUE(current.setFirmwareVersion(mac, "v0.3.1"));
  uint8_t blob[funkmelder::kRegistryStoreBytes];
  const std::size_t n = current.serialize(blob, sizeof(blob));
  TEST_ASSERT_TRUE(n > 2);
  TEST_ASSERT_EQUAL_UINT8(3, blob[0]);
  funkmelder::NodeRegistry restored;
  TEST_ASSERT_TRUE(restored.deserialize(blob, n));
  TEST_ASSERT_EQUAL_STRING("v0.3.1", restored.find(mac)->fw_version);
  TEST_ASSERT_EQUAL_STRING("Gleis 4", restored.find(mac)->note);

  const char* cfg_v031 =
      "espnow_channel=6\nwifi_fallback=1\nwifi_ssid=Anlage\nwifi_psk=geheim\n"
      "udp_port=21105\nhostname=funkmelder-gw\nsecret=OwnKeyOwnKeyOwn1\n"
      "previous_secret=\npending_secret=\n";
  funkmelder::GatewayConfig cfg;
  TEST_ASSERT_TRUE(funkmelder::parseGatewayConfig(cfg_v031, cfg));
  TEST_ASSERT_EQUAL_UINT8(6, cfg.espnow_channel);
  TEST_ASSERT_TRUE(cfg.wifi_fallback);
  TEST_ASSERT_EQUAL_STRING("Anlage", cfg.wifi_ssid);
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", cfg.secret);
  char written[384];
  TEST_ASSERT_TRUE(funkmelder::writeGatewayConfig(cfg, written, sizeof(written)));
  TEST_ASSERT_NOT_NULL(std::strstr(written, "espnow_channel=6"));
  TEST_ASSERT_NOT_NULL(std::strstr(written, "secret=OwnKeyOwnKeyOwn1"));

  char backup[1024];
  TEST_ASSERT_TRUE(funkmelder::writeMappingBackup(restored, "OwnKeyOwnKeyOwn1", backup,
                                                 sizeof(backup)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(backup, "\"version\":2"));
  funkmelder::NodeRegistry imported;
  char error[64];
  char secret[32];
  TEST_ASSERT_TRUE(funkmelder::restoreMappingBackup(imported, backup, error, sizeof(error), secret,
                                                   sizeof(secret)));
  TEST_ASSERT_EQUAL_STRING("OwnKeyOwnKeyOwn1", secret);
  TEST_ASSERT_EQUAL_STRING("nEA51", imported.find(mac)->name);
}

void test_resize_shrink_keeps_base_and_grow_moves_when_blocked() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress a{};
  funkmelder::MacAddress b{};
  a.bytes[5] = 1;
  b.bytes[5] = 2;
  TEST_ASSERT_TRUE(registry.assign(a, 1, 1, "a"));
  TEST_ASSERT_TRUE(registry.assign(b, 2, 1, "b"));
  const auto grown = registry.resize(a, 2);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeRegistry::Resize::Relocated),
                          static_cast<uint8_t>(grown.result));
  TEST_ASSERT_EQUAL_UINT16(1, grown.old_base);
  TEST_ASSERT_TRUE(grown.new_base != 1);
  TEST_ASSERT_EQUAL_UINT8(2, registry.find(a)->channel_count);

  const auto shrunk = registry.resize(a, 1);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeRegistry::Resize::Shrunk),
                          static_cast<uint8_t>(shrunk.result));
  TEST_ASSERT_EQUAL_UINT16(shrunk.old_base, registry.find(a)->base_address);
  TEST_ASSERT_EQUAL_UINT8(1, registry.find(a)->channel_count);

  registry.setAutoLearn(false);
  funkmelder::FeedbackModel feedback;
  funkmelder::DecodedFrame frame;
  frame.type = funkmelder::PacketType::Occupancy;
  frame.node_id.bytes[5] = 9;
  frame.sequence = 1;
  frame.channel_count = 1;
  const auto learned = registry.apply(frame, 0, 1, feedback);
  TEST_ASSERT_FALSE(learned.accepted);
  TEST_ASSERT_EQUAL_UINT(2, registry.usedCount());
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_auto_learn_does_not_overlap);
  RUN_TEST(test_sequence_restart_is_not_counted_as_gap);
  RUN_TEST(test_duplicate_sequence_and_gap);
  RUN_TEST(test_manual_assign_rejects_overlap_and_persists);
  RUN_TEST(test_deserialize_registry_store_v1_blob);
  RUN_TEST(test_deserialize_registry_store_v2_blob);
  RUN_TEST(test_firmware_version_persists_in_registry_v3);
  RUN_TEST(test_v031_registry_config_and_backup_formats_still_load);
  RUN_TEST(test_assignment_parser);
  RUN_TEST(test_resize_shrink_keeps_base_and_grow_moves_when_blocked);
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
