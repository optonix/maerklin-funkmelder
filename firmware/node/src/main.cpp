#include "boot_store.hpp"
#include "ota.hpp"
#include "portal.hpp"
#include "version.hpp"

#include "funkmelder/power_cycle.hpp"

#include <cstdio>

// Reads the internal rail instead of the unconnected TOUT pin.
ADC_MODE(ADC_VCC);

namespace {

constexpr char kNodePath[] = "/node.cfg";

funkmelder::CompensatingClock g_clock;
funkmelder::GpioSampler g_inputs;
funkmelder::EspVcc g_vcc;
funkmelder::EspPower g_power(g_clock);
funkmelder::EspNowLink g_radio;
funkmelder::NodeStore g_store;
funkmelder::NodeApplication* g_app = nullptr;
funkmelder::PowerCycleDetector g_boot_cycle;

funkmelder::MacAddress ownMac() {
  uint8_t raw[6] = {};
  WiFi.macAddress(raw);
  funkmelder::MacAddress mac{};
  std::memcpy(mac.bytes, raw, 6);
  return mac;
}

void serviceBootCounter() {
  g_boot_cycle.tick(millis());
  uint8_t count = 0;
  if (g_boot_cycle.takePersist(count)) {
    funkmelder::bootCounterSave(count);
  }
  if (g_boot_cycle.adoptTriggered() && g_app != nullptr) {
    g_boot_cycle.clearAdoptTrigger();
    g_app->enterAdoptMode(millis());
  }
}

}  // namespace

void setup() {
  // Detector first: raw EEPROM sector, independent of LittleFS, node.cfg, WiFi, OTA.
  funkmelder::bootCounterBegin();
  g_boot_cycle.setStoredCount(funkmelder::bootCounterLoad());
  g_boot_cycle.onBoot();

  Serial.begin(115200);
  Serial.printf("funkmelder node %s\n", FW_VERSION);
  pinMode(funkmelder::kConfigGpio, INPUT_PULLUP);
  delay(30);
  const bool button = digitalRead(funkmelder::kConfigGpio) == LOW;
  const bool fs_ok = g_store.begin();
  g_inputs.begin();
  serviceBootCounter();

  static funkmelder::NodeConfig config;
  config = funkmelder::defaultNodeConfig();
  std::snprintf(config.firmware, sizeof(config.firmware), "%s", FW_VERSION);
  static char text[512];
  if (fs_ok && g_store.loadText(kNodePath, text, sizeof(text))) {
    funkmelder::NodeConfig parsed;
    if (funkmelder::parseNodeConfig(text, parsed)) {
      config = parsed;
      std::snprintf(config.firmware, sizeof(config.firmware), "%s", FW_VERSION);
    }
  }
  if (button) {
    Serial.println("entering config portal");
    funkmelder::runConfigPortal(config, g_store);
  }

  g_app = new funkmelder::NodeApplication(config, ownMac(), funkmelder::kContactGpios, g_clock,
                                          g_inputs, g_vcc, g_radio, g_power);
  serviceBootCounter();
  Serial.printf("node channels=%u esp-now channel=%u boot_count=%u fs=%u\n", config.channel_count,
                config.wifi_channel, g_boot_cycle.storedCount(), fs_ok ? 1u : 0u);
}

void loop() {
  serviceBootCounter();
  if (g_app == nullptr) {
    return;
  }
  if (g_app->otaRequested()) {
    funkmelder::NodeConfig config = g_app->controller().config();
    funkmelder::runNodeOta(config);
    g_app->clearOtaRequest();
  }
  if (g_app->configRequested()) {
    funkmelder::NodeConfig config = g_app->controller().config();
    funkmelder::runConfigPortal(config, g_store, g_app->configTimeoutMs());
  }
  funkmelder::NodeConfig stored;
  if (g_app->takePersist(stored)) {
    char text[512];
    if (funkmelder::writeNodeConfig(stored, text, sizeof(text))) {
      g_store.saveText(kNodePath, text);
    }
  }
  const funkmelder::NodeStep step = g_app->poll();
  uint8_t unused = 0;
  (void)g_app->takePowerCyclePersist(unused);
  static bool adopt_logged = false;
  if (g_app->adoptModeActive() && !adopt_logged) {
    adopt_logged = true;
    Serial.println("Notfallmodus aktiv (10 min)");
  }
  if (!g_app->adoptModeActive()) {
    adopt_logged = false;
  }
  if (step == funkmelder::NodeStep::Listening) {
    delay(2);
  }
  if (step == funkmelder::NodeStep::Ota) {
    funkmelder::NodeConfig config = g_app->controller().config();
    funkmelder::runNodeOta(config);
    g_app->clearOtaRequest();
  }
}
