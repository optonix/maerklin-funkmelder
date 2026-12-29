#include "portal.hpp"
#include "version.hpp"

#include <ArduinoOTA.h>
#include <ESP8266WebServer.h>

#include <cstdio>

namespace funkmelder {
namespace {

constexpr char kNodePath[] = "/node.cfg";

void fillFromRequest(ESP8266WebServer& server, NodeConfig& config) {
  char text[400];
  std::snprintf(text, sizeof(text),
                "name=%s\nchannels=%s\ngateway=%s\nwifi_channel=%s\ndebounce_ms=%s\nrelease_ms=%s\n"
                "heartbeat_ms=%s\nsample_ms=%s\nrx_window_ms=%s\nsecret=%s\n",
                server.arg("name").c_str(), server.arg("channels").c_str(),
                server.arg("gateway").c_str(), server.arg("wifi_channel").c_str(),
                server.arg("debounce_ms").c_str(), server.arg("release_ms").c_str(),
                server.arg("heartbeat_ms").c_str(), server.arg("sample_ms").c_str(),
                server.arg("rx_window_ms").c_str(), server.arg("secret").c_str());
  NodeConfig parsed;
  if (parseNodeConfig(text, parsed) && validInputCount(parsed.channel_count)) {
    std::snprintf(parsed.pending_secret, sizeof(parsed.pending_secret), "%s", config.pending_secret);
    std::snprintf(parsed.previous_secret, sizeof(parsed.previous_secret), "%s",
                  config.previous_secret);
    parsed.installation_id = config.installation_id;
    parsed.previous_installation_id = config.previous_installation_id;
    parsed.adopt_off_ms = config.adopt_off_ms;
    std::snprintf(parsed.firmware, sizeof(parsed.firmware), "%s", config.firmware);
    config = parsed;
  }
}

}  // namespace

void runConfigPortal(NodeConfig& config, NodeStore& store, uint32_t timeout_ms) {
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
    // ESP8266 Arduino stack is 4 KB; keep the HTML page off that stack.
    static char page[2048];
    std::snprintf(page, sizeof(page),
                  "<!doctype html><meta charset=utf-8><title>Funkmelder</title>"
                  "<h1>Funkmelder einrichten</h1>"
                  "<p>Firmware %s</p>"
                  "<p>Zugangspunkt <b>%s</b>, Passwort <b>funkmelder</b>. "
                  "OTA ist in diesem Modus aktiv.</p>"
                  "<form method=post action=/save>"
                  "Name <input name=name value='%s'><br>"
                  "Kanaele <input name=channels value='%u' size=2> (1 bis 4, Standard 1)<br>"
                  "Gateway-MAC <input name=gateway value='%s' size=20> (leer = automatisch)<br>"
                  "ESP-NOW-Kanal <input name=wifi_channel value='%u' size=2> (1-13)<br>"
                  "Entprellung ms <input name=debounce_ms value='%u' size=5><br>"
                  "Abfallverzoegerung ms <input name=release_ms value='%u' size=5><br>"
                  "Heartbeat ms <input name=heartbeat_ms value='%lu' size=6><br>"
                  "Abtastung ms <input name=sample_ms value='%lu' size=4><br>"
                  "Empfangsfenster ms <input name=rx_window_ms value='%lu' size=4><br>"
                  "Schluessel <input name=secret value='%s' size=16><br>"
                  "<button type=submit>Speichern und neu starten</button></form>",
                  FW_VERSION, ssid, config.name, config.channel_count, mac_text,
                  config.wifi_channel, config.debounce_ms, config.release_delay_ms,
                  static_cast<unsigned long>(config.heartbeat_ms),
                  static_cast<unsigned long>(config.sample_period_ms),
                  static_cast<unsigned long>(config.rx_window_ms), config.secret);
    server.send(200, "text/html; charset=utf-8", page);
  });
  server.on("/save", HTTP_POST, [&]() {
    fillFromRequest(server, config);
    if (!funkmelder::validInputCount(config.channel_count)) {
      server.send(400, "text/plain; charset=utf-8", "Kanalzahl 1 bis 4");
      return;
    }
    char text[512];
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
  const uint32_t started = millis();
  while (true) {
    server.handleClient();
    ArduinoOTA.handle();
    if (timeout_ms > 0 && static_cast<uint32_t>(millis() - started) >= timeout_ms) {
      Serial.println("config portal timeout, back to normal");
      delay(20);
      ESP.restart();
    }
    delay(2);
  }
}

}  // namespace funkmelder
