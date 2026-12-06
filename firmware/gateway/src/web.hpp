#pragma once

#include "funkmelder/gateway_application.hpp"

#include <WebServer.h>

namespace funkmelder {

class StatusSite {
public:
  StatusSite(GatewayApplication& app, uint8_t espnow_channel);
  void begin();
  void handle();

private:
  void handleIndex();
  void handleNodes();
  void handleFeedback();
  void handleAssign();
  void handleConfig();
  void handleChannels();
  void handleLearn();

  GatewayApplication& app_;
  uint8_t espnow_channel_;
  WebServer server_{80};
};

}  // namespace funkmelder
