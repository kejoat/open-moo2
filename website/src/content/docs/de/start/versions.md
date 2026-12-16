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
| CD 1.30 oder 1.1 aus der Box, Installation 1.2 | `cd-1.30`, `cd-1.1`, `installed-1.2-en` | wird mit einer Warnung importiert: einige Datendateien weichen von 1.31 ab |

CD-Abbilder lassen sich direkt angeben: ISO, BIN/CUE, IMG/CCD und MDF/MDS. Eine Kopie, die zu keiner dieser Versionen
gut genug passt, wird nur importiert, wenn du es mit `--allow-unknown` ausdrücklich verlangst.

## Fakten zu den Versionen von GOG und Steam

Geprüft durch einen Vergleich der Dateien beider Versionen (2026-12-13):

- **Beide enthalten dieselben Spieldateien**, Bit für Bit. Sie unterscheiden sich nur im DOSBox-Paket um das Spiel
  herum (DOSBox-Version, Klangeinstellungen, Ort der Spielstände).
- **Die Versionswahl „1.31“ bei GOG hat dieselben Spieldateien wie die Wahl „1.40b“.** Nur das DOSBox-Paket ist
  anders. Für den Import macht die Wahl daher keinen Unterschied, nur die Sprache.
- Die englischen Versionen starten ein Community-Update des DOS-Programms (1.40b23), die deutschen das offizielle
  deutsche Programm 1.31. OpenMOO2 nutzt nie die Programmdatei des Spiels, nur seine Datendateien; das Spiel, das
  OpenMOO2 spielt, ändert sich dadurch also nicht.

## Wie deine Kopie gefunden wird

Ohne angegebenen Ordner sucht der Import die GOG-Version (Windows: der Registry-Eintrag von GOG; Linux: die üblichen
Orte von Heroic, Lutris und Wine) und die Steam-Version (Steams Liste der Bibliotheken unter Windows und Linux). Jede
andere Kopie (ein Ordner, ein CD-Abbild) wird mit `--source` angegeben. Mehrere Quellen sind möglich; die erste ist die
Hauptquelle.

## Englische Texte von 1.31

Die CDs 1.31 aus der Box enthalten noch die englischen Texte von Version 1.30. Ist deine Hauptquelle eine solche CD,
gib eine englische Installation 1.31 (zum Beispiel die englische Version von GOG oder Steam) als zweite `--source`
an: Der Import nimmt dann die sechs englischen Textdateien von dort, jede gegen den Hash der offiziellen Datei von
1.31 geprüft. Das offizielle englische Patch-Archiv 1.31 wird ebenfalls als Quelle angenommen, enthält aber nur zwei
der sechs Dateien. Ohne englische Quelle 1.31 behält der Import die Texte von 1.30 und weist einmal darauf hin.
