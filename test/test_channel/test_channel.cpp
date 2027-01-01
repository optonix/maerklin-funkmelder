#include <unity.h>

#include "funkmelder/channel_agent.hpp"

namespace {

funkmelder::ChannelPolicy fastPolicy() {
  funkmelder::ChannelPolicy policy;
  policy.ack_miss_limit = 3;
  policy.ack_wait_ms = 40;
  policy.probe_wait_ms = 20;
  policy.scan_backoff_ms = 1000;
  policy.scan_backoff_max_ms = 8000;
  return policy;
}

}  // namespace

funkmelder::ChannelStep missUntilScan(funkmelder::ChannelAgent& agent) {
  funkmelder::ChannelStep step;
  for (uint8_t miss = 0; miss < 3; ++miss) {
    const uint32_t at = miss * 100;
    agent.noteDataSent(static_cast<uint16_t>(miss + 1), at);
    step = agent.poll(at + 40);
  }
  return step;
}

void test_send_failures_trigger_scan_like_missed_acks() {
  funkmelder::ChannelAgent agent(6, fastPolicy());
  agent.noteSendFailed(0);
  agent.noteSendFailed(50);
  agent.noteSendFailed(100);
  TEST_ASSERT_EQUAL_UINT8(3, agent.misses());
  const funkmelder::ChannelStep probe = agent.poll(100);
  TEST_ASSERT_TRUE(probe.send_probe);
  TEST_ASSERT_EQUAL_UINT8(6, probe.channel);
}

void test_three_missed_acks_start_scan_at_last_channel() {
  funkmelder::ChannelAgent agent(6, fastPolicy());
  const funkmelder::ChannelStep probe = missUntilScan(agent);
  TEST_ASSERT_TRUE(probe.send_probe);
  TEST_ASSERT_EQUAL_UINT8(6, probe.channel);
}

void test_beacon_locks_scan_and_persists_new_channel() {
  funkmelder::ChannelAgent agent(6, fastPolicy());
  TEST_ASSERT_TRUE(missUntilScan(agent).send_probe);
  TEST_ASSERT_TRUE(agent.noteBeacon(11, 200));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::ChannelMode::Locked),
                          static_cast<uint8_t>(agent.mode()));
  TEST_ASSERT_EQUAL_UINT8(11, agent.channel());
  TEST_ASSERT_TRUE(agent.consumePersist());
}

void test_scan_order_then_backoff_grows() {
  funkmelder::ChannelAgent agent(1, fastPolicy());
  uint8_t seen[13] = {};
  funkmelder::ChannelStep first = missUntilScan(agent);
  TEST_ASSERT_TRUE(first.send_probe);
  seen[first.channel - 1] = 1;
  uint32_t now = 240;
  for (int i = 1; i < 13; ++i) {
    now += 20;
    funkmelder::ChannelStep step = agent.poll(now);
    TEST_ASSERT_TRUE(step.send_probe);
    TEST_ASSERT_EQUAL_UINT8(0, seen[step.channel - 1]);
    seen[step.channel - 1] = 1;
  }
  now += 20;
  funkmelder::ChannelStep backoff = agent.poll(now);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::ChannelMode::ScanBackoff),
                          static_cast<uint8_t>(backoff.mode));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::ChannelMode::ScanBackoff),
                          static_cast<uint8_t>(agent.poll(now + 10).mode));
  TEST_ASSERT_TRUE(agent.poll(now + 10).wait_ms > 0);
  funkmelder::ChannelStep again = agent.poll(now + 1000);
  TEST_ASSERT_TRUE(again.send_probe);
}

void test_learn_window_millis_wrap_does_not_underflow() {
  funkmelder::LearnGate gate;
  const uint32_t start = 0xFFFFF000u;
  gate.start(start, 600000);
  TEST_ASSERT_TRUE(gate.enabled(start));
  TEST_ASSERT_EQUAL_UINT32(600000, gate.remainingMs(start));
  const uint32_t later = start + 1000u;
  TEST_ASSERT_TRUE(gate.enabled(later));
  TEST_ASSERT_EQUAL_UINT32(599000, gate.remainingMs(later));
  TEST_ASSERT_TRUE(gate.remainingMs(later) < 600000);
  const uint32_t end = start + 600000u;
  TEST_ASSERT_FALSE(gate.enabled(end));
  TEST_ASSERT_EQUAL_UINT32(0, gate.remainingMs(end));
}

void test_router_channel_change_marks_beacon_due() {
  funkmelder::BeaconScheduler beacons(2000);
  TEST_ASSERT_TRUE(beacons.due(0));
  beacons.noteSent(0);
  TEST_ASSERT_FALSE(beacons.due(1000));
  beacons.setChannel(11, 1000);
  TEST_ASSERT_TRUE(beacons.due(1000));
  TEST_ASSERT_EQUAL_UINT8(11, beacons.channel());
}

void test_learn_window_and_beacon_acceptance() {
  funkmelder::LearnGate gate;
  gate.start(1000);
  TEST_ASSERT_TRUE(gate.enabled(1000));
  TEST_ASSERT_EQUAL_UINT32(funkmelder::LearnGate::kDefaultOpenMs, gate.remainingMs(1000));
  TEST_ASSERT_EQUAL_UINT32(funkmelder::LearnGate::kDefaultOpenMs - 1000, gate.remainingMs(2000));
  TEST_ASSERT_FALSE(gate.enabled(1000 + funkmelder::LearnGate::kDefaultOpenMs));
  TEST_ASSERT_EQUAL_UINT32(0, gate.remainingMs(1000 + funkmelder::LearnGate::kDefaultOpenMs));
  gate.force(true);
  TEST_ASSERT_TRUE(gate.enabled(1000 + funkmelder::LearnGate::kDefaultOpenMs));
  TEST_ASSERT_TRUE(gate.remainingMs(1000) != 0xffffffffu);
  gate.start(5000);
  TEST_ASSERT_TRUE(gate.enabled(5000));
  TEST_ASSERT_FALSE(gate.enabled(5000 + funkmelder::LearnGate::kDefaultOpenMs));
  gate.force(false);
  TEST_ASSERT_FALSE(gate.enabled(1000));

  funkmelder::MacAddress none{};
  funkmelder::MacAddress gw{};
  funkmelder::MacAddress other{};
  gw.bytes[5] = 1;
  other.bytes[5] = 2;
  TEST_ASSERT_TRUE(funkmelder::acceptGatewayBeacon(none, 0, gw, 7));
  TEST_ASSERT_FALSE(funkmelder::acceptGatewayBeacon(gw, 0, other, 7));
  TEST_ASSERT_TRUE(funkmelder::acceptGatewayBeacon(gw, 7, other, 7));
  TEST_ASSERT_FALSE(funkmelder::acceptGatewayBeacon(gw, 7, other, 8));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_send_failures_trigger_scan_like_missed_acks);
  RUN_TEST(test_three_missed_acks_start_scan_at_last_channel);
  RUN_TEST(test_beacon_locks_scan_and_persists_new_channel);
  RUN_TEST(test_scan_order_then_backoff_grows);
  RUN_TEST(test_router_channel_change_marks_beacon_due);
  RUN_TEST(test_learn_window_and_beacon_acceptance);
  RUN_TEST(test_learn_window_millis_wrap_does_not_underflow);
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
