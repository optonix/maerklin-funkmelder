#pragma once

#include "funkmelder/feedback_model.hpp"
#include "funkmelder/mac.hpp"
#include "funkmelder/registry.hpp"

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

enum class NodeHealth : uint8_t { Ok, Gaps, Stale };
NodeHealth nodeHealth(const NodeRecord& node, uint32_t now_ms, uint32_t stale_after_ms = 120000);

struct MappingNode {
  MacAddress mac{};
  uint16_t base = 0;
  uint8_t channels = 0;
  char name[24]{};
  char note[32]{};
};

// Backup is the JSON object {"version":1,"nodes":[{mac,name,note,base,channels}]}.
std::size_t writeMappingBackup(const NodeRegistry& registry, char* out, std::size_t cap);
bool restoreMappingBackup(NodeRegistry& registry, const char* json, char* error, std::size_t error_cap);

}  // namespace funkmelder
