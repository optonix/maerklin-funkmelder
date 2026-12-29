# Changelog

## v0.2.10 — 2026-12-29

### Fixed

- **Knoten-OTA:** `noteOtaApOpen()` setzte die Phase von `WaitContact` auf `ApOpen`, bevor der Update-Befehl gesendet wurde — `wantsUpdate()` blieb false und der Knoten bekam nie `kCommandUpdateFirmware`. Der AP-Status wird separat (`ota_ap_open`) gehalten; Phasenwechsel zu `ApOpen` nur nach erfolgreich zugestelltem Befehl (`AwaitingNode`).
- **Kompakt-Log:** Zeilen `Update-Befehl an <Knoten> gesendet/fehlgeschlagen (Versuch x/3)` bei jedem Sendeversuch.

## v0.2.9 — 2026-12-29

### Fixed

- **Knoten-OTA (ältere Knoten-Firmware):** Die Firmware-Warteschlange startet jetzt vor der ESP-NOW-Verarbeitung, sodass ein eingereihtes Update im gleichen Poll-Zyklus wie der nächste Heartbeat den Befehl senden kann (zuvor blieb der Job oft in `Queued`, bis zum nächsten Zyklus).
- **Hängende OTA-Jobs:** Erneutes „Diesen Knoten aktualisieren“ setzt einen steckengebliebenen Job zurück (außer während AP/Download). Verwaiste `Updating`-Slots ohne aktive Job-Zuordnung werden nach Kontakt-Timeout als Fehler markiert.
- **Gateway-Web-UI:** Eingebettete `ui_gz.hpp` wird wieder aus `index.html` erzeugt und in CI gegen Abweichungen geprüft — der Firmware-Tab zeigt OTA-Phasen, Abbrechen und Erneut versuchen wie vorgesehen.
- **Kompakt-Log:** Jeder erfolgreich gesendete Update-Befehl erzeugt eine Firmware-Logzeile mit Phase und Detailtext.

## v0.2.8 — 2026-12-29

### Fixed

- **Knoten-OTA-Endlosschleife:** Gateway sendet den Update-Befehl höchstens dreimal und nicht erneut bei jedem Probe, bis ein Timeout abläuft. Der Befehl enthält die Zielversion; Knoten ignorieren Updates, wenn sie bereits auf dem Zielstand sind, und senden Info mit der echten Versionsnummer, bevor OTA startet.
- **Version „dev+bc“:** Gespeicherte Node-Konfiguration überschrieb die Build-Version mit dem Default `dev`; nach dem Laden wird wieder `FW_VERSION` gesetzt. Versionsvergleich normalisiert legacy `+bc`-Suffixe.
- **Log-Tab:** Inkrementelles Nachladen (`since`) dedupliziert nach `seq` und verhindert parallele Abrufe.

### Changed

- **Broadcast als Normalmodus:** Knoten senden standardmäßig per Broadcast mit Gateway-Ack (`FUNKMELDER_NODE_BROADCAST_DEFAULT`). Broadcast wird in der UI getrennt von der Version angezeigt.
- **Knoten-OTA-Status:** Firmware-Tab und Gateway-Log zeigen Phasen (Kontakt, Befehl, AP, Download mit Fortschritt, Erfolg/Fehler) inkl. **Abbrechen** und **Erneut versuchen**.
- **OTA-Download:** Log-Eintrag wenn der Funk-Loop während `node.bin` pausiert; HTTP-Header `x-ESP8266-Version`.

## v0.2.7 — 2026-12-29

### Fixed

- **Gateway ESP-NOW unicast ACK:** Leave Wi-Fi promiscuous mode off on the gateway. Sniffer mode (used only for RSSI) prevented the MAC layer from ACKing node unicasts, so ESP8266 nodes fell back to broadcast while beacons still worked.
- **Gateway log:** Info frames log the real ESP-NOW channel instead of a corrupted `wifi_channel` byte (firmware text overwrites that field in the wire format).

### Added

- Gateway serial line at boot: STA MAC, AP MAC, beacon MAC, Wi-Fi mode, ESP-NOW channel, promiscuous flag.

## v0.2.6 — 2026-12-29

### Fixed

- **ESP8266 ESP-NOW unicast:** Restore the v0.1.2 pairing (`ESP_NOW_ROLE_CONTROLLER` + fresh `ESP_NOW_ROLE_SLAVE` peer per send). v0.2.x kept COMBO peers without re-adding them; the send callback then reported failure even when `esp_now_send` returned OK, so nodes never got past channel lock.
- **Broadcast fallback:** If unicast fails while beacons are still heard, nodes send Occupancy/Info/Heartbeat as broadcast and stay on the locked channel; the gateway logs `Knoten sendet Broadcast-Fallback`.

### Added

- Node serial `air:` debug lines (compile-time `FUNKMELDER_NODE_AIR_DEBUG` on the node env).
- Heartbeat desync: MAC-derived 0–3 s boot offset and ±10 % jitter on each interval after a sent packet.