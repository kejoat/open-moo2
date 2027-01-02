# Bilder

[English](pictures.md)

Ein PNG mit dem richtigen Namen tritt an die Stelle eines stehenden Bildes im Spiel: eines Hintergrunds, eines Planeten, eines Porträts, eines Nebels der Karte. Nur
im Remake; Classic behält die Bilder des Originals. Animationen und Knöpfe mit einem zweiten Bild für "gedrückt" lassen sich noch nicht ersetzen: Solche Dateien bleiben mit einem Hinweis weg.

## In fünf Schritten

Du brauchst deine eigene Kopie des Spiels, die OpenMOO2 schon importiert hat, und die mitgelieferten Werkzeuge `openmoo2-viewer` und `openmoo2-tool`.

1. **Finde das Bild.** `openmoo2-viewer` zeigt jedes Archiv deiner Kopie (`BUFFER0.LBX` und so weiter) mit allen Bildern und ihren Nummern.
2. **Schreibe es als Datei** gleich in den Ordner deines Mods:

   ```
   openmoo2-tool mod picture starbg 9 --out mein-mod/pictures --colours
   ```

   Jetzt gibt es `mein-mod/pictures/starbg/9.png` und seine Farben, `9.gpl`. Ohne `--out` nennt der Befehl nur die Größe und die Zahl der Farben.
3. **Male.** Behalte die Größe und nimm nur Farben aus `9.gpl`. GIMP: *Fenster > Andockbare Dialoge > Paletten*, Rechtsklick, *Palette importieren*; am Ende macht
   *Bild > Modus > Indiziert* mit dieser Palette als eigener aus jeder anderen Farbe die nächstgelegene. Nicht bei einem Bild mit halb durchsichtigen Punkten (Schatten, Glas): Dieser Schritt würde sie voll machen. Auch Krita und Aseprite lesen die Datei.
4. **Prüfe:** `openmoo2-tool mod check mein-mod` nennt den ersten Punkt, der nicht passt, mit Ort und Farbe.
5. **Schalte ihn ein** im Fenster Mods. Das Bild wechselt, sobald du das Fenster schließt, auch in einem laufenden Spiel.

`9.gpl` darf im Ordner bleiben: `mod pack` lässt sie weg. Den Kopf `mod.json` beschreibt [`package.md`](package.md) (englisch), den ersten Mod
[`getting-started.de.md`](getting-started.de.md).

## Was eine Datei sein muss

| | |
|---|---|
| Name | `pictures/ARCHIV/NUMMER.png`, das Archiv in kleinen Buchstaben ohne `.lbx`: `pictures/starbg/9.png`. Keine Nullen vor der Nummer |
| Art | PNG ohne Interlacing, mit 8 Bit je Farbe; oder mit einer Farbliste, gleich wie groß sie ist |
| Größe | auf den Punkt genau die des ersetzten Bildes |
| Farben | nur die der Palette, mit der das Spiel dieses Bild zeigt. Steht ein Bild auf mehreren Bildschirmen mit verschiedenen Farben, dann nur die, die auf allen gleich sind, und die, die es selbst hat. Farben, die das Spiel bei offenem Bildschirm ändert (die Planeten im Sternfenster, Schüsse im Kampf), stehen nicht in der Liste |
| Klare Punkte | ganz durchsichtig oder ganz voll. Manche Bilder haben Punkte, durch die das Bild darunter scheint (Schatten, Glas). `mod picture` schreibt sie halb durchsichtig; du darfst solche Punkte verschieben und kopieren, aber keine anderen erfinden |
| Grenzen | 4 MiB für eine Datei; alle Bilder eines Mods zusammen 16 Millionen Punkte, etwa 50 ganze Bildschirme. Mehr ist ein zweiter Mod |

Ist eine Datei beschädigt, zählt nichts vom Mod, bis sie repariert ist; das Fenster Mods und `mod check` sagen, welche es ist und warum. Größen, Nummern und Farben sind die der
Kopie des Spielers. Ein Bild mit gemalten Wörtern passt also vielleicht zu einer englischen Kopie und nicht zu einer deutschen: Ein Bild, das dort eine andere Größe hat, eine deiner Farben nicht kennt oder fehlt, bleibt für sich allein weg, das Fenster nennt es, und der Rest des Mods zählt, auch in einem Netzwerkspiel. Für `mod check` ist es ein Fehler.
Bilder brauchen OpenMOO2 0.174.0, ältere Versionen lassen sie weg. Ist dein Mod ohne sie nichts, schreibe `"needs_game": "0.174.0"` in `mod.json`; dann sagt das Spiel, warum es ihn nicht verwenden kann.

## Was mit deinem Bild geschieht

- **Die Regeln sehen es nicht.** Ein Nebel, den du als kleine Wolke malst, bremst Schiffe an denselben Stellen wie vorher, denn das Spiel richtet sich nach den Daten des Spielers.
- **Es steht in keinem Spielstand und keiner Aufzeichnung.** Ist der Mod aus oder gelöscht, ist das Bild des Spiels wieder da.
- **Von zwei Mods mit demselben Bild** gewinnt der untere im Fenster Mods, wie bei Tönen.
- **Offene Fenster:** Karte, Hauptmenü und Menüs zeigen das neue Bild sofort, jedes andere Fenster beim nächsten Öffnen.
- **Der Rahmen der Karte** (`buffer0`, Nummer 0): Für breite Fenster wird er mit Stücken deines Bildes verbreitert, lass also die Fugen zwischen den Knöpfen, wo sie sind. Solange die Leiste mit den sechs
  Knöpfen graues Metall bleibt (die Nummern 0 bis 31 aus `0.gpl`), schreibt OpenMOO2 seine eigenen Wörter darauf und fügt in breiten Fenstern seine zwei Knöpfe hinzu. Eine Leiste in einer anderen Farbe
  erscheint genau so, wie du sie gemalt hast: Male dann auch die Wörter; die zwei Knöpfe fehlen dort. Gedrückte Knöpfe behalten die grauen Bilder des Spiels, denn sie haben je zwei Bilder.
- **Der Rollbalken der Planetenliste** (`plntsum`, Nummer 13): Das Remake hat dort einen eigenen. Sobald ein Mod dieses Bild mitbringt, wird der Balken des Originals mit ihm gezeigt, samt den
  Pfeilen des Originals. Ein neuer Hintergrund (Nummer 0) behält den Balken des Remakes.
- **Die Kolonienliste** (`colsum`, Nummer 0): Die Schiene ihres Rollbalkens gehört zu diesem Hintergrund. Das Remake räumt den Balken des Originals auf; mit deinem Hintergrund steht er so da, wie du ihn gemalt hast.
- **Das Hauptmenü** (`mainmenu`): Was du dort siehst, ist das Ende seiner Animation, die den ganzen Bildschirm und das stehende Gemälde darunter (Nummer 1) bedeckt. Ein neues Gemälde dafür muss warten, bis sich Animationen ersetzen lassen.

Was `mod picture` schreibt, ist ein Bild des Spiels. Gib es nicht so weiter, wie es ist: Ein Mod braucht nur die Dateien, die du gemalt hast.
