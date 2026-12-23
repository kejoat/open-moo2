# openmoo2-tool lbx

Reads the `.LBX` files of your own copy of Master of Orion II: lists their entries, shows header facts and writes the
entries out as files. Implementation: `src/formats/lbx.*` (parser) and `src/cli/src/lbx_commands.cpp` (commands); the
file format is described in [`../re/formats/lbx.md`](../re/formats/lbx.md). General conventions (`--json`, exit codes,
no prompts): [`README.md`](README.md).

**Copyright:** the tool works on the player's own game files. Extracted entries are game data: never commit, publish or
share them.

## Commands

`--help` of each command prints exactly this one usage line:

```
usage: openmoo2-tool [--json] lbx list FILE
usage: openmoo2-tool [--json] lbx info FILE
usage: openmoo2-tool [--json] lbx extract FILE --out DIR [--dry-run] [--force]
```

- **list**: every entry with index, offset, size and a guessed type (`image`, `image-anim`, `text-table`,
  `record-table`, `wav`, `empty`, ... the same guesses as `original/tools/lbx.py`; a guess from headers and sizes only,
  nothing is decoded; the 12,544-byte entries of the font archives are labelled `palette`, decoded by the [`palette`](palette.md) and [`font`](font.md) commands, pictures by [`image`](image.md)). A Smacker video `.LBX` (`INTRO`, `*FIN`, `SIMTEX`) is reported as a video, not as an error.
- **info**: file kind, size, entry count, version field, start of the entry data, padding size and whether it is all
  zero, trailing bytes after the last entry, number of empty entries, entry count per guessed type; for a video the
  Smacker signature, size and frame count.
- **extract**: writes entry `i` of `NAME.LBX` as `DIR/NAME_<i:04>.<ext>` (`wav`, `xmi`, `mid` for recognised audio, else
  `bin`); empty entries become empty files. Creates `DIR`, which must not be the folder of the input file
  (`output-in-source-folder`). The input is only read. An existing output file is an error
  (`output-exists`) unless `--force`; `--dry-run` lists what would be written and writes nothing. A video is refused
  (`not-an-archive`).

Examples:

```
openmoo2-tool lbx list SHIPS.LBX
openmoo2-tool --json lbx info INTRO.LBX
openmoo2-tool lbx extract SOUND.LBX --out out/sound --dry-run
```

## Exit codes

| Code | When |
|---|---|
| 0 | ok (a video is a valid result of `list` and `info`) |
| 1 | the file is missing or not a valid LBX, output exists, `--out` is the folder of FILE, output cannot be written |
| 2 | invalid command line (missing FILE or `--out`, unknown option) |

## JSON (`--json`)

Success: `{"ok": true, "data": {...}}`, failure: `{"ok": false, "error": {"code": "...", "message": "..."}}`. Field
names and error codes are stable (change only with a major version); new fields may be added. Numbers are JSON numbers.

`list` and `info` share `file` (file name without folders), `kind` (`"archive"` or `"video"`) and `size_bytes`.

`list`, archive:

```json
{"ok": true, "data": {"file": "T.LBX", "kind": "archive", "size_bytes": 90, "entry_count": 3, "data_start": 64,
  "entries": [{"index": 0, "offset": 64, "size": 10, "type": "text"}, ...]}}
```

`list`, video: `"video": {"signature", "width", "height", "frames"}` and `"entries": []`.

`info`, archive: `entry_count`, `version`, `data_start`, `padding_bytes`, `padding_all_zero` (bool),
`trailing_bytes`, `empty_entries`, `entry_types` (object: type name to count). `info`, video: `video` as above.

`extract`: `file`, `out`, `dry_run` (bool), `entries`, `bytes` (total) and `files` (array of `{"path", "size"}`).

Error codes: `usage`, `file-not-found`, `io`, `too-short`, `bad-magic`, `truncated-video`, `table-truncated`,
`first-offset-in-table`, `offsets-out-of-order`, `offset-beyond-file`, `not-an-archive`, `output-exists`, `output-in-source-folder`, `too-large`. The
messages name the file, the byte offset and the values involved (e.g. which offset is smaller than its predecessor).

## For AI agents

Call with `--json` and parse stdout; check `ok` and the exit code, never the message text. The tool never prompts and
never modifies the input. Use `lbx info` first (cheap, tells archive from video), then `lbx list`; `extract` only into
a git-ignored folder (the files are game data). Entry types are guesses; the entry index is the identity of an asset.

## Library

`openmoo2/formats/lbx.hpp`: `parse_lbx_file(bytes, name)` (archive or video), `parse_lbx_archive`, `read_lbx_file(path)`,
`LbxArchive::serialize()` (byte-identical, padding and tail are kept), `guess_entry_type()`. Errors are
`Expected<T, LbxError>` values (`openmoo2/core/expected.hpp`), never exceptions. Tests: `tests/formats/lbx_test.cpp`
(synthetic archives, mutation robustness), `tests/cli/lbx_tool_test.cpp`, the libFuzzer target `tests/fuzz/lbx_fuzz.cpp`
(preset `linux-clang-sanitize`, ctest `fuzz-smoke.fuzz_lbx`) and the data-gated test `tests/formats/lbx_data_test.cpp`:
set `MOO2_LBX_DIR` to a folder with your `.LBX` files and run `openmoo2_tests "[data]"` (skipped when unset).
