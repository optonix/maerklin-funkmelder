# Rocrail

Die ECoS bleibt die Zentrale für Fahren und Schalten. Für die Belegtmelder eine
**weitere** Zentrale vom Typ Z21 anlegen, Host = Gateway-IP, Port **21105**.

- Sensoren an diese Z21-Zentrale hängen, nicht an die ECoS.
- R-BUS-Adresse: Modul 1…20, Kontakt 1…8, Bit 0 = Kontakt 1.
  Viele Rocrail-Stände bilden daraus die flache Sensoradresse
  `(Modul - 1) * 8 + Kontakt` (1…160). Das ist dieselbe Nummer wie die
  Basisadresse auf der Funkmelder-Statusseite.
- Die Option „LocoNet detectors“ aus bleibt. Sie ist für RailCom-Meldungen
  gedacht, und dieses Gateway sendet kein `LAN_LOCONET_DETECTOR`.
- „Program FB“ / `LAN_RMBUS_PROGRAMMODULE` hat hier keine Wirkung. Adressen
  vergibt die Webseite des Gateways.
- Loks bleiben auf der ECoS-Zentrale. Das Gateway lehnt Fahrbefehle ab.

Welche Felder Rocrail in der eigenen Version genau „Adresse“ und „Pin“ nennt,
bitte an einem Kontakt gegen die Statusseite prüfen. Die Bitbelegung selbst ist
die aus der Z21-Spezifikation und durch einen Unit-Test festgehalten.

Mehr als 160 Eingänge: weiteres Gateway, weitere Z21-Zentrale, eigener
ESP-NOW-Kanal nur dann, wenn die Funkreichweiten sich überlappen und stören.
Sonst dürfen mehrere Gateways denselben Kanal nutzen, weil jedes nur die Knoten
auswertet, deren Frames es empfängt; die Zuordnung ist lokal. Knoten senden an
eine bestimmte Gateway-MAC, nicht an alle.
