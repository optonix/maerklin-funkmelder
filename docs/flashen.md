# Flashen

Nur ein **3,3-V-FTDI**. Ein 5-V-Adapter zerstört den ESP8266.

Gleisspannung aus, solange der FTDI die 3,3-V-Schiene speist. Der Schaltregler
wird dann von der Ausgangsseite her versorgt. Wenn der Melder so nicht startet:
FTDI-VCC abziehen, Gleisspannung einschalten und nur GND, TX, RX, GPIO0 und RST
verbinden. Pegel bleiben 3,3 V.

## Belegung

So beschreibt es auch die Mobatron-Seite für den RMEM2xM:

| FTDI 3,3 V | Pad am Melder |
| --- | --- |
| GND | GND |
| TX | RXD |
| RX | TXD |
| RTS | RST |
| DTR | GPIO0 |
| VCC | 3,3 V |

Ohne RTS/DTR: GPIO0 beim Einschalten nach GND, danach Reset loslassen.

## PlatformIO

```bash
pio run -e node -t upload --upload-port /dev/ttyUSB0
pio device monitor -e node
```

Der Knoten spannt beim ersten Start, oder wenn GPIO0 beim Boot Low ist, den
Access-Point `Funkmelder-XXXX` auf. Passwort: `funkmelder`. Im Browser
`192.168.4.1`: Name, Kanalzahl 2 oder 4, Gateway-MAC, ESP-NOW-Kanal. Speichern
startet neu in den Meldebetrieb.

OTA (`ArduinoOTA`) läuft nur in diesem Portal, nicht im Schlafzyklus.

## Gateway

```bash
pio run -e gateway -t upload --upload-port /dev/ttyUSB0
```

Das WT32-ETH01 hat einen eigenen USB-Seriell-Wandler. Nach dem Start zeigt die
serielle Konsole die Ethernet-Adresse. Die Statusseite ist `http://<ip>/`.
Kanal und optionaler WLAN-Fallback stehen in `/gateway.cfg` auf dem LittleFS:

```text
espnow_channel=1
wifi_fallback=0
wifi_ssid=
wifi_psk=
udp_port=21105
hostname=funkmelder-gw
```

LittleFS wird beim ersten Start formatiert, wenn noch kein Dateisystem da ist.
Ein separates `pio run -t uploadfs` ist nicht nötig.
