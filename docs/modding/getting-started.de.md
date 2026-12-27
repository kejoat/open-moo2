# Dein erster Mod in zehn Minuten

[English](getting-started.md)

Du brauchst einen Texteditor und `openmoo2-tool`, das neben dem Spiel liegt (Ordner `bin`).

**1. Ein Ordner mit drei Dateien.** Nenne ihn `often-council` und lege das hinein:

`mod.json`: wer ihn gemacht hat und wie er heißt. Die `id` ist dein Name, ein Punkt und ein Name für den Mod; ändere sie nie wieder.

```json
{
  "format": "openmoo2-mod",
  "format_version": "1.0",
  "package": {
    "id": "dein-name.often-council",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Dein Name" }],
    "licence": "CC0-1.0",
    "languages": ["de"],
    "default_language": "de"
  }
}
```

`licence` sagt, was andere mit deinem Mod tun dürfen. Das entscheidest du: `CC0-1.0` erlaubt jedem alles, jede andere Lizenz ist genauso gut.

`text/de.json`: die Wörter. `title` oben ist der Name eines Textes hier.

```json
{ "title": "Der Rat tagt oft", "summary": "Der Rat tagt alle 10 Spielzüge." }
```

`rules/council.json`: die Zahlen.

```json
{ "set": { "council.interval": 10 } }
```

**2. Prüfen.**

```
openmoo2-tool mod check often-council
```

Es sagt, was der Mod ändert, oder jeden Fehler mit Datei und Zeile. Welche Zahlen es gibt:

```
openmoo2-tool mod rules council
```

**3. Ausprobieren.** Starte das Spiel damit, ohne etwas zu installieren:

```
openmoo2 --mod often-council
```

Beginne ein neues Spiel. Das Fenster mit den Regeln nennt den Mod.

**4. Eine Datei daraus machen.**

```
openmoo2-tool mod pack often-council often-council.ommod
```

Jedes Zip-Programm kann es auch: Packe den **Inhalt** des Ordners (`mod.json` muss ganz oben liegen, nicht in einem Ordner) und ändere die Endung in
`.ommod`. Wer die Datei bekommt, legt sie in den Ordner `mods` und schaltet sie im Hauptmenü im Fenster Mods ein.

**5. Eine neue Version:** Erhöhe `version` und packe noch einmal. Laufende Spiele behalten die Zahlen, mit denen sie begonnen haben.

Weiter: [`package.md`](package.md), [`rules.md`](rules.md) (englisch).
