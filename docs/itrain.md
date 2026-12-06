# iTrain

Die ECoS bleibt Interface 1 und damit die Zentrale für Loks und Zubehör.
Das Gateway kommt als **zweites** Interface hinzu.

1. Schnittstelle „Roco Z21“ (auch die weiße z21 nutzt denselben Dialog).
2. IP-Adresse des Gateways, Port **21105**.
3. Keine Loks und keine Magnetartikel an dieses Interface binden. Fahrbefehle
   beantwortet das Gateway mit „unbekanntes Kommando“.
4. Rückmelder als Module vom Typ Roco 10787 anlegen.
   Moduladresse 1…20, je 8 Kontakte. Kontakt 1 ist Bit 0.
   Die lineare Adresse auf der Funkmelder-Statusseite ist
   `(Modul - 1) * 8 + Kontakt`.
5. iTrain liest die Module per `LAN_RMBUS_GETDATA` und setzt das Broadcast-Flag
   `0x00000002`. Beides beantwortet das Gateway.
6. Mehr als 160 Kontakte brauchen ein zweites Gateway mit eigener IP und einem
   weiteren Z21-Interface.

Der Systemstatus, den iTrain im Kanalintervall abfragt, ist ein Platzhalter
(Strom 0, Capabilities nur Detektor). Das ist nicht der Zustand der ECoS.
Die Track-Power-Anzeige dieses Interfaces ist lokal am Emulator und schaltet
das Gleis nicht.

Die konkrete Bezeichnung der Modulmaske kann sich zwischen iTrain-Versionen
unterscheiden. Maßgeblich ist: Moduladresse und Kontaktnummer wie bei einem
10787, nicht eine LocoNet-Melderadresse.
