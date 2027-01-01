# Changelog

## v0.4.1 — 2027-01-01

### Added

- **Melder online:** Die Übersicht zeigt je Melder **Online**, **Verzögert** oder **Offline**, „zuletzt gesehen vor …“ und oben „N von M Meldern online“. Grün bedeutet nur Online. Frisch übernommene Melder haben einen gestrichelten Rand, keinen grünen.
- **Rohpegel:** Melder ab v0.4.1 senden nach Occupancy und Heartbeat einen Statusrahmen (Typ 12) mit dem ungefilterten Pin-Pegel und Zählern für Belegen und Freiwerden. Die Übersicht zeigt `raw` neben der Maske. Ältere Gateways verwerfen Typ 12 und bleiben mit Occupancy und Heartbeat kompatibel. Ältere Melder senden keinen Rohpegel; die Anzeige bleibt „raw unbekannt“.

### Fixed

- **Lernfenster:** Restzeit und Ablauf rechnen wrap-sicher. **Einschalten** öffnet wieder 10 Minuten und endet danach. Die Restzeit ist nicht mehr `4294967295`.
- **Kanal:** Gateway und Melder melden den tatsächlich benutzten ESP-NOW-Kanal. Eine Abweichung erscheint nur, wenn beide Seiten einen gültigen Kanal 1…13 haben und diese sich unterscheiden.
- **Leere Felder:** RSSI, Spannung, Firmware und Alter werden mit dem ersten Kontakt gefüllt. Fehlt ein Wert noch, steht **unbekannt** statt 0 oder einem leeren Feld.
- **Frisch übernommen:** `learned_age_ms` läuft mit und die Markierung endet nach 10 Minuten.
- **Hängende Belegung:** Nach dem Light-Sleep setzt der Melder die Kontakteingänge wieder auf INPUT, bevor er sie liest. Ein GPIO-Wakeup konnte den Pegel sonst auf LOW halten, bis der Melder neu startete. Entprellung, Abfallverzögerung und Heartbeat selbst haben die Belegung nicht festgehalten: bleibt der Pin HIGH, wird nach 1,5 s frei.

## v0.4.0 — 2026-12-29

### Changed

- **Gateway-Plattform:** Beide Gateway-Umgebungen (`gateway_esp32dev`, `gateway`) nutzen PlatformIO `espressif32@8.0.0` mit Arduino-ESP32 **3.3.12** (ESP-IDF v5.5.5). PlatformIO 9.0.0 wäre Arduino 4.0.0 und bleibt außen vor. Der Melder bleibt auf `espressif8266@4.2.1`.
- **ESP-NOW auf Arduino 3:** Empfang über `esp_now_recv_info_t`, Sende-Callback über `esp_now_send_info_t`. RSSI kommt wieder paketweise aus `rx_ctrl`, ohne Promiscuous-Modus, und steht wieder in der Oberfläche.
- **OTA-Partition unverändert:** `default.csv` bleibt gleich (App-Slots `0x140000`, LittleFS ab `0x290000`). Ein OTA von v0.3.1 schreibt nur den App-Slot; Registry, `/gateway.cfg` und NVS `funkmelder` bleiben erhalten. Nachweis: `test_v031_registry_config_and_backup_formats_still_load`.
- **Protokoll unverändert:** Melder v0.2.x und v0.3.x bleiben kompatibel, einschließlich Knoten-OTA, Info-wanted, Schlüsselwechsel und Notfall-Übernahme. Invarianten I1 und I2 gelten weiter.

### Fixed

- **Einstellungen:** Die WLAN-Karte streckt sich nicht mehr auf die Höhe der Anlagen-Karte. SSID, Passwort und Speichern behalten normale Größe.

## v0.3.1 — 2026-12-29

### Added

- **Firmware-Tab:** Button **Jetzt prüfen** lädt GitHub-Release manuell (kein automatisches Intervall). Klare Zustände für Gateway und Knoten-Abbild: **Aktuell**, **Neue Version vX verfügbar**, **GitHub nicht erreichbar**, **Noch nicht geprüft**, plus **zuletzt geprüft um HH:MM**.
- **Gemeldete Knoten-Version:** Das Gateway speichert die letzte `fw_version` pro Melder in der Registry (nur bei Änderung). Nach Gateway-Neustart fordert ein **Info wanted**-Bit in der Ack (ältere Melder ignorieren) Melder ≥ v0.3.1 auf, ein Info zu senden (rate-limited). Flotten-OTA und **Alle veralteten** überspringen Melder ohne Version.

### Fixed

- **Registry nach OTA:** Gateway v0.3.1 lädt Registry-Blobs der Speicherversionen 1, 2 und 3 (v0.3.0 schreibt Version 2).
- **Knoten-OTA Abschlusszeile:** Erfolg und Fehler frieren Dauer und Zeitpunkt am Gateway ein (`finished_ms`, strukturierte JSON-Felder). Die UI zeigt **Aktualisiert auf vX um HH:MM, Dauer N s** ohne laufenden Sekundenzähler; nach 10 Minuten normale Karte.

## v0.3.0 — 2026-12-29

### Added

- **Eigener Installationsschlüssel:** Beim ersten Start ohne gespeicherten Schlüssel erzeugt das Gateway 16 Zeichen aus dem Hardware-Zufall. Anzeige in den Einstellungen maskiert, mit Anzeigen und Kopieren. Steht noch der Standard `funkmelder`, erscheint ein Banner „Eigenen Schlüssel erzeugen und an alle Melder verteilen“.
- **Sicherung mit Schlüssel:** Export ist Version 2 und enthält den Schlüssel (vertraulich, Download nur nach Anmeldung). Import stellt nach Bestätigung Schlüssel und Zuordnung wieder her. Sicherungen der Version 1 bleiben lesbar.
- **Schlüsselwechsel über Funk:** Zweiphasiger, mit dem aktuellen Schlüssel signierter Befehl. Der neue Schlüssel geht XOR-verknüpft mit einem HMAC-Schlüsselstrom. Melder merken vor, bestätigen und behalten den alten Schlüssel in einer Schonfrist. Oberfläche zeigt den Stand je Melder; ausgefallene Melder bekommen den Wechsel später. Erst möglich, wenn alle Melder v0.3.0 melden.
- **Notfallmodus am Melder:** Fünf Netzzyklen mit 1–4 s Ein. Zähler im EEPROM-Sektor mit CRC, gelesen vor LittleFS. Adopt nur im RAM, 10 Minuten, reversibel. Gateway übernimmt nur nach **Notfall-Übernahme starten**. Anleitung: [docs/handbuch.md](docs/handbuch.md#5-notfall-und-wiederherstellung), Invarianten: [docs/invarianten.md](docs/invarianten.md).
- **Schlüsselwechsel:** Abschluss und Abbruch durch den Nutzer; fehlende Melder namentlich. Vorgemerkter Schlüssel ohne Bestätigung verfällt, der alte Schlüssel bleibt.
- **Flotten-OTA:** Kanarienvogel zuerst, 2 Minuten Heartbeats, Stopp bei Fehler. Melder prüft Größe, Magic und MD5 vor dem Flash. Kein Auto-Rollback auf ESP8266.
- **Gemischte Flotten:** Protokollversion bleibt 1. Melder v0.2.x arbeiten mit einem Gateway v0.3.0 weiter, solange derselbe Schlüssel gilt, einschließlich OTA.

### Notes

- Die Ausschaltzeit kann der Melder nach Stromverlust nicht messen. Standardvorgabe 2 s; Hold-up des Kondensators auf der Anlage messen.

## v0.2.11 — 2026-12-29

### Fixed

- **Firmware-Tab:** Seite wird nur einmal aufgebaut; Status und Knoten-Karten werden per MAC aktualisiert, ohne Buttons bei jedem Refresh (2 s / WebSocket) zu ersetzen. Klicks laufen über Event-Delegation; jeder Button zeigt sofort „Läuft …“ bis die API antwortet.
- **Lernen-Tab:** Gleiches Muster für Ein/Aus und „Übernehmen“ — stabile Buttons, delegierte Klicks.
- **OTA-Erfolg/Fehler:** Feste Abschlusszeile mit Uhrzeit und Dauer (kein laufender Sekundenzähler); nach etwa 10 Minuten wieder die normale Kartenansicht.
- **Lücken:** Sequenz-Neustart nach Melder-Reboot zählt nicht als Lücke (inkl. Info seq=0); Kompakt-Log „Melder neu gestartet“. Anzeige/API `gaps` nutzen ein rollierendes 1-Stunden-Fenster; `gaps_total` seit Gateway-Start auf der Knoten-Detailseite.
- **Knoten-Abbild:** GitHub-Download und lokaler Upload mit Phasen, Fortschrittsbalken und Kompakt-Log; Status auch über `/api/firmware` (`node_image`); UI-Aktualisierung ohne Voll-Repaint.
- **Übersicht reaktiv:** WebSocket-Ereignisse `occupancy` / `presence` sofort nach ESP-NOW (Voll-Snapshot nur noch alle 5 s); UI aktualisiert Karten und Karten-Ansicht in place; HTTP-Polling nur ohne WS.
- **Knoten-Detail:** Feste Statuszeile für Adressblock-Prüfung (kein Springen der Buttons); Formular bleibt beim Refresh stabil; OTA-Panel mit reserviertem Platz auf der Firmware-Seite.
- **Einstellungen:** Doppelte Gateway-Firmware-Karte entfernt; Verweis auf den Tab Firmware (dort weiterhin GitHub, lokale OTA und `/api/ota`).

### Notes

- Z21-R-BUS-Rückmeldung an iTrain/Rocrail läuft weiterhin synchron in `publish()` ohne zusätzliche Drosselung (typisch &lt; 1 ms nach Funk-Frame im Gateway-Poll).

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