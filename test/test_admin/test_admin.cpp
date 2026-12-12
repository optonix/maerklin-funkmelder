#include "funkmelder/admin_gate.hpp"
#include "funkmelder/protocol.hpp"
#include "funkmelder/registry.hpp"
#include "funkmelder/status_api.hpp"

#include <unity.h>

#include <cstring>

void test_admin_password_and_token() {
  funkmelder::AdminGate gate;
  char token[17];
  TEST_ASSERT_FALSE(gate.hasPassword());
  TEST_ASSERT_FALSE(gate.login("geheim", token));
  gate.setPassword("geheim");
  TEST_ASSERT_FALSE(gate.login("falsch", token));
  TEST_ASSERT_FALSE(gate.authorized(""));
  TEST_ASSERT_TRUE(gate.login("geheim", token));
  TEST_ASSERT_EQUAL_UINT(16, std::strlen(token));
  TEST_ASSERT_TRUE(gate.authorized(token));
  TEST_ASSERT_FALSE(gate.authorized("0000000000000000"));
}

void test_mapping_backup_rejects_overlap_and_restores_note() {
  funkmelder::NodeRegistry registry;
  char error[64];
  const char* clash =
      "{\"version\":1,\"nodes\":["
      "{\"mac\":\"AA:BB:CC:DD:EE:01\",\"name\":\"a\",\"note\":\"Gleis "
      "1\",\"base\":1,\"channels\":2},"
      "{\"mac\":\"AA:BB:CC:DD:EE:02\",\"name\":\"b\",\"note\":\"Gleis "
      "2\",\"base\":2,\"channels\":1}"
      "]}";
  TEST_ASSERT_FALSE(funkmelder::restoreMappingBackup(registry, clash, error, sizeof(error)));
  TEST_ASSERT_EQUAL_UINT(0, registry.usedCount());

  const char* ok =
      "{\"version\":1,\"nodes\":["
      "{\"mac\":\"AA:BB:CC:DD:EE:01\",\"name\":\"a\",\"note\":\"Gleis "
      "1\",\"base\":1,\"channels\":1},"
      "{\"mac\":\"AA:BB:CC:DD:EE:02\",\"name\":\"b\",\"note\":\"Schatten\",\"base\":4,\"channels\":"
      "2}"
      "]}";
  TEST_ASSERT_TRUE(funkmelder::restoreMappingBackup(registry, ok, error, sizeof(error)));
  funkmelder::MacAddress a{};
  a.bytes[0] = 0xAA;
  a.bytes[1] = 0xBB;
  a.bytes[2] = 0xCC;
  a.bytes[3] = 0xDD;
  a.bytes[4] = 0xEE;
  a.bytes[5] = 0x01;
  TEST_ASSERT_EQUAL_STRING("Gleis 1", registry.find(a)->note);
  TEST_ASSERT_FALSE(registry.fits(a, 4, 1));
  TEST_ASSERT_TRUE(registry.fits(a, 3, 1));

  char json[400];
  TEST_ASSERT_TRUE(funkmelder::writeMappingBackup(registry, json, sizeof(json)) > 0);
  funkmelder::NodeRegistry again;
  TEST_ASSERT_TRUE(funkmelder::restoreMappingBackup(again, json, error, sizeof(error)));
  TEST_ASSERT_EQUAL_STRING("Gleis 1", again.find(a)->note);
  funkmelder::MacAddress b = a;
  b.bytes[5] = 0x02;
  TEST_ASSERT_EQUAL_STRING("Schatten", again.find(b)->note);
}

void test_assignment_rejects_overflow_and_trailing_text() {
  funkmelder::NodeAssignment assignment;
  TEST_ASSERT_FALSE(funkmelder::parseAssignment(
      "{\"mac\":\"AA:BB:CC:DD:EE:10\",\"base\":1,\"channels\":257}", assignment));
  TEST_ASSERT_FALSE(funkmelder::parseAssignment(
      "{\"mac\":\"AA:BB:CC:DD:EE:10\",\"base\":1,\"channels\":4294967296}", assignment));
  TEST_ASSERT_FALSE(funkmelder::parseAssignment(
      "mac=AA%3ABB%3ACC%3ADD%3AEE%3A10&base=1&channels=2xyz", assignment));
}

void test_health_and_info_frame() {
  funkmelder::NodeRecord node;
  node.last_seen_ms = 1000;
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeHealth::Ok),
                          static_cast<uint8_t>(funkmelder::nodeHealth(node, 5000)));
  node.gap_count = 2;
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeHealth::Gaps),
                          static_cast<uint8_t>(funkmelder::nodeHealth(node, 5000)));
  node.gap_count = 0;
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeHealth::Stale),
                          static_cast<uint8_t>(funkmelder::nodeHealth(node, 1000 + 130000)));

  funkmelder::MacAddress mac{};
  mac.bytes[5] = 7;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeInfo(mac, 6, "dev", raw));
  funkmelder::DecodedFrame frame;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), frame));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Info),
                          static_cast<uint8_t>(frame.type));
  TEST_ASSERT_EQUAL_STRING("dev", frame.info_text);
}

void test_old_registry_blob_still_loads() {
  uint8_t blob[2 + 38] = {};
  blob[0] = 1;
  blob[1] = 1;
  blob[2 + 5] = 0x11;
  blob[2 + 6] = 5;
  blob[2 + 8] = 1;
  std::memcpy(blob + 2 + 9, "alt", 3);
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.deserialize(blob, sizeof(blob)));
  TEST_ASSERT_EQUAL_STRING("alt", registry.at(0)->name);
  TEST_ASSERT_EQUAL_STRING("", registry.at(0)->note);
  TEST_ASSERT_EQUAL_UINT16(5, registry.at(0)->base_address);
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_admin_password_and_token);
  RUN_TEST(test_mapping_backup_rejects_overlap_and_restores_note);
  RUN_TEST(test_assignment_rejects_overflow_and_trailing_text);
  RUN_TEST(test_health_and_info_frame);
  RUN_TEST(test_old_registry_blob_still_loads);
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
