#include "board.hpp"
#include "version.hpp"
#include "web.hpp"

namespace {

constexpr char kGatewayPath[] = "/gateway.cfg";

funkmelder::ArduinoClock g_clock;
funkmelder::GatewayRadio g_radio;
funkmelder::EthUdp g_udp;
funkmelder::GatewayStore g_store;
funkmelder::GatewayApplication* g_app = nullptr;
funkmelder::StatusSite* g_site = nullptr;

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("funkmelder gateway %s\n", FW_VERSION);
  g_store.begin();

  funkmelder::GatewayConfig config = funkmelder::defaultGatewayConfig();
  char text[256];
  if (g_store.loadText(kGatewayPath, text, sizeof(text))) {
    funkmelder::GatewayConfig parsed;
    if (funkmelder::parseGatewayConfig(text, parsed)) {
      config = parsed;
    }
  }

  uint8_t channel = config.espnow_channel;
  funkmelder::startEthernet(channel, config);
  config.espnow_channel = channel;

  if (!g_radio.begin(channel)) {
    Serial.println("ESP-NOW init failed");
  }
  if (!g_udp.begin(config.udp_port)) {
    Serial.println("UDP bind failed");
  }

  g_app = new funkmelder::GatewayApplication(config, g_clock, g_radio, g_udp, &g_store);
  g_app->loadRegistry();
  g_site = new funkmelder::StatusSite(*g_app, channel);
  g_site->begin();
  Serial.printf("Z21 UDP %u, ESP-NOW channel %u, nodes %u\n", config.udp_port, channel,
                static_cast<unsigned>(g_app->registry().usedCount()));
}

void loop() {
  if (g_app != nullptr) {
    g_app->poll();
  }
  if (g_site != nullptr) {
    g_site->handle();
  }
}
