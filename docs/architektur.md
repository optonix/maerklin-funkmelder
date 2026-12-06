# Architektur

## Rollen

Die **ECoS** bleibt die einzige fahrende Zentrale. iTrain oder Rocrail binden Loks
und Magnetartikel dort. Das Funkmelder-Gateway ist eine **zweite Schnittstelle**
und beantwortet nur Rückmeldungen plus die Statusabfragen, die eine Z21-Bibliothek
beim Verbindungsaufbau schickt. Lok-, Weichen- und Programmierbefehle erhalten
`LAN_X_UNKNOWN_COMMAND`.

```mermaid
flowchart TB
  subgraph node [Melder ESP8266 im C-Gleis]
    Sample[InputSampler]
    Debounce[Debouncer und OccupancyState]
    Policy[NodeController]
    RadioN[RadioLink ESP-NOW]
    Power[PowerManager Light-Sleep]
    StoreN[ConfigStore LittleFS]
    Portal[ConfigPortal und OTA]
    Sample --> Debounce --> Policy
    Policy --> RadioN
    Policy --> Power
    StoreN --> Policy
    Portal --> StoreN
  end
  subgraph gw [Gateway ESP32 WT32-ETH01]
    RadioG[RadioReceiver]
    Reg[NodeRegistry]
    Fb[FeedbackModel 160 Bit]
    Z21[Z21Server UDP 21105]
    Eth[EthernetManager]
    Web[Statusseite und REST]
    RadioG --> Reg --> Fb --> Z21 --> Eth
    Web --> Reg
  end
  RadioN -->|Änderung oder Heartbeat| RadioG
  Eth --> Software[iTrain oder Rocrail]
```

Die Klassen in `lib/funkmelder` kennen keine GPIOs und kein UDP. Firmware und Tests
hängen dieselben Schnittstellen (`IClock`, `IInputSampler`, `IRadioLink`,
`IPowerManager`, `IDatagramPort`, `IConfigStore`) an echte Treiber oder an Fakes.

## ESP-NOW und Ethernet

ESP-NOW und WLAN teilen sich **ein** Funkteil und damit **einen** Kanal.

- Knoten und Gateway müssen denselben Kanal benutzen. Voreinstellung ist Kanal 1,
  gespeichert in der Knotendatei und in `/gateway.cfg`.
- Das Gateway hängt im Normalfall nur an Ethernet. Der LAN8720 belegt den WLAN-Kanal
  nicht. Nach `esp_now_init()` setzt die Firmware den Kanal erneut, weil der ESP32
  ihn sonst auf 1 zurücksetzen kann.
- Ein Infrastruktur-Access-Point zwingt den Funk auf dessen Kanal. Der optionale
  WLAN-Fallback des Gateways tut genau das und schreibt den tatsächlichen Kanal ins
  Log. Alle Knoten müssen dann auf diesen Kanal umgestellt werden. Für den Dauerbetrieb
  ist Ethernet der vorgesehene Weg.
- Nach Light-Sleep ist das ESP8266-Funkteil aus. Vor jedem Senden initialisiert der
  Knoten ESP-NOW neu und setzt den gespeicherten Kanal. Sonst sendet er nach dem
  Aufwachen auf Kanal 1.
- Es gibt keine Quittung. Der Zustand im Paket ist absolut (Maske, nicht Delta).
  Ein verlorenes Paket heilt der nächste Heartbeat. Sequenznummern zählen Lücken nur
  für die Diagnose.

Der Knoten hört nicht dauernd. Nach der ersten Meldung und nach jedem Heartbeat
öffnet er ein kurzes Empfangsfenster (Voreinstellung 80 ms). Nur darin kommt das
Magic-Paket `EnterConfig` an. Sofort in den Konfigurationsmodus geht es am
zuverlässigsten über GPIO0 beim Start.

## Strom

Ziel ist wenig Gleisstrom, nicht die theoretische Untergrenze des ESP8266.

Der Recom **ROF-78E3.3-0.5SMD** hat laut Datenblatt **maximal 5 mA Leerlaufstrom**
auf der Eingangsseite. Der Enable-Pin ist im Schaltplan nicht herausgeführt, der
Regler bleibt also an, solange Gleisspannung da ist. Diese 5 mA sind die Untergrenze
pro Melder, unabhängig vom Sleep des Controllers. Der Standby von 3,5 µA gilt nur
bei abgeschaltetem Enable und ist hier nicht erreichbar.

Darüber liegt der ESP8266:

| Zustand | Chip, grob | Bemerkung |
| --- | --- | --- |
| Forced Light-Sleep, Funk aus | etwa 0,4 mA | Espressif-Application-Note / Arduino-LowPowerDemo, nur der Chip |
| Senden inkl. Neuinitialisierung | einige zehn bis etwa 170 mA für einige zehn Millisekunden | nicht gemessen |
| Dauer-WLAN | etwa 70 mA und mehr | wird vermieden |

Planungsrechnung, nicht gemessen. Gleichgerichtete Gleisspannung rechnerisch 12 V,
Wirkungsgrad 75 %:

- Leerlauf: 5 mA Regler plus gespiegelte 0,4 mA am 3,3-V-Ausgang
  (0,4 mA × 3,3 V / (0,75 × 12 V) ≈ 0,15 mA) → **etwa 5,2 mA Gleisstrom**.
- Belegter Eingang: Pull-up 3,3 V / 10 kΩ = 0,33 mA am 3,3-V-Netz, etwa 0,12 mA
  zusätzlich am Gleis. Vier belegte Abschnitte bleiben unter 1 mA extra.
- Heartbeat alle 30 s: selbst bei 50 ms und 80 mA am 3,3-V-Netz liegt der Mittelwert
  am Gleis deutlich unter 0,1 mA.

Dauerhaftes WLAN läge dagegen bei einigen zehn Milliampere Gleisstrom pro Melder.
ESP-NOW plus Light-Sleep ändert vor allem diesen Anteil. Den Regler ruhestrom
nimmt es nicht weg.

Der ESP8266 kann aus dem Light-Sleep nur **einen** GPIO pegelgesteuert wecken,
GPIO16 gar nicht, und GPIO16 ist auf der Platine auch nicht mit RST verbunden.
Die Abtastung ist deshalb ein Timer (Voreinstellung 25 ms). Der eine Wake-Pin ist
nur ein früherer Weckruf für einen einzelnen Eingang. Kürzer als etwa 15 ms lohnt
der Sleep nicht, die Firmware bleibt dann wach und pollt.

`millis()` kann den Sleep auf dem ESP8266 verpassen. `CompensatingClock` ergänzt
die fehlende Zeit, damit Entprellung und Heartbeat nicht stehen bleiben.

## Z21

Siehe [protokoll.md](protokoll.md). Kurz: R-BUS, 160 Eingänge, ein Gateway.
Mehr Melder bedeuten ein weiteres Gateway mit eigener IP.

## Was die Tests abdecken

`pio test -e native` prüft Entprellung, Abfallverzögerung, Frame-CRC, Knotenablauf
(Belegen, kurze Unterbrechung, Heartbeat, Magic-Paket), Register, die
R-BUS-Bitbelegung aus der Z21-Spezifikation und den Weg vom Funkframe bis zum
UDP-Datagramm an einen Client mit gesetztem Broadcast-Flag.
