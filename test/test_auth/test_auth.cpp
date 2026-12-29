#include <unity.h>

#include "funkmelder/protocol.hpp"
#include "funkmelder/sha256.hpp"

#include <cstdio>
#include <cstring>

void test_sha256_empty_and_hmac_vector() {
  uint8_t digest[32];
  funkmelder::sha256(nullptr, 0, digest);
  const uint8_t empty[32] = {0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4,
                             0xc8, 0x99, 0x6f, 0xb9, 0x24, 0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b,
                             0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(empty, digest, 32);

  const char* key = "key";
  const char* msg = "The quick brown fox jumps over the lazy dog";
  funkmelder::hmacSha256(reinterpret_cast<const uint8_t*>(key), 3,
                         reinterpret_cast<const uint8_t*>(msg), std::strlen(msg), digest);
  const uint8_t expect[32] = {0xf7, 0xbc, 0x83, 0xf4, 0x30, 0x53, 0x84, 0x24, 0xb1, 0x32, 0x98,
                              0xe6, 0xaa, 0x6f, 0xb1, 0x43, 0xef, 0x4d, 0x59, 0xa1, 0x49, 0x46,
                              0x17, 0x59, 0x97, 0x47, 0x9d, 0xbc, 0x2d, 0x1a, 0x3c, 0xd8};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, digest, 32);
}

void test_command_roundtrip_and_rejects_tamper_or_empty_key() {
  funkmelder::AuthCommand command;
  command.target.bytes[5] = 0x42;
  command.sequence = 7;
  command.command = funkmelder::kCommandEnterConfig;
  command.nonce = 0x11223344;
  uint8_t raw[funkmelder::kCommandFrameSize];
  funkmelder::AuthCommand out;
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(command, "", raw));
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "", out));
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(command, "anlage", raw));
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anlage", out));
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommandForNode(raw, sizeof(raw), "anlage", out));
  TEST_ASSERT_EQUAL_UINT16(7, out.sequence);
  TEST_ASSERT_EQUAL_UINT32(0x11223344, out.nonce);
  TEST_ASSERT_EQUAL_UINT8(0x42, out.target.bytes[5]);

  raw[12] ^= 0x01;
  // Fixing the CRC would still fail the MAC. Here the CRC fails first.
  TEST_ASSERT_FALSE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anlage", out));
  raw[12] ^= 0x01;
  raw[18] ^= 0x01;
  TEST_ASSERT_FALSE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anlage", out));
  raw[18] ^= 0x01;
  TEST_ASSERT_FALSE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anders", out));
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anlage", out));
}

void test_v027_compatible_update_frame_with_target_bytes() {
  funkmelder::AuthCommand command;
  command.target.bytes[5] = 0x51;
  command.sequence = 2;
  command.command = funkmelder::kCommandUpdateFirmware;
  command.nonce = 1;
  std::snprintf(command.firmware_target, sizeof(command.firmware_target), "v0.2.10");
  uint8_t raw[funkmelder::kCommandFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeAuthCommand(command, "anlage", raw));
  funkmelder::AuthCommand out;
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommand(raw, sizeof(raw), "anlage", out));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kCommandUpdateFirmware, out.command);
  TEST_ASSERT_TRUE(funkmelder::decodeAuthCommandForNode(raw, sizeof(raw), "anlage", out));
  TEST_ASSERT_EQUAL_UINT8(0x51, out.target.bytes[5]);
}

void test_beacon_and_ack_frames_roundtrip() {
  funkmelder::DecodedFrame beacon;
  beacon.type = funkmelder::PacketType::Beacon;
  beacon.node_id.bytes[0] = 0x10;
  beacon.wifi_channel = 6;
  beacon.sequence = 3;
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(beacon, raw));
  funkmelder::DecodedFrame out;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Beacon),
                          static_cast<uint8_t>(out.type));
  TEST_ASSERT_EQUAL_UINT8(6, out.wifi_channel);

  funkmelder::DecodedFrame ack;
  ack.type = funkmelder::PacketType::Ack;
  ack.node_id.bytes[5] = 0x99;
  ack.sequence = 8;
  ack.wifi_channel = 11;
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(ack, raw));
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Ack),
                          static_cast<uint8_t>(out.type));
  TEST_ASSERT_EQUAL_UINT16(8, out.sequence);
  TEST_ASSERT_EQUAL_UINT8(11, out.wifi_channel);
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_sha256_empty_and_hmac_vector);
  RUN_TEST(test_command_roundtrip_and_rejects_tamper_or_empty_key);
  RUN_TEST(test_v027_compatible_update_frame_with_target_bytes);
  RUN_TEST(test_beacon_and_ack_frames_roundtrip);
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
