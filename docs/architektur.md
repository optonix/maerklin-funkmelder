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
  subgraph gw [Gateway ESP32 im Heim-WLAN]
    RadioG[RadioReceiver und Beacon]
    Reg[NodeRegistry]
    Fb[FeedbackModel 160 Bit]
    Z21[Z21Server UDP 21105]
    Sta[WLAN-STA zum Router]
    Web[Statusseite, REST, OTA]
    RadioG --> Reg --> Fb --> Z21 --> Sta
    Web --> Sta
  end
  RadioN -->|Änderung, Heartbeat, Probe| RadioG
  RadioG -->|Ack, Beacon, signierter Befehl| RadioN
  Sta --> Software[iTrain oder Rocrail]
```

Die Klassen in `lib/funkmelder` kennen keine GPIOs und kein UDP. Firmware und Tests
hängen dieselben Schnittstellen (`IClock`, `IInputSampler`, `IRadioLink`,
`IPowerManager`, `IDatagramPort`, `IConfigStore`) an echte Treiber oder an Fakes.

## WLAN und ESP-NOW

Am Anlagenplatz gibt es kein Ethernet. Das Standard-Gateway (`gateway_esp32dev`,
ESP32-DevKitC / WROOM-32) ist eine WLAN-Station am Heimrouter. Z21, Statusseite
und ArduinoOTA laufen über diese Verbindung. ESP-NOW nutzt **denselben** Kanal
wie der Router, weil das Funkteil nur einen Kanal gleichzeitig kann. Details und
die Einrichtung stehen in [wlan.md](wlan.md).

- Das Gateway sendet etwa alle 2 s ein Beacon mit dem aktuellen Kanal und sofort
  noch einmal, wenn der Router den Kanal wechselt.
- Auf Occupancy und Heartbeat antwortet es mit einem Ack. Eine ausstehende
  Konfigurationsanforderung ersetzt das Ack durch den signierten Befehl; der
  Knoten hört in dem Moment, weil er auf die Antwort wartet.
- Fehlen drei Antworten, tastet der Knoten die Kanäle 1 bis 13 ab (zuerst den
  zuletzt guten), jeweils mit einem kurzen Probe. Danach wartet er länger, bis
  höchstens 5 Minuten, und versucht es erneut. Der gefundene Kanal wird ins
  LittleFS geschrieben.
- **Routerkanal festlegen:** Autokanal am 2,4-GHz-WLAN kann während des
  automatischen Zugbetriebs (iTrain, Rocrail) zu blinden Belegtmeldern führen —
  siehe [wlan.md](wlan.md#wichtig-fester-24-ghz-kanal-am-router). Feste Kanäle
  **1, 6 oder 11** empfohlen.
- Nach Light-Sleep setzt der Knoten den gespeicherten Kanal neu, bevor er sendet.
- Ein WT32-ETH01 bleibt als optionale Umgebung `gateway` baubar. Dort ist der
  ESP-NOW-Kanal fest, weil kein Router den Kanal vorgibt.

GPIO0 beim Start öffnet das Knotenportal ohne Zeitlimit. Der Funkbefehl öffnet
dasselbe Portal für 5 Minuten und startet danach neu in den Normalbetrieb.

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

`pio test -e native` prüft Entprellung, Abfallverzögerung, Frame-CRC, Knotenablauf,
Kanal-Scan, HMAC der Fernbedienung, Register, die R-BUS-Bitbelegung aus der
Z21-Spezifikation und den Weg vom Funkframe bis zum UDP-Datagramm.
