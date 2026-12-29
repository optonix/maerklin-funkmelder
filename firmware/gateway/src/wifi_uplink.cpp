#include "wifi_uplink.hpp"

#include "funkmelder/secret_util.hpp"
#include "version.hpp"

#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <cstdio>

namespace funkmelder {
namespace {

constexpr char kNvsNamespace[] = "funkmelder";

void copyArg(char* dest, std::size_t cap, const String& value) {
  std::snprintf(dest, cap, "%s", value.c_str());
}

}  // namespace

uint8_t WifiUplink::channel() const {
  const int ch = WiFi.channel();
  if (ch >= 1 && ch <= 13) {
    return static_cast<uint8_t>(ch);
  }
  return kDefaultWifiChannel;
}

bool WifiUplink::load(GatewayConfig& config) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) {
    return false;
  }
  copyArg(config.wifi_ssid, sizeof(config.wifi_ssid), prefs.getString("ssid", ""));
  copyArg(config.wifi_psk, sizeof(config.wifi_psk), prefs.getString("psk", ""));
  copyArg(config.secret, sizeof(config.secret), prefs.getString("secret", ""));
  const String host = prefs.getString("host", "");
  if (host.length() > 0) {
    copyArg(config.hostname, sizeof(config.hostname), host);
  }
  prefs.end();
  return config.wifi_ssid[0] != '\0';
}

void WifiUplink::save(const GatewayConfig& config) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    return;
  }
  prefs.putString("ssid", config.wifi_ssid);
  prefs.putString("psk", config.wifi_psk);
  prefs.putString("secret", config.secret);
  prefs.putString("host", config.hostname);
  prefs.end();
}

bool WifiUplink::connectSta(const GatewayConfig& config) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(config.hostname[0] != '\0' ? config.hostname : "funkmelder-gw");
  WiFi.disconnect(true, true);
  WiFi.begin(config.wifi_ssid, config.wifi_psk);
  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && static_cast<uint32_t>(millis() - started) < 20000) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }
  esp_wifi_set_ps(WIFI_PS_NONE);
  Serial.print("wifi ");
  Serial.print(WiFi.localIP());
  Serial.printf(" channel %u\n", channel());
  return true;
}

void WifiUplink::portal(GatewayConfig& config) {
  uint8_t mac[6] = {};
  WiFi.macAddress(mac);
  char ap_name[32];
  std::snprintf(ap_name, sizeof(ap_name), "Funkmelder-GW-%02X%02X", mac[4], mac[5]);
  if (config.secret[0] == '\0') {
    auto rng = []() -> uint32_t { return esp_random(); };
    funkmelder::generatePrintableSecret(config.secret, sizeof(config.secret), rng);
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_name);
  const IPAddress ap_ip = WiFi.softAPIP();
  DNSServer dns;
  dns.start(53, "*", ap_ip);
  WebServer server(80);
  server.on("/", HTTP_GET, [&]() {
    static char page[1200];
    std::snprintf(
        page, sizeof(page),
        "<!doctype html><meta charset=utf-8><title>Funkmelder Gateway</title>"
        "<h1>Gateway ins WLAN</h1><p>Firmware %s. Dieses Portal ist offen und nur fuer die "
        "Einrichtung gedacht.</p>"
        "<form method=post action=/save>"
        "SSID <input name=ssid value='%s'><br>"
        "Passwort <input name=psk type=password><br>"
        "Schluessel <input name=secret value='%s'> "
        "(derselbe Wert auf jeden Knoten)<br>"
        "Name <input name=host value='%s'><br>"
        "Admin-Kennwort <input name=admin type=password> (mindestens 4 Zeichen)<br>"
        "<button>Speichern</button></form>",
        FW_VERSION, config.wifi_ssid, config.secret, config.hostname);
    server.send(200, "text/html; charset=utf-8", page);
  });
  server.on("/save", HTTP_POST, [&]() {
    copyArg(config.wifi_ssid, sizeof(config.wifi_ssid), server.arg("ssid"));
    if (server.arg("psk").length() > 0) {
      copyArg(config.wifi_psk, sizeof(config.wifi_psk), server.arg("psk"));
    }
    copyArg(config.secret, sizeof(config.secret), server.arg("secret"));
    copyArg(config.hostname, sizeof(config.hostname), server.arg("host"));
    if (config.wifi_ssid[0] == '\0' || config.secret[0] == '\0') {
      server.send(400, "text/plain; charset=utf-8", "SSID und Schluessel sind noetig");
      return;
    }
    if (server.arg("admin").length() < 4) {
      server.send(400, "text/plain; charset=utf-8", "Admin-Kennwort mindestens 4 Zeichen");
      return;
    }
    {
      Preferences prefs;
      prefs.begin("funkmelder", false);
      prefs.putString("admin", server.arg("admin"));
      prefs.end();
    }
    save(config);
    server.send(200, "text/plain; charset=utf-8", "Gespeichert, Neustart");
    delay(400);
    ESP.restart();
  });
  server.onNotFound([&]() {
    server.sendHeader("Location", String("http://") + ap_ip.toString() + "/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
  Serial.printf("provisioning AP %s\n", ap_name);
  while (true) {
    dns.processNextRequest();
    server.handleClient();
    delay(2);
  }
}

bool WifiUplink::start(GatewayConfig& config) {
  const bool have = load(config);
  std::snprintf(hostname_, sizeof(hostname_), "%s",
                config.hostname[0] != '\0' ? config.hostname : "funkmelder-gw");
  std::snprintf(secret_, sizeof(secret_), "%s", config.secret);
  if (!have || !connectSta(config)) {
    Serial.println("no wifi, opening provisioning portal");
    portal(config);
  }
  return connected();
}

bool WifiUplink::loadAdminPassword(char* out, std::size_t cap) const {
  if (out == nullptr || cap == 0) {
    return false;
  }
  Preferences prefs;
  prefs.begin("funkmelder", true);
  const String value = prefs.getString("admin", "");
  prefs.end();
  if (value.length() == 0) {
    out[0] = '\0';
    return false;
  }
  std::snprintf(out, cap, "%s", value.c_str());
  return true;
}

bool WifiUplink::storeAdminPassword(const char* password) {
  if (password == nullptr || std::strlen(password) < 4) {
    return false;
  }
  Preferences prefs;
  prefs.begin("funkmelder", false);
  prefs.putString("admin", password);
  prefs.end();
  return true;
}

bool WifiUplink::storeWifi(const char* ssid, const char* psk) {
  if (ssid == nullptr || ssid[0] == '\0') {
    return false;
  }
  Preferences prefs;
  prefs.begin("funkmelder", false);
  prefs.putString("ssid", ssid);
  if (psk != nullptr && psk[0] != '\0') {
    prefs.putString("psk", psk);
  }
  prefs.end();
  String saved;
  if (psk == nullptr || psk[0] == '\0') {
    Preferences again;
    again.begin("funkmelder", true);
    saved = again.getString("psk", "");
    again.end();
  }
  WiFi.disconnect();
  WiFi.begin(ssid, (psk != nullptr && psk[0] != '\0') ? psk : saved.c_str());
  return true;
}

void WifiUplink::loop() {
  if (connected()) {
    if (!ota_ready_) {
      ArduinoOTA.setHostname(hostname_);
      if (secret_[0] != '\0') {
        ArduinoOTA.setPassword(secret_);
      }
      ArduinoOTA.begin();
      ota_ready_ = true;
    }
    ArduinoOTA.handle();
    return;
  }
  ota_ready_ = false;
  if (static_cast<uint32_t>(millis() - last_reconnect_ms_) < 5000) {
    return;
  }
  last_reconnect_ms_ = millis();
  Serial.println("wifi reconnect");
  WiFi.reconnect();
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
}

}  // namespace funkmelder
