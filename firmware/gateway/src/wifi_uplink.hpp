#pragma once

#include "funkmelder/config.hpp"

#include <Arduino.h>
#include <WiFi.h>

namespace funkmelder {

// Home-router STA plus a captive portal when nothing is stored or the
// association never comes up. Credentials live in NVS, not in the firmware.
class WifiUplink {
public:
  bool start(GatewayConfig& config);
  void loop();
  bool connected() const { return WiFi.status() == WL_CONNECTED; }
  uint8_t channel() const;
  bool loadAdminPassword(char* out, std::size_t cap) const;
  bool storeAdminPassword(const char* password);
  bool storeWifi(const char* ssid, const char* psk);

private:
  bool load(GatewayConfig& config);
  void save(const GatewayConfig& config);
  bool connectSta(const GatewayConfig& config);
  void portal(GatewayConfig& config);

  bool ota_ready_ = false;
  uint32_t last_reconnect_ms_ = 0;
  char hostname_[24] = "funkmelder-gw";
  char secret_[32]{};
};

}  // namespace funkmelder
