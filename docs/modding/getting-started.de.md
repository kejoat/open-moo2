# Dein erster Mod in zehn Minuten

[English](getting-started.md)

Du brauchst OpenMOO2, einmal mit deiner Kopie des Spiels gestartet, und einen Texteditor. Der, den das System mitbringt, reicht.

**Unter Windows lass zuerst die Endungen der Dateien anzeigen:** im Fenster irgendeines Ordners "Anzeigen", "Einblenden", "Dateinamenerweiterungen". Sonst heißt eine Datei
`mod.json` vielleicht in Wahrheit `mod.json.txt`, und niemand sieht, warum es nicht geht. Wähle im Editor beim Speichern den Dateityp "Alle Dateien" und die
Codierung "UTF-8".

**1. Ein Ordner mit drei Dateien.** Lege irgendwo, zum Beispiel in deinen Dokumenten, einen Ordner `often-council` an, darin zwei Ordner `text` und `rules`:

```
often-council
├── mod.json
├── text
│   └── de.json
└── rules
    └── council.json
```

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

**2. Öffne ein Terminal und sag ihm, wo das Programm ist.** Öffne es in dem Ordner, in dem `often-council` **liegt**, nicht darin.

*Windows:* Klicke im Fenster dieses Ordners mit der rechten Maustaste auf eine leere Stelle, "In Terminal öffnen" (Windows 10: mit gedrückter Umschalttaste, "PowerShell-Fenster hier öffnen"). Dann diese zwei Zeilen.
Hast du im Setup einen anderen Ordner gewählt oder eine portable Kopie, schreibe diesen Ordner; für alle Benutzer installiert ist es
`C:\Program Files\OpenMOO2`.

```powershell
Set-Alias openmoo2 "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2.exe"
Set-Alias openmoo2-tool "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2-tool.exe"
```

*Linux:* Das AppImage enthält beide Programme. Schreibe den Ort und den Namen von deinem:

```sh
alias openmoo2="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage'"
alias openmoo2-tool="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage' --tool"
```

Das Terminal weiß es, bis du es schließt.

**3. Prüfen.**

```
openmoo2-tool mod check often-council
```

Es sagt (auf Englisch), was der Mod ändert, hier `council.interval: 10 instead of` und die Zahl des Spiels. Oder es nennt jeden Fehler mit Datei und Zeile;
die häufigsten erklärt [`package.md`](package.md#messages) (englisch). Eine Zeile mit `is left out` heißt, dass eine Datei falsch heißt oder im falschen Ordner
liegt. Welche Zahlen es gibt:

```
openmoo2-tool mod rules council
```

**4. Ausprobieren.** Starte das Remake mit deinem Mod, ohne ihn zu installieren:

```
openmoo2 --modern --mod often-council
```

`--modern` steht da für den Fall, dass in deinen Einstellungen Classic gewählt ist, das Mods ablehnt.

Beginne ein neues Spiel. Das Fenster mit den Regeln nennt den Mod links. (Im Fenster Mods stehen die Schalter in so einem Lauf fest.)

**5. Eine Datei daraus machen.**

```
openmoo2-tool mod pack often-council often-council.ommod
```

Ein Zip-Programm kann es auch: Packe den **Inhalt** des Ordners (`mod.json` muss ganz oben liegen, nicht in einem Ordner), nur die Dateien des Mods (keine
`desktop.ini`, `Thumbs.db` oder Dateien deines Editors), ändere die Endung von `.zip` in `.ommod` und prüfe diese Datei mit `mod check`. `mod pack` ist der sicherere Weg.

Wer die Datei bekommt, legt sie in den Ordner `mods` und schaltet sie im Hauptmenü im Fenster Mods ein. Das ist unter Windows
`%APPDATA%\OpenMOO2\mods`, unter Linux `~/.local/share/OpenMOO2/mods` und bei einer portablen Kopie `userdata\mods` daneben; das Fenster legt den Ordner an,
wenn es zum ersten Mal geöffnet wird. Ein eigener Ordner für deine Spielstände verschiebt ihn nicht. Auch dein Ordner `often-council` darf dort liegen, solange du daran arbeitest.

**6. Eine neue Version:** Erhöhe `version` und packe noch einmal, mit `--force`, das die alte Datei ersetzt. Laufende Spiele behalten die Zahlen, mit denen sie begonnen haben.

```
openmoo2-tool mod pack often-council often-council.ommod --force
```

**Ein zweiter Mod:** Kopiere den Ordner und gib der Kopie eine eigene `id`.

Weiter: [`package.md`](package.md), [`rules.md`](rules.md) (englisch).

## Wie lang die Worte sein dürfen

Der Titel eines Mods ist eine Zeile mit höchstens 60 Zeichen und darf nicht leer sein, seine Zusammenfassung hat höchstens 1000 Zeichen. Bei Zeichen, die es in der Schrift des Spiels nicht gibt, warnt `mod check`.
Für `@`, `^` und `~` zeichnet das Spiel einen Strich. Ein Text eines Skripts, der für seinen Platz zu lang ist, wird in der Mitte abgeschnitten; `mod check` meldet beides ([`package.md`](package.md), englisch).
