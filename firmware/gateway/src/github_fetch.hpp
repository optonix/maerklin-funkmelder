#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

class EventLog;

using OtaProgressEmitFn = void (*)(void* ctx, const char* line);

// Streams a GitHub release asset (302 redirects to release-assets.githubusercontent.com).
// WiFiClientSecure uses setInsecure() — no CA bundle is embedded in the firmware image.
bool streamGithubHttps(const char* url, bool (*write_chunk)(const uint8_t* data, std::size_t len,
                                                               void* ctx),
                       void* ctx, OtaProgressEmitFn emit, void* emit_ctx, std::size_t* bytes_out,
                       char* error, std::size_t error_cap, const char* connect_phase = "connecting");

bool downloadGatewayOtaFromGithub(const char* url, EventLog& log, uint32_t now_ms,
                                  OtaProgressEmitFn emit, void* emit_ctx, char* error,
                                  std::size_t error_cap, char* version_out, std::size_t version_cap);

bool downloadNodeImageFromGithub(const char* url, const char* version, const char* sha256_hex,
                                 EventLog& log, uint32_t now_ms, OtaProgressEmitFn emit,
                                 void* emit_ctx, char* error, std::size_t error_cap);

}  // namespace funkmelder