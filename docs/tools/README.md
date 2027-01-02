# openmoo2-tool

The command-line tool for fans and modders, shipped with the releases (issue #31). Built from the `cli` layer; it needs
no window; `version`, `about`, `sound track`, `campaign check`, `campaign format`, `mod` and `picture` need no game data. The `lbx`, `image`, `palette`, `font`, `text`, `sound` and `video` commands read LBX files of your own game copy (see [`lbx.md`](lbx.md)); what they export is game data and is never committed or published.

Rule tables (the numeric rule values, plain text files for modders) are described in [`rule-tables.md`](rule-tables.md).

```
openmoo2-tool [--json] <area> <action> [arguments]
openmoo2-tool --help | --version
openmoo2-tool <area> --help          # list the actions of an area
openmoo2-tool <area> <action> --help # description, one usage line, examples
```

**Programs and AI agents:** [`for-ai-agents.md`](for-ai-agents.md) has the call patterns, the JSON schema of every
action and what may not be published.

## Conventions (every command follows them)

- **No interactive prompts.** Everything comes from the command line; the tool never waits for input.
- **`--help` with examples** at every level.
- **`--json`** (global, accepted before or after the command): the result on stdout is one JSON object with a stable
  schema: `{"ok": true, "data": {...}}` on success (simple commands: string fields; list-like commands document their
  own object in their page, e.g. [`lbx.md`](lbx.md)) or
  `{"ok": false, "error": {"code": "<stable identifier>", "message": "<text with the values involved>"}}`, both with
  `"schema_version": 1`. The number goes up when a field or an error code is renamed, removed or changes its meaning;
  new fields may be added without it. Without `--json`, results are `key: value` lines and errors go to stderr.
  `--help` always prints text.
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
| `import detect`, `import run`, `import verify` | find your game, copy its data files for OpenMOO2, check them ([`import.md`](import.md)) |
| `image info FILE [ENTRY]`, `image export FILE ENTRY --out DIR` | picture headers; frames as PNG ([`image.md`](image.md)) |
| `picture windows FILE` | where the round windows of your own painting of a hall are ([`picture.md`](picture.md)) |
| `campaign check FILE\|FOLDER` | whether the game can play a campaign, and every mistake with file and line, in English or German ([`campaign.md`](campaign.md)) |
| `campaign info FILE\|FOLDER` | what a campaign is: title, authors, licence, languages, maps, files, check numbers ([`campaign.md`](campaign.md)) |
| `campaign pack FOLDER FILE.omcampaign` | your campaign as the one file you give away ([`campaign.md`](campaign.md)) |
| `campaign numbers` | which number is which race, technology, building in your copy of the game ([`campaign.md`](campaign.md)) |
| `campaign stars SAVE` | which number is which star on a map ([`campaign.md`](campaign.md)) |
| `campaign format FILE` | the files of a campaign you write by hand, tidily and with what the game finds wrong in it ([`campaign.md`](campaign.md)) |
| `palette export FONTFILE --out DIR` | palettes and mouse cursors of a font archive as PNG ([`palette.md`](palette.md)) |
| `text list FILE`, `text dump FILE [ENTRY]` | text and record tables; strings by number ([`text.md`](text.md)) |
| `video info FILE`, `video frame FILE N`, `video export FILE` | Smacker intro/ending clips: header, PNG frames, WAV audio ([`video.md`](video.md)) |
| `sound list FILE`, `sound export FILE`, `sound track N` | WAV sounds and music tracks ([`sound.md`](sound.md)) |
| `font info FONTFILE`, `font render FONTFILE --font N ...` | the six fonts; text or glyph sheet as PNG ([`font.md`](font.md)) |
| `save info FILE` | summary of a 1.31 save: date, empires, counts ([`save.md`](save.md)) |
| `save dump FILE` | all named fields of the records (`--region`, `--all`) |
| `save sidecar FILE` | the remake sidecar next to a save and whether it fits ([`save.md`](save.md)) |
| `save convert IN OUT` | a 1.31 save into a remake save, or back ([`save.md`](save.md)) |
| `mod check MOD`, `mod pack FOLDER FILE`, `mod rules`, `mod switches`, `mod sounds`, `mod picture` | check a mod, make one file of it, list every number, every switch of the rules and every sound it can change, write a picture of your copy as the file that takes its place ([`mod.md`](mod.md)) |

New commands are added with `Tool::add()` (`src/cli/include/openmoo2/cli/tool.hpp`): area, action, one-line summary,
examples text and a function returning a `CommandResult` (`data` for key/value results, `text` for a table in plain
mode, `json_data` for a complete JSON object in `--json` mode). Each area gets its own page here, `docs/tools/<area>.md`.

The window program `openmoo2-viewer` (browse archives, pictures, palettes, animations, fonts; screen compositions compared with DOSBox captures) is not a subcommand and is built from source only: see [`viewer.md`](viewer.md).
