# Hardware

Die Melder-Platine ist der **Mobatron RMEM2xM** von Gerard Clemens, ein offenes
Hardware-Projekt zum Einbau in ein Maerklin-C-Gleis. Dieses Repository kopiert
die Eagle-Dateien nicht: die Lizenz der Originalunterlagen ist hier nicht
eindeutig als MIT oder vergleichbar ausgezeichnet.

- Projektseite: <https://mobatron.4lima.de/2024/08/wlan-rueckmelder-fuer-maerklin-hardware>
- Schaltplan (PDF): <https://mobatron.4lima.de/wp-content/uploads/2024/10/RMEM2xM_SCH.pdf>
- Stueckliste und Gerber liegen auf derselben Seite.

Die Pinbelegung im [Handbuch](../docs/handbuch.md#21-hardware) wurde gegen die
Eagle-Netzliste `RMEM2xM.sch` (Stand der hochgeladenen Datei, Blatt vom
14.10.2024) geprueft, nicht nur gegen die Projektbeschreibung.

Das Gateway ist kein Mobatron-Board. Standard ist ein ESP32-DevKitC
(`gateway_esp32dev`). Das **WT32-ETH01** (ESP32 + LAN8720) bleibt die
Umgebung `gateway`. Flashen und Erstinbetriebnahme:
[Handbuch, Kapitel 2](../docs/handbuch.md#2-hardware-software-und-erstinbetriebnahme).
