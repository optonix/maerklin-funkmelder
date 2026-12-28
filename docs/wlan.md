# WLAN, Kanal und Fern-OTA

Am Anlagenplatz gibt es kein LAN. Das Gateway (`pio run -e gateway_esp32dev`)
verbindet sich als WLAN-Station mit dem Heimrouter. iTrain und Rocrail erreichen
Z21 auf UDP 21105 und die Statusseite auf Port 80 über diese IP. ESP-NOW läuft
gleichzeitig auf dem Kanal des Routers.

Die Umgebung `gateway` bleibt das WT32-ETH01 mit Ethernet und festem ESP-NOW-Kanal.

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

Im Portal denselben Schlüssel eintragen. Die Kanalzahl 1…4 setzt man später
von der Statusseite oder mit:

```bash
python3 tools/node_admin.py --host 192.168.1.50 --mac AA:BB:CC:DD:EE:FF --channels 1
```

Der Befehl ist signiert und wird beim nächsten Heartbeat erneut geschickt,
falls der Knoten gerade schläft. Verkleinern behält die R-BUS-Basisadresse.
Vergrößern bleibt an derselben Adresse, wenn dahinter frei ist, sonst wandert
der Block.

## Kanal

Der Router sollte auf **1, 6 oder 11** fest eingestellt sein. Wechselt er den
Kanal, sendet das Gateway sofort ein Beacon. Knoten, die das Beacon nicht hören,
bekommen keine Ack mehr. Nach drei fehlenden Antworten tasten sie die Kanäle
1…13 ab (zuerst den gespeicherten), mit kurzer Probe-Wartezeit. Ein kompletter
Fehlversuch verlängert die Pause, bis höchstens 5 Minuten.

Ein Ack ist ein eigener Rahmen, nicht nur die MAC-Quittung von ESP-NOW. Probes
sind Broadcasts und bekommen keine MAC-Quittung; das Gateway antwortet mit einem
Unicast-Beacon. Der Knoten lässt das Funkteil nach dem Probe lange genug an
(etwa 250 ms) und startet die Wartezeit erst, wenn der ESP-NOW-Versand fertig
ist. Zwischen zwei Suchkanälen bleibt die Station oben.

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
