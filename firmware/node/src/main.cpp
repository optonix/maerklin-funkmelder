#include "ota.hpp"
#include "portal.hpp"
#include "version.hpp"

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

  funkmelder::NodeConfig config = funkmelder::defaultNodeConfig();
  std::snprintf(config.firmware, sizeof(config.firmware), "%s", FW_VERSION);
  char text[400];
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
  Serial.printf("node channels=%u esp-now channel=%u\n", config.channel_count, config.wifi_channel);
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
    char text[400];
    if (funkmelder::writeNodeConfig(stored, text, sizeof(text))) {
      g_store.saveText(kNodePath, text);
    }
  }
  const funkmelder::NodeStep step = g_app->poll();
  if (step == funkmelder::NodeStep::Listening) {
    delay(2);
  }
  if (step == funkmelder::NodeStep::Ota) {
    funkmelder::NodeConfig config = g_app->controller().config();
    funkmelder::runNodeOta(config);
    g_app->clearOtaRequest();
  }
}
