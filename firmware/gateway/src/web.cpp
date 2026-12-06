#include "web.hpp"

#include "funkmelder/status_api.hpp"
#include "version.hpp"

namespace funkmelder {

StatusSite::StatusSite(GatewayApplication& app, uint8_t espnow_channel)
    : app_(app), espnow_channel_(espnow_channel) {}

void StatusSite::begin() {
  server_.on("/", HTTP_GET, [this]() { handleIndex(); });
  server_.on("/api/nodes", HTTP_GET, [this]() { handleNodes(); });
  server_.on("/api/feedback", HTTP_GET, [this]() { handleFeedback(); });
  server_.on("/api/nodes", HTTP_POST, [this]() { handleAssign(); });
  server_.on("/api/config", HTTP_POST, [this]() { handleConfig(); });
  server_.on("/api/channels", HTTP_POST, [this]() { handleChannels(); });
  server_.on("/api/learn", HTTP_POST, [this]() { handleLearn(); });
  server_.begin();
}

void StatusSite::handle() {
  server_.handleClient();
}

void StatusSite::handleNodes() {
  char body[4096];
  const std::size_t n =
      writeNodesJson(app_.registry(), espnow_channel_, millis(), body, sizeof(body));
  if (n == 0) {
    server_.send(500, "application/json", "{\"error\":\"buffer\"}");
    return;
  }
  server_.send(200, "application/json", body);
}

void StatusSite::handleFeedback() {
  char body[256];
  const std::size_t n = writeFeedbackJson(app_.feedback(), body, sizeof(body));
  if (n == 0) {
    server_.send(500, "application/json", "{\"error\":\"buffer\"}");
    return;
  }
  server_.send(200, "application/json", body);
}

void StatusSite::handleAssign() {
  String body = server_.arg("plain");
  if (server_.hasArg("mac")) {
    body = "mac=" + server_.arg("mac");
    if (server_.hasArg("forget")) {
      body += "&forget=" + server_.arg("forget");
    }
    if (server_.hasArg("base")) {
      body += "&base=" + server_.arg("base");
    }
    if (server_.hasArg("channels")) {
      body += "&channels=" + server_.arg("channels");
    }
    if (server_.hasArg("name")) {
      body += "&name=" + server_.arg("name");
    }
  }
  NodeAssignment assignment;
  if (!parseAssignment(body.c_str(), assignment)) {
    server_.send(400, "text/plain; charset=utf-8", "ungueltige Zuordnung");
    return;
  }
  const bool ok = assignment.forget ? app_.forgetNode(assignment.mac)
                                    : app_.assignNode(assignment.mac, assignment.base_address,
                                                      assignment.channel_count, assignment.name);
  server_.send(ok ? 200 : 409, "text/plain; charset=utf-8", ok ? "ok" : "Konflikt oder voll");
}

void StatusSite::handleChannels() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac)) {
    server_.send(400, "text/plain; charset=utf-8", "MAC fehlt");
    return;
  }
  const int count = server_.arg("channels").toInt();
  if (count < 1 || count > 4) {
    server_.send(400, "text/plain; charset=utf-8", "Kanalzahl 1 bis 4");
    return;
  }
  const bool ok = app_.setNodeChannels(mac, static_cast<uint8_t>(count));
  server_.send(ok ? 200 : 409, "text/plain; charset=utf-8",
               ok ? "Kanalzahl gemerkt, wird beim naechsten Kontakt gesendet" : "nicht moeglich");
}

void StatusSite::handleLearn() {
  const bool on = server_.arg("on") != "0";
  app_.forceLearn(on);
  server_.send(200, "text/plain; charset=utf-8", on ? "Lernen an" : "Lernen aus");
}

void StatusSite::handleConfig() {
  MacAddress mac{};
  if (!parseMac(server_.arg("mac").c_str(), mac)) {
    server_.send(400, "text/plain; charset=utf-8", "MAC fehlt");
    return;
  }
  const bool ok = app_.requestConfigMode(mac);
  server_.send(
      ok ? 200 : 500, "text/plain; charset=utf-8",
      ok ? "Magic-Paket gesendet (Knoten hoert nur im Empfangsfenster)" : "Senden fehlgeschlagen");
}

void StatusSite::handleIndex() {
  char nodes[4096];
  writeNodesJson(app_.registry(), espnow_channel_, millis(), nodes, sizeof(nodes));
  char feedback[256];
  writeFeedbackJson(app_.feedback(), feedback, sizeof(feedback));
  String page;
  page.reserve(6000);
  page += "<!doctype html><meta charset=utf-8><title>Funkmelder Gateway</title>";
  page += "<h1>Funkmelder Gateway</h1>";
  page += "<p>Firmware ";
  page += FW_VERSION;
  page += "</p>";
  page += "<p>Z21-R-BUS UDP 21105, ESP-NOW Kanal ";
  page += String(app_.config().espnow_channel);
  page += ". Rueckmeldung only, keine Lokbefehle.</p>";
  page += "<h2>Knoten</h2><pre>";
  page += nodes;
  page += "</pre><h2>Module (Byte je Modul, Bit0 = Kontakt 1)</h2><pre>";
  page += feedback;
  page += "</pre><h2>Zuordnung</h2>";
  page +=
      "<form method=post action=/api/nodes>"
      "MAC <input name=mac size=20> "
      "Basis <input name=base size=4> "
      "Kanaele <input name=channels value=4 size=2> "
      "Name <input name=name size=16> "
      "<button>Speichern</button></form>";
  page +=
      "<form method=post action=/api/nodes>"
      "MAC <input name=mac size=20> <input type=hidden name=forget value=1>"
      "<button>Vergessen</button></form>";
  const bool learnEnabled = app_.learnEnabled(millis());
  page +=
      "<form method=post action=/api/config>"
      "MAC <input name=mac size=20> "
      "<button>Konfigmodus anfordern</button></form>";
  page +=
      "<form method=post action=/api/channels>"
      "MAC <input name=mac size=20> Kanaele <input name=channels value=1 size=2> "
      "<button>Kanalzahl senden</button></form>";
  page += learnEnabled ? "<p>Lernmodus an.</p>" : "<p>Lernmodus aus.</p>";
  page +=
      "<form method=post action=/api/learn>"
      "<input type=hidden name=on value=1><button>Lernen einschalten</button></form>";
  page +=
      "<form method=post action=/api/learn>"
      "<input type=hidden name=on value=0><button>Lernen ausschalten</button></form>";
  server_.send(200, "text/html; charset=utf-8", page);
}

}  // namespace funkmelder
