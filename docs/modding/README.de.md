# Mods für OpenMOO2 machen

[English](README.md)

Ein Mod ändert das Spiel ohne eigenes Programm: Er ist eine Datei mit **Zahlen**, **Namen**, **Musik** und **Tönen**, die an die Stelle derer des Spiels treten. Mods gehören zum
Remake; Classic ist das Original und öffnet ihren Ordner nie.

| Du willst | Seite |
|---|---|
| in zehn Minuten deinen ersten Mod machen | [`getting-started.de.md`](getting-started.de.md) |
| `mod.json`, Ordner, Grenzen, Reihenfolge und Meldungen nachschlagen | [`package.md`](package.md) (englisch) |
| die Zahl finden, die du ändern willst | [`rules.md`](rules.md) (englisch) |
| Musik und Töne ersetzen | [`sounds.de.md`](sounds.de.md) |
| Gebäuden, Technologien und Bauteilen andere Namen geben | [`package.md`](package.md), "Names" (englisch) |
| einen fertigen ansehen | [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) (Zahlen), [`examples/mods/own-tones`](../../examples/mods/own-tones/README.md) (Töne) |
| andere Preise für die Picks eines Volks ansehen | [`examples/mods/fair-picks`](../../examples/mods/fair-picks/README.md) |

**Eine Kampagne mit Skript** ist kein Mod, sondern etwas Eigenes: [`scripts.de.md`](scripts.de.md).

## Was heute geht

- **Zahlen der Regeln:** 341 Tabellen mit fast 10.000 Zahlen: Kosten und Platz von Bauteilen, Schaden, Gebäude, Forschung, Wachstum,
  Wahrscheinlichkeiten von Ereignissen, die Galaxie, der Rat, die Computergegner.
- **Musik und Töne:** WAV-, FLAC- und OGG-Dateien an Stelle von 28 Musikstücken und 51 Tönen.
- **Namen** von Technologien, Gebäuden, Waffen und anderen Bauteilen und von Schiffsgrößen, in einer oder mehreren Sprachen. Vorerst zeigen sie die Listen und die Kolonie, die
  anderen Fenster folgen; Namen von Völkern werden gelesen und bleiben mit einem Hinweis weg.
- Noch nicht: Bilder (solche Dateien dürfen schon im Mod liegen, in einem eigenen Ordner unter `pictures/`; sie bleiben mit einem Hinweis weg) und Skripte (so ein Mod wird
  abgelehnt).
- Für 1.0 nicht geplant: neue Völker, Technologien, Gebäude oder Schiffsgrößen neben denen des Originals.

## Worauf sich ein Spieler verlassen kann

- Die Zahlen eines Mods zählen **ab dem nächsten neuen Spiel**, seine Namen und Töne sofort. Das Spiel behält die geänderten Zahlen in seinem Spielstand. Es geht weiter, wenn der Mod gelöscht,
  geändert oder durch eine neuere Version ersetzt wird, auch auf einem anderen Computer.
- Eine Datei mit einem Fehler ändert gar nichts, und das Fenster sagt mit Datei und Zeile, was falsch ist.
- Ein Mod enthält kein Programm. Das Spiel liest ihn, ohne ihn auf die Festplatte zu entpacken.

Das Projekt bietet keine fremden Mods an und führt keine Liste. Du gibst deine Datei selbst weiter. Was du hineintust und ob du es darfst, ist deine
Sache. Dein Mod hat die Lizenz, die du wählst. Unsere Beispiele enthalten nur eigene Arbeit und haben die Lizenz des Projekts (AGPL-3.0-only): Ein
Mod, den du aus einem davon baust, behält diese Lizenz. Ein Mod, den du selbst beginnst, muss das nicht.
