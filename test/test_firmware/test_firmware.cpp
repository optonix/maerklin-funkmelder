#include <unity.h>

#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/node_ota_status.hpp"
#include "funkmelder/protocol.hpp"
#include "funkmelder/live_event.hpp"
#include "funkmelder/status_api.hpp"

#include <cstdio>
#include <cstring>

namespace {

funkmelder::MacAddress macWith(uint8_t last) {
  funkmelder::MacAddress mac{};
  mac.bytes[5] = last;
  return mac;
}

}  // namespace

void test_queue_runs_one_node_at_a_time_and_times_out() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "A"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 2, 1, "B"));
  std::snprintf(registry.findMutable(macWith(1))->fw_version,
                sizeof(registry.findMutable(macWith(1))->fw_version), "v0.1.2");
  std::snprintf(registry.findMutable(macWith(2))->fw_version,
                sizeof(registry.findMutable(macWith(2))->fw_version), "v0.1.2");

  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.1.3");
  TEST_ASSERT_EQUAL_UINT(2, queue.enqueueOutdated(registry, 1000));
  TEST_ASSERT_TRUE(queue.poll(1000, registry));
  funkmelder::MacAddress active{};
  TEST_ASSERT_TRUE(queue.activeMac(active));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Updating),
                          static_cast<uint8_t>(queue.stateOf(active)));
  const funkmelder::MacAddress first = active;
  const funkmelder::MacAddress second = first.bytes[5] == 1 ? macWith(2) : macWith(1);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Queued),
                          static_cast<uint8_t>(queue.stateOf(second)));

  queue.noteNodeVersion(first, "v0.1.3", 2000);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::Canary),
                          static_cast<uint8_t>(queue.otaPhaseOf(first)));
  queue.noteNodeContact(first, 2000 + funkmelder::FirmwareQueue::kCanaryMs);
  TEST_ASSERT_TRUE(queue.poll(2000 + funkmelder::FirmwareQueue::kCanaryMs, registry));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Done),
                          static_cast<uint8_t>(queue.stateOf(first)));
  TEST_ASSERT_TRUE(queue.activeMac(active));
  TEST_ASSERT_TRUE(active == second);

  TEST_ASSERT_FALSE(queue.poll(2000 + funkmelder::FirmwareQueue::kCanaryMs +
                                   funkmelder::FirmwareQueue::kUpdateTimeoutMs,
                               registry));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Error),
                          static_cast<uint8_t>(queue.stateOf(second)));
  TEST_ASSERT_FALSE(queue.busy());
}

void test_update_command_sent_once_per_phase() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac = macWith(9);
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 1, "N"));
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.2.8");
  TEST_ASSERT_TRUE(queue.enqueue(mac, 1));
  queue.poll(1, registry);
  TEST_ASSERT_TRUE(queue.wantsUpdate(mac));
  queue.noteCommandSent(mac, 10, true);
  TEST_ASSERT_FALSE(queue.wantsUpdate(mac));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::AwaitingNode),
                          static_cast<uint8_t>(queue.otaPhaseOf(mac)));
}

void test_enqueue_resets_stuck_updating_without_mid_flight() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac = macWith(7);
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 1, "N"));
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.2.8");
  TEST_ASSERT_TRUE(queue.enqueue(mac, 1));
  queue.poll(1, registry);
  queue.noteCommandSent(mac, 5, true);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::AwaitingNode),
                          static_cast<uint8_t>(queue.otaPhaseOf(mac)));
  TEST_ASSERT_TRUE(queue.enqueue(mac, 100));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::WaitContact),
                          static_cast<uint8_t>(queue.otaPhaseOf(mac)));
  TEST_ASSERT_EQUAL_UINT16(0, queue.find(mac)->command_attempts);
  TEST_ASSERT_TRUE(queue.wantsUpdate(mac));
}

void test_dev_reported_version_still_targets_update() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac = macWith(8);
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 1, "Old"));
  std::snprintf(registry.findMutable(mac)->fw_version,
                sizeof(registry.findMutable(mac)->fw_version), "dev");
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.2.8");
  TEST_ASSERT_TRUE(queue.enqueue(mac, 10));
  queue.poll(10, registry);
  queue.noteNodeVersion(mac, "dev", 20);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Updating),
                          static_cast<uint8_t>(queue.stateOf(mac)));
  TEST_ASSERT_TRUE(queue.wantsUpdate(mac));
}

void test_ap_open_before_heartbeat_still_wants_update() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac = macWith(11);
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 1, "N"));
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.2.10");
  TEST_ASSERT_TRUE(queue.enqueue(mac, 1));
  queue.poll(1, registry);
  queue.noteOtaApOpen(5);
  const funkmelder::NodeUpdateSlot* slot = queue.find(mac);
  TEST_ASSERT_NOT_NULL(slot);
  TEST_ASSERT_TRUE(slot->ota_ap_open);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeOtaPhase::WaitContact),
                          static_cast<uint8_t>(queue.otaPhaseOf(mac)));
  TEST_ASSERT_TRUE(queue.wantsUpdate(mac));
  queue.noteCommandSent(mac, 20, true);
  TEST_ASSERT_FALSE(queue.wantsUpdate(mac));
}

void test_retry_after_awaiting_timeout_sends_again_up_to_max() {
  funkmelder::NodeRegistry registry;
  funkmelder::MacAddress mac = macWith(12);
  TEST_ASSERT_TRUE(registry.assign(mac, 1, 1, "N"));
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.2.10");
  TEST_ASSERT_TRUE(queue.enqueue(mac, 1000));
  queue.poll(1000, registry);
  queue.noteOtaApOpen(1001);
  uint32_t t = 1010;
  for (unsigned i = 0; i < funkmelder::FirmwareQueue::kMaxCommandDeliveries; ++i) {
    TEST_ASSERT_TRUE(queue.wantsUpdate(mac));
    queue.noteCommandSent(mac, t, true);
    TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(i + 1), queue.find(mac)->command_attempts);
    t += funkmelder::FirmwareQueue::kContactTimeoutMs + 1;
    queue.poll(t, registry);
  }
  TEST_ASSERT_FALSE(queue.wantsUpdate(mac));
  t += funkmelder::FirmwareQueue::kContactTimeoutMs + 1;
  queue.poll(t, registry);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::NodeUpdateState::Error),
                          static_cast<uint8_t>(queue.stateOf(mac)));
}

void test_encode_info_carries_firmware_label() {
  funkmelder::MacAddress mac = macWith(4);
  uint8_t raw[funkmelder::kFrameSize];
  TEST_ASSERT_TRUE(funkmelder::encodeInfo(mac, 6, "v0.2.9", raw));
  funkmelder::DecodedFrame frame;
  TEST_ASSERT_TRUE(funkmelder::decodeFrame(raw, funkmelder::kFrameSize, frame));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(funkmelder::PacketType::Info),
                          static_cast<uint8_t>(frame.type));
  TEST_ASSERT_EQUAL_STRING("v0.2.9", frame.info_text);
}

void test_live_event_json() {
  funkmelder::LiveEvent ev{};
  ev.type = funkmelder::LiveEventType::Occupancy;
  ev.mac.bytes[5] = 0x42;
  ev.mask = 0x03;
  ev.rssi = -55;
  ev.vcc_mv = 3100;
  ev.ts_ms = 99;
  char json[160];
  TEST_ASSERT_TRUE(funkmelder::writeLiveEventJson(ev, json, sizeof(json)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"type\":\"occupancy\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"mask\":3"));
}

void test_node_image_job_json_fragment() {
  funkmelder::NodeImageJob job;
  job.beginGithub("v0.2.11");
  job.setProgress(1024, 4096);
  char json[256];
  std::snprintf(json, sizeof(json), "{\"nodes\":[]");
  std::size_t used = job.appendJson(json, sizeof(json), std::strlen(json));
  TEST_ASSERT_TRUE(used > std::strlen("{\"nodes\":[]"));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"node_image\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"phase\":\"checking\""));
}

void test_enqueue_outdated_skips_unknown_version() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "Known"));
  TEST_ASSERT_TRUE(registry.assign(macWith(2), 2, 1, "Old"));
  std::snprintf(registry.findMutable(macWith(2))->fw_version,
                sizeof(registry.findMutable(macWith(2))->fw_version), "v0.1.2");

  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.3.1");
  TEST_ASSERT_EQUAL_UINT(1, queue.enqueueOutdated(registry, 1));
  TEST_ASSERT_EQUAL_UINT16(1, queue.lastFleetSkippedUnknown());
}

void test_success_ota_ui_line_does_not_grow_with_time() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(1), 1, 1, "N"));
  funkmelder::NodeUpdateSlot slot;
  slot.mac = macWith(1);
  slot.started_ms = 1000;
  slot.state = funkmelder::NodeUpdateState::Done;
  slot.ota_phase = funkmelder::NodeOtaPhase::Success;
  slot.finished_ms = 50000;
  slot.finished_duration_ms = 49000;
  std::snprintf(slot.result_version, sizeof(slot.result_version), "v0.3.1");

  char early[160];
  char late[160];
  TEST_ASSERT_GREATER_THAN(0, funkmelder::formatNodeOtaUiLine(registry, slot, 60000, early, sizeof(early)));
  TEST_ASSERT_GREATER_THAN(0, funkmelder::formatNodeOtaUiLine(registry, slot, 600000, late, sizeof(late)));
  TEST_ASSERT_EQUAL_STRING(early, late);
}

void test_firmware_json_lists_update_status() {
  funkmelder::NodeRegistry registry;
  TEST_ASSERT_TRUE(registry.assign(macWith(3), 4, 1, "Hof"));
  std::snprintf(registry.findMutable(macWith(3))->fw_version,
                sizeof(registry.findMutable(macWith(3))->fw_version), "v0.1.2");
  funkmelder::FirmwareQueue queue;
  queue.setImageReady(true);
  queue.setTargetVersion("v0.1.3");
  TEST_ASSERT_TRUE(queue.enqueue(macWith(3), 10));
  queue.poll(10, registry);

  funkmelder::FirmwareJsonFields fields;
  fields.gateway_version = "v0.1.3";
  fields.board = "esp32dev";
  fields.target_version = "v0.1.3";
  fields.image_ready = true;
  fields.busy = true;
  char json[1024];
  TEST_ASSERT_TRUE(funkmelder::writeFirmwareJson(registry, queue, fields, json, sizeof(json)) > 0);
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"status\":\"updating\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"board\":\"esp32dev\""));
  TEST_ASSERT_NOT_NULL(std::strstr(json, "\"image_ready\":true"));
}

int runTests() {
  UNITY_BEGIN();
  RUN_TEST(test_queue_runs_one_node_at_a_time_and_times_out);
  RUN_TEST(test_update_command_sent_once_per_phase);
  RUN_TEST(test_enqueue_resets_stuck_updating_without_mid_flight);
  RUN_TEST(test_dev_reported_version_still_targets_update);
  RUN_TEST(test_ap_open_before_heartbeat_still_wants_update);
  RUN_TEST(test_retry_after_awaiting_timeout_sends_again_up_to_max);
  RUN_TEST(test_encode_info_carries_firmware_label);
  RUN_TEST(test_live_event_json);
  RUN_TEST(test_node_image_job_json_fragment);
  RUN_TEST(test_enqueue_outdated_skips_unknown_version);
  RUN_TEST(test_success_ota_ui_line_does_not_grow_with_time);
  RUN_TEST(test_firmware_json_lists_update_status);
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
