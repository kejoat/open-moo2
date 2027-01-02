# openmoo2-tool mod: checking and packing mods

For authors of mods ([`docs/modding`](../modding/README.md)). The same reader and the same limits as in the game (`src/package`, `src/mods`).

```
usage: openmoo2-tool [--json] mod check FILE|FOLDER [--rules DIR] [--data-dir DIR]
usage: openmoo2-tool [--json] mod pack FOLDER FILE.ommod [--force] [--rules DIR] [--data-dir DIR]
usage: openmoo2-tool [--json] mod rules [BEGINNING] [--rules DIR]
usage: openmoo2-tool [--json] mod switches [BEGINNING]
usage: openmoo2-tool [--json] mod sounds
usage: openmoo2-tool [--json] mod picture ARCHIVE NUMBER [--out DIR [--colours] [--force]] [--data-dir DIR]
```

- **`mod check`** says what the mod changes (each number with the one before, each switch of the rules as `opt.x: on instead of off (Name)`, each own name with its language) and its check numbers, or fails with every mistake, one to a line with
  file and line. Notes do not make it fail: the files of the folder that are none of a mod (another ending or folder, a capital letter), a mod that changes
  nothing, one of two numbers with the same meaning, a renamed building or part whose technology keeps its name, numbers that do not go together in a mod that needs others (the tool does not see those), a switch off that every network game needs, and how many space monsters beside none at all.
  "Instead of" for a switch is what the Remake recommends: a new game begins with that until the player chooses.
- **`mod pack`** checks the folder and writes it as one file. The same folder always gives the same bytes. Files that do not belong into a mod stay out and are named.
- **`mod rules`** lists the numbers a mod can change: table, lowest and highest value, one line for each row. `BEGINNING` = only names that begin so.
  The limits are per table: `research.field` shows 0, but the price of a field from 1 on must be at least 1 and every branch must end in a
  repeatable field (75 to 82), or the check refuses the mod.
- **`mod switches`** lists the switches of the Rules window that a mod can set for a new game ([`rules.md`](../modding/rules.md#switches)): name, on or off as the Remake
  recommends it, and what it is called in the window. Below a switch that is a step of a setting stand the others of it: only one of them can be on. `BEGINNING` = only names that begin so.
- **`mod sounds`** lists the names of the music and the sounds that a WAV, FLAC or OGG file can take the place of ([`sounds.md`](../modding/sounds.md)). `mod check` names for each such file of a
  mod what it replaces, its length and its form; it goes through a FLAC or OGG file to its end.
- **`mod picture`** tells the size and the number of colours of a still picture of your own copy, and under which name a PNG takes its place ([`pictures.md`](../modding/pictures.md)). `--out DIR` writes it as
  `DIR/buffer0/0.png`, `--colours` the colours it may have beside it (`0.gpl`, a palette file of GIMP). Dots that let something shine through are half clear. What it writes is game data.
- `--data-dir DIR`: your copy of the game, else the folder the game uses. `mod check` needs it for the pictures of a mod; without one it says that size and colours were not checked.
- `--rules DIR`: other rule tables than those beside the program (the folder that holds `classic-1.31`).

```
openmoo2-tool mod check examples/mods/busy-yards
openmoo2-tool mod pack examples/mods/busy-yards busy-yards.ommod
openmoo2-tool mod rules economy.building
openmoo2-tool mod switches opt.galaxy
openmoo2-tool mod sounds
openmoo2-tool mod picture starbg 9 --out my-mod/pictures --colours
```

A script is tried without a game: its text, then its functions in a hundred turns with small and with large made-up answers; the large ones hold a galaxy of 254 stars and 2,000 ships, as the largest game does. A fault that comes with every answer is a mistake, one that needs certain answers a note with its turn. What was not reached stays untried; a file in `script/lib` that the trial never came to gets a note.
A mistake in such a file is told with its name and line. A `use()` of a file that is not there, or of two that need each other, is always a mistake, also when the script catches it.
A wrong name in an order is a mistake with its line; an order that only names what the game says no to (technology 0, one that changes the government, one empire twice) is none. Notes name every text that is too long for a place where the
trial has seen it (the game cuts it in its middle) and every text with a sign that the game draws as another one or, with German game data, as an umlaut.

With `--json`, `mod check` gives `script` (`null`, or `bytes`, `moments`, `instructions`, `all_tried`, `window`, `files`: those in `script/lib` with `file` and `bytes`), `id`, `version`, `title`, `sha256`, `content_sha256`, `numbers`, `switches` (`name`, `value`, `before`: true = on, `before` = what the Remake recommends), `sounds` (`file`, `what`, `seconds`, `rate`, `channels`, `bits`), `pictures` (`file`, `archive`, `number`, `width`, `height`, `fits`: `null` = not checked), `names` (`thing`, `language`, `name`), `warnings` and
`left_out` (the names of files that are none of a mod). `window` is `null` without `script/window.lua`, else `bytes`, `instructions` (the most that filling its page took, of 500,000) and `panel_instructions` (the same for a panel, of 150,000; 0 = no panels).

With `--json`, `mod switches` gives `switches`, a list of `name`, `recommended` (true = on), `what` (its name in the window) and `not_with` (the names of the other steps of the same setting).

`mod picture` gives `file`, `width`, `height`, `colours`, `written` and `game_data`.

Error codes: `file-not-found`, `no-such-picture`, `output-in-source-folder`, `bad-mod` (the message has every mistake), `output-exists`, `io`, `no-such-rule`, `no-such-switch`, `bad-rules`, `rules-not-found` (exit
code 3).
