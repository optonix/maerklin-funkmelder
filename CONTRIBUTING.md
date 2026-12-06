# Mitwirken

Code, Bezeichner und Kommentare sind Englisch. README und `docs/` sind Deutsch.

## Bauen und testen

```bash
pio run -e node -e gateway
pio test -e native
```

Die Kernlogik liegt in `lib/funkmelder` und darf kein Arduino-Header einbinden.
Hardware-Adapter gehoeren nach `firmware/node` oder `firmware/gateway`.

## Stil

Vor dem Commit `clang-format -i` auf geaenderte C/C++-Dateien anwenden
(`.clang-format`). Keine Ausnahmen in der Bibliothek, feste Puffer statt
dynamischer Allokation in der Protokoll- und Z21-Schicht.

## Pull Requests

Kurz beschreiben, welches Verhalten sich aendert und wie es getestet wurde.
Annahmen, die noch nicht auf der Anlage gemessen wurden, im Text stehen lassen.
