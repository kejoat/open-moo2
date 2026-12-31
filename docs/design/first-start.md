# First start and import screen (#292)

What a person without a command line sees: [`../installation.md`](../installation.md). This page is for the code.

## Pieces

| Where | What |
|---|---|
| `content/first_start.*` | `portable_root()` (portable mode), `data_state()` (usable / unfinished / incomplete / outdated / none), `needed_files_missing()`, `discover_drives()` (discs in drives; Linux: mounts below `/media`, `/run/media`; macOS `/Volumes`), `check_source()` (one source, read-only: a disc image goes through the importer's scratch folder, then `detect()`; never throws, the error ends up in the result), `missing_files()` |
| `app/import_flow.*` | `ImportFlow`: the list of copies (found by itself or added), the selected main source, the import itself. Everything slow (searching, hashing, extracting an image, copying) runs in an `Errand` (`app/errand.hpp`), one thing after the other; the screen takes a `snapshot()` every tick. See "Nothing waits for a drive". Other ready copies are passed as text sources |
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
  comparison run waits for a person. `--import-screen` asks for it (also headless, for pictures; then `--data` or
  `OPENMOO2_DATA_DIR` must name the folder, #556). The text over the list says one fault only, the one of the settings file first (four lines, #2164); it is in the chosen language, else in that of the computer, as is the page about version 1.1 or 1.2 (#2162).
- **State of the data folder:** usable = archives and an import manifest; archives without a manifest = an interrupted
  import (offered again; the importer skips what is already right). The importer refuses a folder that is not its own
  ([`../tools/import.md`](../tools/import.md), "Where the data goes", #319).
- **Portable mode:** `portable.txt` next to the executable; out of an AppImage next to the package file (`placed_dir()`:
  `APPIMAGE` counts only when the program lies in `APPDIR`, for every program an AppImage starts inherits both, #1580). The data folder, the saves, `openmoo2.ini` and the logs move
  into `userdata`; `OPENMOO2_DATA_DIR` and `OPENMOO2_CONFIG_DIR` still win.
- **Disc images are read once** (#292, round 2): `check_source()` keeps the extracted image (`SourceCheck::prepared`, a
  `shared_ptr` to the `PreparedSource`) and the import takes it with the detection (`ImportOptions::prepared` and
  `::detection`): no second extraction, no second hash pass. The scratch folder goes when the entry is removed, when the
  import is done or when the flow ends. Cost: the ~330 MB stay on disk while the image is listed.
  A killed program leaves them; before the next image or archive is unpacked, our folders older than a day and than this
  run of the program go (#1531).
- **Time** (measured on the owner's PC, 373 files / 325 MB, own copy read-only): a check hashes every file once; the
  import copies without hashing and reads the copy back once, comparing with the hash from the check (that proves the
  write and that the source did not change): two passes over the data where there were four (check, a second
  detection inside the import, hash while copying, read-back). Release build, headless first start: check 1.8 s, copy
  and verify 4.2 s, 6 s from start to "import finished" (`openmoo2-tool import run` 6.7 s). Debug build
  (`openmoo2-tool import run`): 83 s before, 51 s after; the debug SHA-256 is about 15 times slower than the release
  one, which is where the "about a minute" of the independent test came from. Progress: the importer's
  `progress(stage, done, total)` and the `FileFn` hook (the name of the file in work) feed the bar and the line under
  it; both may throw `ImportError("cancelled")`, which is how the Stop button ends a check or an import at the next
  file.
- **Older copy + official patch = 1.31** (#584, decided as S83): `content::check_patches` recognises a patch by the
  hashes of all its files, `wanted_patches` says which languages an older copy can use (both in `SourceCheck`), and
  `import_data` lays the patch over the copy (`docs/tools/import.md`). `EntryUpgrade` (per entry, in the snapshot) holds
  what is given in the list and what is still open: it decides the button *Patch 1.31...*, the state word and the
  sentence. The game imported earlier is put into the list (`SourceKind::imported`) while a patch could still help; it
  can be imported only together with one. No text names an address of the patch; a test looks for one.
- **The same place again** (#1306): a copy that is added a second time takes the place of its old entry when the check
  finds something else than before (repaired, another disc in the drive); otherwise the notice says that it is listed.
- **No file dialog** (Linux without xdg-desktop-portal and zenity, #1307): `FlowNotice::dialog_failed` names the way
  through the start options.
- **All or nothing over an earlier import** (#584, #2544): new files wait in `import-new` until all are checked; then `content/src/exchange.cpp` moves them. See the table below.
- **Damaged is not different** (#292): `formats::check_lbx_layout` reads the header and the offset table of every
  archive (a few KB per file) and compares the table's last offset with the real size, for a film the length that its
  header and its table of frames give (#1308): cut off, truncated table, not an archive, unreadable = *damaged*; a file with an unknown hash and a sound structure stays *different*. `Detection::damaged`
  lists the damaged files the best edition needs; `SourceCheck::importable()` is false for such a copy, `damaged()` true.
  `ImportFlow` marks it as repairable when other entries of the list hold a good, known file for every damaged one
  (`EntryRepair`); the importer then takes those files (`ImportResult::damaged_replaced`) and refuses with
  `damaged-files` otherwise. See `docs/tools/import.md`.
- **Needed files** (#1442): a copy that lacks a file nobody can play without is refused like a damaged one (`DamagedFile` with the code `missing`, sentence `needed-files-missing`), and a second
  source that has it supplies it. The list, `content::needed_files()`, was found on 2026-12-26/27 with the English 1.31 data by leaving out each of the 373 archives and starting the program: main menu, a new game to
  its map and first turn, a saved game with its lists, colony, build screen, race relations, research, GAME menu and two turns, the ship design, an audience, a battle by hand and a turn with one. 68 files stop one of
  these. The pictures of the research advisor exist once for each of the 13 races; one was tried, all 13 are in the list, and `COUNCIL` was only read in the code: 81 files.
  **Only 56 of them (another language has its own in place of the English ones) make a copy refused**, those the start or every game needs. The other 25, `late_files_missing()`, are read late or in some games only (the advisor of a race, talks,
  battles by hand, ship design, the council): such a copy is imported, a game imported before starts, and a notice at each start names the files and what will fail. `needed_files_missing()` knows the
  versions before 1.3 and the languages: the German files were tried with the German data (there the English texts are not needed), the French, Spanish and Italian ones are the same files of their languages and were not tried.
  Three files (`INFO`, `APP_PICS`, `BILLTEX2`) only close the information screen, and without the others a picture, a sound or a film is missing: such a copy is
  imported as before and says what is missing. A file counts only when the edition has it.
- **Imported, but a needed file is gone** (or an older program imported such a copy): `DataState::incomplete` opens the import screen for a person, and its sentence names the files. Where that screen never opens by itself (a named data
  folder, scripts), a screen in the program's own letters stands in place of the main menu (`no-menu`), also when the menu itself could be shown, after a stopped import and in a folder that lacks most files (#1685); a start with a save or a campaign goes on and says it in a box; a person whose data folder of the run is empty or not there reads which folder it is (#2160), and in the Remake that its path is too long, where that is the reason (#2150); the test picture is left for headless and scripted runs.
- **Version 1.1 or 1.2 without the official patch** (#1799): none of the files that came with 1.3 is there, so no main menu button that starts or loads a game
  can work. The import takes such a copy (the patch can be laid over the imported game later) and says so (`note-unplayable`, the list's state word and the
  sentence of the entry). `content::older_than_playable` finds such data: for a folder an import made, `DataState::outdated` opens the import screen for a person; a
  named data folder, `--load` and `--campaign` get the `no-menu` screen with `outdated_data_text`; a run with `--turns` or `--order` ends with that text
  as its error. A folder that no import made (an installed game named by `data_dir` or `--data`) gets no import screen, because nothing can be
  imported into it: the text says to name an empty folder. The page after such an import is headed "Imported, the patch is missing" and has
  **Back** instead of **Start the game**.
- **Language of the importer's own sentences**: `ImportError` and the notes carry a `key` and the `args` next to the
  English text (`content::Message`); `content/message_text.*` turns them into German (`localized_text`), the screen asks
  for that. A key it does not know gives the English text. English stays the text the tool prints.
- **Full disk**: before a file is copied the importer asks the file system for the free space (or
  `ImportOptions::simulated_free_bytes` in tests) and stops with `not-enough-space` (what this file and all after it
  need, and what is free) instead of writing half a file; a write error removes the `.part` file.
- **Opened again from the settings** (`app/reimport.*`): the settings table has a row kind `action`
  ("Other copy of the game..."); `SettingsScreen::set_action_handler` hands the click to the app, which asks (a
  `ConfirmBoxScreen`), writes the auto-save of a running game, and pushes `ReimportScreen` (an `ImportScreen` plus its
  `ImportFlow` and the system dialogs) over the stack in the same window. `ImportScreenHost::leave` marks that mode:
  Cancel/Esc pops back with nothing changed, the page after a successful import says that the running
  game was saved only when it was (`ImportScreenHost::game_saved`, #1303) and has only "Restart the game", which ends `run_once`; `run()` starts it again with the new data (and without `--import-screen`). The importer replaces
  files of the data folder while the old game is still on the screen, so the game does not go on after an import.
- **The language of the game's texts** (#1588): a copy with several languages gets a button for it on the page after the import, on the first start and from the settings, in Classic too. What it does and
  which language is taken: [`data-language.md`](data-language.md). Only the files of that language are needed; `ImportedLanguages` in the snapshot holds what the page says.
- **The player's copy is only read** (the importer opens sources read-only; the tests compare hashes before and after).

## An import over an earlier one

Below the data folder lie `import-new` (the new files) and `import-old` (the ones that made room). `content/src/exchange.cpp` only moves files, never over one that somebody may still
need, and removes nothing before the end. So at every moment one of the two games is complete: the earlier one in the folder and `import-old` together, or the new one in the folder
and `import-new` together. Before the first file moves, `import-new/exchange.txt` names the new files that the earlier game never had. What lies where is the state; no other mark is kept:

| State | What lies where | The next start | A new import |
|---|---|---|---|
| 1 At rest | the list `import-manifest.json` and its files; perhaps loose files of a stopped import in `import-new` | nothing | goes on with the loose files that are right |
| 2 Forward | the new list is in `import-new`; no `way-back.txt` | reads every new file (rows 2a, 2b), moves the rest, the list last | the same first, then begins |
| 2a Contents lost | as 2, but a new file is empty, cut or cannot be read (a power failure) | turns the exchange: the earlier game is back, state 3 and then 1 | the same first, then begins |
| 2b Staged file missing | as 2, but a new file is neither in `import-new` nor in its place (a virus scanner) | as 2a | as 2a; in the import that is still running the exchange turns, too |
| 3 Back | `import-new/way-back.txt` (`exchange.txt` renamed: that turns the exchange) | the new files go to `import-new`, the old ones to their places, then both lists of names go | the same first; while a file is held it is refused and writes nothing |
| 4 Ended | the new list and its files; leftovers in `import-old` | removes them | the same first; refused while one is held, for an exchange begins with an empty `import-old` |
| 5 Left by a version before #2544 | the old list, files that it wants in `import-old`, no direction | those that the list names with this check number go back | the same first; refused while one is held |
| 5a The same, and that version was then killed in another exchange | as 2, and `import-old` has a file that the old list wants while others lie in its place and in `import-new` | that file goes back first, then as 2 | the same first; refused while it is held |
| 6 First import | the mark `import-unfinished.txt`, no list | the import screen | goes on in the folder itself. A mark beside a list goes when every file is right |

- **Which way:** an exchange that cannot go on (a held file, a full disk) turns round, and stays so when the program ends. Each step can be repeated, so a kill or a held file in the
  middle of either way changes nothing: the files say what is still to do. Only when `exchange.txt` itself cannot be renamed the next start goes forward again; both games are there then.
- **A power failure:** the disk has the content of each new file and of each list before it gets its name (`flush_to_disk`). Before the new list takes its place, all files of the new game and the
  folders are flushed again, for an older version may have written some; then the list. Only after that the earlier files go. A disk that refuses turns the exchange; when it refuses at the
  last flush, the earlier files stay until a start has read the new ones and flushed them. So a power failure costs the import at most. This counts on a file system that keeps the order of renames
  (NTFS, ext4, APFS and others with a journal). Each replacement checks the size and sum of every installed archive just before the new list takes its place. A mismatch turns the exchange.
  An ordinary start reads no sums.
- **A mixture is never played:** `earlier_files_wait` stays true while earlier files are out of place or a new file from the journal still lies beside them. Even a single extra archive can
  change the language. A list counts only when every row can be read and with its end; a waiting one only when it names files of the game and has the sum that the journal noted (`list:`, #2714).
  While the journal cannot be read nobody knows that, so nothing goes on in either direction until a start or an import can read it (#2775).
  Until the next successful rollback, `data_state` is `unfinished`, a start with `--data`, `--load` or `--campaign` says why nothing is played (#2694), the import page explains this and the game cannot be used for a patch.
- **One program at a time:** an import holds the folder (`core/folder_lock.hpp`) from before its first look to its end, a start only when there is something to do. A second import is refused with
  `data-folder-busy`; a start waits up to ten seconds and then looks at the state as it is. On Linux and macOS a folder that is not there cannot be held: the import makes it, holds it and only then
  asks whether it has a list, for another first import may have ended meanwhile.
- **Tests** (`tests/content/exchange_test.cpp`): the program is killed before every step and once more in the start that follows; thirteen sets of files are held from every step on, through a start, a
  stopped and a whole further import. The power fails before every step, and what no flush has asked for is empty then (`InsteadOfFlush`); the disk refuses from every flush on; each new file is emptied
  or taken away at every step. `ExchangeSteps` stands for the other program, so this runs on every system; `importer_test.cpp` holds real files on Windows.

## Tests

`tests/render/plain_font_test.cpp`, `tests/content/first_start_test.cpp`, `tests/app/import_flow_test.cpp`,
`tests/app/import_patch_test.cpp` (older copies and patches), `tests/app/import_screen_test.cpp` (states, clicks and keys, that the German texts fit their boxes, that scripted starts do
not open the screen; `OPENMOO2_PICTURES_DIR=<folder>` writes a picture of every state at 640x480 and 1280x720). All
fixtures are synthetic folders and disc images with a made-up edition table; no test opens a system dialog.

## Not yet

- Nothing known; see the issue for the clean-system test by someone else.

## Nothing waits for a drive

A drive that starts, a disc that cannot be read well or a folder on a network drive that is gone answers when it likes (#2527, #2536).

- What the flow and its work share lies in a room that both hold (`ImportFlow::Room`). Each piece of work knows the number of stops it began with; when
  that has changed, it changes nothing any more.
- **Stop** gives a check up at once: the screen is free, the next copy is looked at by a new thread, and the old one runs out behind it. It asks before every
  folder, file and piece of an image, so it ends soon when the drive answers.
- **Leaving** the screen or closing the window waits only for an import, because that one writes files: it stops at its next file.
- When the program ends, what still runs gets one second (`LastErrands`), as with the load page ([`load-page.md`](load-page.md)).
