#include "ota.hpp"
#include "version.hpp"

#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <ESP8266httpUpdate.h>
#include <WiFiClient.h>

namespace funkmelder {

bool runNodeOta(const NodeConfig& config) {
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
  ESPhttpUpdate.rebootOnUpdate(true);
  const t_httpUpdate_return result =
      ESPhttpUpdate.update(client, "192.168.4.1", 80, "/firmware/node.bin", FW_VERSION);
  (void)result;
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
  return false;
}

}  // namespace funkmelder
