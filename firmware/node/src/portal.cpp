#include "portal.hpp"
#include "version.hpp"

#include <ArduinoOTA.h>
#include <ESP8266WebServer.h>

#include <cstdio>

namespace funkmelder {
namespace {

constexpr char kNodePath[] = "/node.cfg";

void fillFromRequest(ESP8266WebServer& server, NodeConfig& config) {
  char text[320];
  std::snprintf(text, sizeof(text),
                "name=%s\nchannels=%s\ngateway=%s\nwifi_channel=%s\ndebounce_ms=%s\nrelease_ms=%s\n"
                "heartbeat_ms=%s\nsample_ms=%s\nrx_window_ms=%s\n",
                server.arg("name").c_str(), server.arg("channels").c_str(),
                server.arg("gateway").c_str(), server.arg("wifi_channel").c_str(),
                server.arg("debounce_ms").c_str(), server.arg("release_ms").c_str(),
                server.arg("heartbeat_ms").c_str(), server.arg("sample_ms").c_str(),
                server.arg("rx_window_ms").c_str());
  NodeConfig parsed;
  if (parseNodeConfig(text, parsed) && parsed.configured()) {
    config = parsed;
  }
}

}  // namespace

void runConfigPortal(NodeConfig& config, NodeStore& store) {
  uint8_t mac[6] = {};
  WiFi.macAddress(mac);
  char ssid[32];
  std::snprintf(ssid, sizeof(ssid), "Funkmelder-%02X%02X", mac[4], mac[5]);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid, "funkmelder", config.wifi_channel == 0 ? 1 : config.wifi_channel);

  char mac_text[18] = "00:00:00:00:00:00";
  if (!config.gateway.isZero()) {
    formatMac(config.gateway, mac_text, sizeof(mac_text));
  }

  ESP8266WebServer server(80);
  server.on("/", HTTP_GET, [&]() {
    char page[2048];
    std::snprintf(page, sizeof(page),
                  "<!doctype html><meta charset=utf-8><title>Funkmelder</title>"
                  "<h1>Funkmelder einrichten</h1>"
                  "<p>Firmware %s</p>"
                  "<p>Zugangspunkt <b>%s</b>, Passwort <b>funkmelder</b>. "
                  "OTA ist in diesem Modus aktiv.</p>"
                  "<form method=post action=/save>"
                  "Name <input name=name value='%s'><br>"
                  "Kanaele <input name=channels value='%u' size=2> (2 oder 4)<br>"
                  "Gateway-MAC <input name=gateway value='%s' size=20><br>"
                  "ESP-NOW-Kanal <input name=wifi_channel value='%u' size=2> (1-13)<br>"
                  "Entprellung ms <input name=debounce_ms value='%u' size=5><br>"
                  "Abfallverzoegerung ms <input name=release_ms value='%u' size=5><br>"
                  "Heartbeat ms <input name=heartbeat_ms value='%lu' size=6><br>"
                  "Abtastung ms <input name=sample_ms value='%lu' size=4><br>"
                  "Empfangsfenster ms <input name=rx_window_ms value='%lu' size=4><br>"
                  "<button type=submit>Speichern und neu starten</button></form>",
                  FW_VERSION, ssid, config.name, config.channel_count, mac_text,
                  config.wifi_channel, config.debounce_ms, config.release_delay_ms,
                  static_cast<unsigned long>(config.heartbeat_ms),
                  static_cast<unsigned long>(config.sample_period_ms),
                  static_cast<unsigned long>(config.rx_window_ms));
    server.send(200, "text/html; charset=utf-8", page);
  });
  server.on("/save", HTTP_POST, [&]() {
    fillFromRequest(server, config);
    if (!config.configured()) {
      server.send(400, "text/plain; charset=utf-8", "Gateway-MAC oder Kanalzahl ungueltig");
      return;
    }
    char text[320];
    if (!writeNodeConfig(config, text, sizeof(text)) || !store.saveText(kNodePath, text)) {
      server.send(500, "text/plain; charset=utf-8", "Speichern fehlgeschlagen");
      return;
    }
    server.send(200, "text/plain; charset=utf-8", "Gespeichert, Neustart");
    delay(400);
    ESP.restart();
  });
  server.begin();

  ArduinoOTA.setHostname(ssid);
  ArduinoOTA.begin();
  Serial.printf("config portal SSID %s\n", ssid);
  while (true) {
    server.handleClient();
    ArduinoOTA.handle();
    delay(2);
  }
}

}  // namespace funkmelder
