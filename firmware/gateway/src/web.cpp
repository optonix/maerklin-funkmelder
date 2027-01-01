#include "web.hpp"

#include "board.hpp"
#include "github_fetch.hpp"
#include "funkmelder/github_release.hpp"
#include "funkmelder/log_api.hpp"
#include "funkmelder/live_event.hpp"
#include "funkmelder/ota_progress.hpp"
#include "funkmelder/key_rollover.hpp"
#include "funkmelder/secret_util.hpp"
#include "funkmelder/status_api.hpp"
#include "ui_gz.hpp"
#include "version.hpp"
#include "wifi_uplink.hpp"

#include <LittleFS.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <MD5Builder.h>
#include <esp_system.h>
#include <esp_wifi.h>

#include <cstdio>
#include <cstring>

#if !defined(FUNKMELDER_GATEWAY_WIFI)
#include <ETH.h>
#endif

namespace funkmelder {
namespace {

constexpr std::size_t kJsonCap = 24576;
constexpr uint32_t kSnapshotPushMs = 5000;

uint8_t liveRadioChannel(uint8_t fallback) {
  uint8_t primary = 0;
  wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
  if (esp_wifi_get_channel(&primary, &second) == ESP_OK && primary >= 1 && primary <= 13) {
    return primary;
  }
  return fallback;
}

bool pullJsonString(const char* line, const char* key, char* out, std::size_t cap) {
  if (line == nullptr || key == nullptr || out == nullptr || cap == 0) {
    return false;
  }
  char pattern[24];
  std::snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
  const char* start = std::strstr(line, pattern);
  if (start == nullptr) {
    return false;
  }
  start += std::strlen(pattern);
  std::size_t i = 0;
  while (start[i] != '\0' && start[i] != '"' && i + 1 < cap) {
    out[i] = start[i];
    ++i;
  }
  out[i] = '\0';
  return i > 0;
}

bool pullJsonInt64(const char* line, const char* key, int64_t* value) {
  if (line == nullptr || key == nullptr || value == nullptr) {
    return false;
  }
  char pattern[24];
  std::snprintf(pattern, sizeof(pattern), "\"%s\":", key);
  const char* start = std::strstr(line, pattern);
  if (start == nullptr) {
    return false;
  }
  start += std::strlen(pattern);
  char* end = nullptr;
  *value = std::strtoll(start, &end, 10);
  return end != start;
}

}  // namespace

StatusSite::StatusSite(GatewayApplication& app, EventLog& log, GatewayRadio* radio,
                       uint8_t espnow_channel)
    : app_(app), log_(log), radio_(radio), espnow_channel_(espnow_channel) {}

bool StatusSite::guard() {
  if (admin_.authorized(server_.header("X-Token").c_str())) {
    return true;
  }
  server_.send(401, "application/json", "{\"error\":\"login\"}");
  return false;
}

void StatusSite::sendJson(int code, const char* body) {
  server_.send(code, "application/json; charset=utf-8", body == nullptr ? "{}" : body);
}

void StatusSite::begin() {
  char password[64];
  WifiUplink uplink;
  if (uplink.loadAdminPassword(password, sizeof(password))) {
    admin_.setPassword(password);
  }
  const char* headers[] = {"X-Token"};
  server_.collectHeaders(headers, 1);
  server_.on("/", HTTP_GET, [this]() { serveUi(); });
  server_.on("/api/snapshot", HTTP_GET, [this]() { handleSnapshot(); });
  server_.on("/api/nodes", HTTP_GET, [this]() { handleNodes(); });
  server_.on("/api/feedback", HTTP_GET, [this]() { handleFeedback(); });
  server_.on("/api/export", HTTP_GET, [this]() {
    if (guard()) handleExport();
  });
  server_.on("/api/secret", HTTP_GET, [this]() {
    if (guard()) handleSecretGet();
  });
  server_.on("/api/key", HTTP_GET, [this]() { handleKeyStatus(); });
  server_.on("/api/key/rollover", HTTP_POST, [this]() {
    if (guard()) handleKeyRollover();
  });
  server_.on("/api/login", HTTP_POST, [this]() { handleLogin(); });
  server_.on("/api/password", HTTP_POST, [this]() { handlePassword(); });
  server_.on("/api/nodes", HTTP_POST, [this]() {
    if (guard()) handleAssign();
  });
  server_.on("/api/config", HTTP_POST, [this]() {
    if (guard()) handleConfig();
  });
  server_.on("/api/channels", HTTP_POST, [this]() {
    if (guard()) handleChannels();
  });
  server_.on("/api/learn", HTTP_POST, [this]() {
    if (guard()) handleLearn();
  });
  server_.on("/api/adopt-window", HTTP_POST, [this]() {
    if (guard()) handleAdoptWindow();
  });
  server_.on("/api/key/complete", HTTP_POST, [this]() {
    if (guard()) handleKeyComplete();
  });
  server_.on("/api/key/abort", HTTP_POST, [this]() {
    if (guard()) handleKeyAbort();
  });
  server_.on("/api/meta", HTTP_POST, [this]() {
    if (guard()) handleMeta();
  });
  server_.on("/api/check", HTTP_POST, [this]() { handleCheck(); });
  server_.on("/api/adopt", HTTP_POST, [this]() {
    if (guard()) handleAdopt();
  });
  server_.on("/api/import", HTTP_POST, [this]() {
    if (guard()) handleImport();
  });
  server_.on("/api/wifi", HTTP_POST, [this]() {
    if (guard()) handleWifi();
  });
  server_.on("/api/secret", HTTP_POST, [this]() {
    if (guard()) handleSecret();
  });
  server_.on("/api/reboot", HTTP_POST, [this]() {
    if (guard()) handleReboot();
  });
  server_.on("/api/ota", HTTP_POST, [this]() { handleOta(); }, [this]() { handleOtaUpload(); });
  server_.on("/api/firmware", HTTP_GET, [this]() { handleFirmware(); });
  server_.on("/api/logs", HTTP_GET, [this]() { handleLogs(); });
  server_.on("/api/logs/config", HTTP_POST, [this]() {
    if (guard()) handleLogsConfig();
  });
  server_.on("/api/logs/clear", HTTP_POST, [this]() {
    if (guard()) handleLogsClear();
  });
  loadLogConfig();
  server_.on(
      "/api/firmware/node", HTTP_POST, [this]() { handleNodeImageDone(); },
      [this]() { handleNodeImageUpload(); });
  server_.on("/api/firmware/update", HTTP_POST, [this]() {
    if (guard()) handleFirmwareUpdate();
  });
  server_.on("/api/firmware/cancel", HTTP_POST, [this]() {
    if (guard()) handleFirmwareCancel();
  });
  server_.on("/api/firmware/retry", HTTP_POST, [this]() {
    if (guard()) handleFirmwareRetry();
  });
  server_.on("/api/firmware/gateway/github", HTTP_POST, [this]() {
    if (guard()) handleGatewayGithub();
  });
  server_.on("/api/firmware/node/github", HTTP_POST, [this]() {
    if (guard()) handleNodeGithub();
  });
  server_.on("/firmware/node.bin", HTTP_GET, [this]() { handleNodeImageDownload(); });
  server_.begin();
  ws_.begin();
}

void StatusSite::handle() {
  static char last_secret[32]{};
  if (std::strcmp(last_secret, app_.config().secret) != 0) {
    std::snprintf(last_secret, sizeof(last_secret), "%s", app_.config().secret);
    Preferences prefs;
    prefs.begin("funkmelder", false);
    prefs.putString("secret", last_secret);
    prefs.end();
  }
  syncOtaAccessPoint();
  trackOtaStations();
  drainRadioEvents();
  log_.tick(millis());
  server_.handleClient();
  ws_.loop();
  flushLiveWs();
  if (ws_.connectedClients() > 0 && static_cast<uint32_t>(millis() - last_push_ms_) > kSnapshotPushMs) {
    last_push_ms_ = millis();
    char* body = new char[kJsonCap];
    if (fillSnapshot(body, kJsonCap) > 0) {
      ws_.broadcastTXT(body);
    }
    delete[] body;
  }
}

void StatusSite::flushLiveWs() {
  if (ws_.connectedClients() == 0) {
    return;
  }
  LiveEvent event;
  char line[160];
  while (app_.liveEvents().pop(event)) {
    if (writeLiveEventJson(event, line, sizeof(line)) > 0) {
      ws_.broadcastTXT(line);
    }
  }
}

std::size_t StatusSite::fillSnapshot(char* out, std::size_t cap) {
  if (out == nullptr || cap < 128) {
    return 0;
  }
  const uint32_t now = millis();
  const uint8_t channel =
      liveRadioChannel(app_.radioChannel() == 0 ? espnow_channel_ : app_.radioChannel());
#if defined(FUNKMELDER_GATEWAY_WIFI)
  const String ip = WiFi.localIP().toString();
  const String ssid = WiFi.SSID();
#else
  const String ip = ETH.localIP().toString();
  const String ssid;
#endif
  SnapshotFields fields;
  fields.gateway_channel = channel;
  fields.learn = app_.learnEnabled(now);
  fields.learn_remaining_ms = app_.learnRemainingMs(now);
  fields.firmware = FW_VERSION;
#if defined(FUNKMELDER_GATEWAY_WIFI)
  fields.board = "esp32dev";
#else
  fields.board = "wt32-eth01";
#endif
  fields.ip = ip.c_str();
  fields.ssid = ssid.c_str();
  fields.z21_port = app_.config().udp_port;
  fields.z21_clients = static_cast<uint16_t>(app_.server().clientCount());
  fields.password_set = admin_.hasPassword();

  GatewayApplication::Candidate seen[12];
  const std::size_t n = app_.candidates(seen, 12);
  SnapshotCandidate candidates[12];
  for (std::size_t i = 0; i < n; ++i) {
    candidates[i].mac = seen[i].mac;
    candidates[i].rssi = seen[i].rssi;
    candidates[i].channel = seen[i].channel;
    candidates[i].age_ms = now - seen[i].seen_ms;
  }
  const std::size_t written =
      writeSnapshotJson(app_.registry(), fields, candidates, n, now, out, cap);
  if (written < 2 || out[written - 1] != '}') {
    return written;
  }
  char extra[220];
  const int m = std::snprintf(
      extra, sizeof(extra),
      ",\"secret_is_default\":%s,\"secret_set\":%s,\"rollover_ready\":%s,\"rollover_active\":%s,"
      "\"adopt\":%s,\"adopt_remaining_ms\":%lu}",
      app_.secretIsDefault() ? "true" : "false",
      app_.config().secret[0] != '\0' ? "true" : "false",
      app_.keyRolloverReady() ? "true" : "false",
      app_.keyRollover().active() ? "true" : "false",
      app_.adoptWindowEnabled(millis()) ? "true" : "false",
      static_cast<unsigned long>(app_.adoptRemainingMs(millis())));
  if (m < 0 || written - 1 + static_cast<std::size_t>(m) >= cap) {
    return written;
  }
  std::memcpy(out + written - 1, extra, static_cast<std::size_t>(m) + 1);
  return written - 1 + static_cast<std::size_t>(m);
}

void StatusSite::serveUi() {
  server_.sendHeader("Content-Encoding", "gzip");
  server_.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server_.sendHeader("Pragma", "no-cache");
  char etag[48];
  std::snprintf(etag, sizeof(etag), "\"%s\"", FW_VERSION);
  server_.sendHeader("ETag", etag);
  server_.send_P(200, "text/html; charset=utf-8", reinterpret_cast<const char*>(kUiGzip),
                 kUiGzipSize);
}

void StatusSite::handleSnapshot() {
  char* body = new char[kJsonCap];
  if (fillSnapshot(body, kJsonCap) == 0) {
    delete[] body;
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
  delete[] body;
}

void StatusSite::handleNodes() {
  char* body = new char[kJsonCap];
  const uint8_t channel =
      liveRadioChannel(app_.radioChannel() == 0 ? espnow_channel_ : app_.radioChannel());
  const std::size_t n = writeNodesJson(app_.registry(), channel, millis(), body, kJsonCap);
  if (n == 0) {
    delete[] body;
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
  delete[] body;
}

void StatusSite::handleFeedback() {
  char body[256];
  if (writeFeedbackJson(app_.feedback(), body, sizeof(body)) == 0) {
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
}

void StatusSite::handleAssign() {
  String body = server_.arg("plain");
  if (server_.hasArg("mac")) {
    body = "mac=" + server_.arg("mac");
    if (server_.hasArg("forget")) body += "&forget=" + server_.arg("forget");
    if (server_.hasArg("base")) body += "&base=" + server_.arg("base");
    if (server_.hasArg("channels")) body += "&channels=" + server_.arg("channels");
    if (server_.hasArg("name")) body += "&name=" + server_.arg("name");
  }
  NodeAssignment assignment;
  if (!parseAssignment(body.c_str(), assignment)) {
    server_.send(400, "text/plain; charset=utf-8", "ungueltige Zuordnung");
    return;
  }
  const bool ok = assignment.forget ? app_.forgetNode(assignment.mac)
                                    : app_.assignNode(assignment.mac, assignment.base_address,
                                                      assignment.channel_count, assignment.name);
  server_.send(ok ? 200 : 409, "text/plain; charset=utf-8", ok ? "ok" : "Konflikt oder voll");
}

void StatusSite::handleChannels() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac)) {
    server_.send(400, "text/plain; charset=utf-8", "MAC fehlt");
    return;
  }
  const int count = server_.arg("channels").toInt();
  if (count < 1 || count > 4) {
    server_.send(400, "text/plain; charset=utf-8", "Kanalzahl 1 bis 4");
    return;
  }
  const bool ok = app_.setNodeChannels(mac, static_cast<uint8_t>(count));
  server_.send(ok ? 200 : 409, "text/plain; charset=utf-8", ok ? "ok" : "nicht moeglich");
}

void StatusSite::handleLearn() {
  app_.forceLearn(server_.arg("on") != "0");
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleAdoptWindow() {
  if (server_.arg("on") == "0") {
    app_.stopAdoptWindow();
  } else {
    app_.startAdoptWindow(millis());
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleKeyComplete() {
  if (!app_.completeKeyRollover()) {
    server_.send(409, "text/plain; charset=utf-8", "kein Wechsel aktiv");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleKeyAbort() {
  if (!app_.abortKeyRollover()) {
    server_.send(409, "text/plain; charset=utf-8", "kein Wechsel aktiv");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleConfig() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac)) {
    server_.send(400, "text/plain; charset=utf-8", "MAC fehlt");
    return;
  }
  const bool ok = app_.requestConfigMode(mac);
  server_.send(ok ? 200 : 500, "text/plain; charset=utf-8", ok ? "ok" : "Senden fehlgeschlagen");
}

void StatusSite::handleLogin() {
  char token[17];
  if (!admin_.login(server_.arg("password").c_str(), token)) {
    sendJson(401, "{\"error\":\"login\"}");
    return;
  }
  char body[48];
  std::snprintf(body, sizeof(body), "{\"token\":\"%s\"}", token);
  sendJson(200, body);
}

void StatusSite::handlePassword() {
  const String password = server_.arg("password");
  if (password.length() < 4) {
    server_.send(400, "text/plain; charset=utf-8", "mindestens 4 Zeichen");
    return;
  }
  if (admin_.hasPassword() && !guard()) {
    return;
  }
  WifiUplink uplink;
  if (!uplink.storeAdminPassword(password.c_str())) {
    server_.send(500, "text/plain; charset=utf-8", "speichern fehlgeschlagen");
    return;
  }
  admin_.setPassword(password.c_str());
  char token[17];
  admin_.login(password.c_str(), token);
  char body[48];
  std::snprintf(body, sizeof(body), "{\"token\":\"%s\"}", token);
  sendJson(200, body);
}

void StatusSite::handleMeta() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac)) {
    server_.send(400, "text/plain; charset=utf-8", "MAC fehlt");
    return;
  }
  const bool ok = app_.setNodeMeta(mac, server_.arg("name").c_str(), server_.arg("note").c_str());
  server_.send(ok ? 200 : 404, "text/plain; charset=utf-8", ok ? "ok" : "unbekannt");
}

void StatusSite::handleCheck() {
  MacAddress mac{};
  parseMac(server_.arg("mac").c_str(), mac);
  const int base = server_.arg("base").toInt();
  const int channels = server_.arg("channels").toInt();
  const bool ok =
      app_.registry().fits(mac, static_cast<uint16_t>(base), static_cast<uint8_t>(channels));
  sendJson(200, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"belegt\"}");
}

void StatusSite::handleAdopt() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac) || !app_.adopt(mac)) {
    server_.send(409, "text/plain; charset=utf-8", "nicht uebernommen");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleExport() {
  char* body = new char[kJsonCap];
  if (writeMappingBackup(app_.registry(), app_.config().secret, body, kJsonCap) == 0) {
    delete[] body;
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  server_.sendHeader("Content-Disposition", "attachment; filename=funkmelder-zuordnung.json");
  sendJson(200, body);
  delete[] body;
}

void StatusSite::handleImport() {
  char error[80];
  const String body = server_.arg("plain");
  const bool has_secret = body.indexOf("\"secret\"") >= 0;
  if (has_secret && server_.arg("restore_secret") != "1") {
    server_.send(409, "text/plain; charset=utf-8",
                 "Sicherung enthaelt den Schluessel, Bestaetigung noetig");
    return;
  }
  if (!app_.importMapping(body.c_str(), error, sizeof(error))) {
    server_.send(409, "text/plain; charset=utf-8", error);
    return;
  }
  if (app_.importedSecret()[0] != '\0') {
    app_.setSharedSecret(app_.importedSecret());
    Preferences prefs;
    prefs.begin("funkmelder", false);
    prefs.putString("secret", app_.importedSecret());
    prefs.end();
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleWifi() {
#if defined(FUNKMELDER_GATEWAY_WIFI)
  WifiUplink uplink;
  if (!uplink.storeWifi(server_.arg("ssid").c_str(), server_.arg("psk").c_str())) {
    server_.send(400, "text/plain; charset=utf-8", "SSID fehlt");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
#else
  server_.send(400, "text/plain; charset=utf-8", "dieses Gateway haengt am Ethernet");
#endif
}

void StatusSite::handleSecretGet() {
  char body[80];
  std::snprintf(body, sizeof(body), "{\"secret\":\"%s\"}", app_.config().secret);
  sendJson(200, body);
}

void StatusSite::handleKeyStatus() {
  char* body = new char[4096];
  int used = std::snprintf(body, 4096,
                           "{\"secret_is_default\":%s,\"rollover_ready\":%s,\"rollover_active\":%s,"
                           "\"nodes\":[",
                           app_.secretIsDefault() ? "true" : "false",
                           app_.keyRolloverReady() ? "true" : "false",
                           app_.keyRollover().active() ? "true" : "false");
  const KeyRolloverSession& session = app_.keyRollover();
  for (std::size_t i = 0; i < session.slotCount(); ++i) {
    const KeyRolloverNodeSlot* slot = session.slotAt(i);
    if (slot == nullptr) {
      continue;
    }
    char mac[18];
    formatMac(slot->mac, mac, sizeof(mac));
    const NodeRecord* rec = app_.registry().find(slot->mac);
    const char* name = rec != nullptr && rec->name[0] != '\0' ? rec->name : mac;
    const int n = std::snprintf(body + used, 4096 - used,
                                "%s{\"mac\":\"%s\",\"name\":\"%s\",\"state\":\"%s\",\"retries\":%u}",
                                i == 0 ? "" : ",", mac, name, keyRolloverStateName(slot->state),
                                slot->retries);
    if (n < 0 || used + n >= 4096) {
      break;
    }
    used += n;
  }
  if (used + 3 < 4096) {
    body[used++] = ']';
    body[used++] = '}';
    body[used] = '\0';
  }
  sendJson(200, body);
  delete[] body;
}

void StatusSite::handleKeyRollover() {
  char generated[32];
  const char* next = server_.arg("secret").c_str();
  if (server_.arg("secret").length() < 4) {
    auto rng = []() -> uint32_t { return esp_random(); };
    if (!generatePrintableSecret(generated, sizeof(generated), rng)) {
      server_.send(500, "text/plain; charset=utf-8", "Zufall fehlgeschlagen");
      return;
    }
    next = generated;
  }
  if (app_.registry().usedCount() > 0 && !app_.keyRolloverReady()) {
    server_.send(409, "text/plain; charset=utf-8",
                 "Zuerst alle Melder auf Firmware v0.3.0 aktualisieren");
    return;
  }
  if (!app_.startKeyRollover(next)) {
    server_.send(409, "text/plain; charset=utf-8", "Schluesselwechsel nicht gestartet");
    return;
  }
  Preferences prefs;
  prefs.begin("funkmelder", false);
  prefs.putString("secret", app_.config().secret);
  prefs.end();
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleSecret() {
  handleKeyRollover();
}

void StatusSite::handleReboot() {
  server_.send(200, "text/plain; charset=utf-8", "ok");
  delay(200);
  ESP.restart();
}

void StatusSite::handleOta() {
  if (!admin_.authorized(server_.header("X-Token").c_str())) {
    server_.send(401, "text/plain; charset=utf-8", "login");
    return;
  }
  const bool ok = !Update.hasError();
  if (!ok) {
    char line[80];
    std::snprintf(line, sizeof(line), "Gateway-OTA Upload: %s", Update.errorString());
    log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Error,
             line);
  } else {
    log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
             "Gateway-OTA Upload abgeschlossen, Neustart");
  }
  server_.send(ok ? 200 : 500, "text/plain; charset=utf-8", ok ? "ok" : Update.errorString());
  if (ok) {
    delay(200);
    ESP.restart();
  }
}

void StatusSite::handleOtaUpload() {
  if (!admin_.authorized(server_.header("X-Token").c_str())) {
    return;
  }
  HTTPUpload& upload = server_.upload();
  if (upload.status == UPLOAD_FILE_START) {
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    Update.write(upload.buf, upload.currentSize);
  } else if (upload.status == UPLOAD_FILE_END) {
    Update.end(true);
  }
}

void StatusSite::handleFirmware() {
  FirmwareJsonFields fields;
  fields.gateway_version = FW_VERSION;
#if defined(FUNKMELDER_GATEWAY_WIFI)
  fields.board = "esp32dev";
#else
  fields.board = "wt32-eth01";
#endif
  fields.target_version = app_.firmwareQueue().targetVersion();
  fields.image_ready = app_.firmwareQueue().imageReady();
  fields.busy = app_.firmwareQueue().busy();
  fields.now_ms = millis();
  fields.node_image = &node_image_job_;
  char* body = new char[kJsonCap];
  if (writeFirmwareJson(app_.registry(), app_.firmwareQueue(), fields, body, kJsonCap) == 0) {
    delete[] body;
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
  delete[] body;
}

void StatusSite::handleNodeImageUpload() {
  if (!admin_.authorized(server_.header("X-Token").c_str())) {
    return;
  }
  HTTPUpload& upload = server_.upload();
  if (upload.status == UPLOAD_FILE_START) {
    const String version = server_.arg("version");
    node_image_job_.beginUpload(version.length() > 0 ? version.c_str() : "unknown");
    node_image_job_.setProgress(0, static_cast<int64_t>(upload.totalSize));
    log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
             "Knoten-Abbild: Hochladen gestartet");
    LittleFS.remove("/node.bin");
    node_image_ = LittleFS.open("/node.bin", "w");
    node_image_ok_ = static_cast<bool>(node_image_);
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!node_image_ok_ ||
        node_image_.write(upload.buf, upload.currentSize) != upload.currentSize) {
      node_image_ok_ = false;
    } else {
      node_image_job_.setProgress(static_cast<int64_t>(upload.currentSize),
                                  static_cast<int64_t>(upload.totalSize));
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (node_image_) {
      node_image_.close();
    }
    node_image_ok_ = node_image_ok_ && upload.totalSize > 1024;
    if (!node_image_ok_) {
      node_image_job_.setError("Hochladen fehlgeschlagen");
    }
  }
}

void StatusSite::handleNodeImageDone() {
  if (!admin_.authorized(server_.header("X-Token").c_str())) {
    server_.send(401, "text/plain; charset=utf-8", "login");
    return;
  }
  if (!node_image_ok_ || !LittleFS.exists("/node.bin")) {
    node_image_job_.setError("Abbild fehlt oder zu klein");
    server_.send(500, "text/plain; charset=utf-8", "Abbild fehlt");
    return;
  }
  const String version = server_.arg("version");
  const char* ver = version.length() > 0 ? version.c_str() : "unknown";
  app_.firmwareQueue().setTargetVersion(ver);
  app_.firmwareQueue().setImageReady(true);
  node_image_job_.setPhase("saving");
  node_image_job_.finishOk(ver);
  log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
           "Knoten-Abbild: Gespeichert");
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleFirmwareCancel() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac) || !app_.firmwareQueue().cancel(mac)) {
    server_.send(409, "text/plain; charset=utf-8", "nicht abgebrochen");
    return;
  }
  log_.add(millis(), LogSource::Gateway, &mac, LogCategory::Firmware, LogLevel::Info,
           "Knoten-Update abgebrochen");
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleFirmwareRetry() {
  if (!app_.firmwareQueue().imageReady()) {
    server_.send(409, "text/plain; charset=utf-8", "kein Knoten-Abbild");
    return;
  }
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac) ||
      !app_.firmwareQueue().retry(mac, millis())) {
    server_.send(409, "text/plain; charset=utf-8", "nicht eingereiht");
    return;
  }
  log_.add(millis(), LogSource::Gateway, &mac, LogCategory::Firmware, LogLevel::Info,
           "Knoten-Update erneut eingereiht");
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::handleFirmwareUpdate() {
  if (!app_.firmwareQueue().imageReady()) {
    server_.send(409, "text/plain; charset=utf-8", "kein Knoten-Abbild");
    return;
  }
  if (server_.arg("all") == "1") {
    const std::size_t n = app_.requestFleetUpdate();
    char body[96];
    std::snprintf(body, sizeof(body),
                  "{\"queued\":%u,\"fleet_skip_unknown\":%u}", static_cast<unsigned>(n),
                  static_cast<unsigned>(app_.firmwareQueue().lastFleetSkippedUnknown()));
    sendJson(200, body);
    return;
  }
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac) || !app_.requestNodeUpdate(mac)) {
    server_.send(409, "text/plain; charset=utf-8", "nicht eingereiht");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "ok");
}

void StatusSite::beginOtaProgressStream() {
  server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server_.sendHeader("Cache-Control", "no-cache");
  server_.send(200, "application/x-ndjson", "");
}

void StatusSite::emitOtaProgress(const char* line) {
  if (line != nullptr && line[0] != '\0') {
    server_.sendContent(line);
    server_.sendContent("\n");
  }
}

void StatusSite::emitNodeGithubProgress(const char* line) {
  emitOtaProgress(line);
  if (line == nullptr || line[0] == '\0') {
    return;
  }
  char phase[20]{};
  if (!pullJsonString(line, "phase", phase, sizeof(phase))) {
    return;
  }
  node_image_job_.setPhase(phase);
  int64_t bytes = 0;
  int64_t total = 0;
  if (pullJsonInt64(line, "bytes", &bytes) && pullJsonInt64(line, "total", &total) && total > 0) {
    node_image_job_.setProgress(bytes, total);
  }
  char err[96]{};
  if (pullJsonString(line, "error", err, sizeof(err))) {
    node_image_job_.setError(err);
    return;
  }
  if (std::strcmp(phase, "done") == 0) {
    char ver[24]{};
    if (!pullJsonString(line, "version", ver, sizeof(ver))) {
      ver[0] = '\0';
    }
    NodeImageJobView view{};
    node_image_job_.view(view);
    node_image_job_.finishOk(ver[0] != '\0' ? ver : view.version);
  }
}

void StatusSite::endOtaProgressStream() { server_.sendContent(""); }

void StatusSite::handleGatewayGithub() {
  const String url = server_.arg("url");
#if defined(FUNKMELDER_GATEWAY_WIFI)
  const GithubReleaseAssetKind kind = GithubReleaseAssetKind::GatewayEsp32DevOta;
#else
  const GithubReleaseAssetKind kind = GithubReleaseAssetKind::GatewayWt32Eth01Ota;
#endif
  if (!isAllowedGithubReleaseAssetUrl(url.c_str()) ||
      !githubReleaseAssetMatches(url.c_str(), kind)) {
    sendJson(400, "{\"error\":\"url\"}");
    return;
  }
  beginOtaProgressStream();
  char error[96]{};
  char version[24]{};
  const uint32_t now = millis();
  const bool ok =
      downloadGatewayOtaFromGithub(url.c_str(), log_, now,
                                   [](void* ctx, const char* line) {
                                     static_cast<StatusSite*>(ctx)->emitOtaProgress(line);
                                   },
                                   this, error, sizeof(error), version, sizeof(version));
  endOtaProgressStream();
  if (ok) {
    delay(200);
    ESP.restart();
  }
}

void StatusSite::handleNodeGithub() {
  const String url = server_.arg("url");
  const String version = server_.arg("version");
  const String sha256 = server_.arg("sha256");
  if (!isAllowedGithubReleaseAssetUrl(url.c_str()) ||
      !githubReleaseAssetMatches(url.c_str(), GithubReleaseAssetKind::NodeFirmware)) {
    sendJson(400, "{\"error\":\"url\"}");
    return;
  }
  const char* ver = version.length() > 0 ? version.c_str() : "unknown";
  node_image_job_.beginGithub(ver);
  beginOtaProgressStream();
  char error[96]{};
  const uint32_t now = millis();
  const bool ok = downloadNodeImageFromGithub(
      url.c_str(), ver, sha256.length() > 0 ? sha256.c_str() : nullptr, log_, now,
      [](void* ctx, const char* line) {
        static_cast<StatusSite*>(ctx)->emitNodeGithubProgress(line);
      },
      this, error, sizeof(error));
  endOtaProgressStream();
  if (!ok) {
    if (error[0] != '\0') {
      node_image_job_.setError(error);
    } else {
      node_image_job_.setError("Download fehlgeschlagen");
    }
    return;
  }
  app_.firmwareQueue().setTargetVersion(ver);
  app_.firmwareQueue().setImageReady(true);
}

void StatusSite::handleNodeImageDownload() {
  if (!LittleFS.exists("/node.bin")) {
    server_.send(404, "text/plain; charset=utf-8", "kein Abbild");
    return;
  }
  File file = LittleFS.open("/node.bin", "r");
  if (!file) {
    server_.send(500, "text/plain; charset=utf-8", "lesen fehlgeschlagen");
    return;
  }
  const size_t total = file.size();
  app_.firmwareQueue().noteDownloadProgress(0, static_cast<int64_t>(total));
  const char* target = app_.firmwareQueue().targetVersion();
  if (target != nullptr && target[0] != '\0') {
    server_.sendHeader("x-ESP8266-Version", target);
  }
  {
    File md5_file = LittleFS.open("/node.bin", "r");
    if (md5_file) {
      MD5Builder md5;
      md5.begin();
      md5.addStream(md5_file, md5_file.size());
      md5.calculate();
      server_.sendHeader("x-MD5", md5.toString());
      md5_file.close();
    }
  }
  log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
           "Knoten-Download gestartet (Beacons pausieren bis Ende)");
  server_.setContentLength(total);
  server_.send(200, "application/octet-stream", "");
  const uint32_t dl_start = millis();
  NetworkClient client = server_.client();
  static uint8_t buffer[512];
  int64_t sent = 0;
  while (file.available()) {
    const size_t chunk = file.read(buffer, sizeof(buffer));
    if (chunk == 0) {
      break;
    }
    client.write(buffer, chunk);
    sent += static_cast<int64_t>(chunk);
    app_.firmwareQueue().noteDownloadProgress(sent, static_cast<int64_t>(total));
    if ((sent % 16384) == 0) {
      yield();
    }
  }
  file.close();
  app_.firmwareQueue().noteDownloadFinished(millis());
  char line[72];
  const uint32_t dl_ms = static_cast<uint32_t>(millis() - dl_start);
  std::snprintf(line, sizeof(line), "Knoten-Download fertig (%lus, %lld Bytes)",
                static_cast<unsigned long>(dl_ms / 1000u), static_cast<long long>(sent));
  log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info, line);
}

void StatusSite::trackOtaStations() {
  if (!ota_ap_up_) {
    return;
  }
  MacAddress active{};
  if (!app_.firmwareQueue().activeMac(active)) {
    return;
  }
  wifi_sta_list_t stations;
  if (esp_wifi_ap_get_sta_list(&stations) != ESP_OK) {
    return;
  }
  for (int i = 0; i < stations.num; ++i) {
    MacAddress sta{};
    std::memcpy(sta.bytes, stations.sta[i].mac, sizeof(sta.bytes));
    if (!(sta == active)) {
      continue;
    }
    char station[20];
    formatMac(sta, station, sizeof(station));
    app_.firmwareQueue().noteStationJoined(active, station, millis());
    break;
  }
}

void StatusSite::loadLogConfig() {
  Preferences prefs;
  if (!prefs.begin("funkmelder", true)) {
    return;
  }
  const uint8_t mode = static_cast<uint8_t>(prefs.getUChar("logmode", 1));
  const uint32_t melder_until = prefs.getUInt("logmelder", 0);
  log_.loadPersisted(mode, melder_until, millis());
  prefs.end();
}

void StatusSite::persistLogConfig() {
  Preferences prefs;
  if (!prefs.begin("funkmelder", false)) {
    return;
  }
  prefs.putUChar("logmode", log_.persistedMode());
  prefs.putUInt("logmelder", log_.persistedMelderDebugUntil());
  prefs.end();
}

void StatusSite::drainRadioEvents() {
  if (radio_ == nullptr) {
    return;
  }
  app_.noteRxOverflow(radio_->rxOverflowCount(), millis());
  GatewayRadio::SendStatus status;
  while (radio_->popSendStatus(status)) {
    app_.noteEspNowTxResult(status.dest, status.ok, millis());
  }
}

void StatusSite::handleLogs() {
  LogQuery query;
  if (server_.hasArg("since")) {
    query.since_seq = static_cast<uint32_t>(server_.arg("since").toInt());
  }
  if (server_.hasArg("source")) {
    const String src = server_.arg("source");
    query.filter_by_source = true;
    query.source_filter =
        src == "node" || src == "melder" ? LogSource::Node : LogSource::Gateway;
  }
  if (server_.hasArg("q")) {
    const String q = server_.arg("q");
    q.toCharArray(query.search, sizeof(query.search));
  }
  char* body = new char[kJsonCap];
  const std::size_t n =
      writeLogsJson(log_, &app_.registry(), query, millis(), body, kJsonCap);
  if (n == 0) {
    delete[] body;
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
  delete[] body;
}

String StatusSite::postBodyFromArgsOrPlain(const char* const* keys, std::size_t key_count) {
  bool any_named = false;
  for (std::size_t i = 0; i < key_count; ++i) {
    if (keys[i] != nullptr && server_.hasArg(keys[i])) {
      any_named = true;
      break;
    }
  }
  if (!any_named) {
    return server_.arg("plain");
  }
  String body;
  for (std::size_t i = 0; i < key_count; ++i) {
    if (keys[i] == nullptr || !server_.hasArg(keys[i])) {
      continue;
    }
    if (body.length() > 0) {
      body += "&";
    }
    body += keys[i];
    body += "=";
    body += server_.arg(keys[i]);
  }
  return body;
}

void StatusSite::handleLogsConfig() {
  static const char* kKeys[] = {"mode", "melder_debug", "clear"};
  const String raw = postBodyFromArgsOrPlain(kKeys, sizeof(kKeys) / sizeof(kKeys[0]));
  LogMode mode = log_.mode();
  bool melder = log_.melderDebug();
  bool clear = false;
  if (!parseLogConfigBody(raw.c_str(), mode, &melder, clear)) {
    sendJson(400, "{\"error\":\"config\"}");
    return;
  }
  log_.setMode(mode);
  log_.setMelderDebug(melder, millis());
  if (clear) {
    log_.clear();
  }
  log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
           "Log-Einstellungen geändert");
  persistLogConfig();
  char body[192];
  if (writeLogConfigJson(log_, millis(), body, sizeof(body)) == 0) {
    sendJson(500, "{\"error\":\"buffer\"}");
    return;
  }
  sendJson(200, body);
}

void StatusSite::handleLogsClear() {
  log_.clear();
  log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::System, LogLevel::Info,
           "Log geleert");
  sendJson(200, "{\"ok\":true}");
}

void StatusSite::syncOtaAccessPoint() {
  const bool want = app_.otaAccessPointWanted();
  if (want == ota_ap_up_) {
    return;
  }
  if (want) {
    const uint8_t channel = app_.radioChannel() == 0 ? espnow_channel_ : app_.radioChannel();
#if defined(FUNKMELDER_GATEWAY_WIFI)
    WiFi.mode(WIFI_AP_STA);
#else
    WiFi.mode(WIFI_AP);
#endif
    ota_ap_up_ = WiFi.softAP("Funkmelder-OTA", "funkmelder", channel);
    if (ota_ap_up_) {
      app_.firmwareQueue().noteOtaApOpen(millis());
      log_.add(millis(), LogSource::Gateway, nullptr, LogCategory::Firmware, LogLevel::Info,
               "Zugangspunkt Funkmelder-OTA offen");
    }
    return;
  }
  WiFi.softAPdisconnect(true);
#if defined(FUNKMELDER_GATEWAY_WIFI)
  WiFi.mode(WIFI_STA);
#endif
  ota_ap_up_ = false;
}

}  // namespace funkmelder
