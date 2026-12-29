#pragma once

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/mac.hpp"
#include "funkmelder/node_image_job.hpp"
#include "funkmelder/registry.hpp"

#include <climits>
#include <cstddef>
#include <cstdint>

namespace funkmelder {

struct NodeAssignment {
  MacAddress mac{};
  uint16_t base_address = 0;
  uint8_t channel_count = 0;
  char name[24]{};
  bool forget = false;
};

// Accepts a JSON object {"mac","base","channels","name","forget"} or an
// application/x-www-form-urlencoded body with the same keys.
bool parseAssignment(const char* body, NodeAssignment& out);

std::size_t writeNodesJson(const NodeRegistry& registry, uint8_t gateway_channel, uint32_t now_ms,
                           char* out, std::size_t cap);
std::size_t writeFeedbackJson(const FeedbackModel& feedback, char* out, std::size_t cap);

struct SnapshotFields {
  uint8_t gateway_channel = 0;
  bool learn = false;
  uint32_t learn_remaining_ms = 0;
  const char* firmware = "";
  const char* board = "";
  const char* ip = "";
  const char* ssid = "";
  uint16_t z21_port = 0;
  uint16_t z21_clients = 0;
  bool password_set = false;
};

struct SnapshotCandidate {
  MacAddress mac{};
  int8_t rssi = 0;
  uint8_t channel = 0;
  uint32_t age_ms = 0;
};

// Full UI snapshot: gateway fields, node list, and learn-mode candidates.
std::size_t writeSnapshotJson(const NodeRegistry& registry, const SnapshotFields& fields,
                              const SnapshotCandidate* candidates, std::size_t candidate_count,
                              uint32_t now_ms, char* out, std::size_t cap);

struct FirmwareJsonFields {
  const char* gateway_version = "";
  const char* board = "";
  const char* target_version = "";
  bool image_ready = false;
  bool busy = false;
  uint32_t now_ms = 0;
  const NodeImageJob* node_image = nullptr;
};

std::size_t writeFirmwareJson(const NodeRegistry& registry, const FirmwareQueue& queue,
                              const FirmwareJsonFields& fields, char* out, std::size_t cap);

enum class NodeHealth : uint8_t { Ok, Gaps, Stale };
NodeHealth nodeHealth(const NodeRecord& node, uint32_t now_ms, uint32_t stale_after_ms = 120000,
                      uint16_t gaps_hour = UINT16_MAX);

struct MappingNode {
  MacAddress mac{};
  uint16_t base = 0;
  uint8_t channels = 0;
  char name[24]{};
  char note[32]{};
};

// Backup v1: {"version":1,"nodes":[...]}.
// Backup v2 adds "secret" (confidential). Import accepts both.
std::size_t writeMappingBackup(const NodeRegistry& registry, char* out, std::size_t cap);
std::size_t writeMappingBackup(const NodeRegistry& registry, const char* secret, char* out,
                               std::size_t cap);
bool restoreMappingBackup(NodeRegistry& registry, const char* json, char* error,
                          std::size_t error_cap);
bool restoreMappingBackup(NodeRegistry& registry, const char* json, char* error,
                          std::size_t error_cap, char* secret_out, std::size_t secret_cap);

}  // namespace funkmelder
