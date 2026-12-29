#include <unity.h>

#include "funkmelder/registry.hpp"
#include "funkmelder/status_api.hpp"

namespace {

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
  RUN_TEST(test_firmware_version_persists_in_registry_v3);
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
