# Invarianten

Die Bedienung dazu steht im [Handbuch, Kapitel 5](handbuch.md#5-notfall-und-wiederherstellung).

Zwei Regeln gelten für den gesamten Betrieb:

- **I1:** Ein Melder darf nie ausgebaut oder per Kabel geflasht werden müssen,
  nur um ihn wieder an ein Gateway zu binden.
- **I2:** Kein Melder darf versehentlich in einen unumkehrbaren Notzustand
  geraten oder zufällig an ein fremdes Gateway wechseln.

Notfallmodus am Melder liegt nur im RAM, endet nach 10 Minuten oder beim
Neustart und lässt sich erneut auslösen. Übernahme durch ein Gateway nur nach
**Notfall-Übernahme starten**.

| Szenario | Behandlung | Nachweis |
| --- | --- | --- |
| Gateway tot, Sicherung vorhanden | Neues Gateway, Sicherung inkl. Schlüssel einspielen, Notfall-Übernahme starten, 5× Stopp/Go | `test_gateway_adopt_uses_imported_mapping`, `test_backup_roundtrip_with_secret_and_v1` |
| Gateway tot, ohne Sicherung | Neues Gateway erzeugt Schlüssel, Notfall-Übernahme, Melder holen den neuen Schlüssel; Namen/Adressen neu setzen | `test_secret_generation_and_legacy_default` |
| Gateway tot mitten im Wechsel | Altes Gateway weg: Melder behalten aktuellen Schlüssel (alt oder schon neu). Rückholung per Notfall-Übernahme auf dem Ersatzgerät | `test_pending_timeout_keeps_old_key`, `test_rollover_offline_node_no_lockout` |
| Melder offline während Wechsel | Bleibt auf altem Schlüssel; Wechsel schließt erst auf Nutzeraktion; fehlende Namen in der UI. Nach Abschluss sendet das Gateway beide Installationskennungen, solange der alte Schlüssel gespeichert ist | `test_rollover_offline_node_no_lockout`, `test_rollover_complete_and_abort` |
| Vormerken oder Bestätigen verloren | Ohne Bestätigung bleibt der alte Schlüssel; Vormerkung verfällt nach 10 min; Bestätigung wird wiederholt | `test_rollover_two_phase_and_lost_confirm`, `test_pending_timeout_keeps_old_key` |
| Nachbar-Gateway startet | Lernfenster setzt kein Adopt-Flag; gebundene Melder wechseln nicht | `test_learn_window_does_not_adopt`, `test_adopt_window_opens_and_boot_learn_has_no_adopt_flag` |
| Nachbar-Gateway in Notfall-Übernahme | Melder übernimmt nur wenn eigenes Gateway ≥ 30 s fehlt | `test_adopt_only_when_old_gateway_absent` |
| Kurzschluss / Stop-Go / Booster-Retry | Ein unter 1 s zählt nicht; über 4 s löscht den Zähler | `test_power_cycle_valid_and_invalid` |
| Zufälliger Auslöser bei lebendem Gateway | Log „altes Gateway aktiv – keine Änderung“ | `test_adopt_only_when_old_gateway_absent` |
| Falsche Übernahme | Erneut 5× Stopp/Go, richtiges Gateway in Notfall-Übernahme, falsches Gateway aus | reasoned only (gleiche Adopt-Regel) |
| Kaputte `node.cfg` | Standardwerte, Zähler aus EEPROM; Portal oder Notfall-Übernahme bindet neu | reasoned only (Firmwarepfad) |
| Volle/kaputte LittleFS | Zähler unabhängig im EEPROM-Sektor mit CRC | `test_boot_counter_crc_and_image_header` |
| OTA durch Stromausfall unterbrochen | ESP8266 behält das vorherige Image, solange der Schreibvorgang nicht abgeschlossen ist | reasoned only |
| Böses Firmware-Abbild | Prüfung auf Größe, Magic `0xE9` und MD5 vor dem Flash | `test_boot_counter_crc_and_image_header` |
| Abbruch nach Teilwechsel | Gateway bleibt auf dem alten Schlüssel, sendet Rücksetzbefehl mit dem neuen Schlüssel und beide Kennungen; umgestellte Melder kehren zurück | `test_abort_reverts_switched_node` |
| Abbild bootet nicht | ESP8266 hat kein automatisches Rollback | residual, dokumentiert |
| Schlüssel in Sicherung verloren | Ohne Schlüssel und ohne laufendes Gateway: Notfall-Übernahme auf neues Gateway mit neuem Schlüssel | reasoned only |
| Gemischte Flotte v0.2.x / v0.3.0 | Protokollversion 1; Rollover gesperrt bis alle ≥ 0.3.0; OTA zuerst | `test_mixed_version_frames_and_ota_command`, `test_rollover_requires_v030_fleet` |
| Flotten-OTA | Ein Melder zuerst, 2 min gesunde Heartbeats, bei Fehler Stopp der ganzen Reihe | `test_fleet_canary_stops_on_failure`, `test_queue_runs_one_node_at_a_time_and_times_out` |

Restrisiko: Ein Image mit gültigem Kopf und MD5, das erst nach dem Start
abstürzt, kann der ESP8266 nicht selbst zurückrollen. Dann hilft nur ein
erneutes OTA, sobald der Melder wieder den Zugangspunkt öffnet, oder GPIO0
falls die Platine erreichbar ist. I1 gilt für die Gateway-Bindung, nicht für
ein dauerhaft startunfähiges Abbild.
