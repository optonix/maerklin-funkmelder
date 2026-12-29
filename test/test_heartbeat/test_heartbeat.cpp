#include <unity.h>

#include "funkmelder/heartbeat.hpp"

namespace {

funkmelder::MacAddress macWithTail(uint8_t b4, uint8_t b5) {
  funkmelder::MacAddress mac{};
  mac.bytes[4] = b4;
  mac.bytes[5] = b5;
  return mac;
}

}  // namespace

void test_mac_boot_delay_range() {
  funkmelder::HeartbeatSchedule hb(30000);
  const auto mac = macWithTail(255, 0);
  hb.applyMacBootOffset(mac, 1000);
  TEST_ASSERT_EQUAL_UINT32(3000, hb.bootDelayMs());
  TEST_ASSERT_FALSE(hb.due(1000));
  TEST_ASSERT_FALSE(hb.due(3999));
  TEST_ASSERT_TRUE(hb.due(4000));
}

void test_jitter_changes_after_reset() {
  funkmelder::HeartbeatSchedule hb(10000);
  const auto mac = macWithTail(10, 20);
  hb.applyMacBootOffset(mac, 0);
  const uint32_t first = hb.effectiveIntervalMs();
  TEST_ASSERT_TRUE(first >= 9000);
  TEST_ASSERT_TRUE(first <= 11000);
  hb.reset(5000);
  const uint32_t second = hb.effectiveIntervalMs();
  TEST_ASSERT_TRUE(second >= 9000);
  TEST_ASSERT_TRUE(second <= 11000);
  TEST_ASSERT_NOT_EQUAL(first, second);
}

void test_next_due_follows_effective_interval() {
  funkmelder::HeartbeatSchedule hb(1000);
  const auto mac = macWithTail(0, 0);
  hb.applyMacBootOffset(mac, 100);
  TEST_ASSERT_TRUE(hb.due(100));
  hb.reset(200);
  const uint32_t interval = hb.effectiveIntervalMs();
  TEST_ASSERT_FALSE(hb.due(200 + interval - 1));
  TEST_ASSERT_TRUE(hb.due(200 + interval));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_mac_boot_delay_range);
  RUN_TEST(test_jitter_changes_after_reset);
  RUN_TEST(test_next_due_follows_effective_interval);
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