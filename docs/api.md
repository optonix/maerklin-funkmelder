# HTTP-Schnittstelle des Gateways

Die Bedienung steht im [Handbuch](handbuch.md#3-bedienung). Die Oberfläche und
diese Schnittstelle laufen auf Port 80. Live-Daten kommen zusätzlich als
WebSocket auf Port 81 (derselbe JSON-Körper wie `GET /api/snapshot`). Lesen ist
im eigenen Netz offen. Schreiben verlangt das Admin-Kennwort.

`POST /api/login` mit `password` liefert `{"token":"..."}`. Jeder weitere
Schreibaufruf schickt den Token im Kopf `X-Token`. Ohne Kennwort (erste
Inbetriebnahme) setzt `POST /api/password` eines und gibt direkt einen Token zurück.
Danach braucht auch das Ändern des Kennworts einen gültigen Token.

| Aufruf | Wirkung |
| --- | --- |
| `GET /` | Oberfläche, gzip |
| `GET /api/snapshot` | Knoten, Kandidaten, Lerncountdown, Z21, IP |
| `GET /api/nodes` | Knotenliste. Je Melder unter anderem `mask`, `raw`, `raw_valid`, `occupy_n`, `release_n`, `seen`, `learned`, `learned_age_ms` |
| `GET /api/feedback` | 20 Modulbytes |
| `GET /api/export` | Sicherung Version 2 inkl. Schlüssel, nur mit Token |
| `GET /api/secret` | Installationsschlüssel, nur mit Token |
| `GET /api/key` | Standardschlüssel, Bereitschaft und Stand des Wechsels je Melder |
| `POST /api/key/rollover` | Eigenen Schlüssel erzeugen und verteilen; optional `secret` |
| `POST /api/key/complete` | Wechsel abschließen; fehlende Melder später per Notfallmodus |
| `POST /api/key/abort` | Wechsel abbrechen; bereits umgestellte Melder bekommen den Rücksetzbefehl |
| `POST /api/adopt-window` | `on=1` startet Notfall-Übernahme für 10 Minuten, `on=0` stoppt |
| `POST /api/nodes` | `mac`, `base`, `channels`, `name` oder `forget=1` |
| `POST /api/meta` | `mac`, `name`, `note` (Ort/Gleis) |
| `POST /api/check` | `mac`, `base`, `channels` → `{"ok":true}` oder Konflikt |
| `POST /api/channels` | signierte Kanalzahl 1…4, Antwort 409 wenn der Block nicht passt |
| `POST /api/config` | signierter Befehl „Konfigurationsmodus“, schon in der vorherigen Fassung enthalten |
| `POST /api/adopt` | Kandidat aus dem Lernmodus auf die nächste freie Adresse legen |
| `POST /api/learn` | `on=1` oder `on=0` |
| `POST /api/import` | JSON-Körper der Sicherung. Version 2 mit Schlüssel braucht `restore_secret=1`. Bei Überlappung 409 |
| `POST /api/wifi` | `ssid`, `psk` (nur WLAN-Gateway) |
| `POST /api/secret` | wie `/api/key/rollover` |
| `POST /api/password` | Admin-Kennwort setzen oder ändern |
| `POST /api/reboot` | Neustart |
| `POST /api/ota` | Gateway-`.bin` als Datei `firmware`, Fortschritt im Browser |
| `GET /api/firmware` | Gateway-Version, Zielversion, Knotenstatus der Flotte |
| `POST /api/firmware/node` | Knoten-`.bin` nach LittleFS, Query `version` |
| `POST /api/firmware/update` | `mac` oder `all=1`, reiht nacheinander ein |
| `GET /firmware/node.bin` | Abbild für den Melder während eines Updates |

Die Sicherung hat die Form

```json
{"version":2,"secret":"…","nodes":[{"mac":"aa:bb:cc:dd:ee:01","name":"Ost","note":"Gleis 3","base":1,"channels":1}]}
```

Version 1 ohne `secret` bleibt gültig. Die Datei ist vertraulich.

`tools/node_admin.py` übergibt `--password` und holt den Token selbst.

Ein Melder schickt einen kurzen Info-Rahmen (Typ 8, dieselbe Länge wie die
übrigen Rahmen), wenn die Firmware noch nicht gemeldet ist, der Kanal
gespeichert wird, oder das Gateway im Ack das Bit **Info wanted** setzt.
Melder ab v0.3.1 tun das höchstens alle 30 s. Darin stehen bis zu 10 Zeichen
der Firmware. Ältere Gateways ignorieren den Typ. Ein Info-Rahmen mit
Sequenz 0 kündigt einen Neustart an und zählt nicht als Lücke.

Ab v0.4.1 folgt auf Occupancy und Heartbeat ein Statusrahmen (Typ 12, 24 Byte).
Darin stehen der ungefilterte Pin-Pegel und die Zähler für Belegen und
Freiwerden. Der Rahmen wiederholt die Sequenz der gerade gesendeten Meldung
und ändert die Belegung nicht. Ein Gateway vor v0.4.1 verwirft Typ 12.
