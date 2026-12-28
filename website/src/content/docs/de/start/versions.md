---
title: Unterstützte Versionen
description: Welche Kopien von Master of Orion II der OpenMOO2-Import erkennt, von den CDs aus der Box bis zu den Versionen von GOG und Steam, und was man zu jeder wissen sollte.
sidebar:
  order: 2
---

OpenMOO2 braucht deine eigene Kopie des Spiels. Der Import erkennt die Version deiner Kopie, indem er jede Datendatei
mit einer Tabelle bekannter Dateien vergleicht (über ihren SHA-256-Hash). Es spielt also keine Rolle, wo die Dateien
liegen oder welcher Shop sie installiert hat. Der Classic-Modus von OpenMOO2 wird so gebaut, dass er sich wie die
letzte offizielle Version 1.31 spielt. Seine Regeln kommen aus OpenMOO2s eigenen Regeltabellen, nie aus der
Programmdatei des Spiels, damit das Spiel nicht davon abhängt, welche unterstützte Kopie du hast.

## Erkannte Kopien

| Deine Kopie | Erkannt als | Gut zu wissen |
| --- | --- | --- |
| Version von GOG oder Steam, Englisch | `digital-1.40b-en` | die Daten von 1.31 mit sieben überarbeiteten Datendateien |
| Version von GOG oder Steam, Deutsch | `digital-1.31-de` | die offizielle deutsche 1.31 |
| CD 1.31 aus der Box (in einen Ordner kopiert oder als Abbild) | `cd-1.31` | alle Textsprachen; die englischen Texte auf dieser CD sind noch die von 1.30 (siehe unten) |
| Englische Installation 1.31, auch mit dem Community-Patch 1.50 | `installed-1.31-en` | der Patch 1.50 bringt eigene Dateien mit und ändert keine Original-Datendatei, daher liest der Import die Originaldaten |
| CD 1.30 oder 1.1 aus der Box, Installation 1.2 | `cd-1.30`, `cd-1.1`, `installed-1.2-en` | älter als 1.31: Mit dem offiziellen Patch 1.31 wird daraus 1.31 (siehe unten). 1.30 geht auch ohne; 1.1 und 1.2 brauchen ihn |

CD-Abbilder lassen sich direkt angeben: ISO, BIN/CUE, IMG/CCD und MDF/MDS. Eine Kopie, die zu keiner dieser Versionen
gut genug passt, wird nur importiert, wenn du es mit `--allow-unknown` ausdrücklich verlangst.

## Sprachen der Texte

Eine Box-CD und die deutschen Versionen von GOG und Steam haben die Texte auf Englisch, Deutsch, Französisch, Spanisch
und Italienisch. OpenMOO2 startet in der Sprache, in der das Original deiner Kopie startet: die französische Box auf
Französisch, die deutschen Kopien auf Deutsch.

- **So änderst du sie:** Die letzte Seite des Imports hat einen Knopf „Texte des Spiels“ (Taste T). Später: Einstellungen (F10),
  Seite „Anzeige“, Zeile „Texte des Spiels“. Das gilt ab dem nächsten Start. In Classic öffnest du den Import noch
  einmal mit `--import-screen` oder schreibst `data_language = fr` (oder `en`, `de`, `es`, `it`) in die Konfigurationsdatei.
- **Deine Spielstände bleiben gut.** Namen, die darin stehen, behalten ihre Sprache. Aufgezeichnete Spielzüge kannst du nur
  in der Sprache ansehen, in der sie gespielt wurden.
- **Nur eine Sprache auf deiner Kopie:** Dann gibt es nichts zu wählen, so bei den englischen Versionen von GOG und Steam.
- **Polnisch:** Das Original gab es nie auf Polnisch. Wähle Englisch oder eine andere Sprache deiner Kopie.
- Die Fenster, die OpenMOO2 hinzufügt, sprechen Deutsch bei deutschen Texten und sonst Englisch. Die Zeile „Sprache“ auf
  derselben Seite ändert das.

## Ältere Kopien und der offizielle Patch 1.31

OpenMOO2 ist für Version 1.31 gemacht, die letzte offizielle. Ist deine Kopie älter, gib dem Import zwei Dinge: deine
Kopie (die CD im Laufwerk, ein CD-Abbild oder einen Ordner) und den offiziellen Patch 1.31 (sein Archiv oder den
entpackten Ordner). Der Import setzt die Dateien des Patches an die Stelle der älteren, und dein Spiel ist Version 1.31.
Du musst nichts installieren, und deine Kopie selbst wird nie verändert.

- **Der Importbildschirm fragt von selbst nach dem Patch**, wenn er eine ältere Kopie findet (Knopf „Patch 1.31...“).
  Auf der Kommandozeile nennst du beide mit `--source`, in beliebiger Reihenfolge.
- **Den Patch gibt es auf Englisch und auf Deutsch.** Der englische passt zu jeder älteren Kopie. Der deutsche ist für
  eine Kopie mit deutschen Texten; die CD 1.30 aus der Box kann beide nehmen. Französische, italienische und spanische
  Texte bleiben, wie sie auf deiner Kopie sind, denn der offizielle Patch enthält sie nicht.
- **Die Versionen 1.1 und 1.2 brauchen den Patch.** Ihnen fehlen Dateien, die erst später kamen, daher lässt sich aus ihnen kein Spiel beginnen oder laden.
  Der Import nimmt sie und sagt es dir; das Programm sagt es bei jedem Start wieder, bis du den Patch hinzufügst. Nimm den
  englischen Patch: Diese Versionen haben nur englische Texte. Bis dahin gibt es kein Hauptmenü und keine Einstellungen;
  starte das Programm mit `--import-screen`. Hast du ein installiertes Spiel 1.1 oder 1.2 als Datenordner angegeben, nenne
  einen leeren Ordner und importiere Spiel und Patch dorthin.
- **Version 1.30 ohne den Patch** wird importiert, wie sie ist. Du kannst den Patch später nachholen: Öffne in den
  Einstellungen (F10) auf der Seite „Anzeige“ die Zeile „Andere Kopie des Spiels...“. Die CD wird dafür nicht mehr gebraucht.
- **Nur der unveränderte Patch wird benutzt.** Der Import prüft jede seiner Dateien. Fehlt etwas, weicht etwas ab oder
  passt der Patch nicht zu deiner Kopie, sagt er es und lässt den Patch weg.

OpenMOO2 enthält den Patch nicht, und dieses Projekt bietet ihn nicht an: Seine Dateien gehören dem Hersteller des Spiels.

## Fakten zu den Versionen von GOG und Steam

Geprüft durch einen Vergleich der Dateien beider Versionen (2026-12-13):

- **Beide enthalten dieselben Spieldateien**, Bit für Bit. Sie unterscheiden sich nur im DOSBox-Paket um das Spiel
  herum (DOSBox-Version, Klangeinstellungen, Ort der Spielstände).
- **Die Versionswahl „1.31“ bei GOG hat dieselben Spieldateien wie die Wahl „1.40b“.** Nur das DOSBox-Paket ist
  anders. Für den Import macht die Wahl daher keinen Unterschied, nur die Sprache.
- Die englischen Versionen starten ein Community-Update des DOS-Programms (1.40b23), die deutschen das offizielle
  deutsche Programm 1.31. OpenMOO2 spielt nur mit den Datendateien; das Spiel ändert sich dadurch also nicht. Aus der
  Programmdatei liest es eine einzige Zahl: die Sprache, in der das Original startet.

## Wie deine Kopie gefunden wird

Ohne angegebenen Ordner sucht der Import die GOG-Version (Windows: der Registry-Eintrag von GOG; Linux: die üblichen
Orte von Heroic, Lutris und Wine) und die Steam-Version (Steams Liste der Bibliotheken unter Windows und Linux). Jede
andere Kopie (ein Ordner, ein CD-Abbild) wird mit `--source` angegeben. Mehrere Quellen sind möglich; das erste
Spiel darunter ist die Hauptquelle.

## Englische Texte von 1.31

Die CDs 1.31 aus der Box enthalten noch die englischen Texte von Version 1.30, die deutsche Version von GOG und Steam ebenso.
Ist deine Hauptquelle eine solche Kopie, gib eine englische Installation 1.31 (zum Beispiel die englische Version von GOG oder Steam) als zweite `--source`
an: Der Import nimmt dann die sechs englischen Textdateien von dort, jede gegen den Hash der offiziellen Datei von
1.31 geprüft. Das offizielle englische Patch-Archiv 1.31 wird ebenfalls als Quelle angenommen, enthält aber nur zwei
der sechs Dateien. Ohne englische Quelle 1.31 behält der Import die Texte von 1.30 und weist einmal darauf hin.
