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

}  // namespace funkmelder
