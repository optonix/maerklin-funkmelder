# Mitwirken

Code, Bezeichner und Kommentare sind Englisch. README und `docs/` sind Deutsch.
Die Anleitung für den Betrieb ist [docs/handbuch.md](docs/handbuch.md). Die
festen Betriebsregeln stehen in [docs/invarianten.md](docs/invarianten.md).

## Bauen und testen

```bash
pio run -e node -e gateway_esp32dev -e gateway
python3 tools/check_stack_usage.py
pio test -e native
```

`tools/check_stack_usage.py` liest die `-fstack-usage`-Dateien der Firmware und bricht ab, wenn eine Funktion aus `firmware/` oder `lib/funkmelder/` mehr als 1024 Byte Stack braucht.

Die Kernlogik liegt in `lib/funkmelder` und darf kein Arduino-Header einbinden.
Hardware-Adapter gehoeren nach `firmware/node` oder `firmware/gateway`.

## Stil

Vor dem Commit `clang-format -i` auf geaenderte C/C++-Dateien anwenden
(`.clang-format`). Keine Ausnahmen in der Bibliothek, feste Puffer statt
dynamischer Allokation in der Protokoll- und Z21-Schicht.

## Pull Requests

Kurz beschreiben, welches Verhalten sich aendert und wie es getestet wurde.
Annahmen, die noch nicht auf der Anlage gemessen wurden, im Text stehen lassen.
