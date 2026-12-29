#include "ota.hpp"
#include "portal.hpp"
#include "version.hpp"

#include <cstdio>

// Reads the internal rail instead of the unconnected TOUT pin.
ADC_MODE(ADC_VCC);

namespace {

constexpr char kNodePath[] = "/node.cfg";
constexpr char kPowerCyclePath[] = "/pcnt";

funkmelder::CompensatingClock g_clock;
funkmelder::GpioSampler g_inputs;
funkmelder::EspVcc g_vcc;
funkmelder::EspPower g_power(g_clock);
funkmelder::EspNowLink g_radio;
funkmelder::NodeStore g_store;
funkmelder::NodeApplication* g_app = nullptr;

funkmelder::MacAddress ownMac() {
  uint8_t raw[6] = {};
  WiFi.macAddress(raw);
  funkmelder::MacAddress mac{};
  std::memcpy(mac.bytes, raw, 6);
  return mac;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("funkmelder node %s\n", FW_VERSION);
  pinMode(funkmelder::kConfigGpio, INPUT_PULLUP);
  delay(30);
  const bool button = digitalRead(funkmelder::kConfigGpio) == LOW;
  g_store.begin();
  g_inputs.begin();

  static funkmelder::NodeConfig config;
  config = funkmelder::defaultNodeConfig();
  std::snprintf(config.firmware, sizeof(config.firmware), "%s", FW_VERSION);
  static char text[512];
  if (g_store.loadText(kNodePath, text, sizeof(text))) {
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
  uint8_t boot_count = 0;
  char count_text[8];
  if (g_store.loadText(kPowerCyclePath, count_text, sizeof(count_text))) {
    boot_count = static_cast<uint8_t>(atoi(count_text));
  }
  g_app->beginPowerCycle(boot_count);
  Serial.printf("node channels=%u esp-now channel=%u boot_count=%u\n", config.channel_count,
                config.wifi_channel, boot_count);
}

void loop() {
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
  uint8_t boot_count = 0;
  if (g_app->takePowerCyclePersist(boot_count)) {
    char count_text[8];
    std::snprintf(count_text, sizeof(count_text), "%u", boot_count);
    g_store.saveText(kPowerCyclePath, count_text);
  }
  static bool adopt_logged = false;
  if (g_app->adoptModeActive() && !adopt_logged) {
    adopt_logged = true;
    Serial.println("Notfallmodus aktiv (10 min)");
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
