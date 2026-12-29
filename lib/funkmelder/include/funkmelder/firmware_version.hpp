#pragma once

#include <cstddef>

namespace funkmelder {

// Strips legacy broadcast suffixes glued onto the version tag (e.g. "dev+bc").
void normalizeFirmwareTag(const char* input, char* output, std::size_t output_cap);

// True when both tags denote the same firmware after normalization.
bool firmwareVersionsMatch(const char* installed, const char* target);

// True when installed firmware is at least major.minor.patch (e.g. 0.3.0).
bool firmwareVersionAtLeast(const char* installed, int major, int minor, int patch);

}  // namespace funkmelder