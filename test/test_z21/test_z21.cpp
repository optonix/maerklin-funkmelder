#include <unity.h>

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/z21_codec.hpp"
#include "funkmelder/z21_server.hpp"

namespace {

void setContact(funkmelder::FeedbackModel& model, uint8_t module, uint8_t contact) {
  const uint16_t address =
      static_cast<uint16_t>((module - 1) * funkmelder::FeedbackModel::kContactsPerModule + contact);
  model.set(address, true);
}

}  // namespace

void test_spec_example_group_1() {
  funkmelder::FeedbackModel model;
  // Spec 7.1: group 1, module 11 contact 1, module 13 contacts 8,7,3,1 -> 01 00 C5
  setContact(model, 11, 1);
  setContact(model, 13, 1);
  setContact(model, 13, 3);
  setContact(model, 13, 7);
  setContact(model, 13, 8);

  uint8_t status[10] = {};
  model.writeGroup(1, status);
  TEST_ASSERT_EQUAL_HEX8(0x01, status[0]);
  TEST_ASSERT_EQUAL_HEX8(0x00, status[1]);
  TEST_ASSERT_EQUAL_HEX8(0xC5, status[2]);

  uint8_t packet[32];
  const std::size_t n = funkmelder::z21AppendRmBus(packet, sizeof(packet), 0, 1, status);
  TEST_ASSERT_EQUAL_UINT(15, n);
  const uint8_t expect[] = {0x0F, 0x00, 0x80, 0x00, 0x01, 0x01, 0x00, 0xC5,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, packet, sizeof(expect));
}

void test_version_reply_xor_matches_spec() {
  const uint8_t payload[] = {0x63, 0x21, 0x30, 0x12};
  uint8_t packet[16];
  const std::size_t n =
      funkmelder::z21AppendXbus(packet, sizeof(packet), 0, payload, sizeof(payload));
  TEST_ASSERT_EQUAL_UINT(9, n);
  TEST_ASSERT_EQUAL_HEX8(0x09, packet[0]);
  TEST_ASSERT_EQUAL_HEX8(0x40, packet[2]);
  TEST_ASSERT_EQUAL_HEX8(0x60, packet[8]);
}

void test_serial_and_broadcast_subscription() {
  funkmelder::FeedbackModel model;
  model.set(1, true);
  funkmelder::Z21Server server;

  const uint8_t serial[] = {0x04, 0x00, 0x10, 0x00};
  server.handleDatagram(0x0100A8C0, 40000, serial, sizeof(serial), 1000, model);
  funkmelder::Z21Outbound out;
  TEST_ASSERT_TRUE(server.popOutbound(out));
  const uint8_t expect_serial[] = {0x08, 0x00, 0x10, 0x00, 0x46, 0x55, 0x4E, 0x4B};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect_serial, out.data, sizeof(expect_serial));
  TEST_ASSERT_FALSE(server.popOutbound(out));

  server.broadcastGroups(0x01, model);
  TEST_ASSERT_FALSE(server.popOutbound(out));

  const uint8_t flags[] = {0x08, 0x00, 0x50, 0x00, 0x02, 0x00, 0x00, 0x00};
  server.handleDatagram(0x0100A8C0, 40000, flags, sizeof(flags), 1100, model);
  TEST_ASSERT_FALSE(server.popOutbound(out));

  server.broadcastGroups(0x01, model);
  TEST_ASSERT_TRUE(server.popOutbound(out));
  TEST_ASSERT_EQUAL_HEX8(0x80, out.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x00, out.data[4]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out.data[5]);
}

void test_getdata_and_unknown_loco_command() {
  funkmelder::FeedbackModel model;
  setContact(model, 1, 1);
  funkmelder::Z21Server server;

  const uint8_t combined[] = {0x08, 0x00, 0x50, 0x00, 0x02, 0x00, 0x00,
                              0x00, 0x05, 0x00, 0x81, 0x00, 0x00};
  server.handleDatagram(0x0A000001, 21105, combined, sizeof(combined), 0, model);
  funkmelder::Z21Outbound out;
  TEST_ASSERT_TRUE(server.popOutbound(out));
  TEST_ASSERT_EQUAL_HEX8(0x0F, out.data[0]);
  TEST_ASSERT_EQUAL_HEX8(0x80, out.data[2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out.data[5]);

  const uint8_t loco[] = {0x07, 0x00, 0x40, 0x00, 0xE4, 0x13, static_cast<uint8_t>(0xE4 ^ 0x13)};
  server.handleDatagram(0x0A000001, 21105, loco, sizeof(loco), 10, model);
  TEST_ASSERT_TRUE(server.popOutbound(out));
  const uint8_t unknown[] = {0x07, 0x00, 0x40, 0x00, 0x61, 0x82, 0xE3};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(unknown, out.data, sizeof(unknown));
}

void test_client_timeout() {
  funkmelder::FeedbackModel model;
  funkmelder::Z21Server server;
  const uint8_t serial[] = {0x04, 0x00, 0x10, 0x00};
  server.handleDatagram(1, 2, serial, sizeof(serial), 0, model);
  TEST_ASSERT_EQUAL_UINT(1, server.clientCount());
  server.expire(funkmelder::kZ21ClientTimeoutMs);
  TEST_ASSERT_EQUAL_UINT(1, server.clientCount());
  server.expire(funkmelder::kZ21ClientTimeoutMs + 1);
  TEST_ASSERT_EQUAL_UINT(0, server.clientCount());
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_spec_example_group_1);
  RUN_TEST(test_version_reply_xor_matches_spec);
  RUN_TEST(test_serial_and_broadcast_subscription);
  RUN_TEST(test_getdata_and_unknown_loco_command);
  RUN_TEST(test_client_timeout);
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
