# Funkmelder

Drahtlose Gleisbelegung für die Märklin-H0-Anlage mit C-Gleis. Jeder Melder
sitzt auf einer
[Mobatron-RMEM2xM-Platine](https://mobatron.4lima.de/2024/08/wlan-rueckmelder-fuer-maerklin-hardware)
im Gleis, bezieht Strom aus der Digitalspannung und spricht per **ESP-NOW**
mit einem ESP32-Gateway. Das Gateway sieht für iTrain und Rocrail aus wie eine
**Roco-Z21 nur für Rückmeldungen** (UDP 21105). Die ESU ECoS bleibt die
fahrende Zentrale.

Aktueller Stand: **v0.4.1**. Die vollständige Anleitung steht im
[Handbuch](docs/handbuch.md).

```mermaid
flowchart LR
  ECoS[ESU ECoS]
  PC[iTrain oder Rocrail]
  GW[Gateway ESP32]
  N1[Melder ESP8266]
  N2[Melder ESP8266]
  ECoS -->|Fahren und Schalten| PC
  N1 -->|ESP-NOW| GW
  N2 -->|ESP-NOW| GW
  GW -->|UDP 21105 Z21 R-BUS| PC
```

## Einstieg

| Thema | Abschnitt |
| --- | --- |
| Zweck, Aufbau, Grenzen | [Kapitel 1](docs/handbuch.md#1-was-macht-das-projekt) |
| Stückliste und Erstinbetriebnahme | [Kapitel 2](docs/handbuch.md#2-hardware-software-und-erstinbetriebnahme) |
| Weboberfläche | [Kapitel 3](docs/handbuch.md#3-bedienung) |
| Updates, immer zuerst sichern | [Kapitel 4](docs/handbuch.md#4-updates) |
| Gateway tauschen, fünfmal Stopp/Go | [Kapitel 5](docs/handbuch.md#5-notfall-und-wiederherstellung) |
| Störungen | [Kapitel 6](docs/handbuch.md#6-störungen-und-häufige-fragen) |
| Funk, Schlüssel, Speicher, Z21 | [Kapitel 7](docs/handbuch.md#7-technik) |
| Bauen und Release | [Kapitel 8](docs/handbuch.md#8-bauen-testen-veröffentlichen) |

Standard-Gateway ist ein ESP32-DevKitC im Heim-WLAN (`gateway_esp32dev`). Das
WT32-ETH01 mit Ethernet bleibt als Umgebung `gateway` baubar. Firmware-Images:
[Release v0.4.0](https://github.com/optonix/maerklin-funkmelder/releases/tag/v0.4.0).

## Weitere Dokumente

- [Invarianten](docs/invarianten.md): ein Melder muss für eine neue Bindung
  nicht ausgebaut werden, und kein Melder wechselt zufällig das Gateway.
- [HTTP-Schnittstelle](docs/api.md)
- [Änderungen](CHANGELOG.md)
- [Mitwirken](CONTRIBUTING.md)
- [Hardware-Verweise](hardware/README.md)

Noch nicht auf der Anlage gemessen: Stromaufnahme, ESP-NOW-Reichweite im
Gleisbett, Zusammenspiel mit einer bestimmten iTrain- oder Rocrail-Version.
