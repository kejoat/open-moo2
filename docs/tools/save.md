# openmoo2-tool save

Reads the save games (`SAVEn.GAM`) of Master of Orion II 1.31 and shows their contents. Implementation:
`src/save/` (reader and writer, own record types) and `src/cli/src/save_commands.cpp`; the file layout is described in
[`../re/formats/save.md`](../re/formats/save.md). General conventions (`--json`, exit codes, no prompts):
[`README.md`](README.md).

**Copyright:** a save is game data of your own copy. The tool only reads it; never commit or publish a save or its
dump.

## Commands

`--help` of each command prints exactly this one usage line:

```
usage: openmoo2-tool [--json] save info FILE
usage: openmoo2-tool [--json] save dump FILE [--region NAME] [--all]
```

- **info**: size (and whether it is the standard 208,000 bytes), description, stardate, last save slot, generator
  state, numbers of stars, planets, used colonies, ships and the empires with leader, race and treasury.
- **dump**: every named field of every record. Regions: `header`, `colony`, `planet`, `star`, `player`, `ship`
  (`--region` shows one). Without `--all` only used slots are listed (colony owner not 0xFF, the first `planet_count`
  planets, `star_count` stars, `player_count` players, ships whose mode is not 5); with `--all` every slot, so a dump
  can be compared field by field with another reader. Text mode prints `name=value` for the non-zero fields.

Any file of at least 203,596 bytes (the end of the ship table) is read; bytes after it are kept as the tail. Table
counts above the size of their table are an error (`count-out-of-range`), a shorter file is `too-short`.

```
openmoo2-tool save info SAVE1.GAM
openmoo2-tool save dump SAVE1.GAM --region player
openmoo2-tool --json save dump SAVE1.GAM --all
```

## Exit codes

| Code | When |
|---|---|
| 0 | ok |
| 1 | the file is missing (`file-not-found`), too short (`too-short`), has an impossible table count (`count-out-of-range`) or cannot be read (`io`) |
| 2 | invalid command line (missing FILE, unknown option or region) |

## JSON (`--json`)

`info`: `{"ok": true, "data": {"file", "size_bytes", "standard_size", "description", "stardate" (text, "3500.1"),
"stardate_x10", "save_slot", "rng_seed", "stars", "planets", "colonies", "players": [{"index", "leader", "race",
"treasury_bc"}], "ships", "tail_bytes"}}`.

`dump`: `{"ok": true, "data": {"file", "size_bytes", "planet_count", "star_count", "player_count", "ship_count",
"header": {...}, "colony": [...], "planet": [...], "star": [...], "player": [...], "ship": [...]}}`. `header` is an
object of fields (plus `index` 0 and `offset` 0); every other region is an array of `{"index", "offset" (file offset of
the record), <fields>}`. Fields are numbers (signed ones as such) or strings (UTF-8; the file holds Latin-1); array
fields have their index appended (`pop_job0`..`pop_job15`, `queue0`..). The field names are those of
`original/tools/turncmp/savecmp.py` and part of the interface. Unnamed bytes are not dumped; the library keeps them,
so writing a read save reproduces the file byte for byte (`openmoo2::save::serialize_save`).

## Tests

`tests/save/`: unit tests with synthetic saves (round trip, offsets, errors, the commands), a libFuzzer target
(`fuzz_save`, seeds from `tests/fuzz/make_save_seeds.py`) and two checks that need your own saves: set `MOO2_SAVE_DIR`
to a folder with `*.GAM` files (searched recursively; nothing is copied) before configuring. They then check that every
save round-trips byte for byte and that all field values equal those of the Python reference `savecmp.py`
(`tests/save/parity_check.py`).
