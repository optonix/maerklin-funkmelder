# Funkmelder-Handbuch

Stand: Firmware **v0.4.1**. Dieses Handbuch beschreibt den Betrieb. Die
[Invarianten](invarianten.md) bleiben die festen Betriebsregeln, die
[HTTP-Schnittstelle](api.md) die technische API.

## Inhalt

1. [Was macht das Projekt](#1-was-macht-das-projekt)
2. [Hardware, Software und Erstinbetriebnahme](#2-hardware-software-und-erstinbetriebnahme)
3. [Bedienung](#3-bedienung)
4. [Updates](#4-updates)
5. [Notfall und Wiederherstellung](#5-notfall-und-wiederherstellung)
6. [Störungen und häufige Fragen](#6-störungen-und-häufige-fragen)
7. [Technik](#7-technik)
8. [Bauen, testen, veröffentlichen](#8-bauen-testen-veröffentlichen)

---

## 1. Was macht das Projekt

Funkmelder meldet Gleisbelegung auf einer Märklin-H0-Anlage mit C-Gleis, ohne
dass jeder Abschnitt ein Kabel zur Zentrale braucht. Jeder Melder sitzt auf
einer [Mobatron-RMEM2xM-Platine](https://mobatron.4lima.de/2024/08/wlan-rueckmelder-fuer-maerklin-hardware)
im Gleis, bezieht Strom aus der Digitalspannung und spricht per **ESP-NOW**
mit einem ESP32-Gateway. Das Gateway sieht für iTrain und Rocrail aus wie eine
**Roco-Z21 nur für Rückmeldungen** (UDP 21105, R-BUS). Die ESU ECoS bleibt die
fahrende Zentrale für Loks und Magnetartikel.

```mermaid
flowchart LR
  ECoS[ESU ECoS]
  PC[iTrain oder Rocrail]
  GW[Gateway ESP32]
  N1[Melder ESP8266]
  N2[Melder ESP8266]
  ECoS -->|Fahren und Schalten| PC
  N1 -->|ESP-NOW Änderung und Heartbeat| GW
  N2 -->|ESP-NOW| GW
  GW -->|UDP 21105 Z21 R-BUS| PC
```

Ein Melder tastet bis zu vier isolierte Außenschienen ab (Standard nur K1),
entprellt die Kontakte und sendet nur bei einer stabilen Änderung plus einem
Heartbeat. Er hängt nicht im Heim-WLAN und hat keine IP-Adresse. Das Gateway
hält das Register, die 160 R-BUS-Bits und die deutsche Weboberfläche.

Wichtige Eigenschaften:

- Lernen neuer Melder in einem 10-Minuten-Fenster nach dem Gateway-Start, oder
  solange Lernen eingeschaltet ist. Bereits gebundene Melder wechseln dabei
  nicht das Gateway.
- Eigener Installationsschlüssel, Sicherung mit Schlüssel, zweiphasiger
  Schlüsselwechsel über Funk, Notfall-Übernahme ohne Ausbau der Platinen.
- Gateway-OTA und Knoten-OTA, Flotten-Update mit einem Melder als
  Kanarienvogel.
- RSSI je ESP-NOW-Paket in der Oberfläche, ohne Promiscuous-Modus.
- Protokollversion 1 bleibt gültig: Melder v0.2.x und v0.3.x arbeiten mit einem
  Gateway v0.4.0 weiter, solange derselbe Schlüssel gilt.

Noch nicht auf der Anlage gemessen: Stromaufnahme, Reichweite im Gleisbett und
das Zusammenspiel mit einer bestimmten iTrain- oder Rocrail-Version.

---

## 2. Hardware, Software und Erstinbetriebnahme

### 2.1 Hardware

**Melder, je Abschnitt**

| Teil | Angabe |
| --- | --- |
| Platine | Mobatron RMEM2xM, Einbau ins C-Gleis. Schaltplan und Stückliste nur auf der Projektseite, nicht in diesem Repo. Siehe [hardware/README.md](../hardware/README.md). |
| Modul | ESP-12F (oder ein pinkompatibles ESP-12E). Der Firmware-Build nutzt das Board `esp12e`, 4 MB, DIO, 40 MHz. |
| Versorgung | `J` Mittelleiter, `K` durchgehende Außenschiene (Masse). `D1` SK34A richtet einwegig gleich, `C3` 22 µF / 35 V, `VR1` Recom ROF-78E3.3-0.5 (3,3 V, 500 mA), `C4` 220 µF auf 3,3 V. Enable ist nicht beschaltet; der Regler bleibt an, solange Gleisspannung da ist. Der Regler braucht etwa 5 V am Eingang. |
| Programmieradapter | USB-Seriell **nur 3,3 V** (FTDI oder gleichwertig). 5 V zerstört den ESP8266. |

Belegt heißt: die isolierte Außenschiene liegt über die Achsen an Masse, der
Eingang wird Low. Pro Kanal 10 kΩ Pull-up nach 3,3 V, 10 kΩ in Reihe zum GPIO,
22 nF vom GPIO nach Masse. Das RC-Glied liegt bei etwa 0,2 ms.

| Klemme | GPIO | Pull-up | Serie | Kondensator |
| --- | --- | --- | --- | --- |
| K1 | GPIO4 | R12 10 kΩ | R11 10 kΩ | C11 22 nF |
| K2 | GPIO14 | R22 10 kΩ | R21 10 kΩ | C21 22 nF |
| K3 | GPIO12 | R32 10 kΩ | R31 10 kΩ | C31 22 nF |
| K4 | GPIO13 | R42 10 kΩ | R41 10 kΩ | C41 22 nF |

K1 und K2 gehören an die isolierten Schienen links und rechts des Moduls. K3
und K4 sind optional. Standard ist nur K1. Die Firmware liest alle vier Pins,
wertet und meldet aber nur die eingestellte Kanalzahl.

| Netz | Beschaltung | Bedeutung |
| --- | --- | --- |
| GPIO15 | 10 kΩ nach GND | muss beim Start Low sein |
| CH_PD | 10 kΩ nach 3,3 V | Enable |
| RST | 10 kΩ nach 3,3 V | Reset |
| GPIO16 | nicht angeschlossen | kein Deep-Sleep-Aufwachen |
| GPIO0 | nur Pad, kein externer Pull-up | Firmware schaltet den internen Pull-up ein; Low beim Start öffnet das Portal |
| GPIO2 | im Netz nicht angeschlossen | muss zum Start High sein |

Die Pinbelegung wurde gegen die Eagle-Netzliste `RMEM2xM.sch` (Blatt vom
14.10.2024) geprüft. Stromaufnahme und Reichweite im Gleis sind nicht gemessen.
Die Zahlen in älteren Notizen (Regler-Leerlauf höchstens 5 mA laut Datenblatt,
Chip im Light-Sleep etwa 0,4 mA laut Espressif) sind Planungsgrößen, keine
Messung an dieser Platine.

**Gateway, eine Variante**

| Variante | Platine | Umgebung | Funk |
| --- | --- | --- | --- |
| Standard | ESP32-DevKitC / WROOM-32 (`esp32dev`) | `gateway_esp32dev` | WLAN-Station am Router. ESP-NOW nutzt denselben 2,4-GHz-Kanal. |
| Ethernet | WT32-ETH01, LAN8720, PHY-Adresse 1 | `gateway` | LAN für iTrain/Rocrail. ESP-NOW auf festem Kanal aus `/gateway.cfg`. |

WT32-ETH01: PHY-Takt 50 MHz als Eingang auf GPIO0 (Pin frei lassen), PHY-Power
GPIO16, MDC GPIO23, MDIO GPIO18. Ab Arduino-ESP32 3.3.x lautet der Start
`ETH.begin(ETH_PHY_LAN8720, 1, 23, 18, 16, ETH_CLOCK_GPIO0_IN)`.

Weiteres: Gleis und ECoS wie bisher, ein Rechner im selben Netz für Browser
und Steuerprogramm, beim Ethernet-Gateway ein LAN-Kabel.

### 2.2 Software

| Wer | Was |
| --- | --- |
| Betrieb | Aktueller Browser. Flashen mit `esptool` (ab v0.4.0 esptool 5) oder einem Browser-Flasher, der die Offsets unten schreibt. |
| Betrieb | iTrain oder Rocrail, zusätzlich zur ECoS. |
| Entwicklung | [PlatformIO](https://platformio.org/). Für den reinen Betrieb nicht nötig. |
| Prüfung | `sha256sum -c SHA256SUMS.txt` aus dem GitHub-Release. |

Release-Dateien von
[v0.4.1](https://github.com/optonix/maerklin-funkmelder/releases/tag/v0.4.1):

| Datei | Inhalt | Größe v0.4.1 |
| --- | --- | ---: |
| `funkmelder-gateway-esp32dev-v0.4.1-full.bin` | DevKitC, komplettes Image, Adresse 0. DIO, 40 MHz. | 1 306 688 |
| `funkmelder-gateway-esp32dev-v0.4.1-ota.bin` | DevKitC, nur Anwendung, Adresse `0x10000`. | 1 241 152 |
| `funkmelder-gateway-v0.4.1-full.bin` | WT32-ETH01, komplettes Image, Adresse 0. DIO, 80 MHz. | 1 341 712 |
| `funkmelder-gateway-v0.4.1-ota.bin` | WT32-ETH01, nur Anwendung, Adresse `0x10000`. | 1 276 176 |
| `funkmelder-node-v0.4.1.bin` | ESP8266 inkl. Bootloader, Adresse 0. Dieselbe Datei für Kabel und OTA. | 393 888 |
| `SHA256SUMS.txt` | Prüfsummen der fünf Images. | |

### 2.3 Erstinbetriebnahme

Die Schritte gelten für das WLAN-Gateway (`esp32dev`). Abweichungen für das
WT32-ETH01 stehen am Ende jedes Schritts, wo sie sich unterscheiden.

#### Schritt 1 — Gateway per Kabel flashen

`*-full.bin` an Adresse 0 schreiben. DIO, 4 MB. DevKitC: 40 MHz. WT32-ETH01:
80 MHz.

esptool 5 (mit PlatformIO 8 ausgeliefert) schreibt mit Bindestrich. Älteres
`esptool.py` verwendet `write_flash`, `--flash_mode`, `--flash_freq` und
`--flash_size`. Ein Browser-Flasher braucht dieselben Offsets und denselben
Flash-Modus. Dieses Repo liefert keinen eigenen Web-Flasher.

```bash
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 \
  write-flash --flash-mode dio --flash-freq 40m --flash-size 4MB \
  0x0 funkmelder-gateway-esp32dev-v0.4.1-full.bin
```

Beim WT32-ETH01 `--flash-freq 80m` und `funkmelder-gateway-v0.4.1-full.bin`.

Erwartet: das Gerät startet, die serielle Konsole (115200) zeigt
`funkmelder gateway v0.4.1`.

Wenn nichts kommt: anderen USB-Port, 3,3-V-Pegel, Boot-Taste des DevKitC
während des Flashens. Ein hängender OTA-Slot wird durch ein erneutes
`*-full.bin` an Adresse 0 behoben, nicht durch ein einzelnes App-Image.

#### Schritt 2 — WLAN einrichten

Beim ersten Start, oder wenn das WLAN nicht verbindet, öffnet das DevKitC den
offenen Zugangspunkt `Funkmelder-GW-XXXX`. Im Browser die Seite des
Zugangspunkts öffnen (das Portal leitet auf die AP-Adresse um).

Eintragen:

- SSID und Passwort des Routers (2,4 GHz)
- den vorgeschlagenen Installationsschlüssel (16 Zeichen), oder einen eigenen
- Hostname, Standard `funkmelder-gw`
- Admin-Kennwort, mindestens 4 Zeichen

Speichern startet neu. SSID, Passwort, Schlüssel und Hostname liegen im
NVS-Namensraum `funkmelder`, nicht im Quelltext.

Erwartet: das Gateway verbindet sich. Die Konsole zeigt `wifi <ip> channel N`.

Wenn das Portal wieder kommt: SSID oder Passwort falsch, oder der Router hat
kein 2,4-GHz-Netz. Reißt die Verbindung später ab, versucht das Gateway alle
5 s `WiFi.reconnect()`, ohne sofort wieder ins Portal zu fallen.

WT32-ETH01: kein Einrichtungsportal. Nach dem Link zeigt die Konsole
`ethernet <ip>`. Kanal und optionaler WLAN-Fallback stehen in `/gateway.cfg`
auf dem LittleFS (`espnow_channel`, Standard 1). Den Schlüssel erzeugt das
Gateway beim ersten Start selbst.

#### Schritt 3 — Oberfläche öffnen und sichern

Im Browser `http://<ip>/` öffnen. Beim ersten Mal legt der Anmeldedialog das
Admin-Kennwort fest, falls es im Portal noch nicht gesetzt wurde. Danach
verlangen Schreibaktionen dieses Kennwort.

Unter **Einstellungen → Sicherung** **Sicherung herunterladen**. Die Datei ist
Version 2, enthält den Installationsschlüssel und ist vertraulich.

Erwartet: JSON mit `"version":2` und `"secret"`.

Wenn der Download scheitert: zuerst anmelden. Ohne Token liefert der Export
keinen Schlüssel.

#### Schritt 4 — Routerkanal festlegen

Beim WLAN-Gateway teilen sich ESP-NOW und die Router-Verbindung ein 2,4-GHz-Radio.
Den Kanal im Router fest auf **1, 6 oder 11** stellen, Autokanal aus. Repeater
müssen denselben Kanal mitführen.

Wechselt der Router den Kanal, fehlen Belegtmelder: ein aktiver Melder typisch
einige Sekunden, ein ruhender Melder bis zum nächsten Heartbeat (Standard 30 s)
und im schlechten Fall bis zur Suchpause von höchstens 5 Minuten. Das reicht,
damit ein Zug einen Halt- oder Schattenabschnitt überfährt.

Das Ethernet-Gateway hat einen eigenen, festen ESP-NOW-Kanal und ist von
Autokanal nicht betroffen.

#### Schritt 5 — Ersten Melder per Kabel flashen

Gleisspannung aus, solange der Adapter die 3,3-V-Schiene speist. Der Regler
wird dann von der Ausgangsseite versorgt. Startet der Melder so nicht:
Adapter-VCC abziehen, Gleisspannung ein, nur GND, TX, RX, GPIO0 und RST
verbinden. Pegel bleiben 3,3 V.

| Adapter 3,3 V | Pad |
| --- | --- |
| GND | GND |
| TX | RXD |
| RX | TXD |
| RTS | RST |
| DTR | GPIO0 |
| VCC | 3,3 V |

Ohne RTS/DTR: GPIO0 beim Einschalten nach GND, danach Reset loslassen.

```bash
esptool --chip esp8266 --port /dev/ttyUSB0 --baud 115200 \
  write-flash --flash-mode dio --flash-freq 40m --flash-size 4MB \
  0x0 funkmelder-node-v0.4.1.bin
```

Mit älterem `esptool.py` dieselben Werte, aber `write_flash` und Unterstriche
in den Optionen.

Erwartet: Konsole `funkmelder node v0.4.1`. Ein frischer Melder hat keine
Gateway-MAC. Er sucht per Broadcast auf den Kanälen 1…13. Nach zwei
erfolglosen Suchläufen öffnet er den Zugangspunkt `Funkmelder-XXXX`, Passwort
`funkmelder`, `192.168.4.1`. Für die normale Bindung ist dieses Portal nicht
nötig: das Lernen am Gateway reicht. Den Schlüssel muss man dort nicht von
Hand eintragen. Solange der Melder noch keinen Schlüssel gespeichert hat,
akzeptiert er Befehle, die das Gateway zusätzlich mit dem Standard
`funkmelder` signiert.

GPIO0 beim Start öffnet dasselbe Portal ohne Zeitlimit.

#### Schritt 6 — Lernen und binden

Nach jedem Gateway-Start ist das Lernfenster **10 Minuten** offen (Tab
**Lernen**, Countdown). In dieser Zeit beantwortet das Gateway Suchanfragen
mit einem Unicast-Beacon (MAC, Kanal, Installationskennung).

1. Melder an die Gleisspannung.
2. Unter **Lernen** erscheint er bei **Neu gesehen**, mit RSSI und Kanal.
3. **Übernehmen** gibt den nächsten freien R-BUS-Block (Standard 1 Eingang, K1).

Erwartet: der Melder steht in der Übersicht, die Karte ist 10 Minuten als
frisch markiert. Nachbarn ohne Klick auf **Übernehmen** bleiben draußen. Das
Lernfenster setzt kein Notfall-Flag und übernimmt keine schon gebundenen Melder.

Wenn niemand erscheint: Lerncountdown prüfen, Melder und Gateway auf demselben
2,4-GHz-Kanal, Abstand verringern, serielle Zeile `radio boot` am Gateway
(Promiscuous muss 0 sein).

#### Schritt 7 — R-BUS-Adresse prüfen

Die lineare Adresse auf der Karte ist die Nummer in iTrain und Rocrail.

- Modul = `(n - 1) / 8 + 1` (1…20)
- Kontakt = `(n - 1) % 8 + 1` (1…8)
- Umgekehrt: `n = (Modul - 1) * 8 + Kontakt`

Ein Eingang ist ein Kontakt. Zwei bis vier Eingänge belegen aufeinanderfolgende
Adressen. Verkleinern behält die Basis und gibt die hinteren Adressen frei.
Vergrößern bleibt an derselben Basis, wenn dahinter frei ist, sonst wandert
der Block. Überlappung wird abgelehnt.

#### Schritt 8 — iTrain oder Rocrail

Die ECoS bleibt die Zentrale für Fahren und Schalten. Das Gateway ist ein
**zweites** Interface.

iTrain:

1. Schnittstelle „Roco Z21“, IP des Gateways, Port **21105**.
2. Keine Loks und keine Magnetartikel an dieses Interface.
3. Rückmelder als Roco-Modul 10787, Modul 1…20, je 8 Kontakte, Kontakt 1 ist Bit 0.
4. iTrain setzt `LAN_RMBUS_GETDATA` und das Broadcast-Flag `0x00000002`. Beides beantwortet das Gateway.

Rocrail:

1. Weitere Zentrale vom Typ Z21, Host = Gateway-IP, Port **21105**.
2. Sensoren an diese Zentrale, nicht an die ECoS.
3. Option „LocoNet detectors“ aus. Das Gateway sendet kein `LAN_LOCONET_DETECTOR`.
4. „Program FB“ hat keine Wirkung. Adressen vergibt die Webseite.

Mehr als 160 Kontakte: zweites Gateway, eigene IP, weiteres Z21-Interface.
Mehrere Gateways dürfen denselben ESP-NOW-Kanal nutzen, solange sie sich nicht
stören. Jeder Melder spricht eine Gateway-MAC an, nicht alle Gateways.

Erwartet: ein belegter Abschnitt setzt den Kontakt in der Software. Die
Track-Power-Anzeige dieses Interfaces ist nur ein Platzhalter und schaltet die
ECoS nicht. Fahrbefehle bekommen `LAN_X_UNKNOWN_COMMAND`.

Wenn der Kontakt tot bleibt: Adresse gegen die Karte prüfen, nicht eine
LocoNet-Adresse. Die genaue Feldbezeichnung kann sich zwischen Programmversionen
unterscheiden; maßgeblich sind Modul und Kontakt wie bei einem 10787.

#### Schritt 9 — Belegung prüfen

Achse auf den isolierten Abschnitt. Die Übersicht zeigt die Lampe, RSSI in dBm,
Spannung und das Alter der letzten Meldung. iTrain oder Rocrail zeigen denselben
Kontakt.

Wenn die Lampe am Gateway kommt, in der Software aber nicht: falsches Interface
oder falsche Modul/Kontakt-Rechnung. Wenn auch die Lampe fehlt: Verdrahtung K1,
Entprellung (30 ms) und Abfallverzögerung (1,5 s) abwarten, Lernstatus und
Kanal prüfen.

---

## 3. Bedienung

Die Seite steckt gzip-komprimiert in der Firmware, ohne Nachladen. Hell und
Dunkel folgen zuerst dem System; der Knopf **Hell/Dunkel** schaltet um und
merkt sich die Wahl. Dieselbe Seite gilt für Telefon und Rechner. Lesen ist
im eigenen Netz offen. Schreiben verlangt das Admin-Kennwort (`X-Token` nach
`POST /api/login`).

Es gibt keinen eigenen Tab „Knoten“. Die Karte in der Übersicht öffnet die
Detailseite eines Melders.

### Übersicht

Karten mit Name, Ort, Lampen je Eingang, **Online** / **Verzögert** / **Offline**,
„zuletzt gesehen vor …“, **RSSI in dBm**, Spannung, Firmware, Maske und **raw**.
Oben steht, wie viele Melder online sind, zum Beispiel „4 von 4 Meldern online“.
Das Suchfeld filtert sofort. Die Seite aktualisiert Alter und Online-Stand laufend.

**Online** heißt: die letzte Meldung ist jünger als etwa 65 s (rund das Doppelte
des Heartbeats von 30 s). **Verzögert** gilt bis etwa 130 s, danach **Offline**.
Grün steht nur für Online. Ein gestrichelter Rand markiert Melder, die in den
letzten 10 Minuten übernommen wurden.

**raw** ist der ungefilterte Pin-Pegel (Bit 0 = K1, 1 = Pin LOW = belegt).
Weicht raw von der Maske ab, läuft gerade die Entprellung oder die
Abfallverzögerung von 1,5 s. Bleibt die Maske belegt und raw frei, hängt der
Firmware-Zustand. Bleiben beide belegt, liegt der Eingang wirklich LOW.
Melder vor v0.4.1 senden kein raw; dann steht „raw unbekannt“.
Fehlen RSSI, Spannung oder Firmware noch, steht **unbekannt**.

**Lücken** sind fehlende Sequenznummern in einem rollierenden Fenster von
**einer Stunde** (`gaps`, sechs Abschnitte à 10 Minuten). `gaps_total` auf der
Detailseite zählt seit dem Gateway-Start. Ein Neustart ist keine Lücke: die
Sequenz fällt auf höchstens 3, nachdem sie mindestens 16 war, oder springt um
mehr als 64 zurück, oder ein Info-Rahmen mit Sequenz 0 kündigt den Neustart an.
Das Kompakt-Log schreibt dann „Melder neu gestartet“.

Gesundheit: „in Ordnung“, „Lücken N“ oder „still“ (keine Meldung seit etwa
2 Minuten). Karten kommen per WebSocket (Port 81) sofort nach ESP-NOW.
Vollständige Snapshots etwa alle 5 s. Ohne WebSocket fragt die Seite per HTTP.

### Melder-Detail

Name, Ort, Eingänge 1…4, R-BUS-Start. Vor dem Speichern prüft die Seite, ob
der Block frei ist.

- **Konfigurationsmodus starten** schickt den signierten Befehl. Der Melder
  öffnet 5 Minuten `Funkmelder-XXXX` (Passwort `funkmelder`) und startet danach
  neu, auch wenn nichts gespeichert wurde.
- **Firmware-Update** ist der OTA-Befehl und öffnet danach denselben Zugangspunkt
  `Funkmelder-OTA` am Gateway (siehe Kapitel 4).
- **Entfernen** löscht nur die Zuordnung im Gateway, nicht die Platine.

GPIO0 beim Einschalten öffnet dasselbe Portal ohne Zeitlimit. Der Befehl wird
sofort und erneut auf den nächsten Heartbeat geschickt, höchstens 3 Minuten.

### Lernen

Countdown der ersten 10 Minuten, **Einschalten** / **Ausschalten**, Kandidaten
mit RSSI und **Übernehmen**. **Einschalten** öffnet das Fenster erneut für
10 Minuten; danach endet das Lernen von selbst. Frisch übernommene Melder
bleiben 10 Minuten mit einem gestrichelten Rand markiert.

**Notfall-Übernahme starten** ist ein separates 10-Minuten-Fenster. Nur darin
dürfen Melder im Notfallmodus dieses Gateway annehmen. Das normale Lernen tut
das nicht.

### Adressen

Alle 160 R-BUS-Nummern. Eine Farbe je Melder, ein Rand wenn der Eingang belegt
ist. Dieselbe Nummer gehört in iTrain oder Rocrail.

### Firmware

**Jetzt prüfen** fragt GitHub einmal ab. Es gibt kein automatisches Intervall.
Zustände für Gateway und Knoten-Abbild: **Aktuell**, **Neue Version vX
verfügbar**, **GitHub nicht erreichbar**, **Noch nicht geprüft**, plus
**zuletzt geprüft um HH:MM**.

Gateway: **Gateway von GitHub aktualisieren** oder **Lokale -ota.bin laden**.

Knoten-Abbild: einmal auf das Gateway legen (GitHub oder lokale `.bin`), dann
einen Melder oder **Alle veralteten nacheinander aktualisieren**. Melder ohne
gemeldete Version werden übersprungen; das Gateway fordert per Info-wanted ein
Info an. Die Flotte nimmt zuerst einen Melder, wartet 2 Minuten auf Heartbeats
und stoppt die Reihe bei Fehler oder wenn ein Heartbeat länger als 45 s ausbleibt.
Abbrechen und Erneut versuchen sitzen an der Karte. Erfolg und Fehler zeigen
eine feste Zeile **Aktualisiert auf vX um HH:MM, Dauer N s** ohne laufenden
Zähler; nach etwa 10 Minuten ist wieder die normale Karte da.

### Log

Modus Aus, Kompakt oder Ausführlich. Kompakt: Fehler und Zustandswechsel.
Ausführlich: jedes ESP-NOW-Paket. Melder-Debug schaltet nach 15 Minuten ab.
Filter Gateway/Melder, Suche, Kopieren, Leeren.

### Einstellungen

Die Karten behalten ihre natürliche Höhe. WLAN (SSID, Passwort, Speichern) ist
nicht auf die Höhe der Anlagen-Karte gestreckt.

- **WLAN** (nur WLAN-Gateway): SSID und Passwort, dann neu verbinden.
- **Anlage:** Installationsschlüssel maskiert, **Anzeigen** und **Kopieren**.
  Steht noch der Standard `funkmelder`, erscheint ein Banner.
  **Eigenen Schlüssel erzeugen und an alle Melder verteilen** startet den
  Wechsel, sobald alle zugeordneten Melder v0.3.0 oder neuer melden.
  **Wechsel abschließen** beendet den Wechsel; fehlende Melder bleiben namentlich
  sichtbar und holen den Schlüssel später.
  **Wechsel abbrechen** behält den alten Schlüssel und schickt umgestellten
  Meldern einen Rücksetzbefehl.
- **Notfall-Übernahme starten** / **Stopp:** dasselbe 10-Minuten-Fenster wie
  im Tab Lernen.
- **Kennwort ändern:** Admin-Kennwort der Webseite.
- **Z21:** IP, Port 21105, Zahl der verbundenen Clients.
- **Sicherung herunterladen** / **JSON einspielen:** Version 2 enthält den
  Schlüssel. Der Import fragt, ob der Schlüssel übernommen werden soll.
  Version 1 ohne Schlüssel bleibt lesbar. Überlappende Adressen werden mit
  Fehler 409 abgelehnt.
- **Gateway neu starten.**

Die Firmware-Karte verweist nur auf den Tab Firmware.

![Übersicht](bilder/uebersicht.png)

![Lernen](bilder/lernen.png)

![Adressplan](bilder/adressen.png)

![Einstellungen](bilder/einstellungen.png)

![Übersicht auf dem Telefon](bilder/uebersicht-telefon.png)

Die Bilder stammen aus `python3 tools/ui_preview.py` mit Beispieldaten, nicht
aus einem Lauf auf der Anlage.

---

## 4. Updates

Immer zuerst **Sicherung herunterladen**.

Empfohlene Reihenfolge:

1. Sicherung.
2. Gateway auf die neue Version (GitHub oder lokale `-ota.bin`). Registry,
   `/gateway.cfg` und NVS bleiben liegen, solange die Partitionstabelle gleich
   bleibt.
3. Knoten-Abbild auf das Gateway legen.
4. Einen Melder aktualisieren und prüfen (Belegung, Heartbeat, Version auf der
   Karte).
5. Danach **Alle veralteten**. Der erste Melder der Reihe ist der Kanarienvogel
   (2 Minuten Heartbeats). Ein Fehler stoppt den Rest.

Knoten-OTA: das Gateway sendet einen signierten Befehl (höchstens dreimal),
öffnet `Funkmelder-OTA` (Passwort `funkmelder`) und legt `/firmware/node.bin`
bereit. Der Melder lädt das Abbild, prüft Größe, Magic `0xE9` und MD5 und
schreibt es. Der ESP8266 hat kein automatisches Rollback. Ein Abbild mit
gültigem Kopf, das erst nach dem Start abstürzt, braucht ein erneutes OTA,
sobald der Zugangspunkt wieder offen ist, oder GPIO0 falls die Platine
erreichbar ist. Ein unterbrochener Schreibvorgang lässt das vorherige Image
liegen, solange der Schreibvorgang nicht abgeschlossen wurde.

### v0.4.0 und Downgrade

v0.4.0 wechselt den ESP32-Core (Arduino-ESP32 3.3.12), nicht die
Partitionstabelle. Ein OTA von v0.3.1 schreibt nur den App-Slot. Beide
v0.4.0-OTA-Images passen in `0x140000` (1 310 720 Byte): DevKitC mit 70 976 Byte
Luft, WT32-ETH01 mit 35 936 Byte. Der Stand v0.4.1 in diesem Baum passt
ebenfalls: DevKitC 1 241 152 Byte (69 568 Byte Luft), WT32-ETH01 1 276 176 Byte
(34 544 Byte Luft), Melder 393 888 Byte. Ein Wechsel der Partitionstabelle wäre ohne
Kabel-Flash nicht möglich.

Ein Rücksprung per OTA auf ein älteres App-Image ist kein unterstützter Weg:

- v0.3.1 liest Registry-Blobs 1, 2 und 3. Ältere Gateways als v0.3.1 lesen
  Version 3 nicht zuverlässig.
- Ein per Kabel geschriebenes v0.4.0-`full.bin` bringt den Bootloader von
  Core 3 mit. Ob ein danach per OTA eingespieltes App-Image von Core 2 darauf
  startet, ist nicht geprüft.
- Wer von v0.3.1 nur per OTA auf v0.4.0 gegangen ist, behält den bisherigen
  Bootloader. Auch dann zuerst sichern, bevor irgendetwas zurückgeschrieben wird.

Knoten-Firmware und Funkprotokoll bleiben Version 1. Ein Gateway v0.4.0 spricht
weiter mit Meldern v0.2.x und v0.3.x. Schlüsselwechsel und Notfallmodus
brauchen Melder ab v0.3.0. Info-wanted verstehen Melder ab v0.3.1; ältere
ignorieren das Bit.

---

## 5. Notfall und Wiederherstellung

Die Regeln stehen vollständig in [invarianten.md](invarianten.md). Kurz:

- **I1:** Ein Melder muss nie ausgebaut oder per Kabel geflasht werden, nur um
  ihn wieder an ein Gateway zu binden.
- **I2:** Kein Melder gerät versehentlich in einen unumkehrbaren Zustand oder
  wechselt zufällig das Gateway.

### Hold-up messen

Der ESP8266 verliert beim Stromausfall den RAM und kann die Pause nicht selbst
messen. Am ersten eingebauten Melder: Gleisstrom auf **Stopp**, mit Multimeter
oder LED beobachten, wie lange die Platine noch versorgt bleibt. Die Pause
zwischen zwei Stopps muss länger sein als diese Hold-up-Zeit, sonst bleibt der
Melder durchgehend an und der Zähler steigt nicht. Standard für die Bedienung
sind **2 s** (`adopt_off_ms` in `/node.cfg`). Die Firmware prüft die Pause
nicht. Liegt die Hold-up-Zeit darüber, den Wert anheben.

### Fünfmal Stopp/Go

Der Zähler liegt im EEPROM (16 Byte reserviert) als 6-Byte-Satz mit Magic
`P` `C` und CRC-16, gelesen in `setup()` vor LittleFS. Die Ausschaltzeit kann
der Chip nicht messen; jeder Neustart zählt als Aus. Die Einschaltzeit schon:

- Einschalten kürzer als 1 s zählt nicht.
- Einschalten 1 bis 4 s erhöht den Zähler.
- Länger als 4 s an löscht den Zähler.
- Nach dem fünften gültigen Einschalten läuft der Notfallmodus 10 Minuten nur
  im RAM und endet beim nächsten Neustart. Er lässt sich erneut auslösen.

Praktisch, Standardvorgabe 2 s Pause (länger als die Hold-up-Zeit des
Kondensators auf der ersten Platine, sonst bleibt der Melder durchgehend an):

1. **Stopp**, mindestens diese Pause.
2. **Go**, die Melder laufen **1 bis 4 Sekunden**.
3. Fünfmal, danach die Anlage **anlassen**.

Solange das eigene Gateway in den letzten 30 s noch ein Beacon geschickt hat,
ändert der Modus nichts. Die serielle Konsole des Melders (Air-Debug ist im
Knoten-Build eingeschaltet) schreibt dann
`Notfallmodus ausgeloest, altes Gateway aktiv – keine Aenderung`. Nach dem
fünften Zyklus schreibt sie `Notfallmodus aktiv (10 min)`. Eine Übernahme
braucht zusätzlich **Notfall-Übernahme starten**, mindestens 30 s seit dem
Start des Notfallmodus und mindestens 30 s ohne Beacon des alten Gateways.

### Gateway tot, Sicherung vorhanden

1. Neues Gateway flashen und ins Netz bringen.
2. Sicherung einspielen und den Schlüssel bestätigen. Namen und Adressen sind
   wieder da.
3. Altes Gateway aus.
4. Oft reicht ein Neustart der Melder: gleiche Installationskennung, die
   Gateway-MAC darf wechseln.
5. Sonst fünfmal Stopp/Go und auf dem neuen Gateway **Notfall-Übernahme starten**.

### Gateway tot, ohne Sicherung

1. Neues Gateway erzeugt einen eigenen Schlüssel.
2. Altes Gateway aus, **Notfall-Übernahme starten**.
3. Fünfmal Stopp/Go, Anlage anlassen.
4. Die Melder übernehmen den neuen Schlüssel. Namen und Adressen neu setzen.

### Mitten im Schlüsselwechsel

Ein Melder ohne Bestätigung behält den alten Schlüssel. Die Vormerkung verfällt
nach 10 Minuten. **Wechsel abschließen** erst, wenn die Oberfläche keine
fehlenden Melder mehr nennt, oder bewusst später per Notfall. **Wechsel
abbrechen** schickt den Rücksetzbefehl. Solange der alte Schlüssel gespeichert
ist, sendet das Gateway beide Installationskennungen.

---

## 6. Störungen und häufige Fragen

| Beobachtung | Was prüfen |
| --- | --- |
| Kein Melder im Lernen | Lernfenster an? Gleisspannung? Abstand? Fester Routerkanal? |
| Melder kurz, dann still | Autokanal oder Repeater auf anderem Kanal. Ethernet-Gateway oder Kanal fest 1, 6 oder 11. |
| Lampe am Gateway, nicht in iTrain | Zweites Z21-Interface, Port 21105, Modul/Kontakt, nicht LocoNet. |
| Lücken-Zähler | Sequenzlücken der letzten Stunde, kein Neustart des Melders. |
| RSSI fehlt oder ist 0 | v0.4.0 liest RSSI aus `rx_ctrl`. Promiscuous bleibt aus, sonst fehlen MAC-Acks. Ältere Gateway-Stände zeigten absichtlich keinen Sniffer-RSSI. |
| OTA-Abbild passt nicht | `-ota.bin` muss ≤ 1 310 720 Byte sein. `full.bin` nie als OTA hochladen. |
| Knoten-OTA startet nicht | Abbild auf dem Gateway? Befehl höchstens dreimal. Ein Melder ohne gespeicherten Schlüssel nimmt den Befehl an, den das Gateway zusätzlich mit `funkmelder` signiert. |
| Flotte stoppt nach dem ersten Melder | Kanarienvogel: 2 Minuten Heartbeats, Abbruch wenn 45 s nichts kommt. |
| Standardschlüssel-Banner | Noch `funkmelder`. Eigenen Schlüssel erzeugen, vorher sichern, alle Melder ≥ v0.3.0. |
| Falsches Gateway hat übernommen | Falsches Gerät aus, erneut fünfmal Stopp/Go, richtiges Gateway in Notfall-Übernahme. |
| Portal des Melders | `Funkmelder-XXXX`, Passwort `funkmelder`, `192.168.4.1`. Nur 3,3-V-Adapter. |

---

## 7. Technik

### Funkprotokoll

24 Byte, Little-Endian, Protokollversion 1. CRC-16/CCITT-FALSE über die ersten
22 Byte (Prüfwert für `123456789` ist `0x29B1`).

| Offset | Größe | Feld |
| --- | --- | --- |
| 0 | 1 | Magic `0xA5` |
| 1 | 1 | Magic `0x5A` |
| 2 | 1 | Version `1` |
| 3 | 1 | Typ |
| 4 | 6 | Knoten-MAC (STA) |
| 10 | 2 | Sequenznummer, Little-Endian |
| 12 | 1 | Kanalzahl 1…4, sonst 0 |
| 13 | 1 | Flags |
| 14 | 1 | Belegung, Bit 0 = K1, 1 = belegt |
| 15 | 1 | ESP-NOW-Kanal |
| 16 | 2 | Versorgung mV, 0 wenn unbekannt |
| 18 | 4 | Uptime ms. Im Beacon: Installationskennung, nicht die Laufzeit |
| 22 | 2 | CRC |

| Typ | Wert | Richtung |
| --- | --- | --- |
| Occupancy | 1 | Melder |
| Heartbeat | 2 | Melder |
| EnterConfig | 3 | unsigniert, Melder ignorieren ihn |
| Beacon | 4 | Gateway, Broadcast oder Unicast |
| Ack | 5 | Gateway an Melder. `flags` Bit 0 = **Info wanted** (ab Gateway v0.3.1) |
| Probe | 6 | Melder, Broadcast, Kanalsuche |
| AuthCommand | 7 | 48 Byte, signiert |
| Info | 8 | bis zu 10 Zeichen Firmware |
| AdoptRequest | 9 | Melder im Notfallmodus |
| KeyOffer | 10 | 72 Byte, neuer Schlüssel, mit SHA-256 aus beiden MACs verschleiert |
| KeyCommand | 11 | 72 Byte, Befehle 4 vormerken, 5 bestätigen, 6 zurücksetzen |
| Status | 12 | Melder ab v0.4.1, gleiche 24 Byte. Byte 14 ist der Rohpegel, Byte 16 der Belegen-Zähler, Byte 18 der Frei-Zähler. Ältere Gateways verwerfen den Typ. |

**Normalbetrieb ist Broadcast plus Ack der Anwendung.** Der Build setzt
`FUNKMELDER_NODE_BROADCAST_DEFAULT`. Occupancy, Heartbeat und Info gehen an
`FF:FF:FF:FF:FF:FF`. Das Gateway antwortet mit einem Unicast-Ack, Sequenz der
Anfrage, und nennt darin den Routerkanal. Das ist der gewöhnliche Weg, nicht
ein Notbehelf.

Unicast zum gespeicherten Gateway bleibt im Code. Schlägt er dreimal fehl,
obwohl Beacons noch ankommen, fällt der Melder auf Broadcast zurück. Die
MAC-Quittung von ESP-NOW allein reicht nicht: Broadcast-Probes werden nicht
quittiert, und der Melder muss den Kanal des Routers genannt bekommen.

Info wanted: nach einem Gateway-Neustart setzt das Ack das Bit. Melder
≥ v0.3.1 senden ein Info, höchstens alle 30 s. Ältere Firmware ignoriert das
Bit. Ein Info geht auch, wenn die Version noch nicht gemeldet wurde oder der
Kanal gespeichert wird, nicht bei jedem Heartbeat.

Heartbeat-Standard 30 s. Der erste Heartbeat kommt nach einem MAC-Versatz von
0 bis 3 s. Danach liegt das Intervall bei 90 bis 110 Prozent des eingestellten
Werts.
Sequenznummern: dieselbe Nummer ändert den Zustand nicht. Eine Lücke zählt.
Ein Neustart (kleine Sequenz) zählt nicht.

Signierter Befehl, 48 Byte: HMAC-SHA256 über die ersten 18 Byte, 16 Byte HMAC
ab Offset 18, CRC über die ersten 46 Byte. Befehle: `1` Portal, `2` Kanalzahl,
`3` Firmware holen. Fehlt am Melder der Schlüssel, gilt `funkmelder`, und das
Gateway schickt den Befehl zusätzlich mit diesem Standard. Nonce ist die
Gateway-Zeit. Zustellung sofort und erneut auf den nächsten Kontakt, höchstens
3 Minuten.

Beacon-Flags: Bit 0 Lernfenster, Bit 1 Notfall-Übernahme. Melder-Flags: Bit 0
Notfall, Bit 1 Schlüssel vorgemerkt, Bit 2 Schlüssel gewechselt.

### Kanal

Das Gateway sendet etwa alle 2 s ein Beacon und sofort noch einmal, wenn der
Routerkanal wechselt. Fehlen dem Melder Antworten, tastet er die Kanäle 1…13
ab, zuerst den zuletzt guten, etwa 250 ms je Kanal. Danach eine längere Pause,
höchstens 5 Minuten. Der gefundene Kanal landet im LittleFS.

### Schlüssel

16 druckbare Zeichen aus dem Hardware-Zufall, wenn noch keiner gespeichert ist.
Anzeige maskiert. Wechsel zweiphasig, HMAC und XOR-Schlüsselstrom. Erst wenn
alle zugeordneten Melder ≥ v0.3.0 melden. Vormerkung ohne Bestätigung verfällt
nach 10 Minuten. Abschluss und Abbruch nur durch den Nutzer.

Das Melderportal `Funkmelder-XXXX` hat das WLAN-Passwort `funkmelder`. Solange
das Portal offen ist, läuft dort auch ArduinoOTA **ohne** eigenes Passwort.
Wer das Portal nicht braucht, lässt GPIO0 frei. Das Gateway-ArduinoOTA nimmt
den Installationsschlüssel als Passwort. Der übliche Update-Weg ist die
Webseite, nicht ArduinoOTA.

### Zeitverhalten der Melder

| Größe | Standard |
| --- | --- |
| Entprellung | 30 ms |
| Abfallverzögerung | 1500 ms |
| Heartbeat | 30 s |
| Abtastung | 25 ms |
| Empfangsfenster | 80 ms |
| Kürzester Sleep | etwa 15 ms, darunter bleibt die Firmware wach |

Belegt heißt Low an K1…K4. Die RC-Glieder auf der Platine liegen bei etwa
0,2 ms; die Firmware filtert Prellen und Lücken zwischen Achsen.

### Was bleibt nach einem Update

| Ort | Inhalt |
| --- | --- |
| LittleFS `/registry` | Zuordnung. Speicherversion 3 (ab v0.3.1, mit Firmwarestand). Versionen 1 und 2 werden weiter gelesen. v0.3.0 schrieb Version 2. |
| LittleFS `/gateway.cfg` | Kanal, WLAN-Fallback, UDP-Port, Hostname, Schlüssel, vorheriger und vorgemerkter Schlüssel. |
| LittleFS `/node.bin` | zwischengespeichertes Knoten-Abbild, kein Dauerzustand der Anlage. |
| NVS `funkmelder` | `ssid`, `psk`, `secret`, `host`, `admin`. |
| Sicherung JSON | Version 2 mit Schlüssel, Version 1 ohne. |
| Melder `/node.cfg` | Name, Kanäle, Gateway-MAC, Zeiten, Schlüssel, `install_id`, `pending_secret`, `previous_secret`, `prev_install_id`, `adopt_off_ms`. |
| EEPROM | Boot-Zähler, 6 Byte: Magic `P` `C`, Zähler, reserviert, CRC-16. `EEPROM.begin(16)`. Unabhängig von LittleFS. |

Host-Nachweis, dass die Formate von v0.3.1 weiter lesbar sind:
`test_v031_registry_config_and_backup_formats_still_load`.

### Partition und Image-Größen

`default.csv`, gleich bei Arduino-ESP32 2.0.14 und 3.3.12:

| Name | Offset | Größe |
| --- | --- | --- |
| nvs | `0x9000` | `0x5000` |
| otadata | `0xE000` | `0x2000` |
| app0 | `0x10000` | `0x140000` (1 310 720) |
| app1 | `0x150000` | `0x140000` |
| LittleFS (Typ spiffs) | `0x290000` | `0x160000` |
| coredump | `0x3F0000` | `0x10000` |

Factory-Image: Bootloader `0x1000`, Partitionstabelle `0x8000`, `boot_app0`
`0xE000`, Anwendung `0x10000`. `*-full.bin` wird an Adresse 0 geschrieben.
`*-ota.bin` ist nur die Anwendung.

### Z21

R-BUS, 20 Module × 8 Kontakte = 160. Hardwaretyp `0x00000201`, Firmware-Meldung
1.40, Seriennummer `FUNK`. Beantwortet werden unter anderem Seriennummer,
Hardwareinfo, Version, Status, Systemzustand und die Broadcast-Flags. Strom im
Systemstatus ist 0, Capabilities nur Detektor (`0x40`). `LAN_RMBUS_PROGRAMMODULE`
wird ignoriert. `LAN_X`-Fahr- und Schaltbefehle erhalten `0x61 0x82`.

Lineares Beispiel aus der Z21-Spezifikation (Gruppe 1, Modul 11 Kontakt 1,
Modul 13 Kontakte 8, 7, 3 und 1) ist als Unit-Test festgehalten:
`0F 00 80 00 01 01 00 C5 00 00 00 00 00 00 00`.

### Invarianten

Siehe [invarianten.md](invarianten.md). Jede Zeile nennt den Host-Test oder
kennzeichnet eine nur begründete Aussage.

---

## 8. Bauen, testen, veröffentlichen

```bash
pio run -e node -e gateway_esp32dev -e gateway
python3 tools/check_stack_usage.py
pio test -e native
python3 tools/pack_ui.py
```

`check_stack_usage.py` bricht ab, wenn eine Funktion aus `firmware/` oder
`lib/funkmelder/` mehr als 1024 Byte Stack braucht. CI prüft, dass
`firmware/gateway/src/ui_gz.hpp` zum gepackten UI passt.

Plattformen in v0.4.0: Gateway `espressif32@8.0.0` (Arduino-ESP32 3.3.12,
ESP-IDF v5.5.5). Melder `espressif8266@4.2.1`. PlatformIO 9.0.0 wäre Arduino
4.0.0 und wird nicht verwendet. Gateway-Builds schalten C++-Exceptions aus,
damit das Ethernet-Image in den OTA-Slot passt.

Ein Git-Tag `v*` startet `.github/workflows/release.yml`, baut mit
`FW_VERSION` gleich dem Tagnamen und hängt die fünf Images plus
`SHA256SUMS.txt` an das Release. Lokal ohne `FW_VERSION` zeigt die Firmware
den Inhalt von `VERSION` oder `dev`.

```bash
python3 tools/sim_feedback.py --bind 127.0.0.1 --demo
python3 tools/z21_monitor.py --host 127.0.0.1
python3 tools/ui_preview.py
```

| Pfad | Inhalt |
| --- | --- |
| `firmware/node` | Melder, ESP8266 |
| `firmware/gateway` | Gateway, beide ESP32-Umgebungen, Oberfläche |
| `lib/funkmelder` | Protokoll, Entprellung, Register, Z21. Kein Arduino-Header. |
| `test` | Native Tests (Unity) |
| `tools` | Packen, Release, Z21-Monitor, UI-Vorschau |
| `docs` | Dieses Handbuch, API, Invarianten |
| `hardware` | Verweis auf Mobatron, ohne Kopie der Eagle-Dateien |

Änderungen: [CHANGELOG.md](../CHANGELOG.md). Mitwirken: [CONTRIBUTING.md](../CONTRIBUTING.md).
