# openmoo2-tool mod: checking and packing mods

For authors of mods ([`docs/modding`](../modding/README.md)). The same reader and the same limits as in the game (`src/package`, `src/mods`).

```
usage: openmoo2-tool [--json] mod check FILE|FOLDER [--rules DIR]
usage: openmoo2-tool [--json] mod pack FOLDER FILE.ommod [--force] [--rules DIR]
usage: openmoo2-tool [--json] mod rules [BEGINNING] [--rules DIR]
```

- **`mod check`** says what the mod changes (each number with the one before) and its check numbers, or fails with every mistake, one to a line with
  file and line. Notes do not make it fail.
- **`mod pack`** checks the folder and writes it as one file. The same folder always gives the same bytes. Files that do not belong into a mod stay out.
- **`mod rules`** lists the numbers a mod can change: table, lowest and highest value, one line for each row. `BEGINNING` = only names that begin so.
- `--rules DIR`: other rule tables than those beside the program.

```
openmoo2-tool mod check examples/mods/busy-yards
openmoo2-tool mod pack examples/mods/busy-yards busy-yards.ommod
openmoo2-tool mod rules economy.building
```

Error codes: `file-not-found`, `bad-mod` (the message has every mistake), `output-exists`, `io`, `no-such-rule`, `bad-rules`, `rules-not-found` (exit
code 3).
