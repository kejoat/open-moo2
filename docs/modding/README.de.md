# Mods für OpenMOO2 machen

[English](README.md)

Ein Mod ändert das Spiel ohne eigenes Programm: Er ist eine Datei mit **Zahlen**, **Namen**, **Musik**, **Tönen** und **Bildern**, die an die Stelle derer des Spiels treten. Mods gehören zum
Remake; Classic ist das Original und öffnet ihren Ordner nie.

| Du willst | Seite |
|---|---|
| in zehn Minuten deinen ersten Mod machen | [`getting-started.de.md`](getting-started.de.md) |
| `mod.json`, Ordner, Grenzen, Reihenfolge und Meldungen nachschlagen | [`package.md`](package.md) (englisch) |
| die Zahl oder den Schalter finden, den du ändern willst | [`rules.md`](rules.md) (englisch) |
| Musik und Töne ersetzen | [`sounds.de.md`](sounds.de.md) |
| Gebäuden, Technologien, Bauteilen und Völkern andere Namen geben | [`names.de.md`](names.de.md) |
| ein Bild ersetzen | [`pictures.de.md`](pictures.de.md) |
| einen fertigen ansehen | [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) (Zahlen und ein Name), [`examples/mods/own-tones`](../../examples/mods/own-tones/README.md) (Töne) |
| andere Preise für die Picks eines Volks ansehen | [`examples/mods/fair-picks`](../../examples/mods/fair-picks/README.md) |
| einen Mod ansehen, der Schalter der Regeln stellt | [`examples/mods/quiet-borders`](../../examples/mods/quiet-borders/README.md) |

**Eine Kampagne mit Skript** ist kein Mod, sondern etwas Eigenes: [`scripts.de.md`](scripts.de.md).

## Was heute geht

- **Zahlen der Regeln:** 395 Tabellen mit mehr als 10.000 Zahlen: Kosten und Platz von Bauteilen, Schaden, Gebäude und was sie bringen, Forschung, Wachstum,
  Wahrscheinlichkeiten von Ereignissen, die Galaxie, der Rat, die Computergegner.
- **Schalter der Regeln:** die aus dem Fenster mit den Regeln vor einem neuen Spiel, siehe unten.
- **Musik und Töne:** WAV-, FLAC- und OGG-Dateien an Stelle von 28 Musikstücken und 51 Tönen.
- **Namen** von Technologien, Gebäuden, Waffen und anderen Bauteilen, Schiffsgrößen und Völkern, in einer oder mehreren Sprachen.
- **Ein Skript** für kleine Ereignisse zwischen zwei Spielzügen, in einem Spiel mit einer Person: [`package.md`](package.md) "Script" (englisch).
- **Bilder:** ein PNG an Stelle eines stehenden Bildes, in dessen Größe und Farben. Noch nicht: Animationen und Knöpfe mit einem Bild für "gedrückt" (solche Dateien bleiben mit einem Hinweis weg).
- Für 1.0 nicht geplant: neue Völker, Technologien, Gebäude oder Schiffsgrößen neben denen des Originals.

## Schalter der Regeln

Eine Datei in `rules/` kann auch Schalter aus dem Fenster mit den Regeln stellen, neben den Zahlen oder allein: `true` ist an, `false` ist aus.

```json
{ "switches": { "opt.galaxy.no_wormholes": true, "opt.galaxy.rare_space_monsters": true } }
```

Alle Namen zeigt `openmoo2-tool mod switches`. Der Spieler hat das letzte Wort: Im Fenster steht "Mod" hinter der Zeile, und was er dort ändert, gilt. In einer Kampagne
zählen die Schalter nicht, denn dort bestimmt der Autor die Regeln. Jedes Netzwerkspiel braucht einige Korrekturen des Originals: Schaltet dein Mod eine davon aus, kann damit niemand im
Netzwerk spielen, und `mod check` warnt dich. Schreibe `"needs_game": "0.174.0"` in `mod.json`, denn ältere Versionen lehnen so eine Datei ab. Alles Weitere:
[`rules.md`](rules.md#switches) (englisch).

## Worauf sich ein Spieler verlassen kann

- Die Zahlen und Schalter eines Mods zählen **ab dem nächsten neuen Spiel**, seine Namen, Töne und Bilder sofort. Das Spiel behält die geänderten Zahlen und Schalter in seinem Spielstand. Es geht weiter, wenn der Mod gelöscht,
  geändert oder durch eine neuere Version ersetzt wird, auch auf einem anderen Computer.
- Eine Datei mit einem Fehler ändert gar nichts, und das Fenster sagt mit Datei und Zeile, was falsch ist.
- Ein Mod enthält kein Programm. Ein Skript ist ein Text, der in einem geschlossenen Raum im Spiel läuft: Es kommt an keine Dateien, kein Netzwerk und kein anderes Programm, und der Spieler wird vorher gefragt. Das Spiel liest einen Mod, ohne ihn auf die Festplatte zu entpacken.

Das Projekt bietet keine fremden Mods an und führt keine Liste. Du gibst deine Datei selbst weiter. Was du hineintust und ob du es darfst, ist deine
Sache. Dein Mod hat die Lizenz, die du wählst. Unsere Beispiele enthalten nur eigene Arbeit und haben die Lizenz des Projekts (AGPL-3.0-only): Ein
Mod, den du aus einem davon baust, behält diese Lizenz. Ein Mod, den du selbst beginnst, muss das nicht.
