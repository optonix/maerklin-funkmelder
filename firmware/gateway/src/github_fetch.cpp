#include "github_fetch.hpp"

#include "funkmelder/event_log.hpp"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFiClientSecure.h>

#include <cstdio>

namespace funkmelder {
namespace {

constexpr std::size_t kChunkBytes = 1024;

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
  return true;
}

}  // namespace

bool streamGithubHttps(const char* url, bool (*write_chunk)(const uint8_t* data, std::size_t len,
                                                               void* ctx),
                       void* ctx, std::size_t* bytes_out, char* error, std::size_t error_cap) {
  if (bytes_out != nullptr) {
    *bytes_out = 0;
  }
  if (url == nullptr || write_chunk == nullptr) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "parameter");
    }
    return false;
  }

  WiFiClientSecure* tls = new WiFiClientSecure();
  HTTPClient* http = new HTTPClient();
  uint8_t* chunk = new uint8_t[kChunkBytes];
  if (tls == nullptr || http == nullptr || chunk == nullptr) {
    delete[] chunk;
    delete http;
    delete tls;
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "speicher");
    }
    return false;
  }

  tls->setInsecure();
  http->setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  bool ok = false;
  if (!http->begin(*tls, url)) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "verbindung");
    }
  } else {
    const int code = http->GET();
    if (code != HTTP_CODE_OK) {
      if (error != nullptr && error_cap > 0) {
        std::snprintf(error, error_cap, "HTTP %d", code);
      }
    } else {
      WiFiClient* stream = http->getStreamPtr();
      std::size_t total = 0;
      ok = true;
      while (ok && (http->connected() || (stream != nullptr && stream->available()))) {
        if (stream == nullptr || stream->available() == 0) {
          delay(1);
          continue;
        }
        const int avail = stream->available();
        const std::size_t want =
            static_cast<std::size_t>(avail) > kChunkBytes ? kChunkBytes : static_cast<std::size_t>(avail);
        const std::size_t rd = stream->readBytes(chunk, want);
        if (rd == 0) {
          break;
        }
        if (!write_chunk(chunk, rd, ctx)) {
          ok = false;
          if (error != nullptr && error_cap > 0) {
            std::snprintf(error, error_cap, "schreiben");
          }
          break;
        }
        total += rd;
      }
      if (ok && bytes_out != nullptr) {
        *bytes_out = total;
      }
    }
  }

  http->end();
  delete[] chunk;
  delete http;
  delete tls;
  return ok;
}

bool downloadGatewayOtaFromGithub(const char* url, EventLog& log, uint32_t now_ms, char* error,
                                  std::size_t error_cap) {
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Gateway-OTA von GitHub gestartet");
  OtaWriterCtx writer{};
  std::size_t bytes = 0;
  const bool streamed =
      streamGithubHttps(url, otaWriter, &writer, &bytes, error, error_cap);
  if (!streamed || !writer.ok || !writer.started) {
    char line[96];
    std::snprintf(line, sizeof(line), "Gateway-OTA fehlgeschlagen: %s",
                  (error != nullptr && error_cap > 0 && error[0] != '\0') ? error : "unbekannt");
    log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error, line);
    return false;
  }
  if (!Update.end(true)) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "Update.end");
    }
    log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error,
            "Gateway-OTA: Update.end fehlgeschlagen");
    return false;
  }
  char line[80];
  std::snprintf(line, sizeof(line), "Gateway-OTA fertig (%u Bytes)", static_cast<unsigned>(bytes));
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info, line);
  return true;
}

bool downloadNodeImageFromGithub(const char* url, const char* version, EventLog& log,
                                 uint32_t now_ms, char* error, std::size_t error_cap) {
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
          "Knoten-Abbild von GitHub gestartet");
  LittleFS.remove("/node.bin");
  FileWriterCtx writer{};
  writer.file = LittleFS.open("/node.bin", "w");
  if (!writer.file) {
    if (error != nullptr && error_cap > 0) {
      std::snprintf(error, error_cap, "littlefs");
    }
    log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error,
            "Knoten-Abbild: LittleFS open fehlgeschlagen");
    return false;
  }
  std::size_t bytes = 0;
  const bool streamed =
      streamGithubHttps(url, fileWriter, &writer, &bytes, error, error_cap);
  writer.file.close();
  if (!streamed || !writer.ok || bytes < 1024) {
    LittleFS.remove("/node.bin");
    char line[96];
    std::snprintf(line, sizeof(line), "Knoten-Abbild fehlgeschlagen: %s",
                  (error != nullptr && error_cap > 0 && error[0] != '\0') ? error : "unbekannt");
    log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error, line);
    return false;
  }
  char line[96];
  std::snprintf(line, sizeof(line), "Knoten-Abbild gespeichert (%u Bytes, %s)",
                static_cast<unsigned>(bytes), version != nullptr ? version : "?");
  log.add(now_ms, LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info, line);
  return true;
}

}  // namespace funkmelder