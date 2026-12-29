#include "board.hpp"
#include "version.hpp"
#include "web.hpp"

#include <Preferences.h>

#include "funkmelder/event_log.hpp"
#include "funkmelder/secret_util.hpp"

#include <esp_system.h>

#if defined(FUNKMELDER_GATEWAY_WIFI)
#include "wifi_uplink.hpp"
#endif

namespace {

constexpr char kGatewayPath[] = "/gateway.cfg";

funkmelder::ArduinoClock g_clock;
funkmelder::GatewayRadio g_radio;
funkmelder::EthUdp g_udp;
funkmelder::GatewayStore g_store;
funkmelder::GatewayApplication* g_app = nullptr;
funkmelder::EventLog g_log;
funkmelder::StatusSite* g_site = nullptr;
#if defined(FUNKMELDER_GATEWAY_WIFI)
funkmelder::WifiUplink g_wifi;
#endif

funkmelder::MacAddress ownMac() {
  uint8_t raw[6] = {};
  if (esp_wifi_get_mac(WIFI_IF_STA, raw) != ESP_OK) {
    WiFi.macAddress(raw);
  }
  funkmelder::MacAddress mac{};
  std::memcpy(mac.bytes, raw, 6);
  return mac;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("funkmelder gateway %s\n", FW_VERSION);
  g_store.begin();

  static funkmelder::GatewayConfig config;
  config = funkmelder::defaultGatewayConfig();
  static char text[512];
  if (g_store.loadText(kGatewayPath, text, sizeof(text))) {
    funkmelder::GatewayConfig parsed;
    if (funkmelder::parseGatewayConfig(text, parsed)) {
      config = parsed;
    }
  }

  uint8_t channel =
      config.espnow_channel == 0 ? funkmelder::kDefaultWifiChannel : config.espnow_channel;
#if defined(FUNKMELDER_GATEWAY_WIFI)
  g_wifi.start(config);
  channel = g_wifi.channel();
  const bool lock_channel = false;
#else
  funkmelder::startEthernet(channel, config);
  const bool lock_channel = true;
#endif

  if (!g_radio.begin(channel, lock_channel)) {
    Serial.println("ESP-NOW init failed");
  }
  const funkmelder::MacAddress boot_mac = ownMac();
  funkmelder::logRadioBootState(boot_mac, channel);
  if (!g_udp.begin(config.udp_port)) {
    Serial.println("UDP bind failed");
  }

  if (funkmelder::secretIsEmpty(config.secret)) {
    auto rng = []() -> uint32_t { return esp_random(); };
    funkmelder::generatePrintableSecret(config.secret, sizeof(config.secret), rng);
    Serial.println("neuer Installationsschluessel erzeugt");
  }
  g_app = new funkmelder::GatewayApplication(config, g_clock, g_radio, g_udp, &g_store);
  g_app->setEventLog(&g_log);
  g_log.add(millis(), funkmelder::LogSource::Gateway, nullptr, funkmelder::LogCategory::System,
            funkmelder::LogLevel::Info, "Gateway gestartet");
  g_app->setIdentity(boot_mac);
  g_app->setSharedSecret(config.secret);
  g_app->observeChannel(channel, millis());
  g_app->startLearnWindow(millis());
  g_app->loadRegistry();
#if defined(FUNKMELDER_GATEWAY_WIFI)
  {
    Preferences prefs;
    prefs.begin("funkmelder", false);
    prefs.putString("secret", config.secret);
    prefs.end();
  }
#endif
  g_site = new funkmelder::StatusSite(*g_app, g_log, &g_radio, channel);
  g_site->begin();
  Serial.printf("Z21 UDP %u, ESP-NOW channel %u, nodes %u\n", config.udp_port, channel,
                static_cast<unsigned>(g_app->registry().usedCount()));
}

void loop() {
#if defined(FUNKMELDER_GATEWAY_WIFI)
  g_wifi.loop();
  if (g_app != nullptr && g_wifi.connected()) {
    const uint8_t channel = g_wifi.channel();
    g_radio.followChannel(channel);
    g_app->observeChannel(channel, millis());
  }
#endif
  if (g_app != nullptr) {
    g_app->poll();
  }
  if (g_site != nullptr) {
    g_site->handle();
  }
}
