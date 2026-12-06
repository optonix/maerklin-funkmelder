#pragma once

#include "funkmelder/admin_gate.hpp"
#include "funkmelder/gateway_application.hpp"

#include <WebServer.h>
#include <WebSocketsServer.h>

namespace funkmelder {

class StatusSite {
 public:
  StatusSite(GatewayApplication& app, uint8_t espnow_channel);
  void begin();
  void handle();

 private:
  bool guard();
  std::size_t fillSnapshot(char* out, std::size_t cap);
  void sendJson(int code, const char* body);
  void serveUi();
  void handleSnapshot();
  void handleNodes();
  void handleFeedback();
  void handleAssign();
  void handleConfig();
  void handleChannels();
  void handleLearn();
  void handleLogin();
  void handlePassword();
  void handleMeta();
  void handleCheck();
  void handleAdopt();
  void handleExport();
  void handleImport();
  void handleWifi();
  void handleSecret();
  void handleReboot();
  void handleOta();
  void handleOtaUpload();

  GatewayApplication& app_;
  uint8_t espnow_channel_;
  AdminGate admin_{};
  WebServer server_{80};
  WebSocketsServer ws_{81};
  uint32_t last_push_ms_ = 0;
};

}  // namespace funkmelder
