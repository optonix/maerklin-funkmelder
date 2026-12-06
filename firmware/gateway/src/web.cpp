#include "web.hpp"

#include "funkmelder/status_api.hpp"
#include "ui_gz.hpp"
#include "version.hpp"
#include "wifi_uplink.hpp"

#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>

#include <cstdio>
#include <cstring>

#if !defined(FUNKMELDER_GATEWAY_WIFI)
#include <ETH.h>
#endif

namespace funkmelder {
namespace {

constexpr std::size_t kJsonCap = 20480;

void add(char* out, std::size_t cap, std::size_t& used, const char* text) {
  if (text == nullptr || used >= cap) {
    return;
  }
  const std::size_t n = std::strlen(text);
  if (used + n >= cap) {
    used = cap;
    return;
  }
  std::memcpy(out + used, text, n);
  used += n;
  out[used] = '\0';
}

}  // namespace

StatusSite::StatusSite(GatewayApplication& app, uint8_t espnow_channel)
    : app_(app), espnow_channel_(espnow_channel) {}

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
  server_.on("/api/export", HTTP_GET, [this]() { handleExport(); });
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
  server_.begin();
  ws_.begin();
}

void StatusSite::handle() {
  server_.handleClient();
  ws_.loop();
  if (ws_.connectedClients() > 0 && static_cast<uint32_t>(millis() - last_push_ms_) > 1000) {
    last_push_ms_ = millis();
    char* body = new char[kJsonCap];
    if (fillSnapshot(body, kJsonCap) > 0) {
      ws_.broadcastTXT(body);
    }
    delete[] body;
  }
}

std::size_t StatusSite::fillSnapshot(char* out, std::size_t cap) {
  if (out == nullptr || cap < 128) {
    return 0;
  }
  const uint32_t now = millis();
  const uint8_t channel = app_.radioChannel() == 0 ? espnow_channel_ : app_.radioChannel();
  char* nodes = new char[kJsonCap];
  if (writeNodesJson(app_.registry(), channel, now, nodes, kJsonCap) == 0) {
    std::snprintf(nodes, kJsonCap, "{\"nodes\":[]}");
  }
  const char* array = std::strchr(nodes, '[');
  if (array == nullptr) {
    array = "[]";
  }
#if defined(FUNKMELDER_GATEWAY_WIFI)
  const String ip = WiFi.localIP().toString();
  const String ssid = WiFi.SSID();
#else
  const String ip = ETH.localIP().toString();
  const String ssid;
#endif
  const uint32_t left = app_.learnRemainingMs(now);
  int used = std::snprintf(
      out, cap,
      "{\"gateway_channel\":%u,\"learn\":%s,\"learn_remaining_ms\":%lu,\"firmware\":\"%s\","
      "\"ip\":\"%s\",\"ssid\":\"%s\",\"z21_port\":%u,\"z21_clients\":%u,\"password_set\":%s,"
      "\"nodes\":",
      channel, app_.learnEnabled(now) ? "true" : "false", static_cast<unsigned long>(left),
      FW_VERSION, ip.c_str(), ssid.c_str(), app_.config().udp_port,
      static_cast<unsigned>(app_.server().clientCount()), admin_.hasPassword() ? "true" : "false");
  if (used < 0 || static_cast<std::size_t>(used) >= cap) {
    delete[] nodes;
    return 0;
  }
  std::size_t at = static_cast<std::size_t>(used);
  add(out, cap, at, array);
  add(out, cap, at, ",\"candidates\":[");
  GatewayApplication::Candidate seen[12];
  const std::size_t n = app_.candidates(seen, 12);
  for (std::size_t i = 0; i < n; ++i) {
    char mac[18];
    char item[96];
    formatMac(seen[i].mac, mac, sizeof(mac));
    const uint32_t age = now - seen[i].seen_ms;
    std::snprintf(item, sizeof(item),
                  "%s{\"mac\":\"%s\",\"rssi\":%d,\"channel\":%u,\"age_ms\":%lu}", i == 0 ? "" : ",",
                  mac, seen[i].rssi, seen[i].channel, static_cast<unsigned long>(age));
    add(out, cap, at, item);
  }
  add(out, cap, at, "]}");
  delete[] nodes;
  return at < cap ? at : 0;
}

void StatusSite::serveUi() {
  server_.sendHeader("Content-Encoding", "gzip");
  server_.sendHeader("Cache-Control", "no-cache");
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
  const std::size_t n =
      writeNodesJson(app_.registry(), app_.radioChannel(), millis(), body, kJsonCap);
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
  if (writeMappingBackup(app_.registry(), body, kJsonCap) == 0) {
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
  if (!app_.importMapping(body.c_str(), error, sizeof(error))) {
    server_.send(409, "text/plain; charset=utf-8", error);
    return;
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

void StatusSite::handleSecret() {
  const String secret = server_.arg("secret");
  if (secret.length() < 4) {
    server_.send(400, "text/plain; charset=utf-8", "Schluessel zu kurz");
    return;
  }
  app_.setSharedSecret(secret.c_str());
  Preferences prefs;
  prefs.begin("funkmelder", false);
  prefs.putString("secret", secret);
  prefs.end();
  server_.send(200, "text/plain; charset=utf-8", "ok");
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
  server_.send(ok ? 200 : 500, "text/plain; charset=utf-8", ok ? "ok" : "Update fehlgeschlagen");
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

}  // namespace funkmelder
