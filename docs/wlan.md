# WLAN, Kanal und Fern-OTA

Am Anlagenplatz gibt es kein LAN. Das Gateway (`pio run -e gateway_esp32dev`)
verbindet sich als WLAN-Station mit dem Heimrouter. iTrain und Rocrail erreichen
Z21 auf UDP 21105 und die Statusseite auf Port 80 über diese IP. ESP-NOW läuft
gleichzeitig auf dem Kanal des Routers.

Die Umgebung `gateway` bleibt das WT32-ETH01 mit Ethernet und festem ESP-NOW-Kanal.

## Wichtig: Fester 2,4-GHz-Kanal am Router

**Wer das WLAN-Gateway (`gateway_esp32dev`) im automatischen Zugbetrieb nutzt,
muss im Router einen festen 2,4-GHz-WLAN-Kanal einstellen — nicht Autokanal.**

Die Belegtmelder (Knoten) sind **kein** Teil des Heim-WLAN: Sie haben keine
IP-Adresse, kennen kein WLAN-Passwort und sprechen nur per ESP-NOW mit dem
Gateway. Trotzdem teilen sie sich am WLAN-Gateway einen physikalischen
2,4-GHz-Funkteil mit der Router-Verbindung des ESP32. Dieses Radio kann **nur
einen** Kanal gleichzeitig nutzen. ESP-NOW läuft deshalb immer auf dem Kanal,
auf dem der Router (bzw. Repeater) seine 2,4-GHz-Station gerade betreibt.

**Risiko bei Autokanal:** Wechselt der Router den 2,4-GHz-Kanal während des
Betriebs, merken die Knoten das erst, wenn Sends ohne passende Ack ausbleiben.
Nach drei fehlgeschlagenen Versuchen (jeweils mit kurzer Ack-Wartezeit) tasten
sie die Kanäle 1…13 ab — pro Kanal eine Probe mit etwa **250 ms** Wartezeit.
In dieser Zeit fehlen zuverlässige Belegtmeldungen:

- ein **aktiver** Melder (Gleis gerade belegt, Heartbeat und Occupancy laufen)
  ist typischerweise **circa 2–4 Sekunden** blind, bis der Scan den neuen Kanal
  findet oder ein Beacon des Gateways ankommt;
- ein **ruhender** Melder ohne Gleisänderung sendet seltener (Standard-Heartbeat
  alle 30 s). Er kann den Kanalwechsel erst beim nächsten Sendeversuch bemerken;
  schlägt ein kompletter Scan fehl, folgen Backoff-Pausen bis höchstens 5 Minuten
  — in Extremfällen also **viele Sekunden bis etwa eine Minute und mehr**, bevor
  wieder eine verlässliche Meldung beim Steuerprogramm ankommt.

Das reicht bei iTrain oder Rocrail mit automatischem Zuglauf aus, dass ein Zug
einen **Haltemelder** oder einen **Schattenbahnhof** überfährt oder mit einem
weiteren Zug kollidiert, weil die Rückmeldung kurz fehlt.

**Empfehlung:**

1. **WLAN-Gateway:** Im Router (z. B. FRITZ!Box → *WLAN* → *Funkkanal*) den
   **2,4-GHz-Kanal fest** auf 1, 6 oder 11 stellen, Autokanal abschalten.
   Repeater und Mesh-Knoten müssen denselben Kanal mitführen, sonst kann der
   Effekt dort wieder auftreten.
2. **Alternative:** **Ethernet-Gateway** (WT32-ETH01, Umgebung `gateway`):
   LAN-Kabel statt Heim-WLAN; ESP-NOW nutzt einen **eigenen, festen** Kanal
   unabhängig vom Router. Details: [hardware.md](hardware.md).

Technischer Ablauf beim Kanalwechsel: Abschnitt [Kanal](#kanal) unten.

## Gateway einrichten

Beim ersten Start, oder wenn das WLAN nicht verbindet, öffnet das Gateway den
offenen Access-Point `Funkmelder-GW-XXXX`. Im Browser:

- SSID und Passwort des Routers
- Installationsschlüssel (wird vorgeschlagen, wenn noch keiner da ist)
- Hostname

Beides landet im NVS, nicht im Quelltext. Danach startet das Gateway neu und
verbindet sich. Reißt die Verbindung ab, versucht es alle 5 s `WiFi.reconnect()`,
ohne gleich wieder ins Portal zu fallen. ArduinoOTA benutzt den Installationsschlüssel
als Passwort.

## Knoten

Ein neuer Knoten hat keine Gateway-MAC. Er sucht zuerst: Probe als Broadcast
auf den Kanälen 1…13. Das Gateway antwortet nur im Lernmodus (die ersten 10
Minuten nach dem Start, oder solange die Statusseite Lernen eingeschaltet hat)
mit seiner MAC, dem Kanal und der Installationskennung. Der Knoten speichert
das und meldet danach normal. Die Gateway-MAC im Portal ist nur noch ein
optionaler Eintrag von Hand. Standard ist ein aktiver Eingang (K1).

Nach zwei erfolglosen Suchläufen öffnet der Knoten das Portal. GPIO0 beim
Start tut das sofort.

Im Portal denselben Schlüssel eintragen wie auf dem Gateway (Einstellungen,
Anzeigen). Die Kanalzahl 1…4 setzt man später
von der Statusseite oder mit:

```bash
python3 tools/node_admin.py --host 192.168.1.50 --mac AA:BB:CC:DD:EE:FF --channels 1
```

Der Befehl ist signiert und wird beim nächsten Heartbeat erneut geschickt,
falls der Knoten gerade schläft. Verkleinern behält die R-BUS-Basisadresse.
Vergrößern bleibt an derselben Adresse, wenn dahinter frei ist, sonst wandert
der Block.

## Kanal

Der Router sollte auf **1, 6 oder 11** fest eingestellt sein (siehe Abschnitt
[Wichtig](#wichtig-fester-24-ghz-kanal-am-router) oben). Wechselt er den Kanal
trotzdem, sendet das Gateway sofort ein Beacon. Knoten, die das Beacon nicht hören,
bekommen keine Ack mehr. Nach drei fehlenden Antworten tasten sie die Kanäle
1…13 ab (zuerst den gespeicherten), mit kurzer Probe-Wartezeit (etwa 250 ms pro
Kanal). Ein kompletter Fehlversuch verlängert die Pause, bis höchstens 5 Minuten.

Ein Ack ist ein eigener Rahmen, nicht nur die MAC-Quittung von ESP-NOW. Probes
sind Broadcasts und bekommen keine MAC-Quittung; das Gateway antwortet mit einem
Unicast-Beacon. Der Knoten lässt das Funkteil nach dem Probe lange genug an
und startet die Wartezeit erst, wenn der ESP-NOW-Versand fertig ist. Zwischen
zwei Suchkanälen bleibt die Station oben.

## Knoten aus der Ferne ins Portal holen

Auf der Statusseite „Konfigmodus anfordern“, oder:

```bash
python3 tools/node_admin.py --host 192.168.1.50 --mac AA:BB:CC:DD:EE:FF
```

Das Gateway signiert den Befehl. Es schickt ihn sofort und noch einmal als
Antwort auf den nächsten Heartbeat oder Probe, höchstens 3 Minuten lang. Der
Knoten öffnet dann für 5 Minuten seinen Access-Point `Funkmelder-XXXX` (OTA und
das Formular) und startet danach neu in den Normalbetrieb, auch wenn nichts
gespeichert wurde.

GPIO0 beim Einschalten öffnet dasselbe Portal ohne Zeitlimit.

Der Schlüssel schützt nur den Funk. Wer im Heim-WLAN die Statusseite öffnen kann,
kann den Befehl auslösen.