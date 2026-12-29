# Funkmelder

Drahtlose Belegtmelder für die Märklin-H0-Anlage. Jeder Melder sitzt auf einer
[Mobatron-RMEM2xM-Platine](https://mobatron.4lima.de/2024/08/wlan-rueckmelder-fuer-maerklin-hardware)
im C-Gleis, spricht per **ESP-NOW** mit einem ESP32-Gateway, und das Gateway
sieht für iTrain und Rocrail aus wie ein **Roco-Z21 nur für Rückmeldungen**.
Die ESU ECoS bleibt die fahrende Zentrale.

## Stand

Meilenstein 1 ist ein übersetzbares, modulares Gerüst mit echter Kernlogik:

- Knoten (ESP8266): Entprellung, Abfallverzögerung, Heartbeat, Light-Sleep-Plan, Konfigurationsportal
- Gateway (ESP32-DevKitC im Heim-WLAN, Ethernet am WT32-ETH01 optional): Knotenregister, R-BUS, Z21-UDP, deutsche Oberfläche, OTA
- gemeinsame, hardwarefreie Bibliothek und Host-Tests (`pio test -e native`)

Noch nicht auf der Anlage gemessen: Stromaufnahme, ESP-NOW-Reichweite im Gleisbett,
Zusammenspiel mit einer konkreten iTrain- und Rocrail-Version. Offene Punkte stehen
in den Dokumenten und in der Pull-Request-Beschreibung.

## Architektur

```mermaid
flowchart LR
  ECoS[ESU ECoS]
  PC[iTrain oder Rocrail]
  GW[Gateway ESP32 im WLAN]
  N1[Melder ESP8266]
  N2[Melder ESP8266]
  ECoS -->|Fahren| PC
  N1 -->|ESP-NOW nur bei Änderung und Heartbeat| GW
  N2 -->|ESP-NOW| GW
  GW -->|UDP 21105 Z21 R-BUS| PC
```

Ein Knoten meldet standardmäßig nur K1. Weitere Eingänge schaltet die Statusseite
des Gateways frei. Neue Knoten finden das Gateway selbst, solange dessen Lernmodus
an ist.

Der Knoten hängt nicht dauerhaft im WLAN. Er tastet die Eingänge im Light-Sleep ab,
sendet nur bei einer stabilen Änderung und zusätzlich einen Heartbeat. Das Gateway
ist selbst im Heim-WLAN; ESP-NOW läuft auf dem Kanal des Routers.

**Wichtig (WLAN-Gateway, automatischer Zugbetrieb):** Die Melder haben keine
WLAN-IP und sprechen nur per ESP-NOW mit dem Gateway — der ESP32 hat aber nur ein
2,4-GHz-Radio; ESP-NOW teilt sich den Kanal mit der Router-Verbindung. **Autokanal
am Router kann Belegtmeldungen für Sekunden ausfallen lassen** (Kanalwechsel → Scan
der Knoten), genug für iTrain/Rocrail, um Halte- oder Schattenbahnhof-Abschnitte
zu überfahren. **2,4-GHz-Kanal im Router fest einstellen** (z. B. 1, 6 oder 11) oder
das Ethernet-Gateway nutzen. Ausführlich: [docs/wlan.md](docs/wlan.md).

Einrichtung und Fern-OTA: ebenfalls [docs/wlan.md](docs/wlan.md).
Gateway tauschen und Notfallübernahme: [docs/notfall-gateway.md](docs/notfall-gateway.md).

Ausführlich: [docs/architektur.md](docs/architektur.md).

## Verzeichnis

| Pfad | Inhalt |
| --- | --- |
| `firmware/node` | Melder, ESP8266, Arduino |
| `firmware/gateway` | Gateway, ESP32 WT32-ETH01, Arduino |
| `lib/funkmelder` | Protokoll, Entprellung, Register, Z21-Kern |
| `test` | Native Unit-Tests (Unity) |
| `tools` | Z21-Monitor, Simulator, Paketwerkzeug |
| `docs` | Architektur, Protokoll, Hardware, Flashen, iTrain, Rocrail |
| `hardware` | Verweise auf die Mobatron-Unterlagen, ohne Kopie der Dateien |

## Schnellstart

Voraussetzung: [PlatformIO](https://platformio.org/).

```bash
pio run -e node -e gateway
pio test -e native
```

Monitor gegen ein laufendes Gateway, oder gegen den Simulator:

```bash
python3 tools/sim_feedback.py --bind 127.0.0.1 --demo
python3 tools/z21_monitor.py --host 127.0.0.1
```

Flashen des Melders über den 3,3-V-FTDI-Adapter: [docs/flashen.md](docs/flashen.md).
Einrichten in der Steuerungssoftware: [docs/itrain.md](docs/itrain.md), [docs/rocrail.md](docs/rocrail.md).

## Protokollwahl

Rückmeldungen laufen über **R-BUS** (`LAN_RMBUS_DATACHANGED` / `LAN_RMBUS_GETDATA`,
Broadcast-Flag `0x00000002`). Das ist der Weg, den iTrain und Rocrail am Z21-Interface
beide als gewöhnliche Belegtmeldung verstehen. Grenze: **20 Module × 8 Kontakte = 160
Eingänge** pro Gateway. `LAN_LOCONET_DETECTOR` wäre adressreicher, ist aber in beiden
Programmen nicht derselbe einfache Rückmeldepfad. Begründung und Grenzen:
[docs/protokoll.md](docs/protokoll.md).

## Lizenz

MIT, siehe [LICENSE](LICENSE). Die RMEM2xM-Hardware bleibt bei Gerard Clemens;
Schaltplan und Stückliste werden nur verlinkt.
