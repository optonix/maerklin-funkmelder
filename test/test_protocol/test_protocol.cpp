#include <unity.h>

#include "funkmelder/config.hpp"
#include "funkmelder/crc16.hpp"
#include "funkmelder/protocol.hpp"

void test_roundtrip() {
  funkmelder::DecodedFrame in;
  in.type = funkmelder::PacketType::Occupancy;
  in.node_id.bytes[0] = 0x02;
  in.node_id.bytes[5] = 0x11;
  in.sequence = 0x1234;
  in.channel_count = 4;
  in.occupied_mask = 0x0A;
  in.wifi_channel = 6;
  in.vcc_mv = 3300;
  in.uptime_ms = 0x89ABCDEFu;

  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(in, raw));
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kProtocolMagic0, raw[0]);
  TEST_ASSERT_EQUAL_UINT8(1, raw[2]);
  TEST_ASSERT_EQUAL_UINT8(0x34, raw[10]);
  TEST_ASSERT_EQUAL_UINT8(0x12, raw[11]);

  funkmelder::DecodedFrame out;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Occupancy),
                          static_cast<uint8_t>(out.type));
  TEST_ASSERT_EQUAL_UINT16(0x1234, out.sequence);
  TEST_ASSERT_EQUAL_UINT8(0x0A, out.occupied_mask);
  TEST_ASSERT_EQUAL_UINT16(3300, out.vcc_mv);
  TEST_ASSERT_EQUAL_UINT32(0x89ABCDEFu, out.uptime_ms);
  TEST_ASSERT_EQUAL_UINT8(0x11, out.node_id.bytes[5]);
}

void test_rejects_bad_crc_magic_and_version() {
  funkmelder::DecodedFrame in;
  in.type = funkmelder::PacketType::Heartbeat;
  in.channel_count = 2;
  uint8_t raw[funkmelder::kFrameSize];
  funkmelder::encodeFrame(in, raw);

  funkmelder::DecodedFrame out;
  raw[22] ^= 0xFF;
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  raw[22] ^= 0xFF;
  raw[0] = 0x00;
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  raw[0] = funkmelder::kProtocolMagic0;
  raw[2] = 99;
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(raw, sizeof(raw) - 1, out));
}

void test_status_frame_roundtrip_and_classic_frame_still_decodes() {
  uint8_t raw[funkmelder::kFrameSize];
  funkmelder::MacAddress node{};
  node.bytes[5] = 0x3C;
  TEST_ASSERT_TRUE(funkmelder::encodeStatus(node, 9, 1, 0x01, 1, 4, 3, raw));
  funkmelder::DecodedFrame out;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Status),
                          static_cast<uint8_t>(out.type));
  TEST_ASSERT_EQUAL_UINT8(0x01, out.raw_mask);
  TEST_ASSERT_EQUAL_UINT16(4, out.occupy_count);
  TEST_ASSERT_EQUAL_UINT16(3, out.release_count);
  TEST_ASSERT_EQUAL_UINT8(funkmelder::kStatusFlagRawValid, out.flags);

  funkmelder::DecodedFrame classic;
  classic.type = funkmelder::PacketType::Heartbeat;
  classic.node_id = node;
  classic.channel_count = 1;
  classic.occupied_mask = 0x01;
  classic.wifi_channel = 1;
  classic.vcc_mv = 3300;
  TEST_ASSERT_TRUE(funkmelder::encodeFrame(classic, raw));
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, sizeof(raw), out));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Heartbeat),
                          static_cast<uint8_t>(out.type));
  TEST_ASSERT_EQUAL_UINT8(0x01, out.occupied_mask);
  TEST_ASSERT_EQUAL_UINT16(3300, out.vcc_mv);

  raw[3] = 13;
  const uint16_t crc = funkmelder::crc16CcittFalse(raw, 22);
  raw[22] = static_cast<uint8_t>(crc);
  raw[23] = static_cast<uint8_t>(crc >> 8);
  TEST_ASSERT_FALSE(funkmelder::decodeFrame(raw, sizeof(raw), out));
}

void test_node_config_roundtrip() {
  const char* text =
      "name=Gleis-12\nchannels=4\ngateway=aa:bb:cc:dd:ee:ff\nwifi_channel=6\n"
      "debounce_ms=20\nrelease_ms=1500\nheartbeat_ms=30000\nsample_ms=25\nrx_window_ms=80\n";
  funkmelder::NodeConfig cfg;
  TEST_ASSERT_TRUE(funkmelder::parseNodeConfig(text, cfg));
  TEST_ASSERT_EQUAL_STRING("Gleis-12", cfg.name);
  TEST_ASSERT_EQUAL_UINT8(4, cfg.channel_count);
  TEST_ASSERT_EQUAL_UINT8(0xAA, cfg.gateway.bytes[0]);
  TEST_ASSERT_EQUAL_UINT8(0xFF, cfg.gateway.bytes[5]);
  TEST_ASSERT_EQUAL_UINT8(6, cfg.wifi_channel);
  TEST_ASSERT_TRUE(cfg.configured());

  char written[256];
  TEST_ASSERT_TRUE(funkmelder::writeNodeConfig(cfg, written, sizeof(written)));
  funkmelder::NodeConfig again;
  TEST_ASSERT_TRUE(funkmelder::parseNodeConfig(written, again));
  TEST_ASSERT_EQUAL_UINT8(4, again.channel_count);
  TEST_ASSERT_EQUAL_UINT16(1500, again.release_delay_ms);
}

void test_node_config_rejects_bad_values() {
  funkmelder::NodeConfig cfg;
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("channels=5\n", cfg));
  TEST_ASSERT_TRUE(funkmelder::parseNodeConfig("channels=1\n", cfg));
  TEST_ASSERT_EQUAL_UINT8(1, cfg.channel_count);
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("channels=257\n", cfg));
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("channels=4294967296\n", cfg));
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("channels=2xyz\n", cfg));
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("gateway=zz:00:00:00:00:00\n", cfg));
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("wifi_channel=0\n", cfg));
  TEST_ASSERT_FALSE(funkmelder::parseNodeConfig("wifi_channel=257\n", cfg));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_roundtrip);
  RUN_TEST(test_rejects_bad_crc_magic_and_version);
  RUN_TEST(test_status_frame_roundtrip_and_classic_frame_still_decodes);
  RUN_TEST(test_node_config_roundtrip);
  RUN_TEST(test_node_config_rejects_bad_values);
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
