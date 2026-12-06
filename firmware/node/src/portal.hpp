#pragma once

#include "board.hpp"

namespace funkmelder {

// Blocks until the user saves a config, then restarts into normal mode.
// Also serves ArduinoOTA while the soft-AP is up.
void runConfigPortal(NodeConfig& config, NodeStore& store);

}  // namespace funkmelder
