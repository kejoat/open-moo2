---
title: Farbenblindheit
description: Wie OpenMOO2 hilft, wenn du manche Farben nicht unterscheiden kannst, wo du die Hilfe einschaltest und was jede Auswahl ändert.
sidebar:
  order: 4
---

Das Originalspiel sagt vieles nur mit einer Farbe: wem ein Stern gehört, wessen Flotte kommt, ob eine Reise möglich ist.
Der Remake-Modus kann dasselbe mit Formen, Buchstaben und Strichen zeigen. **Classic** sieht immer aus wie das Original und
hat nichts davon.

:::note[Entwicklungsstand]
Von OpenMOO2 gibt es noch keine Version zum Herunterladen (Stand 2026-12-24). Diese Seite beschreibt den aktuellen
Entwicklungsstand.
:::

## Einschalten

- **Beim ersten Start:** auf der Seite nach dem Import die Zeile **Farbenblindheit** anklicken (oder `0` drücken), bis deine
  Art dort steht.
- **Später:** mit `F10` die Einstellungen öffnen, Seite **Barrierefreiheit**, erste Zeile. Es wirkt sofort, auch im
  laufenden Spiel.
- **In der Datei** `openmoo2.ini`, ohne `#` davor: `access_colour_sight = red_green` (oder `blue_yellow`, `none`, `normal`).

| Auswahl | Für wen | Zeichen zu den Farben | Blaue und orange Linien |
| --- | --- | --- | --- |
| Keine Hilfe | Aussehen wie im Original | aus | aus |
| Rot-Grün | Rot, Grün und Braun sehen gleich aus (die häufigste Art) | an | an |
| Blau-Gelb | Blau und Grün oder Gelb und Pink sehen gleich aus | an | aus: Grün und Rot bleiben für dich gut unterscheidbar |
| Keine Farben | du siehst nur Hell und Dunkel | an | aus: Blau und Orange sind gleich hell, hier helfen die Striche |

Es gibt zwei Arten der Rot-Grün-Blindheit. Beide brauchen dieselbe Hilfe, du musst also nicht wissen, welche du hast. Die
beiden Schalter unter der Auswahl lassen sich auch einzeln ändern; dann steht dort **Eigene Wahl**.

## Was die Zeichen zeigen

Jede Reichsfarbe hat ihre eigene Form: Rot ein Quadrat, Gelb ein Dreieck, Grün eine Raute, Weiß einen Ring, Blau ein Plus,
Braun ein Kreuz, Violett ein Dreieck auf der Spitze, Orange zwei Balken. In einer Partie mit mehr als acht Reichen haben die
übrigen ein Dreieck nach links, eines nach rechts, eine Sanduhr, den Buchstaben H und vier Punkte.

- **Neues Spiel:** An jedem Banner stehen die Form und der Name der Farbe.
- **Sternenkarte:** Die Form steht neben Sternnamen und Flotten, ein Buchstabe an jedem Stern nennt seine Klasse, und Linien
  von anderen oder zu unerreichbaren Zielen sind gestrichelt. Hast du die Gebiete der Reiche eingeschaltet, ist jedes mit der Form seines Reichs bestreut.
- **Kleine Sternenkarten** (Planeten, Kolonien, Flotten, Anführer): Ein Stern mit Besitzer ist dessen Form; Sterne ohne
  Besitzer bleiben kleine Kreuze.
- **Listen und Fenster:** Die Form kennzeichnet fremde Kolonien in der Planetenliste, Flaggen und Schiffe im Fenster eines
  Sternsystems, Porträts, Kurven und Überschriften.
- **Bericht über ein anderes Volk:** `(-)` hinter einer Technologie heißt, dass du sie nicht hast.
- **Schiffe:** Ein Kreuz kennzeichnet ein beschädigtes System; der verlorene Teil eines Schadensbalkens ist eine dünne
  Linie; ein Torpedorohr, das noch lädt, zeigt leere Quadrate.
- **Kolonisten schicken:** `!` vor dem Namen einer Kolonie, die blockiert ist oder die Seuche hat.
- **Informationsbildschirm:** Zahlen verbinden die Säulen deiner Ausgaben mit den Zeilen darunter. Enden mehrere Kurven des
  Verlaufs an derselben Stelle, stehen ihre Formen nebeneinander.
- **Kämpfe:** Formen an Schiffen, Jägern und Porträts; auf dem Radar sind die Schiffe der anderen Kreuze.

Nur das Bild ändert sich: keine Regel, kein Ergebnis und kein Spielstand.
