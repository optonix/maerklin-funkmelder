#pragma once

#include "funkmelder/config.hpp"

namespace funkmelder {

// Joins the gateway OTA access point, pulls /firmware/node.bin and reboots.
// Returns false when the transfer fails; the caller then resumes ESP-NOW.
bool runNodeOta(const NodeConfig& config);

}  // namespace funkmelder
