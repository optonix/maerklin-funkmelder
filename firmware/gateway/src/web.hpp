#pragma once

#include "funkmelder/admin_gate.hpp"
#include "funkmelder/event_log.hpp"
#include "funkmelder/gateway_application.hpp"

#include <FS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>

namespace funkmelder {

class GatewayRadio;

class StatusSite {
public:
  StatusSite(GatewayApplication& app, EventLog& log, GatewayRadio* radio, uint8_t espnow_channel);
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
  void handleFirmware();
  void handleNodeImageUpload();
  void handleNodeImageDone();
  void handleFirmwareUpdate();
  void handleFirmwareCancel();
  void handleFirmwareRetry();
  void trackOtaStations();
  void handleGatewayGithub();
  void handleNodeGithub();
  void beginOtaProgressStream();
  void emitOtaProgress(const char* line);
  void endOtaProgressStream();
  void handleNodeImageDownload();
  void syncOtaAccessPoint();
  void drainRadioEvents();
  void handleLogs();
  void handleLogsConfig();
  void handleLogsClear();
  void persistLogConfig();
  void loadLogConfig();
  String postBodyFromArgsOrPlain(const char* const* keys, std::size_t key_count);

  GatewayApplication& app_;
  EventLog& log_;
  GatewayRadio* radio_;
  uint8_t espnow_channel_;
  AdminGate admin_{};
  WebServer server_{80};
  WebSocketsServer ws_{81};
  uint32_t last_push_ms_ = 0;
  File node_image_;
  bool node_image_ok_ = false;
  bool ota_ap_up_ = false;
};

}  // namespace funkmelder
