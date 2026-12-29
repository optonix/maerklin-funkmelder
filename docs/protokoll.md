# Protokoll

Stand der Auswertung: Roco Z21 LAN Protocol Specification (öffentliches PDF,
u. a. Fassung mit den Kapiteln 7 und 9.5), UDP-Port **21105**. Mehrere Datensätze
dürfen in einem UDP-Paket stehen. Ein Client, der sich etwa eine Minute nicht
meldet, wird gestrichen. Die Firmware benutzt 60 s.

## Warum R-BUS

| Weg | Adressen | iTrain | Rocrail |
| --- | --- | --- | --- |
| R-BUS `LAN_RMBUS_*`, Flag `0x00000002` | 20 Module × 8 Kontakte = **160** | Rückmeldemodule 10787 am Interface „Roco Z21“ | Sensoren am Z21-Interface, R-BUS ist der normale Weg |
| `LAN_LOCONET_DETECTOR`, Flag `0x08000000` | viele einzelne Rückmeldeadressen | im Handbuch als LocoNet-Bus der Z21 beschrieben, typisch über Rohpakete `LAN_LOCONET_Z21_RX` und nicht als der einfache Melderpfad | Option „LocoNet detectors“ ist für RailCom / `OPC_MULTI_SENSE` dokumentiert und soll ohne solche Melder aus bleiben |

Beide Programme akzeptieren am Z21-Interface die **Roco-Rückmeldemodule** als
Belegtmeldung ohne Lokadresse. `LAN_LOCONET_DETECTOR` Typ `0x01` (frei/belegt)
wäre ab etwa 160 Eingängen interessant, ist aber nicht der gemeinsame, einfache
Pfad. Diese Firmware spricht deshalb nur R-BUS. Ein späteres, abschaltbares
LocoNet-Profil wäre ein eigenes Stück Arbeit und müsste an beiden Programmen
geprüft werden.

Weitere Grenzen:

- 160 Eingänge pro Gateway. Jeder Knoten belegt genau so viele aufeinanderfolgende
  Adressen, wie er aktive Eingänge hat (1 bis 4, Standard 1 = nur K1). Mit einem
  Eingang sind das 160 Knoten. Ungenutzte Eingänge werden nicht abgetastet und
  nicht gemeldet.
- Verkleinern der Kanalzahl behält die Basisadresse und gibt die hinteren
  Adressen frei. Vergrößern verlängert den Block, wenn dahinter frei ist, sonst
  zieht der Knoten auf den ersten freien Block um. Geht das nicht ohne
  Überlappung, bleibt die alte Belegung.
- Das Gateway fährt keine Loks. `LAN_X`-Fahr- und Schaltbefehle bekommen
  `LAN_X_UNKNOWN_COMMAND` (`0x61 0x82`, XOR `0xE3`).
- Track-Power-Flags sind lokal im Emulator. Sie schalten die ECoS nicht.
- `LAN_RMBUS_PROGRAMMODULE` wird ignoriert. Moduladressen vergibt die Statusseite.
- Als Hardwaretyp wird `0x00000201` (schwarze Z21) und Firmware 1.40 gemeldet,
  damit übliche Clients die R-BUS-Befehle überhaupt absetzen. Die Seriennummer
  ist die vier Bytes `F U N K`.
- `LAN_GET_SERIAL_NUMBER`, `LAN_GET_HWINFO`, `LAN_X_GET_VERSION`,
  `LAN_X_GET_FIRMWARE_VERSION`, `LAN_X_GET_STATUS`, `LAN_SYSTEMSTATE_GETDATA`
  und die Broadcast-Flags werden beantwortet. Der Systemstatus meldet Strom 0
  und im Capabilities-Byte nur `capDetectorCmds` (`0x40`).

## Adressen

Lineare Adresse `n` von 1 bis 160:

- Modul = `(n - 1) / 8 + 1` (1…20)
- Kontakt = `(n - 1) % 8 + 1` (1…8)
- Gruppe = 0 für Module 1…10, Gruppe = 1 für Module 11…20
- Bit 0 eines Modulbytes ist Kontakt 1

Das Beispiel aus Kapitel 7.1 der Spezifikation (Gruppe 1, Modul 11 Kontakt 1,
Modul 13 Kontakte 8, 7, 3 und 1) ergibt die Statusbytes `01 00 C5 …`.
Ein Unit-Test codiert genau dieses Paket:

`0F 00 80 00 01 01 00 C5 00 00 00 00 00 00 00`

Neue Knoten bekommen den ersten freien Block in dieser Breite (Auto-Learn).
Die Zuordnung liegt auf dem Gateway (LittleFS) und lässt sich auf der Statusseite
verschieben. Überlappende Blöcke werden abgelehnt.

## Funkframe Version 1

24 Byte, Little-Endian, CRC-16/CCITT-FALSE über die ersten 22 Byte
(Prüfwert für die ASCII-Zeichen `123456789` ist `0x29B1`).

| Offset | Größe | Feld |
| --- | --- | --- |
| 0 | 1 | Magic `0xA5` |
| 1 | 1 | Magic `0x5A` |
| 2 | 1 | Version `1` |
| 3 | 1 | Typ: 1 Belegung, 2 Heartbeat, 3 EnterConfig |
| 4 | 6 | Knoten-ID, STA-MAC |
| 10 | 2 | Sequenznummer |
| 12 | 1 | Kanalzahl 1 bis 4, sonst 0 |
| 13 | 1 | Flags. Beacon: Bit 0 Lernfenster offen, Bit 1 Notfall-Übernahme offen. Melder: Bit 0 Notfall, Bit 1 Schlüssel vorgemerkt, Bit 2 Schlüssel gewechselt |
| 14 | 1 | Belegungsmaske, Bit 0 = K1, 1 = belegt |
| 15 | 1 | ESP-NOW-Kanal, den der Knoten benutzt |
| 16 | 2 | Versorgung in mV, 0 wenn unbekannt |
| 18 | 4 | Uptime in ms |
| 22 | 2 | CRC |

Zusätzliche Typen im selben 24-Byte-Rahmen:

| Typ | Wert | Richtung | Bedeutung |
| --- | --- | --- | --- |
| Beacon | 4 | Gateway, Broadcast oder Unicast | Kanal in `wifi_channel`, Absender-MAC des Gateways, `uptime_ms` ist die Installationskennung (nicht die Laufzeit) |
| Ack | 5 | Gateway an Knoten | `sequence` wiederholt die Anfrage, `node_id` ist der Knoten, `wifi_channel` der Routerkanal; `flags` Bit0 (**Info wanted**) ab Gateway v0.3.1: Melder ≥ v0.3.1 senden ein Info (ältere Firmware ignoriert das Bit) |
| Probe | 6 | Knoten, Broadcast | Kanalsuche. Das Gateway antwortet mit einem Unicast-Beacon |
| AdoptRequest | 9 | Knoten, Broadcast | Notfallübernahme. Nur während **Notfall-Übernahme starten** beantwortet |

ESP-NOW hat auf Unicast eine MAC-Quittung des Funkchips. Die reicht nicht für die
Kanalsuche (Broadcast-Probes werden nicht quittiert) und nicht dafür, dem Knoten
den Kanal des Routers zu nennen. Deshalb gibt es die Ack- und Beacon-Rahmen.

### Signierter Befehl

48 Byte, Typ 7 (`AuthCommand`). HMAC-SHA256 über die ersten 18 Byte, die ersten
16 Byte des HMAC stehen ab Offset 18. CRC-16 über die ersten 46 Byte.

| Offset | Inhalt |
| --- | --- |
| 4 | Ziel-MAC des Knotens |
| 10 | Sequenz |
| 12 | Befehl: `1` Portal, `2` Kanalzahl setzen, `3` Firmware vom Gateway holen |
| 13 | Argument, bei Befehl 2 die neue Kanalzahl 1…4 |
| 14 | Nonce, Millisekunden des Gateways |
| 18 | 16 Byte HMAC |
| 46 | CRC |

Der Schlüssel ist das Installationsgeheimnis (NVS am Gateway, `secret=` am
Knoten). Fehlt der Schlüssel am Knoten, gilt der Standard `funkmelder`. Das
Gateway schickt denselben Befehl dann zusätzlich mit diesem Standard, damit ein
nur per Lernen gefundener Melder Fernkonfiguration und Flotten-OTA annehmen kann. Ein unsigniertes
`EnterConfig` (Typ 3) wird vom Knoten ignoriert. Der Befehl geht sofort los und
wird erneut als Antwort auf den nächsten Heartbeat, die nächste Belegung oder
einen Probe desselben Knotens gesendet, höchstens 3 Minuten lang.

Belegung und Heartbeat tragen dieselbe absolute Maske. Eine Wiederholung derselben
Sequenznummer ändert den Zustand nicht. Eine Lücke erhöht nur den Zähler `gaps`
auf der Statusseite.

### Schlüsselrahmen (72 Byte)

Protokollversion bleibt 1. Rahmen mit 48 Byte (Befehl) und 24 Byte bleiben gültig.
Ältere Melder verwerfen unbekannte Längen.

| Typ | Wert | Bedeutung |
| --- | --- | --- |
| KeyOffer | 10 | Gateway an Melder im Notfallmodus: neuer Schlüssel, mit SHA-256 aus beiden MACs verschleiert |
| KeyCommand | 11 | Befehl `4` Schlüssel vormerken, `5` Wechsel bestätigen, `6` auf den vorherigen Schlüssel zurücksetzen. HMAC über Kopf und Nutzdaten, Nutzdaten XOR HMAC-Schlüsselstrom aus dem aktuellen Schlüssel |

`tools/packet_tool.py` kodiert und prüft dieses Frame.
