#include <unity.h>

#include "funkmelder/air_rx_queue.hpp"
#include "funkmelder/event_log.hpp"
#include "funkmelder/log_api.hpp"
#include "funkmelder/protocol.hpp"

#include <cstdio>
#include <cstring>

namespace {

funkmelder::MacAddress macFrom(const char* text) {
  funkmelder::MacAddress mac{};
  funkmelder::parseMac(text, mac);
  return mac;
}

}  // namespace

void test_event_log_compacts_espnow() {
  funkmelder::EventLog log;
  const funkmelder::MacAddress node = macFrom("84:F3:EB:99:EA:51");
  log.setMode(funkmelder::LogMode::Compact);
  log.add(1000, funkmelder::LogSource::Node, &node, funkmelder::LogCategory::EspNow,
          funkmelder::LogLevel::Debug, "RX Probe");
  TEST_ASSERT_EQUAL_UINT32(0, log.count());
  log.add(1001, funkmelder::LogSource::Node, &node, funkmelder::LogCategory::Occupancy,
          funkmelder::LogLevel::Info, "Heartbeat");
  TEST_ASSERT_EQUAL_UINT32(1, log.count());
}

void test_event_log_verbose_and_overflow() {
  funkmelder::EventLog log;
  log.setMode(funkmelder::LogMode::Verbose);
  for (unsigned i = 0; i < funkmelder::EventLog::kCapacity + 5; ++i) {
    log.add(i, funkmelder::LogSource::Gateway, nullptr, funkmelder::LogCategory::System,
            funkmelder::LogLevel::Info, "tick");
  }
  TEST_ASSERT_EQUAL_UINT32(funkmelder::EventLog::kCapacity, log.count());
  funkmelder::EventLogEntry entry;
  TEST_ASSERT_TRUE(log.entryAt(0, entry));
  TEST_ASSERT_EQUAL_UINT32(6, entry.seq);
}

void test_air_rx_queue_drops_overflow() {
  funkmelder::AirRxQueue q;
  uint8_t data[funkmelder::kAirCapacity]{};
  uint8_t mac[6] = {0x84, 0xF3, 0xEB, 0x99, 0xEA, 0x51};
  for (int i = 0; i < 10; ++i) {
    data[0] = static_cast<uint8_t>(i);
    q.push(mac, data, 8, -55);
  }
  TEST_ASSERT_EQUAL_UINT32(2, q.overflowCount());
  TEST_ASSERT_EQUAL_UINT8(8, q.depth());
  uint8_t buffer[64];
  std::size_t len = 0;
  funkmelder::MacAddress from{};
  int received = 0;
  while (q.pop(buffer, sizeof(buffer), &len, &from, nullptr)) {
    ++received;
  }
  TEST_ASSERT_EQUAL_INT(8, received);
}

void test_log_json_truncates_to_newest_in_tight_buffer() {
  funkmelder::EventLog log;
  log.setMode(funkmelder::LogMode::Verbose);
  for (unsigned i = 1; i <= funkmelder::EventLog::kCapacity; ++i) {
    char msg[48];
    std::snprintf(msg, sizeof(msg), "verbose entry %u padding", i);
    log.add(i * 10, funkmelder::LogSource::Gateway, nullptr, funkmelder::LogCategory::System,
            funkmelder::LogLevel::Info, msg);
  }
  TEST_ASSERT_EQUAL_UINT32(funkmelder::EventLog::kCapacity, log.count());
  char out[2200];
  funkmelder::LogQuery query;
  const std::size_t n =
      funkmelder::writeLogsJson(log, nullptr, query, 1000, out, sizeof(out));
  TEST_ASSERT_GREATER_THAN(0, n);
  TEST_ASSERT_EQUAL_UINT8('}', out[n - 1]);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"entries\":["));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"latest_seq\":140"));
  TEST_ASSERT_NULL(strstr(out, "\"message\":\"verbose entry 6 padding\""));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"message\":\"verbose entry 140 padding\""));
  unsigned entry_count = 0;
  const char* marker = "\"message\":\"verbose entry ";
  for (const char* hit = out; (hit = strstr(hit, marker)) != nullptr; hit += std::strlen(marker)) {
    ++entry_count;
  }
  TEST_ASSERT_GREATER_THAN(10, entry_count);
  TEST_ASSERT_LESS_THAN(static_cast<int>(funkmelder::EventLog::kCapacity), entry_count);

  char full[65536];
  const std::size_t n_full =
      funkmelder::writeLogsJson(log, nullptr, query, 1000, full, sizeof(full));
  TEST_ASSERT_GREATER_THAN(0, n_full);
  unsigned full_count = 0;
  for (const char* hit = full; (hit = strstr(hit, marker)) != nullptr;
       hit += std::strlen(marker)) {
    ++full_count;
  }
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::EventLog::kCapacity), static_cast<int>(full_count));
}

void test_log_json_escape() {
  funkmelder::EventLog log;
  log.setMode(funkmelder::LogMode::Compact);
  log.add(10, funkmelder::LogSource::Gateway, nullptr, funkmelder::LogCategory::System,
          funkmelder::LogLevel::Warn, "WLAN \"Anlage\" ok\n");
  char out[512];
  funkmelder::LogQuery query;
  const std::size_t n = funkmelder::writeLogsJson(log, nullptr, query, 20, out, sizeof(out));
  TEST_ASSERT_GREATER_THAN(0, n);
  TEST_ASSERT_NOT_NULL(strstr(out, "WLAN \\\"Anlage\\\" ok"));
}

void test_parse_log_config_form_urlencoded() {
  funkmelder::LogMode mode = funkmelder::LogMode::Compact;
  bool melder = false;
  bool clear = false;
  TEST_ASSERT_TRUE(funkmelder::parseLogConfigBody("mode=verbose&melder_debug=1", mode, &melder,
                                                   clear));
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::LogMode::Verbose), static_cast<int>(mode));
  TEST_ASSERT_TRUE(melder);
  TEST_ASSERT_FALSE(clear);
}

void test_parse_log_config_json_body() {
  funkmelder::LogMode mode = funkmelder::LogMode::Verbose;
  bool melder = true;
  bool clear = false;
  TEST_ASSERT_TRUE(funkmelder::parseLogConfigBody(R"({"mode":"off","melder_debug":false,"clear":true})",
                                                  mode, &melder, clear));
  TEST_ASSERT_EQUAL(static_cast<int>(funkmelder::LogMode::Off), static_cast<int>(mode));
  TEST_ASSERT_FALSE(melder);
  TEST_ASSERT_TRUE(clear);
}

void test_gateway_back_to_back_frames() {
  funkmelder::AirRxQueue q;
  uint8_t mac[6] = {0x84, 0xF3, 0xEB, 0x99, 0xEA, 0x51};
  uint8_t info[funkmelder::kFrameSize]{};
  uint8_t occ[funkmelder::kFrameSize]{};
  funkmelder::DecodedFrame info_frame;
  info_frame.type = funkmelder::PacketType::Info;
  info_frame.node_id = macFrom("84:F3:EB:99:EA:51");
  funkmelder::encodeInfo(info_frame.node_id, 6, "v0.2.0", info);
  funkmelder::DecodedFrame occ_frame;
  occ_frame.type = funkmelder::PacketType::Heartbeat;
  occ_frame.node_id = info_frame.node_id;
  funkmelder::encodeFrame(occ_frame, occ);
  TEST_ASSERT_TRUE(q.push(mac, info, funkmelder::kFrameSize, -61));
  TEST_ASSERT_TRUE(q.push(mac, occ, funkmelder::kFrameSize, -60));
  uint8_t buffer[funkmelder::kAirCapacity];
  std::size_t len = 0;
  funkmelder::DecodedFrame decoded;
  TEST_ASSERT_TRUE(q.pop(buffer, sizeof(buffer), &len, nullptr, nullptr));
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(buffer, len, decoded));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Info),
                          static_cast<uint8_t>(decoded.type));
  TEST_ASSERT_TRUE(q.pop(buffer, sizeof(buffer), &len, nullptr, nullptr));
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(buffer, len, decoded));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Heartbeat),
                          static_cast<uint8_t>(decoded.type));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_event_log_compacts_espnow);
  RUN_TEST(test_event_log_verbose_and_overflow);
  RUN_TEST(test_air_rx_queue_drops_overflow);
  RUN_TEST(test_log_json_truncates_to_newest_in_tight_buffer);
  RUN_TEST(test_log_json_escape);
  RUN_TEST(test_parse_log_config_form_urlencoded);
  RUN_TEST(test_parse_log_config_json_body);
  RUN_TEST(test_gateway_back_to_back_frames);
  return UNITY_END();
}