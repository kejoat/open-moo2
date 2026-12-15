# openmoo2-tool

The command-line tool for fans and modders, shipped with the releases (issue #31). Built from the `cli` layer; it needs
no window and no game data for the commands below. The `lbx`, `image`, `palette`, `font`, `text`, `sound` and `video` commands read LBX files of your own game copy (see [`lbx.md`](lbx.md)); what they export is game data and is never committed or published.

Rule tables (the numeric rule values, plain text files for modders) are described in [`rule-tables.md`](rule-tables.md).

```
openmoo2-tool [--json] <area> <action> [arguments]
openmoo2-tool --help | --version
openmoo2-tool <area> --help          # list the actions of an area
openmoo2-tool <area> <action> --help # description, one usage line, examples
```

## Conventions (every command follows them)

- **No interactive prompts.** Everything comes from the command line; the tool never waits for input.
- **`--help` with examples** at every level.
- **`--json`** (global, accepted before or after the command): the result on stdout is one JSON object with a stable
  schema: `{"ok": true, "data": {...}}` on success (simple commands: string fields; list-like commands document their
  own object in their page, e.g. [`lbx.md`](lbx.md)) or
  `{"ok": false, "error": {"code": "<stable identifier>", "message": "<text with the values involved>"}}`. Field names
  and error codes are part of the interface and only change with a major version. Without `--json`, results are
  `key: value` lines and errors go to stderr.
- Results go to stdout, diagnostics and progress to stderr (log level via `OPENMOO2_LOG`).

## Exit codes

| Code | Meaning |
|---|---|
| 0 | ok |
| 1 | the command ran and failed (bad data, missing file, ...) |
| 2 | invalid command line (unknown area/action, missing or bad argument) |
| 3 | a required resource is missing (e.g. the game data is not imported yet) |
| 70 | internal error (a bug: please report it) |

## Commands

| Command | Does |
|---|---|
| `version show` | the version of this build |
| `about show` | name, licence and the note that no game data is included |
| `lbx list FILE` | entries of an LBX archive: index, offset, size, guessed type ([`lbx.md`](lbx.md)) |
| `lbx info FILE` | header facts: entry count, padding, video yes/no |
| `lbx extract FILE --out DIR` | write the entries as files (`--dry-run`, `--force`) |
| `image info FILE [ENTRY]`, `image export FILE ENTRY --out DIR` | picture headers; frames as PNG ([`image.md`](image.md)) |
| `palette export FONTFILE --out DIR` | palettes and mouse cursors of a font archive as PNG ([`palette.md`](palette.md)) |
| `text list FILE`, `text dump FILE [ENTRY]` | text and record tables; strings by number ([`text.md`](text.md)) |
| `video info FILE`, `video frame FILE N`, `video export FILE` | Smacker intro/ending clips: header, PNG frames, WAV audio ([`video.md`](video.md)) |
| `sound list FILE`, `sound export FILE`, `sound track N` | WAV sounds and music tracks ([`sound.md`](sound.md)) |
| `font info FONTFILE`, `font render FONTFILE --font N ...` | the six fonts; text or glyph sheet as PNG ([`font.md`](font.md)) |
| `save info FILE` | summary of a 1.31 save: date, empires, counts ([`save.md`](save.md)) |
| `save dump FILE` | all named fields of the records (`--region`, `--all`) |
| `save sidecar FILE` | the remake sidecar next to a save and whether it fits ([`save.md`](save.md)) |

New commands are added with `Tool::add()` (`src/cli/include/openmoo2/cli/tool.hpp`): area, action, one-line summary,
examples text and a function returning a `CommandResult` (`data` for key/value results, `text` for a table in plain
mode, `json_data` for a complete JSON object in `--json` mode). Each area gets its own page here, `docs/tools/<area>.md`.

The window program `openmoo2-viewer` (browse archives, pictures, palettes, animations, fonts; screen compositions compared with DOSBox captures) is not a subcommand: see [`viewer.md`](viewer.md).
