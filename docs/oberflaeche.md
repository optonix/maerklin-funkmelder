# Oberfläche

Das Gateway zeigt eine deutsche Seite im Browser, ohne Internet und ohne
Nachladen. HTML, CSS und Skript stecken gzip-komprimiert in der Firmware.
Hell und Dunkel folgen dem System und lassen sich umschalten. Auf dem Telefon
und am Rechner ist es dieselbe Seite.

- Übersicht: Karten mit Name, Ort, Lampen je Eingang, RSSI (dBm je ESP-NOW-Paket), Spannung, Firmware,
  letzter Meldung und einem Hinweis auf Lücken. Das Suchfeld filtert sofort.
  Die Karten kommen per WebSocket, ersatzweise alle zwei Sekunden per Abruf.
- Knoten: Name, Ort, Eingänge 1…4, R-BUS-Start. Vor dem Speichern prüft die
  Seite, ob der Block frei ist. „Konfigurationsmodus starten“ schickt den
  signierten Befehl, den der Knoten im Empfangsfenster annimmt. „Firmware-Update“
  ist derselbe Befehl und öffnet danach für fünf Minuten den Zugangspunkt des
  Knotens. Entfernen löscht nur die Zuordnung im Gateway.
- Lernen: Countdown der ersten zehn Minuten, Schalter, und Melder, die sich
  gemeldet haben, aber noch keine Adresse haben. „Übernehmen“ gibt die nächste
  freie Adresse. Frisch übernommene Knoten bleiben zehn Minuten markiert.
  **Notfall-Übernahme starten** öffnet 10 Minuten, in denen bereits gebundene
  Melder im Notfallmodus dieses Gateway annehmen dürfen.
- Adressen: alle 160 R-BUS-Nummern. Eine Farbe je Knoten, ein Rand wenn der
  Eingang gerade belegt ist. Dieselbe Nummer gehört in iTrain oder Rocrail.
- Firmware: installierte Gateway-Version, neueste GitHub-Release, Gateway-Update
  per Download oder lokaler `-ota.bin`. Knoten-Abbild einmal auf das Gateway
  legen, dann einen Melder oder alle veralteten nacheinander aktualisieren.
  Die Flotte nimmt zuerst einen Melder, wartet 2 Minuten auf gesunde Heartbeats
  und stoppt bei jedem Fehler mit einer Meldung.
- Einstellungen: WLAN, maskierter Schlüssel mit Anzeigen und Kopieren,
  Schlüsselwechsel an alle Melder mit **Wechsel abschließen** und
  **Wechsel abbrechen**, Notfall-Übernahme, Admin-Kennwort, Z21-IP und Clients,
  JSON-Sicherung (vertraulich, enthält den Schlüssel), Neustart.
  Steht noch der Standardschlüssel, erscheint ein Banner.

Schreibaktionen fragen nach dem Kennwort aus der Ersteinrichtung. Die
Schnittstelle steht in [api.md](api.md).

Die Bilder unten stammen aus `python3 tools/ui_preview.py` mit Beispieldaten
und einem kopflosen Browser, nicht aus einem Lauf auf der Anlage.

![Übersicht](bilder/uebersicht.png)

![Lernen](bilder/lernen.png)

![Adressplan](bilder/adressen.png)

![Einstellungen](bilder/einstellungen.png)

![Übersicht auf dem Telefon, dunkler Modus](bilder/uebersicht-telefon.png)
