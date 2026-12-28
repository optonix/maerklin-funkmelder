#include "board.hpp"

namespace funkmelder {

GatewayRadio* GatewayRadio::instance_ = nullptr;

namespace {

void lockEspNowChannel(uint8_t channel) {
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
}

}  // namespace

bool startEthernet(uint8_t& espnow_channel, const GatewayConfig& config) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.disconnect(true, true);

  // WT32-ETH01: LAN8720, PHY address 1, power GPIO16, MDC GPIO23, MDIO GPIO18,
  // 50 MHz clock is an input on GPIO0. GPIO0 must stay free for that clock.
  const bool began = ETH.begin(1, 16, 23, 18, ETH_PHY_LAN8720, ETH_CLOCK_GPIO0_IN);
  Serial.printf("ETH.begin %s\n", began ? "ok" : "failed");

  const uint32_t started = millis();
  while (!ETH.linkUp() && millis() - started < 8000) {
    delay(100);
  }
  if (ETH.linkUp()) {
    Serial.print("ethernet ");
    Serial.println(ETH.localIP());
    lockEspNowChannel(config.espnow_channel);
    espnow_channel = config.espnow_channel;
    return true;
  }

  if (!config.wifi_fallback || config.wifi_ssid[0] == '\0') {
    Serial.println("no ethernet link and no WiFi fallback");
    lockEspNowChannel(config.espnow_channel);
    espnow_channel = config.espnow_channel;
    return false;
  }

  Serial.printf("WiFi fallback SSID %s\n", config.wifi_ssid);
  WiFi.begin(config.wifi_ssid, config.wifi_psk);
  const uint32_t wifi_started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifi_started < 12000) {
    delay(200);
  }
  if (WiFi.status() == WL_CONNECTED) {
    espnow_channel = static_cast<uint8_t>(WiFi.channel());
    Serial.printf("WiFi channel %u (ESP-NOW follows the AP)\n", espnow_channel);
    return false;
  }
  lockEspNowChannel(config.espnow_channel);
  espnow_channel = config.espnow_channel;
  return false;
}

}  // namespace funkmelder
