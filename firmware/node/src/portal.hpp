#pragma once

#include "board.hpp"

namespace funkmelder {

// Blocks until the user saves, or until timeout_ms elapses (0 waits for a save).
// Also serves ArduinoOTA while the soft-AP is up.
void runConfigPortal(NodeConfig& config, NodeStore& store, uint32_t timeout_ms = 0);

}  // namespace funkmelder
