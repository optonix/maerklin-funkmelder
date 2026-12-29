#include "github_fetch.hpp"

#include "funkmelder/event_log.hpp"
#include "funkmelder/github_release.hpp"
#include "funkmelder/ota_progress.hpp"
#include "funkmelder/sha256.hpp"

#include <Arduino.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <cstdio>
#include <cstdlib>

#include <esp_task_wdt.h>

namespace funkmelder {
namespace {

constexpr std::size_t kChunkBytes = 1024;
constexpr uint16_t kConnectTimeoutMs = 20000;
constexpr uint16_t kHttpClientTimeoutMs = 60000;
constexpr uint32_t kTotalDownloadTimeoutMs = 180000;
constexpr uint32_t kIdleReadTimeoutMs = 45000;
constexpr uint32_t kMinMaxAllocHeap = 40000;
constexpr std::size_t kProgressEveryBytes = 32768;

struct OtaWriterCtx {
  bool started = false;
  bool ok = true;
};

bool otaWriter(const uint8_t* data, std::size_t len, void* raw) {
  auto* ctx = static_cast<OtaWriterCtx*>(raw);
  if (!ctx->ok) {
    return false;
  }
  if (!ctx->started) {
    ctx->started = true;
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      ctx->ok = false;
      return false;
    }
  }
  if (Update.write(const_cast<uint8_t*>(data), len) != len) {
    ctx->ok = false;
    return false;
  }
  return true;
}

struct FileWriterCtx {
  File file;
  bool ok = true;
  Sha256Hasher hasher;
  bool hash = false;
};

bool fileWriter(const uint8_t* data, std::size_t len, void* raw) {
  auto* ctx = static_cast<FileWriterCtx*>(raw);
  if (!ctx->ok || !ctx->file) {
    ctx->ok = false;
    return false;
  }
  if (ctx->file.write(data, len) != len) {
    ctx->ok = false;
    return false;
  }
  if (ctx->hash) {
    ctx->hasher.update(data, len);
  }
  return true;
}

bool hexEq(const char* a, const uint8_t digest[32]) {
  if (a == nullptr || a[0] == '\0') {
    return true;
  }
  for (int i = 0; i < 32; ++i) {
    char pair[3] = {a[i * 2], a[i * 2 + 1], '\0'};
    if (pair[0] == '\0') {
      return false;
    }
    char* end = nullptr;
    const unsigned v = static_cast<unsigned>(std::strtoul(pair, &end, 16));
    if (end == pair || v > 255 || digest[i] != static_cast<uint8_t>(v)) {
      return false;
    }
  }
  return a[64] == '\0';
}

void feedWatchdog() {
  yield();
  esp_task_wdt_reset();
}

void emitLine(OtaProgressEmitFn emit, void* emit_ctx, const char* phase, int64_t bytes,
              int64_t total, const char* error, const char* version) {
  if (emit == nullptr) {
    return;
  }
  char line[256];
  if (writeOtaProgressLine(line, sizeof(line), phase, bytes, total, error, version) == 0) {
    return;
  }
  emit(emit_ctx, line);
}

bool heapOkForTls(char* error, std::size_t error_cap) {
  const uint32_t free_heap = ESP.getFreeHeap();
  const uint32_t max_alloc = ESP.getMaxAllocHeap();
  if (max_alloc >= kMinMaxAllocHeap) {
    return true;
  }
  if (error != nullptr && error_cap > 0) {
    std::snprintf(error, error_cap, "Heap zu klein (frei %u, max %u)",
                  static_cast<unsigned>(free_heap), static_cast<unsigned>(max_alloc));
  }
  return false;
}

void logFirmwareError(EventLog& log, uint32_t now_ms, const char* message) {
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error, message);
}

}  // namespace

bool streamGithubHttps(const char* url, bool (*write_chunk)(const uint8_t* data, std::size_t len,
                                                               void* ctx),
                       void* ctx, OtaProgressEmitFn emit, void* emit_ctx, std::size_t* bytes_out,
                       char* error, std::size_t error_cap, const char* connect_phase) {
  if (bytes_out != nullptr) {
    *bytes_out = 0;
  }
  if (url == nullptr || write_chunk == nullptr) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "Parameter fehlen");
    }
    return false;
  }

  if (!heapOkForTls(error, error_cap)) {
    emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
    return false;
  }

  emitLine(emit, emit_ctx, connect_phase != nullptr ? connect_phase : "connecting", -1, -1, nullptr,
           nullptr);
  feedWatchdog();

  WiFiClientSecure* tls = new WiFiClientSecure();
  HTTPClient* http = new HTTPClient();
  uint8_t* chunk = static_cast<uint8_t*>(malloc(kChunkBytes));
  if (tls == nullptr || http == nullptr || chunk == nullptr) {
    free(chunk);
    delete http;
    delete tls;
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "Speicher reservieren fehlgeschlagen");
    }
    emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
    return false;
  }

  tls->setInsecure();
  tls->setTimeout(kHttpClientTimeoutMs);
  http->setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http->setConnectTimeout(kConnectTimeoutMs);
  http->setTimeout(kHttpClientTimeoutMs);
  http->setReuse(false);

  bool ok = false;
  const uint32_t started_ms = millis();
  uint32_t last_progress_emit = 0;
  if (!http->begin(*tls, url)) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "TLS/HTTP begin fehlgeschlagen");
    }
  } else {
    feedWatchdog();
    const int code = http->GET();
    feedWatchdog();
    if (code != HTTP_CODE_OK) {
      if (error != nullptr && error_cap > 0) {
        std::snprintf(error, error_cap, "HTTP %d", code);
      }
    } else {
      NetworkClient* stream = http->getStreamPtr();
      const int content_len = http->getSize();
      const int64_t total_bytes =
          content_len > 0 ? static_cast<int64_t>(content_len) : static_cast<int64_t>(-1);
      std::size_t total = 0;
      uint32_t last_data_ms = millis();
      ok = true;
      emitLine(emit, emit_ctx, "downloading", 0,
               total_bytes > 0 ? total_bytes : 0, nullptr, nullptr);
      while (ok) {
        feedWatchdog();
        if (static_cast<uint32_t>(millis() - started_ms) > kTotalDownloadTimeoutMs) {
          ok = false;
          if (error != nullptr && error_cap > 0) {
            std::snprintf(error, error_cap, "Gesamtzeitlimit");
          }
          break;
        }
        if (stream == nullptr || stream->available() == 0) {
          if (http->connected()) {
            if (static_cast<uint32_t>(millis() - last_data_ms) > kIdleReadTimeoutMs) {
              ok = false;
              if (error != nullptr && error_cap > 0) {
                std::snprintf(error, error_cap, "Lesezeitlimit");
              }
            } else {
              delay(5);
            }
            continue;
          }
          break;
        }
        const int avail = stream->available();
        const std::size_t want = static_cast<std::size_t>(avail) > kChunkBytes
                                     ? kChunkBytes
                                     : static_cast<std::size_t>(avail);
        const std::size_t rd = stream->readBytes(chunk, want);
        if (rd == 0) {
          if (!http->connected()) {
            break;
          }
          continue;
        }
        last_data_ms = millis();
        if (!write_chunk(chunk, rd, ctx)) {
          ok = false;
          if (error != nullptr && error_cap > 0) {
            if (Update.hasError()) {
              std::snprintf(error, error_cap, "Flash: %s", Update.errorString());
            } else {
              std::snprintf(error, error_cap, "Schreiben fehlgeschlagen");
            }
          }
          break;
        }
        total += rd;
        if (total - last_progress_emit >= kProgressEveryBytes) {
          last_progress_emit = total;
          emitLine(emit, emit_ctx, "downloading",
                   static_cast<int64_t>(total),
                   total_bytes > 0 ? total_bytes : static_cast<int64_t>(total), nullptr, nullptr);
        }
      }
      if (ok && content_len > 0 && static_cast<int>(total) < content_len) {
        ok = false;
        if (error != nullptr && error_cap > 0) {
          std::snprintf(error, error_cap, "Unvollständig (%u/%d Bytes)",
                        static_cast<unsigned>(total), content_len);
        }
      }
      if (ok && bytes_out != nullptr) {
        *bytes_out = total;
      }
      if (ok) {
        emitLine(emit, emit_ctx, "downloading",
                 static_cast<int64_t>(total),
                 total_bytes > 0 ? total_bytes : static_cast<int64_t>(total), nullptr, nullptr);
      }
    }
  }

  http->end();
  free(chunk);
  delete http;
  delete tls;
  if (!ok) {
    emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
  }
  return ok;
}

bool downloadGatewayOtaFromGithub(const char* url, EventLog& log, uint32_t now_ms,
                                  OtaProgressEmitFn emit, void* emit_ctx, char* error,
                                  std::size_t error_cap, char* version_out,
                                  std::size_t version_cap) {
  if (version_out != nullptr && version_cap > 0) {
    version_out[0] = '\0';
    githubReleaseTagFromUrl(url, version_out, version_cap);
  }
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Gateway-OTA von GitHub gestartet");
  OtaWriterCtx writer{};
  std::size_t bytes = 0;
  const bool streamed =
      streamGithubHttps(url, otaWriter, &writer, emit, emit_ctx, &bytes, error, error_cap);
  if (!streamed || !writer.ok || !writer.started) {
    char line[112];
    std::snprintf(line, sizeof(line), "Gateway-OTA fehlgeschlagen: %s",
                  (error != nullptr && error_cap > 0 && error[0] != '\0') ? error : "unbekannt");
    logFirmwareError(log, now_ms, line);
    return false;
  }
  emitLine(emit, emit_ctx, "flashing", -1, -1, nullptr, version_out);
  feedWatchdog();
  if (!Update.end(true)) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "Update.end: %s", Update.errorString());
    }
    emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
    logFirmwareError(log, now_ms, error != nullptr ? error : "Update.end");
    return false;
  }
  char line[80];
  std::snprintf(line, sizeof(line), "Gateway-OTA fertig (%u Bytes)", static_cast<unsigned>(bytes));
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info, line);
  emitLine(emit, emit_ctx, "rebooting", -1, -1, nullptr, version_out);
  emitLine(emit, emit_ctx, "done", static_cast<int64_t>(bytes), static_cast<int64_t>(bytes), nullptr,
            version_out);
  return true;
}

bool downloadNodeImageFromGithub(const char* url, const char* version, const char* sha256_hex,
                                 EventLog& log, uint32_t now_ms, OtaProgressEmitFn emit,
                                 void* emit_ctx, char* error, std::size_t error_cap) {
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Knoten-Abbild von GitHub gestartet");
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Knoten-Abbild: Release prüfen");
  LittleFS.remove("/node.bin");
  FileWriterCtx writer{};
  writer.hash = sha256_hex != nullptr && sha256_hex[0] != '\0';
  writer.file = LittleFS.open("/node.bin", "w");
  if (!writer.file) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "LittleFS");
    }
    emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
    logFirmwareError(log, now_ms, "Knoten-Abbild: LittleFS open fehlgeschlagen");
    return false;
  }
  std::size_t bytes = 0;
  const bool streamed = streamGithubHttps(url, fileWriter, &writer, emit, emit_ctx, &bytes, error,
                                          error_cap, "checking");
  writer.file.close();
  if (!streamed || !writer.ok || bytes < 1024) {
    LittleFS.remove("/node.bin");
    char line[96];
    std::snprintf(line, sizeof(line), "Knoten-Abbild fehlgeschlagen: %s",
                  (error != nullptr && error_cap > 0 && error[0] != '\0') ? error : "unbekannt");
    logFirmwareError(log, now_ms, line);
    return false;
  }
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Knoten-Abbild: Herunterladen abgeschlossen");
  if (writer.hash) {
    emitLine(emit, emit_ctx, "verifying", static_cast<int64_t>(bytes),
             static_cast<int64_t>(bytes), nullptr, version);
    log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
            "Knoten-Abbild: SHA256 prüfen");
    uint8_t digest[32];
    writer.hasher.finish(digest);
    if (!hexEq(sha256_hex, digest)) {
      LittleFS.remove("/node.bin");
      if (error != nullptr && error_cap > 0) {
        std::snprintf(error, error_cap, "SHA256 stimmt nicht");
      }
      emitLine(emit, emit_ctx, "error", -1, -1, error, nullptr);
      logFirmwareError(log, now_ms, "Knoten-Abbild: SHA256 stimmt nicht");
      return false;
    }
  }
  emitLine(emit, emit_ctx, "saving", -1, -1, nullptr, version);
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Knoten-Abbild: Gespeichert");
  char line[96];
  std::snprintf(line, sizeof(line), "Knoten-Abbild gespeichert (%u Bytes, %s)",
                static_cast<unsigned>(bytes), version != nullptr ? version : "?");
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info, line);
  emitLine(emit, emit_ctx, "done", static_cast<int64_t>(bytes), static_cast<int64_t>(bytes), nullptr,
            version);
  return true;
}

}  // namespace funkmelder