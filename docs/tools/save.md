# openmoo2-tool save

Reads the save games (`SAVEn.GAM`) of Master of Orion II 1.31 and the remake's own Remake saves (`.omsave`, #157,
[`../design/remake-save.md`](../design/remake-save.md)), shows their contents and converts between the two. Implementation:
`src/save/` (reader, writer and the named-field layer, own record types) and `src/cli/src/save_commands.cpp`; the file layout is described in
[`../re/formats/save.md`](../re/formats/save.md). General conventions (`--json`, exit codes, no prompts):
[`README.md`](README.md).

**Copyright:** a save is game data of your own copy (a Remake save too). The tool only reads it (`convert` writes a
new file OUT); never commit or publish a save or its dump.

## Commands

`--help` of each command prints exactly this one usage line:

```
usage: openmoo2-tool [--json] save info FILE
usage: openmoo2-tool [--json] save dump FILE [--region NAME] [--all]
usage: openmoo2-tool [--json] save sidecar FILE
usage: openmoo2-tool [--json] save convert IN OUT [--overwrite]
```

- **info**: the format (`original` or `remake`, recognised by the content, not the name), size (and whether it is the
  standard 208,000 bytes), description, stardate, last save slot, generator state, numbers of stars, planets, used
  colonies, ships and the empires with leader, race and treasury. For a Remake save also: format version, program
  version, rule set, overlays, options, mods, rules hash, origin (`new-game`, `original-1.31`) and the SHA-256 of the
  imported file, the tables (slots, count, record layout), the number of journal entries and whether the game fits the
  original's save (`fits_original`; a larger game shows its own values and the reason, and whether the program plays
  it: a larger Remake galaxy of #163, [`../design/large-galaxies.md`](../design/large-galaxies.md), loads in the game but
  has no export; the same for a game saved in a battle, #439). `dump` also reads a Remake save
  that fits.
- **dump**: every named field of every record. Regions: `header`, `colony`, `planet`, `star`, `leader`, `player`,
  `ship` and the tables after the ships (`popup_order`, `galaxy`, `history_head`, `turn_counter`, `history_max`,
  `report_flags`, `event`, `msg`, `msg_state`, `msg_flags`, `council`, `invaders`, `map_view`); `--region` shows one,
  a wrong name lists them all. Without `--all` only used slots are listed (colony owner not 0xFF, the first
  `planet_count` planets, `star_count` stars, `player_count` players, leaders whose status is not 0xFF, events whose
  state is not 0, ships whose mode is not 5; the message queue only with `--all`); with `--all` every slot, so a dump
  can be compared field by field with another reader. Text mode prints `name=value` for the non-zero fields.

- **sidecar** (#124): the remake's sidecar `FILE.openmoo2` next to the save: mode, rule set, overlays, options, rule-set
  hash, program version, and whether it belongs to the save (`status`: `none` = no sidecar, the save is Classic; `ok`;
  `stale` = the save changed after the sidecar was written, the game ignores the sidecar and loads Classic). A
  sidecar from a newer program version is shown as far as known (`from_newer`). Both files are only read. A broken
  sidecar is an error (exit 1, code `sidecar-<reason>`: `bad-header`, `bad-line`, `unknown-value`, `duplicate-key`,
  `missing-key`, `inconsistent`, `io`; the message names file, line and value), the game itself only warns and loads
  the save as Classic.

Any file of at least 203,596 bytes (the end of the ship table) is read; bytes after it are kept as the tail. Table
counts above the size of their table are an error (`count-out-of-range`), a shorter file is `too-short`.

```
openmoo2-tool save info SAVE1.GAM
openmoo2-tool save sidecar SAVE1.GAM
openmoo2-tool save dump SAVE1.GAM --region player
openmoo2-tool --json save dump SAVE1.GAM --all
```

- **convert** (#157): IN's format decides the direction. **Import** (a 1.31 save): read like the program does (its
  sidecar `IN.openmoo2` is used when it belongs to IN), converted with `origin original-1.31` and the SHA-256 of IN.
  A save of another size than 208,000 bytes is refused as in the program (`not-original-layout`); one that lacks only bytes at its very end gets them back.
  **Export** (a Remake save): the 1.31 file when the game fits the original's tables (`remake-does-not-fit` names what
  does not, also a map that is not of one of the original's four sizes and scales, #1822), byte-identical to the imported file for an unchanged import, plus `OUT.openmoo2` with the game's settings
  (mode `modern`, rule set, options, changed numbers, journal) so the remake loads it as the same game; without a recorded rules hash
  (an import the program has not saved yet) no sidecar is written. What the original's save has no place for (message log, notes, waiting build
  items, orders to explore, unread news, what the other people at one computer shall not see yet, the recording) stays behind; `warnings` names it. A letter in a name that the original's fonts do not have (a game that went on with data of another language, #2149) becomes the plain one; when the game came from the original and does not say the language of its names, every byte of them stays. IN is never changed; OUT and, when one is written,
  `OUT.openmoo2` must not exist unless `--overwrite` is given (`exists`), and IN and OUT must differ (`same-file`).

```
openmoo2-tool save convert SAVE1.GAM GAME.omsave
openmoo2-tool --json save info GAME.omsave
openmoo2-tool save convert GAME.omsave SAVE2.GAM
```

## Exit codes

| Code | When |
|---|---|
| 0 | ok |
| 1 | the file is missing (`file-not-found`), too short (`too-short`), has an impossible table count (`count-out-of-range`) or cannot be read (`io`); a Remake save is refused (`remake-<reason>`: `not-remake-save`, `newer-format`, `truncated`, `checksum`, `bad-structure`, `unknown-section`, `bad-value`, `missing`, `newer-layout`, `too-large`, `does-not-fit`, `io`); `convert`: `exists`, `same-file`, `not-original-layout`, `rules` (a held sale needs the rule tables next to the program) |
| 2 | invalid command line (missing FILE, unknown option or region) |

## JSON (`--json`)

`info`: `{"ok": true, "data": {"file", "format" ("original" | "remake"), "size_bytes", "standard_size", "description", "stardate" (text, "3500.1"),
"stardate_x10", "save_slot", "rng_seed", "stars", "planets", "colonies", "players": [{"index", "leader", "race",
"treasury_bc"}], "ships", "tail_bytes"}}`. A Remake save adds `"format_version"` ("1.0"), `"from_newer"`,
`"remake_version"`, `"ruleset"`, `"overlays"`, `"options"`, `"mods"` (`"<id> <version> <sha256>"` each),
`"rules_hash"`, `"origin"`, `"origin_sha256"`, `"journal_entries"`, `"tables": [{"name", "layout", "record_size",
"slots", "count"}]`, `"fits_original"`, `"fit_error"`; `size_bytes`, `standard_size` and `tail_bytes` then describe the
game in the original's layout (what an export would write), not the `.omsave` file. When it does not fit, the size and
record counts are missing (the game is not in the original's layout).

`convert`: `{"ok": true, "data": {"in", "out", "direction" ("import" | "export"), "bytes", "sidecar", "origin"
(import only), "warnings" (only when there is something to say)}}`, all values strings.

`dump`: `{"ok": true, "data": {"file", "size_bytes", "planet_count", "star_count", "player_count", "ship_count",
"report_count", "header": {...}, "colony": [...], "planet": [...], "star": [...], "leader": [...], "player": [...],
"ship": [...], ...one array for every other region}}`. `header` is an
object of fields (plus `index` 0 and `offset` 0); every other region is an array of `{"index", "offset" (file offset of
the record), <fields>}`. Fields are numbers (signed ones as such) or strings (UTF-8; the file holds Latin-1); array
fields have their index appended (`pop_job0`..`pop_job41`, `queue0`..`queue6`); byte arrays (`history0`..,
`lane_blocked_bits`, `specials`) are hex strings. The field names are those of
`original/tools/turncmp/savecmp.py` and part of the interface. Unnamed bytes are not dumped; the library keeps them,
so writing a read save reproduces the file byte for byte (`openmoo2::save::serialize_save`).

`sidecar`: `{"ok": true, "data": {"file", "sidecar_file", "present" (bool), "status" ("none" | "ok" | "stale"), "mode"
("classic" | "modern"), "format_version", "from_newer" (bool), "remake_version", "ruleset", "overlays": [text], "options":
[text], "rules_hash", "save_sha256" (as stored), "actual_save_sha256" (of the save file now)}}`. Without a sidecar only
`file`, `sidecar_file`, `present` (false), `status` ("none"), `mode` ("classic") and `actual_save_sha256` are present.

## Library: named fields and the writer (`src/save`, #103)

- `save/fields.hpp`: every field of the table above by name. `regions()` lists the tables (`RegionDef`: name, file
  offset of the first record, record size, count, `FieldDef`s with offset, width and kind), `get_field` /
  `describe_region` read, `set_field` (numbers) and `set_field_text` (text and hex) write. A write checks the width and
  signedness of the field and fails with `value_out_of_range` (message `colony[3].planet: value 70000 does not fit u16
  (0..65535)`, plus file offset) or `unknown_field`; it goes through the typed record, so a typed member (`Colony::planet`)
  and the same field by name always agree, and no other byte changes. The tables (`src/save/src/field_tables.cpp`) are
  **generated** from the Python reference by `py -3 -I scripts/gen_save_fields.py` (`--check` is a ctest), so both tools
  name the same fields.
- `serialize_save` fails with the record, field and value for a text longer than its field (or with a NUL inside), a
  table with the wrong number of slots or a count above its table. `check_original_layout` /
  `serialize_original_save` / `write_original_save_file` additionally require what the original 1.31 loads: exactly
  208,000 bytes, format version 0xE0, colony high-water mark within the table; the file is written through a temporary
  file and replaces the target at the end.
- `apply_game_state` (`save/game_state.hpp`) is the reverse of `to_game_state`: stars, nebulae, galaxy extent, stardate,
  current player and each empire's colour and contacts go back into the save; every other byte stays, so a state read
  from a save and applied to it changes nothing.
- `apply_economy_state` (`save/economy_state.hpp`, #118) is the reverse of `to_economy_state`: the colony, planet, star,
  leader, player, event and ship tables, the colony high-water mark, the player and ship counts and the generator state
  go back into the save, but only the bytes that differ from the state read from the same save, so an unchanged state
  changes nothing. A turn computed by the economy (`all_colony_calculations`, `apply_all_colony_changes`) can thus be
  saved and loaded again. Not written (the economy does not model them): effects such as ship completion, messages and
  the stardate.
- `save/sidecar.hpp` (#118): the remake-only data of ADR 0007 in a text file `<save>.openmoo2` next to the save (mode,
  rule set, overlays, options, rule-set hash, program version, hash of the save). `parse_sidecar` / `serialize_sidecar`
  validate and name file, line and value in every error; `read_sidecar_file` returns nothing for a missing file (the save
  is then Classic); `match_sidecar` reports a sidecar that no longer belongs to the save as stale. A newer format
  version is read as far as known and keeps its unknown keys. The format is documented in
  [`../design/save-sidecar.md`](../design/save-sidecar.md); the rule-set hash is `rule_set_hash` (`core/rule_file.hpp`).

- `save/save_with_sidecar.hpp` (#124): `write_save_with_sidecar` writes the save (as `write_original_save_file`), then
  its sidecar with the hash of the bytes written; `load_save_with_sidecar` reads both and returns the sidecar only when
  it belongs to the save (`LoadedSave::sidecar`; none = Classic) plus one warning sentence for a stale, broken or newer
  sidecar. It never fails because of the sidecar.
- **In the program** (`src/app`): `open_galaxy_map` loads through `load_save_with_sidecar`, logs the warnings and sets
  `Session::game_mode` (a save without a usable sidecar is Classic, whatever `--classic`/Modern says) and
  `Session::sidecar`. `write_game_save(session, save, path)` is the one way the program writes a save: it adds the
  sidecar (`make_sidecar`: program version, game mode, rule set id and hash of the loaded rule tables, the loaded
  overlays and options) for a Classic game; a Remake game is written as a Remake save (`save/remake_save.hpp`,
  `write_remake_game`: the same settings plus the origin). The save screen, the quick save and
  the automatic saves all write through it (`app/save_slots.cpp`).
- `save/remake_save.hpp` (#157): the Remake format. `parse_remake_save` / `serialize_remake_save` (no I/O, every error a
  value with file, section offset, field and value), `from_original_save` (import) and `to_original_save` (export),
  `remake_settings_sidecar`, `read_remake_save_file` / `write_remake_save_file` (through a temporary file).
  `load_save_with_sidecar` reads both formats (`LoadedSave::format`, `LoadedSave::remake`).

## Tests

`tests/save/`: unit tests with synthetic saves (round trip, offsets, errors, the commands; the Remake format in
`remake_save_test.cpp`), two libFuzzer targets (`fuzz_save`, seeds from `tests/fuzz/make_save_seeds.py`;
`fuzz_remake_save`, seeds from `tests/fuzz/make_remake_save_seeds.py`; both go on to the links, the map's and the turn's
state of what they parsed, #1321) and two checks that need your own saves: set `MOO2_SAVE_DIR`
to a folder with `*.GAM` files (searched recursively; nothing is copied) before configuring. They then check that every
save round-trips byte for byte (also through `serialize_original_save` and `to_game_state` + `apply_game_state`), that
every region can be described, and that all field values equal those of the Python reference `savecmp.py`
(`tests/save/parity_check.py`). The economy write-back is checked on every save of the folder (a turn computed in C++, written, read again: all tables and the generator state equal; `OPENMOO2_WRITEBACK_DIR` keeps the written saves for a load check in the original). A save written by the remake was loaded in the original 1.31 (headless DOSBox, on a
copy) as the last check of #103; see the issue for the result.
