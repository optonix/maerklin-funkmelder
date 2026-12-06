# Hardware

Geprüft an der Eagle-Netzliste `RMEM2xM.sch` (Mobatron, Blatt vom 14.10.2024).
Die Originaldateien liegen nicht in diesem Repo, Verweise stehen in
`hardware/README.md`.

## Versorgung

`J` ist der Mittelleiter (Pukos), `K` die durchgehende Außenschiene (Masse).
`D1` (SK34A) richtet die Digitalspannung einwegig gleich. Danach siebt `C3`
(22 µF, 35 V). `VR1` ist der Recom **ROF-78E3.3-0.5** (3,3 V, 500 mA). `C4`
(220 µF) sitzt auf 3,3 V.

Der Regler braucht mindestens etwa 5 V am Eingang. Bei abgeschalteter Gleisspannung
ist der Melder aus. Der Enable-Pin ist nicht beschaltet; offen bedeutet laut
Datenblatt „ein“. Ruheeingangsstrom maximal 5 mA, siehe [architektur.md](architektur.md).

Beim Senden zieht der ESP8266 kurz einen hohen Strom. `C4` stützt die 3,3-V-Schiene.
Ob `C3` bei schwacher Digitalspannung einbricht, ist an dieser Platine eine
Eigenschaft der Mobatron-Schaltung und hier nicht gemessen.

## Eingänge

Belegt heißt: die isolierte Außenschiene wird über die Achsen mit der Masse-Außenschiene
verbunden. Der Eingang wird **Low** (active low).

Pro Kanal: 10 kΩ Pull-up nach 3,3 V auf der Kontaktseite, 10 kΩ in Reihe zum GPIO,
22 nF vom GPIO nach Masse. Das RC-Glied liegt bei etwa 0,2 ms. Die Entprellung in
der Firmware (Voreinstellung 30 ms) filtert Kontaktprellen, die Abfallverzögerung
(Voreinstellung 1,5 s) überbrückt Lücken zwischen Achsen.

| Klemme | Abschnitt | Pull-up | Serie | Kondensator | GPIO |
| --- | --- | --- | --- | --- | --- |
| K1 | Gleis 1 | R12 10 kΩ | R11 10 kΩ | C11 22 nF | GPIO4 |
| K2 | Gleis 2 | R22 10 kΩ | R21 10 kΩ | C21 22 nF | GPIO14 |
| K3 | Gleis 3 | R32 10 kΩ | R31 10 kΩ | C31 22 nF | GPIO12 |
| K4 | Gleis 4 | R42 10 kΩ | R41 10 kΩ | C41 22 nF | GPIO13 |

K1 und K2 gehören an die isolierten Schienen links und rechts des Moduls. K3 und K4
sind optional. Aktiv sind 1 bis 4 Eingänge, Standard ist nur K1. Ungenutzte
Eingänge wertet die Firmware nicht aus.

## Strap und Programmierung

| Netz | Beschaltung im Schaltplan | Bedeutung |
| --- | --- | --- |
| GPIO15 | R1 10 kΩ nach GND | muss beim Start Low sein |
| CH_PD | R3 10 kΩ nach 3,3 V | Enable |
| RST | R2 10 kΩ nach 3,3 V | Reset, Pad `RST` |
| GPIO16 | **nicht angeschlossen**, auch nicht an RST | kein zeitgesteuertes Deep-Sleep-Aufwachen |
| GPIO0 | nur Pad, **kein externer Pull-up** | die Firmware schaltet den internen Pull-up ein; Low beim Start öffnet das Portal |
| GPIO2 | im Netz nicht angeschlossen | muss zum Start High sein; am Modul meist intern |
| TXD, RXD, GPIO0, RST, 3,3 V, GND | Programmierpads | 3,3-V-FTDI, siehe [flashen.md](flashen.md) |

GPIO0 ohne externen Pull-up kann ohne den internen Pull-up falsch in den
Download-Modus laufen. Der interne Pull-up ist die softwareseitige Absicherung.
Wer den Pad beim Start nach GND legt, landet im Konfigurationsportal.

## Gateway WT32-ETH01

| Signal | GPIO | Anmerkung |
| --- | --- | --- |
| PHY-Takt 50 MHz | GPIO0 Eingang | nicht anders verwenden |
| PHY-Power | GPIO16 | LAN8720-Reset/Enable |
| MDC | GPIO23 | |
| MDIO | GPIO18 | |
| PHY-Adresse | 1 | `ETH.begin(1, 16, 23, 18, ETH_PHY_LAN8720, ETH_CLOCK_GPIO0_IN)` |

Ethernet und ESP-NOW laufen gleichzeitig. Der WLAN-Kanal ist davon unabhängig,
solange das Gateway keinem Access-Point beitritt. Die Statusseite lauscht auf
TCP-Port 80, Z21 auf UDP 21105.
