#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// One NDJSON object per line (no newline). Returns 0 if cap is too small.
std::size_t writeOtaProgressLine(char* out, std::size_t cap, const char* phase, int64_t bytes,
                                 int64_t total, const char* error, const char* version);

}  // namespace funkmelder