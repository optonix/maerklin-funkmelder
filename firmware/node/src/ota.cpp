#include "ota.hpp"
#include "version.hpp"

#include "funkmelder/boot_counter.hpp"

#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <Updater.h>
#include <WiFiClient.h>

namespace funkmelder {

bool runNodeOta(const NodeConfig& config) {
  (void)config;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.begin("Funkmelder-OTA", "funkmelder");
  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && static_cast<uint32_t>(millis() - started) < 20000) {
    delay(100);
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    return false;
  }

  WiFiClient client;
  HTTPClient http;
  if (!http.begin(client, "192.168.4.1", 80, "/firmware/node.bin")) {
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    return false;
  }
  const char* headers[] = {"x-MD5"};
  http.collectHeaders(headers, 1);
  const int code = http.GET();
  const int total = http.getSize();
  WiFiClient* stream = http.getStreamPtr();
  uint8_t first[16];
  const int peeked = stream == nullptr ? 0 : stream->readBytes(first, sizeof(first));
  if (code != 200 || !nodeImageHeaderOk(first, static_cast<std::size_t>(peeked),
                                        total > 0 ? static_cast<std::size_t>(total) : 0)) {
    http.end();
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    return false;
  }

  const String expect_md5 = http.header("x-MD5");
  if (!Update.begin(static_cast<size_t>(total))) {
    http.end();
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    return false;
  }
  if (expect_md5.length() == 32) {
    Update.setMD5(expect_md5.c_str());
  }
  Update.write(first, static_cast<size_t>(peeked));
  uint8_t buf[512];
  int written = peeked;
  while (http.connected() && written < total) {
    const int n = stream->readBytes(buf, sizeof(buf));
    if (n <= 0) {
      break;
    }
    if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
      Update.end(false);
      http.end();
      WiFi.disconnect();
      WiFi.mode(WIFI_OFF);
      return false;
    }
    written += n;
    yield();
  }
  const bool ok = written == total && Update.end(true);
  http.end();
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
  if (ok) {
    ESP.restart();
  }
  return false;
}

}  // namespace funkmelder
