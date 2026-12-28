#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

class EventLog;

// Streams a GitHub release asset (follows redirects to release-assets.githubusercontent.com).
// WiFiClientSecure uses setInsecure() — no CA bundle is embedded in the firmware image.
bool streamGithubHttps(const char* url, bool (*write_chunk)(const uint8_t* data, std::size_t len,
                                                               void* ctx),
                       void* ctx, std::size_t* bytes_out, char* error, std::size_t error_cap);

bool downloadGatewayOtaFromGithub(const char* url, EventLog& log, uint32_t now_ms, char* error,
                                  std::size_t error_cap);

bool downloadNodeImageFromGithub(const char* url, const char* version, EventLog& log,
                                 uint32_t now_ms, char* error, std::size_t error_cap);

}  // namespace funkmelder