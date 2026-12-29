# Notfall: Gateway tauschen

Die Melder sitzen im Gleis und hängen an der Gleisspannung. Das Knotenportal
(GPIO0 beim Start) ist dann nicht erreichbar. Diese Seite beschreibt den Tausch
des Gateways mit und ohne Sicherung.

## Vorbereitung

1. Alle Melder auf Firmware **v0.3.0 oder neuer** bringen, solange das alte
   Gateway noch läuft (Tab Firmware). Knoten v0.2.x verstehen den
   Schlüsselwechsel und den Notfallmodus nicht.
2. Unter Einstellungen die Sicherung herunterladen. Die Datei enthält den
   Installationsschlüssel und ist **vertraulich**.
3. Den Wert `adopt_off_ms` (Standard 2000) nur ändern, wenn die Messung unten
   etwas anderes ergibt.

## Messung: Ausschaltzeit und Kondensator

Der ESP8266 verliert beim Stromausfall den RAM. Die Firmware kann die Dauer
der Pause deshalb **nicht** selbst messen. Jeder Neustart zählt als „Aus“.

Miss am ersten eingebauten Melder:

1. Gleisstrom an der ECoS auf **Stopp**.
2. Mit einem Multimeter oder der LED beobachten, wie lange die Platine noch
   versorgt bleibt (Kondensator). Das ist die Hold-up-Zeit.
3. Die Pause zwischen zwei Stopps muss **länger** sein als diese Hold-up-Zeit,
   sonst bleibt der Melder durchgehend an und der Zähler steigt nicht.
4. Standard sind **2 s**. Liegt die Hold-up-Zeit darüber, in `node.cfg`
   `adopt_off_ms` anheben (nur relevant als Vorgabe für die Bedienung; die
   Firmware prüft die Pause nicht).

Kurze Kurzschlüsse und schnelles Stopp/Go unter etwa 1 s Einschaltzeit
erhöhen den Zähler nicht. Bleibt ein Melder länger als 4 s an, wird der
Zähler gelöscht.

## Fünfmal Stopp/Go an der ECoS

Jeder Zyklus:

1. **Stopp**, mindestens die gemessene Ausschaltzeit (Standard 2 s).
2. **Go**, die Melder laufen **1 bis 4 Sekunden**.
3. Wieder Stopp.

Nach dem **fünften** Einschalten die Anlage **anlassen**. Der Melder startet
dann für 10 Minuten den Notfallmodus (seriell: `Notfallmodus aktiv`, Flag in
Belegung/Heartbeat).

Im Normalbetrieb ändert ein versehentlicher Auslöser nichts, solange das alte
Gateway noch sendet. Dann erscheint `Notfallmodus ausgelöst, altes Gateway aktiv – keine Änderung`.

## Mit Sicherung

1. Neues Gateway flashen (v0.3.0) und ins Netz bringen.
2. Sicherung einspielen und die Übernahme des Schlüssels bestätigen.
   Namen und R-BUS-Adressen liegen wieder auf dem Gateway.
3. Altes Gateway vom Netz und von der Versorgung nehmen.
4. Melder brauchen den Notfallmodus nur, wenn sie das neue Gateway nicht
   über die gespeicherte Installationskennung finden. Bei gleichem Schlüssel
   reicht oft ein Neustart der Melder: die Kennung bleibt gleich, die
   Gateway-MAC darf wechseln.
5. Findet ein Melder das neue Gateway nicht: fünfmal Stopp/Go wie oben.
   Dann auf dem neuen Gateway **Notfall-Übernahme starten** (Lernen oder
   Einstellungen, 10 Minuten). Nur in diesem Fenster nimmt das Gateway
   Adopt-Anfragen an und setzt Name und Adresse anhand der MAC aus der
   Sicherung. Das normale Lernfenster nach dem Start bindet nur fabrikneue
   Melder und übernimmt keine bereits gebundenen Knoten.

## Ohne Sicherung

1. Neues Gateway flashen. Beim ersten Start erzeugt es einen eigenen Schlüssel.
2. Altes Gateway abschalten, sonst bleibt der Notfallmodus wirkungslos.
3. **Notfall-Übernahme starten** auf dem neuen Gateway.
4. Fünfmal Stopp/Go, danach die Anlage anlassen.
5. Die Melder übernehmen den neuen Schlüssel. Namen und R-BUS-Adressen sind
   weg und müssen neu vergeben werden.

## Bedrohungsmodell der Übernahme

Die Adopt-Antwort (KeyOffer) ist nur mit den MAC-Adressen verschleiert, nicht
mit einem vorher gemeinsamen Geheimnis. Das ist Absicht: der Melder kennt den
neuen Schlüssel noch nicht. Voraussetzungen für einen Missbrauch:

- physischer Zugang zur Gleisspannung (fünf Zyklen),
- das alte Gateway sendet seit mindestens 30 s nicht mehr,
- ein anderes Gateway hat **Notfall-Übernahme** ausdrücklich gestartet.

Im Fahrbetrieb mit laufendem alten Gateway ändert der Notfallmodus nichts.

## Flash-Verschleiß

Der Zähler liegt in einem eigenen EEPROM-/Flash-Sektor mit Magic und CRC,
nicht in LittleFS und nicht in `node.cfg`. Er wird in `setup()` vor dem
Dateisystem gelesen.

- Höchstens zwei Schreibvorgänge je Start: einmal wenn der Zähler steigt
  (Ein 1–4 s), einmal wenn er nach mehr als 4 s wieder auf 0 geht.
- Unveränderte Werte werden nicht erneut geschrieben.
- Brownouts unter 1 s schreiben nicht.
- Der Notfallmodus selbst liegt nur im RAM, endet nach 10 Minuten oder beim
  nächsten Neustart und kann jederzeit erneut ausgelöst werden.

## Schlüsselwechsel im laufenden Betrieb

Unter Einstellungen: **Eigenen Schlüssel erzeugen und an alle Melder verteilen**.
Das geht erst, wenn jeder zugeordnete Melder v0.3.0 meldet. Der Wechsel ist
zweiphasig (vormerken, bestätigen). Das Gateway sendet weiter die alte Installationskennung, bis Sie
**Wechsel abschließen** wählen. Fehlende Melder holen Sie danach per
Notfallmodus zurück. **Wechsel abbrechen** behält den alten Schlüssel;
bereits umgestellte Melder bekommen einen Rücksetzbefehl. Solange der Abbruch
läuft, sendet das Gateway beide Installationskennungen, damit Melder mit altem
oder neuem Schlüssel erreichbar bleiben. Fehlt ein bereits umgestellter Melder,
bleibt der Abbruch offen, bis er den alten Schlüssel wieder meldet. Ein
vorgemerkter Schlüssel ohne Bestätigung verfällt nach 10 Minuten; der alte
Schlüssel bleibt gültig.
