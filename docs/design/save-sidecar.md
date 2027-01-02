# Save sidecar: file format and rules (issue #118)

Status 2026-12-15, design note for ADR [0007](../decisions/0007-saves.md). The save stays the original's `SAVEn.GAM`
(see [`../re/formats/save.md`](../re/formats/save.md)); everything the 1.31 layout cannot hold goes into a second
file next to it. Where the disk tells capital from small letters, a companion whose name differs only in the letter case (`save3.gam` with `SAVE3.GAM.openmoo2`, as some
sticks and discs give it back) is taken, too, when there is none of exactly the name and no other save it is named after; everything that writes, moves or keeps the save uses the
same file (`sidecar_path`, #2244). A new save never takes the companion of another one in other letters: that one gets its companion under exactly its own name first, or
nothing is written. Implementation: `src/save/include/openmoo2/save/sidecar.hpp`; tool page: [`../tools/save.md`](../tools/save.md).

## Decisions

- **Name and place:** `<save file name>.openmoo2` in the same folder (`SAVE1.GAM` -> `SAVE1.GAM.openmoo2`). The original
  never looks at it, so a save with a sidecar loads in the original, which then plays with the original's rules.
- **Plain text, one `key value` pair per line** (UTF-8, `\n` or `\r\n`, `#` starts a comment line, blank lines
  allowed), first line `openmoo2-sidecar 1`. Same style as the rule tables: readable, diffable, no library. Numbers
  only in decimal; names are `[a-z0-9._-]+`. A text format is enough because the sidecar is small (a few hundred
  bytes) and written rarely.
- **Keys (format version 4; version 1 had no `command` lines, version 2 no `invader-prices`, version 3 no `moved-settings`; older files are read as they are). Version 5 is written only for a game with changed numbers of the rules, every other game keeps 4:**

| Key | Meaning | Rule |
|---|---|---|
| `remake` | version of the program that wrote it, `major.minor.patch` | required |
| `mode` | `classic` or `modern` | required |
| `ruleset` | base rule set id (`classic-1.31`) | required |
| `overlay` | one overlay rule set per line, in the order applied | repeatable, at most 1,024; Modern only |
| `option` | one enabled option (`fix.<area>.<name>`, `opt.<area>.<name>`, ADR 0006) per line; Remake: with a minus before the id a switch that is off although the Remake always did so (#1030, [`rule-options.md`](rule-options.md) "Running games") | repeatable, at most 1,024; Classic: `fix.*` only |
| `moved-settings` | how many of the player's settings that became rules of a Remake game `option` speaks for (1 = ship initiative, #940); a game with fewer takes the others from the player's settings when it is loaded ([`settings.md`](settings.md)) | optional, once; Modern only; format version 4 |
| `mod` | `<id> <version> <sha256>` of a mod whose numbers follow (#158) | repeatable; Modern only; format version 5 |
| `rule` | one changed number of the rule tables, as a line of the section `RULE` ([`remake-save.md`](remake-save.md)) | repeatable, sorted; Modern only; format version 5; `mod` without `rule` is an error |
| `rules-hash` | SHA-256 (64 hex digits) of the resolved rule set (`rule_set_hash`, below), with the changed numbers | required |
| `save-sha256` | SHA-256 of the save file it belongs to | required |
| `invader-prices` | the invaders' cost and maximum tables, 19 numbers: 9 costs, 9 maxima of the attack table, the cost-cut flag 0/1 (`fix.invaders.tables_in_save`, #223) | optional, once; format version 3 |
| `command` | one applied player command: stardate x 10, a space, its text form (printable ASCII, up to 4,096 characters: an order names all its ships; [`commands.md`](commands.md) "Journal") | repeatable, oldest first; format version 2 (#184) |

- **Classic has bug fixes only:** a `classic` sidecar with `overlay` lines, `option` lines that are not `fix.*`, or a
  `ruleset` other than the base, is an error (ADR 0006, [`rule-options.md`](rule-options.md)). A save without sidecar is Classic (the original's saves, ADR 0007).
- **Rule-set hash:** SHA-256 over the merged rule file in a fixed form: for every table in name order the text
  `name rows cols v0 v1 ...\n`. It does not depend on file order, comments or spacing, so the same values always give
  the same hash. The tables of the colonies (#2943) and of battle behaviour (#2948) are included only when their
  values differ from the previously implicit defaults, so older saves and recordings keep their identity. The vanilla
  guarantee test (ADR 0006) compares it with the Classic hash.
- **A sidecar that cannot be read now** (another program holds it: a virus scanner, a backup, a synchronised folder) is neither missing nor damaged: the
  save is not loaded, because the next save would make the loss of its rules last. The load the player asked for tries again for one second first
  (`load_save_patiently`), then he reads that another program may have the file open (#1111). The same goes for the save itself and for a waiting `.old`.
- **Matching the save:** `save-sha256` is the hash of the save as written. If the save was changed afterwards (the
  original saved over it, or the player copied an older sidecar) the hashes differ: that is reported as *stale* and the
  sidecar is not trusted; the game loads the save as Classic with a warning in the log. When it held chosen rules, or cannot be read at all, the program says so once at loading: the Remake over the window that asks for the rules again (#992), Classic over the map, in one sentence for each of the two reasons (the owner's decision, #1181). When it held numbers that mods had changed, the Remake adds that they are gone, too, for nobody can choose them again (`mod_numbers_lost`). It says nothing when no rule was chosen, as far as the file still tells, and nothing for a save without a sidecar. A file that is pure rubbish does not tell it: then the sentence comes also when nothing had been chosen. Never a crash.
- **Old and new files (ADR 0007):** the format version is the number on the first line. Older versions are migrated on
  read (none yet). A **newer** version is read as far as known: unknown keys are kept (and written back unchanged),
  the result is flagged `from_newer` so the caller warns; a newer file never fails because of keys it does not know. The program writes
  them back with the version number of that file (#936).
  A broken file (missing first line, bad value, repeated single key, missing required key) is an error with file, line
  and value; callers treat it like a missing sidecar plus a warning, never lose the save.
- **Writing (#992):** save and sidecar are replaced together or not at all. Both new files are written completely under temporary names (`.tmp`) and waited for until the disk has them;
  the sidecar of before is copied to `<save>.openmoo2.old` (one line with the save's hash when there was none); then the new sidecar takes its place, then the save, then the `.old` file goes. A failure at any step
  puts back what was there and is an error for the player. Whenever the program ends, one whole game is there: when the sidecar is missing or does not belong to the save and the `.old` file does, the load takes that one. `settle_sidecar` puts it back in its place
  before anybody saves there, makes the backup of another game's save or moves the automatic saves on; a move (`move_save_with_sidecar`) keeps the same order. When it cannot be put back, the slot is not saved to, so it is never written over.
- **Two programs** that write the same place in the same fraction of a second use the same temporary name (`<file>.tmp`). One of them may then read that its save failed. It is left so: a name for each program would leave files behind after every crash.
- **Not in the sidecar:** the generator state (the save has it), the map view (the save has it). View settings
  are added as new keys later (each needs a higher format version: in a version the program knows, an unknown key is an error; only those of a newer one are kept).
- **Tests:** `tests/save/sidecar_test.cpp` and the libFuzzer target `fuzz_sidecar` (seeds from
  `tests/fuzz/make_sidecar_seeds.py`): whatever the parser accepts can be written and reads back to the same values.

## Writing the economy state back

`apply_economy_state(SaveFile&, EconomyState)` is the reverse of `to_economy_state`: it writes the colony, planet, star,
leader, player, event and ship tables, the colony high-water mark, player and ship counts and the generator state
into the save. Only bytes that differ from the state read from the same save are written, so applying an unchanged
state changes nothing. The original's load fix-ups are a step of their own (`apply_load_fixups`, run once when the
program opens an original save), because they forget the wars and peaces agreed for the next turn. Not applied (the economy
does not model them): effects such as ship completion, messages, the stardate. A turn computed by the remake and
written this way loads in the remake and in the original.

## In the program (#124)

The program writes the sidecar with every Classic save it writes (`app::write_game_save`: mode `classic`, the base rule
set, the chosen fix options) and reads it on load. Since #157 a Remake (Modern) game is written in the Remake save
format instead ([`remake-save.md`](remake-save.md)), which holds the same settings itself; a Modern sidecar is still
read (games written before #157, and the export of a Remake game to the original's file). No sidecar, a stale one or an unreadable one means a Classic game and
at most a warning in the log; a newer one is used and warned about. The game mode comes from the loaded save, not from
the presentation mode of the command line: a Modern program that loads an original save plays it by the original's
rules. `openmoo2-tool save sidecar FILE` shows the sidecar and its status (see [`../tools/save.md`](../tools/save.md)).
