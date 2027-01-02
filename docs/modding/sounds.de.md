# Musik und Töne

[English](sounds.md)

Eine WAV-, FLAC- oder OGG-Datei mit dem richtigen Namen ersetzt ein Musikstück oder einen Ton des Spiels. Nur im Remake; Classic behält die des Originals.
FLAC ist derselbe Ton in etwa der halben Größe, OGG (Vorbis) braucht mit kleinem Verlust etwa ein Zehntel. MP3 und Opus gehen nicht: Speichere den Ton in einer der drei Arten.

| Wo die Dateien liegen | Wofür |
|---|---|
| in einem Mod: `music/battle-1.wav`, `sounds/click.flac` | zum Weitergeben. Alle Dateinamen stehen in den Listen auf der [englischen Seite](sounds.md#music), mit deutscher Erklärung; jeder darf statt auf `.wav` auf `.flac` oder `.ogg` enden |
| im Ordner `own-sounds` neben dem Ordner deiner Spielstände: `own-sounds/music/battle-1.wav`, `own-sounds/sounds/click.wav` (Windows `%APPDATA%\OpenMOO2\own-sounds`, Linux `~/.local/share/OpenMOO2/own-sounds`, portable Version `userdata/own-sounds`; hast du selbst einen Ordner für Spielstände gewählt, neben diesem) | für dich selbst, ohne Mod. Lege die Ordner selbst an |

- Deine eigene Datei gewinnt gegen jeden Mod; von zwei Mods gewinnt der untere im Fenster Mods, außer er
  muss zuerst kommen: Ein Mod, den ein anderer braucht oder in `after` nennt, gilt vor diesem.
- Ein Ton, für den es keine Datei gibt, bleibt der des Spiels. Du musst nicht alle ersetzen.
- Eine Datei für jeden Ton: `click.wav` und `click.flac` zusammen sind in einem Mod ein Fehler; in deinen eigenen Ordnern geht FLAC vor OGG und OGG vor WAV.
- **Ab wann es zählt:** sofort, wenn du das Fenster Mods schließt, auch im laufenden Spiel; Töne sind nie Teil eines Spielstands. Eine neue Datei in
  deinen eigenen Ordnern zählt ab dem nächsten Start, oder sobald du die Liste im nächsten Punkt öffnest. Der Schalter "Eigene Töne" (Optionen,
  Seite Audio) gilt auch für die Töne von Mods.
- **Welche Dateien im Einsatz sind, und warum eine nicht:** Optionen, Seite Audio, "Eigene Töne im Einsatz...". Die Liste nennt jedes Stück und jeden Ton mit der Datei oder dem Mod,
  der ihn ersetzt, die nicht verwendeten Dateien mit dem Grund und für alle anderen den Namen, den eine Datei braucht. Beim Öffnen sucht sie auch nach neuen Dateien.

## Wie eine Datei sein muss

| | |
|---|---|
| Art | WAV (PCM, 8 oder 16 Bit), FLAC (8 bis 24 Bit) oder OGG Vorbis mit einem Stück darin; ein oder zwei Kanäle, 8.000 bis 48.000 Hz. 16 Bit mit 44.100 Hz ist eine gute Wahl |
| Länge | Musik 1 Sekunde bis 10 Minuten, ein Ton höchstens 15 Sekunden |
| Größe in einem Mod | 32 MiB für ein Musikstück, 4 MiB für einen Ton, 64 MiB für den ganzen Mod. 32 MiB WAV sind 3 Minuten Stereo mit 16 Bit und 44.100 Hz oder 6 Minuten mit 22.050 Hz; als FLAC meist etwa 6 und 12; als OGG in guter Qualität mehr als die 10 Minuten, die ein Stück dauern darf. In deinen eigenen Ordnern zählt nur die Länge |
| Notizen und Bilder in der Datei | werden übergangen. Der Ton muss im ersten MiB beginnen; speichere eine Datei mit einem großen Bild ohne das Bild |

- **Tempo:** das der Datei. Manche Töne spielt das Spiel etwas tiefer, etwa Treffer auf große Schiffe; deine auch.
- **Ort:** In einem Kampf kommt ein Ton von dort, wo er entsteht. Aus den beiden Kanälen einer Stereodatei wird dabei einer.
- **Lautstärke:** Das Spiel macht deine Datei so laut wie den Ton, den sie ersetzt, damit niemand erschrickt; eine leise wird höchstens doppelt so laut.
  Laute und leise Stellen in einer Datei bleiben, wie sie sind. Die Regler der Optionen gelten wie für die Töne des Spiels.
- **Musik wiederholt sich** ohne Lücke vom Ende zum Anfang. Beides soll zusammenpassen; lass am Ende keine Stille. Nur `science` spielt einmal.
  Ein- und Ausblenden macht das Spiel selbst.
- **Gar kein Ton:** eine Datei mit einer Zehntelsekunde Stille (Musik: eine Sekunde).

```
openmoo2-tool mod sounds            alle Namen
openmoo2-tool mod check my-mod      welche Dateien zählen, wie lang sie sind und was falsch ist
```

In einem Mod ist eine Datei mit beschädigtem Anfang oder eine von anderer Art ein Fehler, und nichts an dem Mod zählt, bis er behoben ist. Schäden
weiter hinten findet `mod check`, das die ganze Datei liest; das Spiel merkt sie erst beim Abspielen, dann hörst du den Ton des Spiels, und der Rest
des Mods gilt. Eine WAV-Datei ist die Ausnahme: Beschädigter Ton in einer, die in einem Ordner liegt oder von `mod pack` gepackt wurde, fällt beim
Abspielen nicht auf, du hörst also den Schaden, auch bei einer eigenen WAV-Datei. Eine Datei mit einem unbekannten Namen bleibt nur mit einem Hinweis weg. In deinen eigenen Ordnern steht jede Datei für sich: Eine, die
sich nicht abspielen lässt, bleibt weg, das Spiel sagt es einmal, und du hörst den Ton des Spiels. Das gilt auch für eine eigene Datei, die sich erst
beim Abspielen als beschädigt erweist: Keine andere von dir oder aus einem Mod springt ein, bis sie repariert oder entfernt ist.

Baue die Datei des Mods mit `mod pack`: Es lässt die Töne, wie sie sind. Ein anderes Zip-Programm packt sie, und dann beginnt ein langes Stück ein, zwei Sekunden später.

Ein Musikstück als FLAC oder OGG sieht das Spiel vor dem ersten Abspielen einmal ganz durch: Ist es vollständig, wie lang, wie laut? Darum beginnt es beim ersten Mal einen Moment
später (weniger als eine Sekunde bei drei Minuten); danach kommt es sofort, bis du das Spiel verlässt.
Speichere lange Töne als WAV: Ein Ton als FLAC oder OGG mit mehr als etwa drei Sekunden kann beim ersten Mal noch der des Spiels sein.

Ein Beispiel mit einem Skript, das seine Klänge selbst macht: [`examples/mods/own-tones`](../../examples/mods/own-tones/README.md). Nimm nur Töne in
einen Mod, die du weitergeben darfst.
