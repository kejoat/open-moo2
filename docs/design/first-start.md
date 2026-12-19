# First start and import screen (#292)

What a person without a command line sees: [`../installation.md`](../installation.md). This page is for the code.

## Pieces

| Where | What |
|---|---|
| `content/first_start.*` | `portable_root()` (portable mode), `data_state()` (usable / unfinished / none), `discover_drives()` (discs in drives; Linux: mounts below `/media`, `/run/media`; macOS `/Volumes`), `check_source()` (one source, read-only: a disc image goes through the importer's scratch folder, then `detect()`; never throws, the error ends up in the result), `missing_files()` |
| `app/import_flow.*` | `ImportFlow`: the list of copies (found by itself or added), the selected main source, the import itself. One worker thread does everything slow (hashing, extracting an image, copying); the screen takes a `snapshot()` every tick. Cancel = an exception from the importer's progress callback (code `cancelled`). Other ready copies are passed as text sources |
| `app/import_texts.*` | all words, English and German: labels, the plain sentences about a copy (`describe_entry`), notices, progress, result, failure. No game text; edition labels and file names come from the edition table |
| `app/import_screen.*` | `ImportScreen` (a `ui::Screen`): drawing, mouse and keys; knows nothing about SDL; dialogs and "start" come in through `ImportScreenHost` |
| `app/first_start.*` | `first_start_wanted()` (the decision, pure), `run_first_start()` (own window and loop before the game's own, with `--snap`, `--snap-at`, `--input-script`, `--frames` for tests), the hook in `app::run` |
| `render/plain_font.*` | the program's own 5x7 font (ASCII, the German umlauts, sharp s) at whole-number scales, `plain_wrap`, `plain_ellipsis_middle` |
| `platform/dialogs.*` | the system file and folder dialogs (SDL3, asynchronous, polled once per tick); the only SDL user |

The screen needs no picture or font of the game (the game's files are what it fetches), so it has its own palette
(slots in `import_screen.cpp`) and the own font. It is the same in Remake and Classic: Classic's promise is the original's
picture and rules, and before the import there is none; the Classic flag only decides which main menu follows.

## Decisions

- **The screen runs before the game's own loop** (`run_first_start` has its own platform, window and loop). After the
  import `run` goes on as if the data had been there from the start, so the music, the videos and the rule tables need no
  special case. The cost: SDL starts twice on a first start.
- **Automatic only for a person at the keyboard** (`first_start_wanted`): headless, `--frames`, scripts, snapshots,
  `--load`, `--tactical`, `--settings-screen`, a named data folder or `OPENMOO2_DATA_DIR` never open it, so no test or
  comparison run waits for a person. `--import-screen` asks for it (also headless, for pictures).
- **State of the data folder:** usable = archives and an import manifest; archives without a manifest = an interrupted
  import (offered again; the importer skips what is already right).
- **Portable mode:** `portable.txt` next to the executable. The data folder, the saves and the settings file move into
  `userdata`; `OPENMOO2_DATA_DIR` and `OPENMOO2_CONFIG_DIR` still win.
- **Disc images are read twice** (once to check, once to import) so the check never leaves anything behind; the scratch
  folder is removed after each. A single read would need the importer to take a prepared source (open point).
- **The player's copy is only read** (the importer opens sources read-only; the tests compare hashes before and after).

## Tests

`tests/render/plain_font_test.cpp`, `tests/content/first_start_test.cpp`, `tests/app/import_flow_test.cpp`,
`tests/app/import_screen_test.cpp` (states, clicks and keys, that the German texts fit their boxes, that scripted starts do
not open the screen; `OPENMOO2_PICTURES_DIR=<folder>` writes a picture of every state at 640x480 and 1280x720). All
fixtures are synthetic folders and disc images with a made-up edition table; no test opens a system dialog.

## Not yet

- Opening the screen again from the settings screen (a row of kind "action" is needed there; today `--import-screen`).
- Start-up videos on the very first start (they play from the second start; the first goes straight to the main menu).
