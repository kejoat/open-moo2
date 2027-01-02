# openmoo2-tool for programs and AI agents

How a script or an AI agent uses `openmoo2-tool`. People find the same commands, explained at length, in the pages
linked from [`README.md`](README.md). All names and numbers in the examples here are invented.

## Rules you can rely on

- **It never asks.** No prompt, no confirmation, no waiting for input. Everything comes from the command line.
- **It never changes the player's files.** It reads them. It writes only where you say: into `--out DIR`, into the
  data folder of `import` (`--data-dir`) and its scratch folder, and the `OUT` file of `save convert` (with
  `OUT.openmoo2`). An existing file is an error unless you pass `--force` or `--overwrite`. `--out` must not be the
  folder of a source file; do not point it anywhere else inside the game folder either.
- **Add `--json`** (before or after the command). stdout then holds exactly one JSON object; diagnostics go to stderr.
  `--help` is the exception: it always prints text.
- **Check `ok` and the exit code**, and branch on `error.code`. Never parse `error.message`: it is for people.

```
openmoo2-tool --json <area> <action> [arguments]
openmoo2-tool <area> --help             # the actions of an area
openmoo2-tool <area> <action> --help    # usage line and examples
```

## The envelope

```json
{"ok": true, "data": {"name": "value"}, "schema_version": 1}
{"ok": false, "error": {"code": "file-not-found", "message": "X.LBX: no such file"}, "schema_version": 1}
```

`schema_version` goes up when a field or an error code is renamed, removed or changes its meaning or type. New fields
and new commands do not change it, so ignore fields you do not know.

## Exit codes

| Code | Meaning | What to do |
|---|---|---|
| 0 | ok | |
| 1 | the command ran and failed (`error.code` says why) | fix the input |
| 2 | invalid command line (`usage`) | fix the call, see `--help` |
| 3 | something required is missing (`no-source-found`, `no-manifest`) | ask the player for the game folder, or run `import run` |
| 70 | internal error | a bug: report it |

## Call patterns

- Look before you write: `lbx info` (archive or video?), then `lbx list` or `image info`, then the export with
  `--dry-run`, then the export.
- Export into a new empty folder of your own, outside the game folder and outside any version control.
- Entry numbers and string numbers are the identity of an asset. Guessed types (`lbx list`) are only hints.
- `FILE` is a path to a file of the player's copy. Names with any letters work (UTF-8; Windows 10 1903 or newer).
- Numbers in `data` are JSON numbers, except where this page says **strings**: the `key: value` commands (`version`,
  `about`, `import`, `picture windows`, `sound track`, `save convert`, `mod pack`) give every value as a string.

## What may not be published

The program contains no game data, but almost everything it reads out of the player's files **is** game data of a game
that is still sold. Never commit, upload, post or quote: extracted entries, pictures, palettes, fonts, sounds, music,
video frames and audio, texts and strings, saves and their dumps (they hold names). Show them to their owner only. File
names, entry numbers, sizes, counts and hashes are fine. The `import` answers hold folder paths of the player's PC:
do not post them either.

## Common shapes

`EXPORT` (every command that writes files into `--out`, except `lbx extract`):

```json
{"file": "X.LBX", "what": "picture entry 3", "out": "out/x", "dry_run": false,
 "files": [{"path": "out/x/X_0003_000.png", "size": 1234}], "bytes": 1234, "game_data": true}
```

With `--dry-run` nothing is written and `size` is 0. `video frame` and `video export` have no `what`. Exports share
these error codes: `output-exists`, `output-in-source-folder`, `io`.

`LBX` errors (every command that opens an archive): `file-not-found`, `not-an-archive`, `io`, `too-short`, `bad-magic`,
`truncated-video`, `table-truncated`, `first-offset-in-table`, `offsets-out-of-order`, `offset-beyond-file`,
`too-large`. Every command can also answer `usage` (exit 2) and `internal` (exit 70).

## version

The version of the program, to record it next to your results.

### version show

`openmoo2-tool --json version show` (the same answer as `openmoo2-tool --json --version`).
`data` (strings): `version` (like "0.165.0"), `name`.

## about

Name, licence and the note that no game data is included.

### about show

`openmoo2-tool --json about show`. `data` (strings): `name`, `description`, `licence`, `game data`.

## lbx

The archives (`.LBX`) that hold nearly all game data; some files with that extension are videos.
Page: [`lbx.md`](lbx.md). Error codes: `LBX`; `extract` also the export codes.

### lbx list

`openmoo2-tool --json lbx list X.LBX`. `data`: `file`, `kind` ("archive" | "video"), `size_bytes`; for an archive
`entry_count`, `data_start`, `entries`: `[{"index", "offset", "size", "type"}]`; for a video `video`:
`{"signature", "width", "height", "frames"}` and `entries: []`.

### lbx info

`openmoo2-tool --json lbx info X.LBX`. `data`: `file`, `kind`, `size_bytes`; for an archive `entry_count`, `version`,
`data_start`, `padding_bytes`, `padding_all_zero` (bool), `trailing_bytes`, `empty_entries`, `entry_types` (object,
type to count); for a video `video`.

### lbx extract

`openmoo2-tool --json lbx extract X.LBX --out out/x [--dry-run] [--force]`. `data`: `file`, `out`, `dry_run` (bool),
`entries` (count), `bytes`, `files`: `[{"path", "size"}]` (`size` is the entry's size, also in a dry run).

## image

Picture entries: sprites, backgrounds, animations. Page: [`image.md`](image.md). Error codes: `LBX`, `bad-index`,
`not-a-picture`, `no-palette-part`, `offset-table`, `frame-offsets`, `palette-part`, `frame-overlap`,
`frame-too-short`, `frame-truncated`, `run-past-width`, `unsupported-coding`, `bad-palette-entry`.

### image info

`openmoo2-tool --json image info X.LBX [ENTRY]`. `data`: `file`, `entry_count`, `pictures`: `[{"index", "width",
"height", "frames", "loop_frame", "key_interval", "flags", "coding" ("rle" | "raw" | "screen" | "invalid"),
"complete_frames" (bool), "translucent" (bool), "palette_part" (null or {"start", "count"})}]`. Without `ENTRY` only
entries that look like pictures are listed.

### image export

`openmoo2-tool --json image export X.LBX 3 --out out/x [--frame N | --frames] [--palette FONTS.LBX:N]
[--with-palette Y.LBX:ENTRY]... [--force] [--dry-run]`. `data`: `EXPORT`. Without `--palette` the colours are greys
except where the picture brings its own palette.

## palette

The palettes and mouse cursors of a font archive. Page: [`palette.md`](palette.md). Error codes: `LBX`, `no-palettes`,
`bad-index`, `bad-palette-entry`, `too-short`.

### palette export

`openmoo2-tool --json palette export FONTS.LBX --out out/p [--palette N] [--force] [--dry-run]`. `data`: `EXPORT`.

## font

The six fonts of a font archive. Page: [`font.md`](font.md). Error codes: `LBX`, `no-fonts`, `bad-font`,
`glyph-truncated`, `bad-index`.

### font info

`openmoo2-tool --json font info FONTS.LBX`. `data`: `file`, `palettes` (count), `fonts`: `[{"index", "height",
"horizontal_spacing", "vertical_spacing", "glyphs", "max_width"}]`, `blend_colours`: `[{"percent", "r", "g", "b"}]`.

### font render

`openmoo2-tool --json font render FONTS.LBX --font N (--text TEXT | --sheet) --out out/f` (plus `--palette`,
`--colours`, `--style`, `--outline`, `--force`, `--dry-run`). `data`: `EXPORT`.

## text

Texts and records. Page: [`text.md`](text.md). Error codes: `LBX`, `bad-index`; `dump --out` also the export codes.

### text list

`openmoo2-tool --json text list X.LBX`. `data`: `file`, `entries` (count), `strings` (total), `text_entries`:
`[{"entry", "bytes", "kind", "count", "record_size", "strings"}]` (empty for an archive without text).

### text dump

`openmoo2-tool --json text dump X.LBX ENTRY [--string N]`: `data`: `file`, `entry`, `kind`, `strings` (count),
`items`: `[{"number", "text", "codes"}]`, `game_data` (true). Control and placeholder bytes in `text` are written as
`\xNN`; `codes` counts them.
`openmoo2-tool --json text dump X.LBX [ENTRY] --out out/t [--force] [--dry-run]`: `data`: `EXPORT`.

## sound

Sounds and music. Page: [`sound.md`](sound.md). Error codes: `LBX`, `bad-index`; `export` also the export codes.

### sound list

`openmoo2-tool --json sound list X.LBX`. `data`: `file`, `entries`, `seconds` (total), `sounds`: `[{"entry", "bytes",
"channels", "rate", "bits", "pcm" (bool), "data_bytes", "seconds", "name" (or null), "track" (or null),
"riff_size_ok" (bool)}]`.

### sound export

`openmoo2-tool --json sound export X.LBX [ENTRY] --out out/s [--force] [--dry-run]`. `data`: `EXPORT`.

### sound track

`openmoo2-tool --json sound track 7` (1 to 200; needs no file). `data` (strings): `track`, `archive`, `entry`.

## video

The intro and ending clips (Smacker 2, extension `.LBX`). Page: [`video.md`](video.md). Error codes: `file-not-found`,
`io`, `not-smk`, `truncated`, `unsupported`, `bad-header`, `bad-tree`, `bad-frame`, `bad-palette`, `bad-audio`,
`bad-index` (frame beyond the clip), `no-audio`; `frame` and `export` also the export codes.

### video info

`openmoo2-tool --json video info CLIP.LBX`. `data`: `file`, `width`, `height`, `frames`, `frame_micros`,
`duration_micros`, `palette_records`, `tracks`: `[{"track", "rate", "channels", "bits", "packed" (bool)}]`.

### video frame

`openmoo2-tool --json video frame CLIP.LBX 25 --out out/v [--force] [--dry-run]`. `data`: `EXPORT` without `what`.

### video export

`openmoo2-tool --json video export CLIP.LBX --out out/v [--from N] [--to N] [--every K] [--no-frames] [--audio]
[--track T] [--force] [--dry-run]`. `data`: `EXPORT` without `what`. A whole clip is many large files: use `--every`
or a range.

## picture

Files for pictures of the player's own. Page: [`picture.md`](picture.md). Error codes: `file-not-found`, `too-large`, `io`, `bad-picture`,
`no-windows`, `output-exists`.

### picture windows

`openmoo2-tool --json picture windows FILE [--out HALL.txt] [--force] [--dark N] [--light N] [--grey N]`. `data` (strings): `picture`,
`size`, `windows` (how many), with `--out` also `written`, and `warnings` (one text) when fewer than the six windows the game
needs were found; the file is written all the same. Without `--json` and `--out` the text file is printed.
`FILE`: PNG, JPEG, WebP, BMP, TGA or GIF.

## campaign

Campaigns that somebody writes by hand; only `numbers` needs game data. Page: [`campaign.md`](campaign.md). Error codes: `file-not-found`, `bad-campaign`, `not-tidy`, `io`,
`no-game-data` (3), `bad-game-data`, `bad-save`.

### campaign check

`openmoo2-tool --json campaign check FILE|FOLDER [--language en|de]`. Reads only. `data` when the campaign can be played: `id`, `version`, `title`, `stations` (number), `sha256`,
`file_sha256` (empty for a folder),
`script` (`null`, or an object: `bytes`, `events` (list), `trials`, `cut_short` (not every function was tried on every map), `most_instructions`; the script is run for it, in its closed room),
`warnings` (list of objects: `file`, `line`, `station`, `text`). A mistake is the error `bad-campaign` (exit 1) with every sentence in `message`, one to a line.

### campaign info

`openmoo2-tool --json campaign info FILE|FOLDER [--language en|de]`. Reads only. `data`: `id`, `version`, `title`, `summary`, `authors` (list), `licence`, `languages` (list), `maps`, `stations`, `script_bytes`
(numbers; 0 = no script), `files` (list of objects: `name`, `bytes`), `sha256` (of the content), `file_sha256` (of the file as it lies on the disk; empty for a folder). Errors: `file-not-found`, `bad-campaign`.

### campaign pack

`openmoo2-tool --json campaign pack FOLDER FILE.omcampaign [--force] [--language en|de]`. **Writes FILE**, never into the folder's own files. `data` (strings): `file`, `files`, `bytes`, `sha256`, `file_sha256`. The
same folder gives the same bytes. Errors: `bad-campaign` (it cannot be played: nothing is written), `output-exists` (without `--force`), `changed` (the folder changed meanwhile), `io`.

### campaign stars

`openmoo2-tool --json campaign stars SAVE [--find NAME] [--language en|de|fr|es|it]`. `data`: `stars` (list of objects: `number`, `name`, `x`, `y`). Reads only.

### campaign numbers

`openmoo2-tool --json campaign numbers [KIND] [--find WORD] [--language LANGUAGE] [--data-dir DIR]`. Without `KIND` and `--find` `data` is `kinds` (list of objects: `kind`, `lowest`, `highest`) and needs no
game data; else `names` (list of objects: `kind`, `number`, `name`). The names are game data: never publish them.

### campaign format

`openmoo2-tool --json campaign format FILE [--check]`. `FILE`: the folder or its `campaign.json`. **Changes the files in place**, only their layout; `--check`
writes nothing and answers `not-tidy` (exit 1). `data`: `campaign`, `files` and `changed` (lists of names), `problems` (list of objects: `warning`, `file`, `line`,
`station`, `place`, `text`), what the game finds wrong. Problems do not change the exit code.

## import

Finds the player's game, recognises its edition and copies the data files into the data folder of OpenMOO2.
Page: [`import.md`](import.md). Without `--source` it looks for installed copies on the PC; give `--source` when the
player named a folder. All values are **strings**; flags are "yes" / "no", lists are joined with `,` or ` | `. Error
codes: `source-not-found`, `no-source-found` (3), `no-manifest` (3), `bad-manifest`, `no-game-data`,
`unknown-edition`, `damaged-files`, `verify-failed`, `target-inside-source`, `target-not-ours`, `patch-only-source`,
`disc-image-unsupported`, `disc-image-invalid`, `archive-invalid`, `archive-unsupported`, `io-error`.

The *edition fields* of a source: `edition` (id or "unknown"), `edition_label`, `match` ("exact" | "close" |
"incomplete" | "unknown"), `languages`, `language_hint`, `original_language`, `community_patch`, `community_patch_build`,
`community_patch_folder`, `community_patch_overlay_lbx`, `files`, `known_files`, `bytes`, `edition_english_texts`,
`pre_1_31`, `differs_from_1_31` and `missing_for_1_31` (only when `pre_1_31` is "yes"), `closest`, `damaged_files`,
`damaged`, `patch`, `patch_wrong_files`, `wanted_patches`, `importable`.

### import detect

`openmoo2-tool --json import detect [--source PATH]... [--scratch-dir DIR]`. Reads only. `data`: `sources` (count) and
for each source N from 1: `source.N.kind`, `source.N.path`, `source.N.origin`, `source.N.data_root` and the edition
fields as `source.N.<field>`; `source.N.error` instead when a source found by itself cannot be read.

### import run

`openmoo2-tool --json import run --source PATH --data-dir DIR [--dry-run] [--allow-unknown] [--scratch-dir DIR]`.
Without `--data-dir` it writes into the player's OpenMOO2 data folder. `data`: `source`, `source_kind`, the edition
fields (no prefix), `data_dir`, `dry_run`, `copied`, `skipped`, `removed`, `bytes_copied`, `manifest`,
`patched_from`, `patch_source`, `patch_files`,
`english_texts`, `english_texts_note`, `text_files_replaced`, `damaged_replaced`, `text_source`,
`english_texts_source`, `german_texts`, `german_texts_source`, `classic_texts_warning`, `classic_warning`, `notes`.
Running it again copies only what is missing or wrong.

### import verify

`openmoo2-tool --json import verify [--data-dir DIR]`. `data`: `data_dir`, `edition`, `edition_label`, `languages`,
`files`, `ok` (number of good files, not the `ok` of the envelope), `missing`, `different`. A failed check is the
error `verify-failed`; no import yet is `no-manifest` (exit 3).

## save

Save games of the original 1.31 (`SAVEn.GAM`) and of the remake (`.omsave`), told apart by their content.
Page: [`save.md`](save.md). Error codes: `file-not-found`, `io`, `too-short` and `count-out-of-range` (also: not a
save), `remake-<reason>` (`not-remake-save`, `newer-format`, `truncated`, `checksum`, `bad-structure`,
`unknown-section`, `bad-value`, `missing`, `newer-layout`, `too-large`, `does-not-fit`, `io`), `remake-does-not-fit`,
`sidecar-<reason>` (`bad-header`, `bad-line`, `unknown-value`, `duplicate-key`, `missing-key`, `inconsistent`, `io`),
`exists`, `same-file`.

### save info

`openmoo2-tool --json save info SAVE1.GAM`. `data`: `file`, `format` ("original" | "remake"), `size_bytes`,
`standard_size` (bool), `description`, `stardate` (text), `stardate_x10`, `save_slot`, `rng_seed`, `stars`, `planets`,
`colonies`, `players`: `[{"index", "leader", "race", "treasury_bc"}]`, `ships`, `tail_bytes`. A remake save adds
`format_version` (text), `from_newer` (bool), `remake_version`, `ruleset`, `overlays`, `options`, `mods`, `changed_numbers` (lists
of text), `rules_hash`, `origin`, `origin_sha256`, `journal_entries`, `tables`: `[{"name", "layout", "record_size",
"slots", "count"}]`, `fits_original` (bool), `fit_error`. A remake save larger than the original's tables has no
`size_bytes`, `standard_size`, `stars`, `planets`, `colonies`, `players`, `ships`, `tail_bytes`.

### save dump

`openmoo2-tool --json save dump SAVE1.GAM [--region NAME] [--all]`. `data`: `file`, `size_bytes`, `planet_count`,
`star_count`, `player_count`, `ship_count`, `report_count`, `header` (one object) and one array per region: `colony`,
`planet`, `star`, `leader`, `player`, `ship`, `popup_order`, `galaxy`, `history_head`, `turn_counter`, `history_max`,
`report_flags`, `event`, `msg`, `msg_state`, `msg_flags`, `council`, `invaders`, `map_view`. Each record is
`{"index", "offset", <field>: number or string...}`. With `--region` only that one is present (the counts stay).
Without `--all` only used records are listed. The answer is large: ask for one region.

### save sidecar

`openmoo2-tool --json save sidecar SAVE1.GAM` reads `SAVE1.GAM.openmoo2` next to the save. `data`: `file`,
`sidecar_file`, `present` (bool), `status` ("none" | "ok" | "stale"), `mode` ("classic" | "modern"),
`actual_save_sha256`, and with a sidecar `format_version`, `from_newer` (bool), `remake_version`, `ruleset`,
`overlays`, `options` (lists of text), `rules_hash`, `save_sha256`.

### save convert

`openmoo2-tool --json save convert IN OUT [--overwrite]`: a 1.31 save into a remake save, or back; `IN`'s content
decides. `data` (strings): `in`, `out`, `direction` ("import" | "export"), `bytes`, `sidecar` (import: "used" |
"none"; export: the file name written, or "none"), `origin` (import only), `warnings` (only when there is something to
say).

### mod check

`openmoo2-tool --json mod check FILE|FOLDER [--rules DIR] [--data-dir DIR]`: whether the game can use a mod. `data`: `id`, `version`, `title`, `sha256` (empty for
a folder), `content_sha256`, `numbers`: `[{"name", "value", "before"}]`, `switches`: the same with true (on) or false (`before` = what the Remake recommends), `sounds`: `[{"file", "what", "seconds", "rate", "channels", "bits", "kind"}]`
(`kind`: WAV, FLAC or OGG; an OGG file has no bits, 16 stand there), `pictures`: `[{"file", "archive", "number", "width", "height", "fits"}]` (`fits`: true, or
null without a copy of the game to compare with), `script`: `null` or
`{"bytes", "moments", "instructions", "all_tried", "window"}` (tried without a game, `instructions` = the most one event took; `window`: `null` or
`{"bytes", "instructions", "panel_instructions"}`, the most that filling its page and one of its panels took),
`warnings`: `[{"warning", "file", "line", "text"}]`. Errors: `bad-mod`
(the message has every mistake, one to a line), `file-not-found`, `bad-rules`, `rules-not-found`.

### mod pack

`openmoo2-tool --json mod pack FOLDER FILE.ommod [--force] [--rules DIR] [--data-dir DIR]`: checks the folder and writes it as one file. `data` (strings): `file`,
`files`, `bytes`, `sha256`. Errors as `mod check`, and `output-exists`, `io`.

### mod rules

`openmoo2-tool --json mod rules [BEGINNING] [--rules DIR]`: every table of the rules a mod can change. `data`: `tables`: `[{"name", "rows",
"columns", "lowest", "highest", "values"}]`, `values` row by row. Error: `no-such-rule`.

### mod switches

`openmoo2-tool --json mod switches [BEGINNING]`: every switch of the rules a mod can set for a new game. `data`: `switches`: `[{"name", "recommended",
"what", "not_with"}]`, `recommended` = true or false, `not_with` = the names that cannot be on together with it. Error: `no-such-switch`.

### mod sounds

`openmoo2-tool --json mod sounds`: every piece of music and every sound a WAV, FLAC or OGG file can take the place of. `data`: `sounds`: `[{"file", "music", "what"}]`,
`file` = its name in a mod (or with `.flac` or `.ogg` at its end), `music` = true or false.

### mod picture

`openmoo2-tool --json mod picture ARCHIVE NUMBER [--out DIR [--colours] [--force]] [--data-dir DIR]`: a still picture of the player's own copy as the file that takes its place
in a mod. `data`: `file` (its name in a mod), `width`, `height`, `colours` (how many it may have), `written` (the files, with `--out`), `game_data`: true.
Errors: `no-such-picture` (also an animation, or one that is never shown), `file-not-found`, `output-exists`, `output-in-source-folder`, `io`.
