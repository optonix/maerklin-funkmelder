#include "funkmelder/node_ota_status.hpp"

#include "funkmelder/config.hpp"

#include <cstdio>
#include <cstring>

namespace funkmelder {

const char* nodeOtaPhaseName(NodeOtaPhase phase) {
  switch (phase) {
    case NodeOtaPhase::Queued:
      return "queued";
    case NodeOtaPhase::WaitContact:
      return "wait_contact";
    case NodeOtaPhase::AwaitingNode:
      return "awaiting_node";
    case NodeOtaPhase::ApOpen:
      return "ap_open";
    case NodeOtaPhase::NodeConnected:
      return "node_connected";
    case NodeOtaPhase::Downloading:
      return "downloading";
    case NodeOtaPhase::DownloadDone:
      return "download_done";
    case NodeOtaPhase::Success:
      return "success";
    case NodeOtaPhase::Failed:
      return "error";
    case NodeOtaPhase::None:
    default:
      return "idle";
  }
}

namespace {

uint32_t ageSec(uint32_t now_ms, uint32_t then_ms) {
  if (then_ms == 0 || now_ms < then_ms) {
    return 0;
  }
  return static_cast<uint32_t>((now_ms - then_ms) / 1000u);
}

}  // namespace

std::size_t formatNodeOtaUiLine(const NodeRegistry& registry, const NodeUpdateSlot& slot,
                                uint32_t now_ms, char* out, std::size_t cap) {
  if (out == nullptr || cap == 0) {
    return 0;
  }
  const NodeRecord* node = registry.find(slot.mac);
  const uint32_t elapsed = ageSec(now_ms, slot.started_ms);
  const uint32_t phase_elapsed = ageSec(now_ms, slot.phase_ms);
  const uint32_t last_seen =
      node != nullptr && node->last_seen_ms != 0 ? ageSec(now_ms, node->last_seen_ms) : 0;
  const uint32_t expect_hb = kDefaultHeartbeatMs / 1000u;

  switch (slot.ota_phase) {
    case NodeOtaPhase::Queued:
      return static_cast<std::size_t>(std::snprintf(
          out, cap, "In Warteschlange · läuft seit %lus", static_cast<unsigned long>(elapsed)));
    case NodeOtaPhase::WaitContact:
      if (slot.ota_ap_open) {
        return static_cast<std::size_t>(std::snprintf(
            out, cap,
            "Zugangspunkt Funkmelder-OTA offen, warte auf Knotenkontakt für Update-Befehl "
            "(letzter Kontakt vor %lus) · %lus",
            static_cast<unsigned long>(last_seen), static_cast<unsigned long>(elapsed)));
      }
      return static_cast<std::size_t>(std::snprintf(
          out, cap,
          "Befehl wartet auf nächsten Kontakt des Knotens (letzter Kontakt vor %lus, nächster "
          "Heartbeat erwartet in ca. %lus) · %lus",
          static_cast<unsigned long>(last_seen), static_cast<unsigned long>(expect_hb),
          static_cast<unsigned long>(elapsed)));
    case NodeOtaPhase::AwaitingNode:
      return static_cast<std::size_t>(std::snprintf(
          out, cap,
          "Befehl zugestellt (Versuch %u/%u), warte auf OTA-Modus des Knotens · %lus",
          static_cast<unsigned>(slot.command_attempts),
          static_cast<unsigned>(funkmelder::FirmwareQueue::kMaxCommandDeliveries),
          static_cast<unsigned long>(phase_elapsed)));
    case NodeOtaPhase::ApOpen:
      return static_cast<std::size_t>(std::snprintf(
          out, cap, "Zugangspunkt Funkmelder-OTA offen · %lus",
          static_cast<unsigned long>(phase_elapsed)));
    case NodeOtaPhase::NodeConnected:
      if (slot.station_ip[0] != '\0') {
        return static_cast<std::size_t>(std::snprintf(
            out, cap, "Knoten verbunden (%s) · %lus", slot.station_ip,
            static_cast<unsigned long>(phase_elapsed)));
      }
      return static_cast<std::size_t>(std::snprintf(
          out, cap, "Knoten verbunden an Funkmelder-OTA · %lus",
          static_cast<unsigned long>(phase_elapsed)));
    case NodeOtaPhase::Downloading: {
      if (slot.download_total > 0 && slot.download_bytes >= 0) {
        const int pct = static_cast<int>((100 * slot.download_bytes) / slot.download_total);
        return static_cast<std::size_t>(std::snprintf(
            out, cap, "Download läuft · %d%% (%lld / %lld Bytes) · %lus", pct,
            static_cast<long long>(slot.download_bytes),
            static_cast<long long>(slot.download_total),
            static_cast<unsigned long>(phase_elapsed)));
      }
      return static_cast<std::size_t>(std::snprintf(out, cap, "Download läuft · %lus",
                                                    static_cast<unsigned long>(phase_elapsed)));
    }
    case NodeOtaPhase::DownloadDone:
      return static_cast<std::size_t>(std::snprintf(
          out, cap, "Download fertig, Knoten startet neu · %lus",
          static_cast<unsigned long>(phase_elapsed)));
    case NodeOtaPhase::Success:
      return static_cast<std::size_t>(
          std::snprintf(out, cap, "Knoten meldet Zielversion · erfolgreich · %lus",
                        static_cast<unsigned long>(elapsed)));
    case NodeOtaPhase::Failed:
      return static_cast<std::size_t>(std::snprintf(
          out, cap, "Fehler: %s · %lus", slot.error[0] != '\0' ? slot.error : "unbekannt",
          static_cast<unsigned long>(elapsed)));
    default:
      return static_cast<std::size_t>(std::snprintf(out, cap, "Bereit"));
  }
}

bool appendNodeOtaJsonExtras(const NodeUpdateSlot& slot, uint32_t now_ms, char* out,
                             std::size_t cap, std::size_t& used) {
  if (out == nullptr || used >= cap) {
    return false;
  }
  const uint32_t elapsed_ms =
      slot.started_ms == 0 || now_ms < slot.started_ms ? 0 : (now_ms - slot.started_ms);
  char chunk[96];
  const int n0 = std::snprintf(chunk, sizeof(chunk), ",\"ota_phase\":\"%s\",\"elapsed_ms\":%lu",
                               nodeOtaPhaseName(slot.ota_phase),
                               static_cast<unsigned long>(elapsed_ms));
  if (n0 < 0 || static_cast<std::size_t>(n0) >= sizeof(chunk)) {
    return false;
  }
  if (used + static_cast<std::size_t>(n0) >= cap) {
    return false;
  }
  std::memcpy(out + used, chunk, static_cast<std::size_t>(n0));
  used += static_cast<std::size_t>(n0);
  out[used] = '\0';
  int n = 0;
  if (slot.ota_phase == NodeOtaPhase::Downloading && slot.download_total > 0 &&
      slot.download_bytes >= 0) {
    n = std::snprintf(out + used, cap - used, ",\"bytes\":%lld,\"total\":%lld",
                      static_cast<long long>(slot.download_bytes),
                      static_cast<long long>(slot.download_total));
    if (n < 0 || used + static_cast<std::size_t>(n) >= cap) {
      return false;
    }
    used += static_cast<std::size_t>(n);
    out[used] = '\0';
  }
  if (slot.station_ip[0] != '\0') {
    n = std::snprintf(chunk, sizeof(chunk), ",\"station_ip\":\"%s\"", slot.station_ip);
    if (n < 0 || static_cast<std::size_t>(n) >= sizeof(chunk) || used + static_cast<std::size_t>(n) >= cap) {
      return false;
    }
    std::memcpy(out + used, chunk, static_cast<std::size_t>(n));
    used += static_cast<std::size_t>(n);
    out[used] = '\0';
  }
  if (slot.error[0] != '\0' &&
      (slot.ota_phase == NodeOtaPhase::Failed || slot.state == NodeUpdateState::Error)) {
    if (used + 12 >= cap) {
      return false;
    }
    std::memcpy(out + used, ",\"error\":\"", 11);
    used += 11;
    for (const char* p = slot.error; *p != '\0'; ++p) {
      if (used + 2 >= cap) {
        return false;
      }
      if (*p == '"' || *p == '\\') {
        out[used++] = '\\';
      }
      out[used++] = *p;
    }
    if (used + 2 >= cap) {
      return false;
    }
    out[used++] = '"';
    out[used] = '\0';
  }
  return true;
}

}  // namespace funkmelder