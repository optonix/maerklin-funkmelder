#pragma once

#include "funkmelder/firmware_queue.hpp"
#include "funkmelder/registry.hpp"

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// Human-readable German line for the gateway UI (single line).
std::size_t formatNodeOtaUiLine(const NodeRegistry& registry, const NodeUpdateSlot& slot,
                                uint32_t now_ms, char* out, std::size_t cap);

// Short NDJSON fragment fields merged into /api/firmware node entries: phase, detail,
// bytes, total, elapsed_ms.
bool appendNodeOtaJsonExtras(const NodeUpdateSlot& slot, uint32_t now_ms, char* out,
                             std::size_t cap, std::size_t& used);

const char* nodeOtaPhaseName(NodeOtaPhase phase);

}  // namespace funkmelder