#include <unity.h>

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/registry.hpp"
#include "funkmelder/status_api.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

struct JsonParser {
  const char* p = nullptr;
  const char* error = nullptr;

  void skip() {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
      ++p;
    }
  }

  bool fail(const char* text) {
    if (error == nullptr) {
      error = text;
    }
    return false;
  }

  bool parseValue() {
    skip();
    if (*p == '{') {
      return parseObject();
    }
    if (*p == '[') {
      return parseArray();
    }
    if (*p == '"') {
      return parseString();
    }
    if (*p == '-' || std::isdigit(static_cast<unsigned char>(*p))) {
      return parseNumber();
    }
    if (std::strncmp(p, "true", 4) == 0) {
      p += 4;
      return true;
    }
    if (std::strncmp(p, "false", 5) == 0) {
      p += 5;
      return true;
    }
    if (std::strncmp(p, "null", 4) == 0) {
      p += 4;
      return true;
    }
    return fail("value");
  }

  bool parseString() {
    if (*p != '"') {
      return fail("string");
    }
    ++p;
    while (*p != '\0' && *p != '"') {
      const unsigned char c = static_cast<unsigned char>(*p++);
      if (c < 32) {
        return fail("control");
      }
      if (c != '\\') {
        continue;
      }
      const char esc = *p++;
      if (esc == '"' || esc == '\\' || esc == '/' || esc == 'b' || esc == 'f' || esc == 'n' ||
          esc == 'r' || esc == 't') {
        continue;
      }
      if (esc == 'u') {
        for (int i = 0; i < 4; ++i) {
          if (!std::isxdigit(static_cast<unsigned char>(*p++))) {
            return fail("unicode");
          }
        }
        continue;
      }
      return fail("escape");
    }
    if (*p != '"') {
      return fail("unterminated");
    }
    ++p;
    return true;
  }

  bool parseNumber() {
    if (*p == '-') {
      ++p;
    }
    if (*p == '0') {
      ++p;
    } else if (std::isdigit(static_cast<unsigned char>(*p))) {
      while (std::isdigit(static_cast<unsigned char>(*p))) {
        ++p;
      }
    } else {
      return fail("number");
    }
    if (*p == '.') {
      ++p;
      if (!std::isdigit(static_cast<unsigned char>(*p))) {
        return fail("fraction");
      }
      while (std::isdigit(static_cast<unsigned char>(*p))) {
        ++p;
      }
    }
    if (*p == 'e' || *p == 'E') {
      ++p;
      if (*p == '+' || *p == '-') {
        ++p;
      }
      if (!std::isdigit(static_cast<unsigned char>(*p))) {
        return fail("exponent");
      }
      while (std::isdigit(static_cast<unsigned char>(*p))) {
        ++p;
      }
    }
    return true;
  }

  bool parseArray() {
    ++p;
    skip();
    if (*p == ']') {
      ++p;
      return true;
    }
    while (true) {
      if (!parseValue()) {
        return false;
      }
      skip();
      if (*p == ']') {
        ++p;
        return true;
      }
      if (*p != ',') {
        return fail("array");
      }
      ++p;
    }
  }

  bool parseObject() {
    ++p;
    skip();
    if (*p == '}') {
      ++p;
      return true;
    }
    while (true) {
      skip();
      if (!parseString()) {
        return false;
      }
      skip();
      if (*p != ':') {
        return fail("colon");
      }
      ++p;
      if (!parseValue()) {
        return false;
      }
      skip();
      if (*p == '}') {
        ++p;
        return true;
      }
      if (*p != ',') {
        return fail("object");
      }
      ++p;
    }
  }
};

bool parseJson(const char* text, const char** error) {
  if (text == nullptr) {
    if (error != nullptr) {
      *error = "null";
    }
    return false;
  }
  JsonParser parser;
  parser.p = text;
  if (!parser.parseValue()) {
    if (error != nullptr) {
      *error = parser.error;
    }
    return false;
  }
  parser.skip();
  if (*parser.p != '\0') {
    if (error != nullptr) {
      *error = "trailing";
    }
    return false;
  }
  return true;
}

void assertValidJson(const char* text) {
  const char* error = nullptr;
  if (!parseJson(text, &error)) {
    char message[160];
    std::snprintf(message, sizeof(message), "invalid JSON (%s): %s", error == nullptr ? "?" : error,
                  text == nullptr ? "" : text);
    TEST_FAIL_MESSAGE(message);
  }
}

funkmelder::MacAddress macWith(uint8_t last) {
  funkmelder::MacAddress mac{};
  mac.bytes[0] = 0xAA;
  mac.bytes[1] = 0xBB;
  mac.bytes[2] = 0xCC;
  mac.bytes[3] = 0xDD;
  mac.bytes[4] = 0xEE;
  mac.bytes[5] = last;
  return mac;
}

funkmelder::SnapshotFields sampleFields() {
  funkmelder::SnapshotFields fields;
  fields.gateway_channel = 6;
  fields.learn = true;
  fields.learn_remaining_ms = 1200;
  fields.firmware = "v0.1.2";
  fields.board = "esp32dev";
  fields.ip = "192.168.178.183";
  fields.ssid = "Anlage";
  fields.z21_port = 21105;
  fields.z21_clients = 1;
  fields.password_set = false;
  return fields;
}

}  // namespace

void test_json_parser_rejects_old_snapshot_splice() {
  const char* broken =
      "{\"gateway_channel\":6,\"learn\":true,\"learn_remaining_ms\":1,\"firmware\":\"v0.1.1\","
      "\"ip\":\"192.168.178.183\",\"ssid\":\"Anlage\",\"z21_port\":21105,\"z21_clients\":0,"
      "\"password_set\":false,\"nodes\":[]},\"candidates\":[]}";
  const char* error = nullptr;
  TEST_ASSERT_FALSE(parseJson(broken, &error));
}

void test_empty_snapshot_is_valid_json() {
  funkmelder::NodeRegistry registry;
  char json[2048];
  const funkmelder::SnapshotFields fields = sampleFields();
  TEST_ASSERT_TRUE(
      funkmelder::writeSnapshotJson(registry, fields, nullptr, 0, 1000, json, sizeof(json)) > 0);
  assertValidJson(json);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"nodes\":[]"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"candidates\":[]"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"board\":\"esp32dev\""));
  TEST_ASSERT_NULL(std::strstr(json, "]},\"candidates\""));
}

void test_populated_snapshot_is_valid_json() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 2, "Ost"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 3, 1, "West"));
  registry.findMutable(macWith(1))->last_seen_ms = 900;
  registry.findMutable(macWith(1))->last_mask = 0x01;
  registry.findMutable(macWith(1))->last_rssi = -61;
  std::snprintf(registry.findMutable(macWith(1))->fw_version,
                sizeof(registry.findMutable(macWith(1))->fw_version), "v0.1.1");

  funkmelder::SnapshotCandidate candidates[2];
  candidates[0].mac = macWith(9);
  candidates[0].rssi = -70;
  candidates[0].channel = 6;
  candidates[0].age_ms = 400;
  candidates[1].mac = macWith(10);
  candidates[1].rssi = -80;
  candidates[1].channel = 6;
  candidates[1].age_ms = 800;

  char json[4096];
  const funkmelder::SnapshotFields fields = sampleFields();
  TEST_ASSERT_TRUE(
      funkmelder::writeSnapshotJson(registry, fields, candidates, 2, 1000, json, sizeof(json)) > 0);
  assertValidJson(json);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"mac\":\"AA:BB:CC:DD:EE:01\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"mac\":\"AA:BB:CC:DD:EE:09\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"candidates\":["));
}

void test_snapshot_escapes_ssid_and_node_names() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(3), 8, 1, "A\"B\\C"));
  TEST_ASSERT_TRUE(registry.setMeta(macWith(3), nullptr, "Gleis \"3\""));

  funkmelder::SnapshotFields fields = sampleFields();
  fields.ssid = "Hof\"netz\\1";
  fields.firmware = "dev\"x";
  char json[4096];
  TEST_ASSERT_TRUE(
      funkmelder::writeSnapshotJson(registry, fields, nullptr, 0, 50, json, sizeof(json)) > 0);
  assertValidJson(json);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"ssid\":\"Hof\\\"netz\\\\1\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"name\":\"A\\\"B\\\\C\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"note\":\"Gleis \\\"3\\\"\""));
}

void test_node_json_reports_seen_raw_and_learned_age() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(5), 20, 1, "Sued"));
  funkmelder::NodeRecord* node = registry.findMutable(macWith(5));
  TEST_ASSERT_NOT_NULL(node);
  node->learned_ms = 1000;
  node->last_seen_ms = 1500;
  node->last_mask = 0x01;
  node->raw_valid = true;
  node->raw_mask = 0x00;
  node->occupy_count = 4;
  node->release_count = 3;
  node->last_wifi_channel = 1;
  node->last_rssi = -60;
  node->vcc_mv = 3300;

  char json[2048];
  TEST_ASSERT_TRUE(funkmelder::writeNodesJson(registry, 1, 2500, json, sizeof(json)) > 0);
  assertValidJson(json);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"seen\":true"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"raw\":0"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"raw_valid\":true"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"mask\":1"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"occupy_n\":4"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"release_n\":3"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"learned\":true"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"learned_age_ms\":1500"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"channel_mismatch\":false"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"age_ms\":1000"));

  TEST_ASSERT_TRUE(funkmelder::writeNodesJson(registry, 6, 2500, json, sizeof(json)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"channel_mismatch\":true"));

  node->last_wifi_channel = 0;
  TEST_ASSERT_TRUE(funkmelder::writeNodesJson(registry, 6, 2500, json, sizeof(json)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"channel_mismatch\":false"));

  node->learned_ms = 1000;
  TEST_ASSERT_TRUE(funkmelder::writeNodesJson(registry, 1, 1000 + 600000, json, sizeof(json)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"learned_age_ms\":600000"));
}

void test_nodes_feedback_and_backup_are_valid_json() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(4), 12, 1, "Sued"));
  char nodes[2048];
  TEST_ASSERT_TRUE(funkmelder::writeNodesJson(registry, 6, 10, nodes, sizeof(nodes)) > 0);
  assertValidJson(nodes);

  funkmelder::FeedbackModel feedback;
  TEST_ASSERT_TRUE(feedback.set(1, true));
  char body[256];
  TEST_ASSERT_TRUE(funkmelder::writeFeedbackJson(feedback, body, sizeof(body)) > 0);
  assertValidJson(body);

  char backup[1024];
  TEST_ASSERT_TRUE(funkmelder::writeMappingBackup(registry, backup, sizeof(backup)) > 0);
  assertValidJson(backup);
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_json_parser_rejects_old_snapshot_splice);
  RUN_TEST(test_empty_snapshot_is_valid_json);
  RUN_TEST(test_populated_snapshot_is_valid_json);
  RUN_TEST(test_snapshot_escapes_ssid_and_node_names);
  RUN_TEST(test_node_json_reports_seen_raw_and_learned_age);
  RUN_TEST(test_nodes_feedback_and_backup_are_valid_json);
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
