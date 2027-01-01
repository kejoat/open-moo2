# Namen in einem Mod

[English](names.md)

Ein Mod kann Technologien, Gebäuden, Bauteilen und Größen von Schiffen und Völkern einen eigenen Namen geben. Namen zählen, sobald das Fenster Mods geschlossen ist, auch in
einem laufenden Spiel. Sie werden nur gezeigt: Keine Regel ändert sich, und sie stehen in keinem Spielstand und keiner Aufzeichnung.

## Die Datei

`names/de.json`, eine Datei für jede Sprache in `languages` der `mod.json`. Jede Zeile hat eine Art, eine Zahl und den Namen:

```json
{
  "building:7": "Unsere Werft",
  "technology:22": "Unsere Werft",
  "weapon:3": "Strahl",
  "weapons:3": "Strahlen",
  "race:5": "Unser Volk"
}
```

| Art | Zahlen | Buchstaben höchstens |
|---|---|---|
| `technology`, eine Technologie | 0 bis 211 | 35 |
| `building`, ein Gebäude | 1 bis 48 | 32 |
| `weapon`, eine Waffe, und `weapons` für mehrere davon | 1 bis 39 | 28, 31 |
| `special`, ein Spezialsystem eines Schiffs | 1 bis 38 | 34 |
| `armour`, eine Panzerung | 1 bis 6 | 23 |
| `shield`, ein Schild | 0 bis 5 | 25 |
| `computer`, ein Computer | 0 bis 5 | 27 |
| `drive`, ein Antrieb | 0 bis 6 | 23 |
| `hull`, eine Schiffsgröße, und `hulls` für mehrere Schiffe davon | 0 bis 5 | 15, 17 |
| `race`, ein Volk | 0 bis 12 | 11 |

**Welche Zahl wozu gehört:** `openmoo2-tool campaign numbers building` zeigt alle Gebäude mit den Namen deiner eigenen Kopie des Spiels; mit den anderen Arten geht es genauso. Die
Namen bleiben auf deinem Bildschirm, ein Mod braucht nur die Zahl. `openmoo2-tool mod check` nennt die Namen eines Mods und jeden Fehler mit Datei und Zeile.

## Wie ein Name sein darf

- Eine Zeile, nicht leer, ohne Leerzeichen am Anfang oder Ende, nicht länger als in der Tabelle. Das ist der längste Name seiner Art in den fünf Sprachen des Spiels.
- Buchstaben ohne Akzent, Umlaute und ß, Ziffern und gewöhnliche Zeichen. Nicht `$ # | [ ] { }`, die das deutsche Spiel als Umlaute zeigt, nicht `%` und nicht `@ ^ ~`, für die die Schrift des Spiels andere Zeichen hat (`mod check` lehnt sie ab; ein Mod, der doch eines hat, läuft weiter, mit einem Strich an der Stelle). Striche und
  Anführungszeichen erscheinen in ihrer einfachen Form, Auslassungspunkte zählen als drei Buchstaben.
- Kurze Namen sehen am besten aus. Ein einziger sehr langer Name macht eine ganze Liste klein, ein schmales Feld schneidet ihn an seinem Rand ab, und ab etwa 24 Buchstaben kann ein
  Name beim Schiffsentwurf und in der Übersicht der Technologien in die nächste Spalte laufen.
  Im Schiffsfenster werden Namen verkleinert, damit Platz für Schadenszeichen und Trefferpunkte bleibt. Was dann noch übersteht, wird am Spaltenrand abgeschnitten.

Mit einem Fehler darin zählt nichts vom Mod.

## Was zusammengehört

- **Ein Gebäude oder Bauteil und seine Technologie** haben je einen Namen, meistens denselben. Benenne beide um, sonst sagt die Liste der Forschung etwas anderes als die Kolonie. Die
  Prüfung nennt, was du ausgelassen hast.
- **Mehrere davon:** Ohne `weapons:3` heißen mehrere wie eine, `weapon:3`. Das Gleiche gilt für `hulls` und `hull`.

## Welche Sprache ein Spieler liest

Zuerst die Sprache seiner Kopie des Spiels, dann die Standardsprache des Mods, dann den Namen des Spiels. Schreibe also jeden Namen in die Datei der Standardsprache und in die anderen,
was dort anders ist. Benennen zwei Mods dasselbe, gewinnt der, der zuletzt zählt: der untere in der Liste, außer ein Mod braucht den anderen oder ein Hinweis in `after`
stellt ihn dahinter (alle Regeln, auch für Hinweise im Kreis: [`package.md`](package.md), "Order"). Was nur der obere benennt, behält dessen Namen.

## Wo ein Name steht

In allen Fenstern und in den Texten und Hilfeseiten des Spiels, die den alten Namen als ganzes Wort enthalten.
Steht ein Name in der Liste mit großem Anfangsbuchstaben, bleibt die kleingeschriebene Form im Satz unverändert.

Auch die Mehrzahl auf der Hilfeseite eines Volkes bekommt den neuen Namen. Du kannst im Lexikon danach suchen.
Bei der Wahl des Volkes bekommt ein langer Name schmalere Buchstaben und am Ende `...`, wenn er immer noch nicht auf den Knopf passt.
Ein Zeichen, das die Buchstaben der Knöpfe nicht haben, fehlt dort.
Kolonie-, Außenposten- und Transportschiffe tragen den neuen Namen ihrer Technologie überall, wo sie noch gebaut werden: im Baufenster, in der Kolonie und in der Liste der Kolonien.
Das fertige Schiff behält den Namen, den das Spiel ihm gibt.

Vier Dinge bleiben:

- **Wörter, die zweierlei bedeuten können.** Nennt das Spiel zwei Dinge gleich und nur eines davon hat einen neuen Namen, behalten seine Texte den alten, denn niemand kann sagen,
  welches gemeint ist. Das trifft ein Gebäude, dessen Technologie du nicht umbenannt hast. Die Technologien 204 bis 211 heißen wie gewöhnliche Wörter, die in jedem Text bleiben; ihre
  eigenen Namen stehen nur in Listen.
- **Was ein Spieler getippt hat oder womit ein Spiel begann:** Namen von Herrschern, Sternen, Schiffen, Entwürfen und eigenen Völkern. Ein Schiff, das das Spiel nach seiner Größe
  benannt hat, behält diesen Namen, und ein Spiel, das mit einer anderen Sprache des Originals begonnen wurde, die Namen seiner Völker. Wird ein solches Schiff verschrottet,
  steht in der Übersicht des Spielzugs dein Name für seine Größe, im Meldungsprotokoll der alte: Seine Zeile nennt Größe und Namen mit demselben Wort.
- **Gemalte Wörter.** Die sechs Schiffsgrößen zur Auswahl beim Schiffsentwurf sind ein Bild.
- **Die Worte von OpenMOO2 selbst.** Eine Frage nach dem Speichern, Laden oder Löschen sagt immer die Wahrheit.

In der Hilfe, in Nachrichten und im Meldungsprotokoll ändert die Einstellung für natürliche Volksnamen nur den umgebenden Text. Auch bei mehrteiligen Namen bleiben Schreibweise und Endungen erhalten.

Beispiel: [`examples/mods/busy-yards`](../../examples/mods/busy-yards/README.md) gibt einem Gebäude und seiner Technologie einen Namen auf Deutsch und Englisch.
