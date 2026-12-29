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
`192.168.4.1`: Name, Kanalzahl 1 bis 4, optional die Gateway-MAC, Schlüssel. Speichern
startet neu in den Meldebetrieb.

OTA (`ArduinoOTA`) läuft nur in diesem Portal, nicht im Schlafzyklus.
Zusätzlich kann die Gateway-Seite **Firmware** ein Knoten-Abbild speichern und
den Melder per signiertem Befehl auf den Zugangspunkt `Funkmelder-OTA` holen.
Der Melder lädt `/firmware/node.bin` und startet neu. Mehrere Knoten kommen
nacheinander dran.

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

## Release schneiden

Ein Git-Tag `v*` startet `.github/workflows/release.yml`. Der Workflow baut Knoten
und Gateway mit `FW_VERSION` gleich dem Tagnamen und hängt vier Dateien an ein
GitHub-Release:

| Datei | Inhalt |
| --- | --- |
| `funkmelder-node-<tag>.bin` | ESP8266-Image inklusive eboot. Flash an Adresse 0, und dieselbe Datei für OTA im Konfigurationsportal. |
| `funkmelder-gateway-<tag>-ota.bin` | WT32-ETH01, nur die Anwendung, Adresse `0x10000`. |
| `funkmelder-gateway-<tag>-full.bin` | WT32-ETH01 Factory-Image (DIO, 80 MHz), Flash an Adresse 0. |
| `funkmelder-gateway-esp32dev-<tag>-ota.bin` | ESP32-DevKitC, nur die Anwendung, Adresse `0x10000`. |
| `funkmelder-gateway-esp32dev-<tag>-full.bin` | ESP32-DevKitC Factory-Image (DIO, 40 MHz), Flash an Adresse 0. |
| `SHA256SUMS.txt` | SHA-256 der drei Images. |

```bash
git tag v0.1.0
git push origin v0.1.0
```

Lokal ohne Tag bleibt die angezeigte Version `dev`. Serielle Konsole und die
Statusseite des Gateways (sowie das Portal des Knotens) zeigen `FW_VERSION`. Aktuelle
Funkmelder-Versionen und Änderungen: [CHANGELOG.md](../CHANGELOG.md).

Prüfsummen:

```bash
sha256sum -c SHA256SUMS.txt
```

### Knoten, erster Flash über FTDI

DIO, 40 MHz, 4 MB, passend zum Image-Header des ESP-12E-Builds. Gleisspannung
und Adapter wie oben.

```bash
esptool.py --chip esp8266 --port /dev/ttyUSB0 --baud 115200 \
  write_flash --flash_mode dio --flash_freq 40m --flash_size 4MB \
  0x0 funkmelder-node-v0.1.0.bin
```

### Knoten, OTA

OTA läuft nur im Konfigurationsportal (GPIO0 beim Start, Access-Point
`Funkmelder-XXXX`, `192.168.4.1`). Dieselbe Datei wie für den Erstflash:

```bash
python3 ~/.platformio/packages/framework-arduinoespressif8266/tools/espota.py \
  -i 192.168.4.1 -f funkmelder-node-v0.1.0.bin
```

### Gateway, erster Flash

Das WT32-ETH01 hat einen eigenen USB-Seriell-Wandler. PlatformIO schreibt den
Image-Header als DIO/80 MHz, auch wenn das Board QIO nennt. Das Factory-Image
ist an Adresse 0 flashbar.

```bash
esptool.py --chip esp32 --port /dev/ttyUSB0 --baud 460800 \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 4MB \
  0x0 funkmelder-gateway-v0.1.0-full.bin
```

### Gateway, nur die Anwendung

Solange `otadata` auf `app0` zeigt (das ist der Zustand nach dem Factory-Image),
genügt das App-Image an `0x10000`. Das Gateway hat in diesem Stand keinen
OTA-Dienst; `-ota.bin` ist das Image für diese Adresse.

```bash
esptool.py --chip esp32 --port /dev/ttyUSB0 --baud 460800 \
  write_flash 0x10000 funkmelder-gateway-v0.1.0-ota.bin
```

Ein Hängen im falschen OTA-Slot behebt das `-full.bin` an Adresse 0.

### Gateway-OTA von v0.3.1 auf v0.4.0

v0.4.0 wechselt den ESP32-Core, nicht die Partitionstabelle. `default.csv` ist
dieselbe wie unter Arduino-ESP32 2.0.14: `app0`/`app1` je `0x140000` Bytes,
LittleFS (`spiffs`) ab `0x290000`, NVS bei `0x9000`. Das Gateway-OTA schreibt
nur das Anwendungsabbild in den freien Slot. Die Partitionstabelle auf dem
Gerät bleibt die von v0.3.1. Deshalb muss `funkmelder-gateway-*-ota.bin` in
`0x140000` passen; ein Partitionswechsel wäre ohne Kabel-Flash nicht möglich.

LittleFS-Pfade `/registry` und `/gateway.cfg` sowie der NVS-Namensraum
`funkmelder` (SSID, PSK, Schlüssel, Hostname, Admin) bleiben unverändert.
Registry-Blobs der Versionen 1–3 und Sicherungen der Versionen 1–2 lädt v0.4.0
weiter. Host-Nachweis: `test_v031_registry_config_and_backup_formats_still_load`
zusammen mit den bestehenden Registry- und Backup-Tests.
