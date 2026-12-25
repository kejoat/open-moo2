---
title: Installation und erster Start
description: Von OpenMOO2 gibt es noch keine Version zum Herunterladen. Was du brauchen wirst, was der aktuelle Entwicklungsstand kann und wo er die importierten Spieldaten ablegt.
sidebar:
  order: 1
---

:::note[Noch keine Version]
Von OpenMOO2 gibt es noch keine Version zum Herunterladen (Stand 2026-12-24). Pakete für Windows und Linux sind für
Version 1.0 geplant; diese Seite erklärt sie, sobald die erste Version erschienen ist. Bis dahin lässt sich OpenMOO2 nur
aus dem Quellcode bauen, und das richtet sich an Entwickler.
:::

## Was du brauchen wirst

- **Deine eigene Kopie von Master of Orion II.** OpenMOO2 enthält nichts vom Originalspiel. Es liest die Datendateien
  des Spiels (Grafik, Klang, Musik, Texte) aus deiner Installation. Welche Kopien funktionieren: [Unterstützte
  Versionen](/open-moo2/de/start/versions/).
- **Windows oder Linux.** Für diese beiden Plattformen wird OpenMOO2 gebaut und getestet.

## Was der aktuelle Stand kann

Wer OpenMOO2 aus dem Quellcode baut (Anleitung in
[`docs/building.md`](https://github.com/kejoat/open-moo2/blob/main/docs/building.md), Englisch), bekommt drei
Programme:

- **`openmoo2-tool import run`** findet deine Kopie des Spiels, erkennt ihre Version und kopiert die Datendateien, die
  OpenMOO2 braucht, in einen eigenen Datenordner. Jede Kopie wird nach dem Schreiben geprüft. Kopiert werden nur die
  Datenarchive des Spiels, nie Programme, Spielstände oder Einstellungen, und deine Installation wird nur gelesen, nie
  verändert.
- **`openmoo2`** ist das Spiel. Beim ersten Start öffnet es ein Fenster, das denselben Import ohne Kommandozeile macht.
  Mit dem Entwicklungsstand lässt sich eine ganze Partie spielen, vom neuen Spiel bis zum Ende; Tests und Korrekturen
  gehen weiter. So fängst du an: [Deine erste Partie](/open-moo2/de/start/first-game/).
- **`openmoo2-viewer`** zeigt Archive, Bilder und Schriften deiner eigenen Kopie in einem Fenster:
  [Werkzeuge](/open-moo2/de/tools/fan-tools/).

Der Projektstand auf der [Startseite](/open-moo2/de/) zeigt, wie weit die einzelnen Teile sind.

## Wohin die importierten Daten kommen

| System | Datenordner |
| --- | --- |
| Windows | `%APPDATA%\OpenMOO2\data` |
| Linux | `~/.local/share/OpenMOO2/data` (oder unter `$XDG_DATA_HOME`) |

Manchmal muss der Import zuerst etwas entpacken, zum Beispiel das Archiv eines Patches. Dann prüft er, ob auf dem Datenträger
genug Platz ist. Wenn nicht, sagt er, wie viel nötig und wie viel frei ist, und schreibt nichts.

Ein anderer Ordner lässt sich mit `--data-dir` (beim Spiel selbst `--data`) oder der Umgebungsvariable `OPENMOO2_DATA_DIR` angeben. Ein zweiter
Import überspringt jede Datei, die schon vorhanden und richtig ist, und `openmoo2-tool import verify` prüft den Ordner
gegen die Liste, die beim Import geschrieben wurde. Die vollständige Beschreibung des Import-Befehls mit allen Optionen
und Meldungen steht in [`docs/tools/import.md`](https://github.com/kejoat/open-moo2/blob/main/docs/tools/import.md)
im Repository (Englisch).
