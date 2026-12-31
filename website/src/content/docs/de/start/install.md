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
- **Windows oder Linux.** Für diese beiden Plattformen wird OpenMOO2 gebaut und getestet. Unter Linux brauchst du Ubuntu 24.04,
  Debian 13, Fedora 39 oder ein neueres System: Auf älteren startet das Paket nicht (es braucht glibc 2.38). Auf einem Linux-Desktop mit GNOME
  kommt die Titelleiste des Fensters aus der Bibliothek libdecor deines Systems. Fehlt sie, hat das Fenster keine Titelleiste;
  spiel dann im Vollbild (F11) oder installiere sie (Debian, Ubuntu: `libdecor-0-0` und `libdecor-0-plugin-1-gtk`).

## Was der aktuelle Stand kann

Wer OpenMOO2 aus dem Quellcode baut (Anleitung in
[`docs/building.md`](https://github.com/kejoat/open-moo2/blob/main/docs/building.md), Englisch), bekommt drei
Programme:

- **`openmoo2-tool import run`** findet deine Kopie des Spiels, erkennt ihre Version und kopiert die Datendateien, die
  OpenMOO2 braucht, in einen eigenen Datenordner. Jede Kopie wird nach dem Schreiben geprüft. Kopiert werden nur die
  Datenarchive des Spiels, nie Programme, Spielstände oder Einstellungen, und deine Installation wird nur gelesen, nie
  verändert.
- **`openmoo2`** ist das Spiel. Beim ersten Start öffnet es ein Fenster, das denselben Import ohne Kommandozeile macht.
  Drückst du während der Suche **Esc**, steht in der leeren Liste, dass die Suche gestoppt wurde. Du kannst weiterhin einen Ordner oder eine Disc hinzufügen.
  Mit dem Entwicklungsstand lässt sich eine ganze Partie spielen, vom neuen Spiel bis zum Ende; Tests und Korrekturen
  gehen weiter. So fängst du an: [Deine erste Partie](/open-moo2/de/start/first-game/).
- **`openmoo2-viewer`** zeigt Archive, Bilder und Schriften deiner eigenen Kopie in einem Fenster:
  [Werkzeuge](/open-moo2/de/tools/fan-tools/).

Der Projektstand auf der [Startseite](/open-moo2/de/) zeigt, wie weit die einzelnen Teile sind.

## Wenn deiner Kopie eine Datei fehlt

- **Eine Datei, ohne die das Spiel nicht läuft** (schon beim Start oder in jedem Spiel): Die Kopie wird nicht importiert,
  und das Programm nennt die fehlenden Dateien. Es hilft, eine zweite Kopie, die sie hat, als weitere Quelle dazuzunehmen.
- **Eine Datei, die nur manche Spiele oder erst später brauchen:** Die Kopie wird importiert und das Spiel startet. Bei
  jedem Start nennt dir ein Hinweis die Dateien und was nicht gehen wird. Eine fehlende Datei hält deine Spielzüge nicht mehr an
  einer Frage an; das Fenster sagt, was hilft.

## Wohin die importierten Daten kommen

| System | Datenordner |
| --- | --- |
| Windows | `%APPDATA%\OpenMOO2\data` |
| Linux | `~/.local/share/OpenMOO2/data` (oder unter `$XDG_DATA_HOME`) |

Manchmal muss der Import zuerst etwas entpacken, zum Beispiel das Archiv eines Patches. Dann prüft er, ob auf dem Datenträger
genug Platz ist. Wenn nicht, sagt er, wie viel nötig und wie viel frei ist, und schreibt nichts.

Ein anderer Ordner lässt sich mit `--data-dir` (beim Spiel selbst `--data`) oder der Umgebungsvariable `OPENMOO2_DATA_DIR` angeben; schreib den ganzen Pfad.
Ist dieser Ordner leer, verschwunden oder nicht zu öffnen, nennt ihn das Spiel und sagt das. Ein zweiter
Import überspringt jede Datei, die schon vorhanden und richtig ist, und `openmoo2-tool import verify` prüft den Ordner
gegen die Liste, die beim Import geschrieben wurde. Die vollständige Beschreibung des Import-Befehls mit allen Optionen
und Meldungen steht in [`docs/tools/import.md`](https://github.com/kejoat/open-moo2/blob/main/docs/tools/import.md)
im Repository (Englisch).

Wenn du einen Import ersetzt, prüft OpenMOO2 alle installierten Archive erneut, bevor es die neue Kopie übernimmt.
Schlägt die Prüfung fehl, stellt es die früheren Dateien wieder her. Schon eine zusätzliche Sprachdatei, die ein anderes Programm offen hält, kann das verzögern.
Schließe dieses Programm und starte OpenMOO2 erneut, damit es die Wiederherstellung abschließen kann.

## Auf eine neuere Version umsteigen

Leg die neuere Version in **denselben Ordner** wie die alte, dann bleibt alles, was dir gehört: OpenMOO2 bringt keine
Einstellungen und keine Spielstände mit, also kann es deine nicht ersetzen.

Kommt sie in einen **neuen Ordner**, nimm mit, was neben dem alten Programm liegt, am besten vor dem ersten Start:

| Du benutzt | Nimm mit | Wenn du es vergisst |
| --- | --- | --- |
| das Programm wie üblich | die Datei `openmoo2.ini` | Einstellungen, eigene Tasten und eigene Bauvorlagen fangen von vorn an. Nennt die Datei einen eigenen Ordner für Spielstände (`save_dir`) oder für das importierte Spiel (`data_dir`), findet das Programm auch die nicht. Steht dort nur ein Name ohne ganzen Pfad, liegt der Ordner meistens neben dem alten Programm: Nimm ihn auch mit |
| den portablen Modus (neben dem Programm, unter Linux neben dem AppImage, liegt eine Datei `portable.txt`) | `portable.txt` und den Ordner `userdata` | das Programm sucht in den üblichen Ordnern: Spielstände, Einstellungen und das importierte Spiel scheinen weg zu sein |

**Es ist nichts verloren,** wenn du schon gestartet hast: Deine Dateien liegen noch dort, wo sie waren. Beende das Spiel, kopiere
sie im neuen Ordner über die neuen und starte wieder. Spielstände im [üblichen Ordner](/open-moo2/de/play/saving/#wo-die-dateien-liegen)
und das importierte Spiel findet jede Version. Dasselbe gilt für die Einstellungen, wenn sie in deinem Benutzerordner liegen, wie
beim AppImage für Linux oder bei einer Installation für alle Benutzer.
