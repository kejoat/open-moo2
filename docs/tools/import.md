# openmoo2-tool import

Finds your own copy of Master of Orion II, recognises its edition, copies the data files OpenMOO2 needs into its own
data folder and verifies every copy (issue #30, [ADR 0001](../decisions/0001-reference-edition-and-import-sources.md)).
No game data is shipped; the tool only reads your installation. General rules of the tool (JSON shape, exit codes):
[`README.md`](README.md) (moved there from `docs/tool.md`).

`--help` of each command prints exactly this one usage line (`--source` can be repeated):

```
usage: openmoo2-tool [--json] import detect [--source <folder|image|patch.zip>]... [--scratch-dir <folder>]
usage: openmoo2-tool [--json] import run [--source <folder|image|patch.zip>]... [--data-dir <folder>] [--scratch-dir <folder>] [--dry-run] [--allow-unknown]
usage: openmoo2-tool [--json] import verify [--data-dir <folder>]
```

## What is copied, what is not

Only the `*.LBX` data archives of the source folder (graphics, animation, sound, music, video, fonts and texts all live
in LBX archives). **Never** executables, sound drivers, saves or configs, and never rule tables from an executable: the
remake ships its own rules (ADR 0001, amendment). The source is only read; a second `import run` skips every file that
is already present and correct. File names in the data folder are upper case, whatever the source's letter case.

## Where the data goes

`--data-dir`, else `$OPENMOO2_DATA_DIR`, else in a portable copy (a `portable.txt` beside the program) `userdata/data`
beside the program, else `%APPDATA%\OpenMOO2\data` (Windows), `~/.local/share/OpenMOO2/data` (Linux; `$XDG_DATA_HOME` is honoured), `~/Library/Application Support/OpenMOO2/data` (macOS). The folder holds the LBX
copies and `import-manifest.json`. The data folder must not contain the source or the other way round.

An import never writes into a folder that is not its own (#319), so it cannot change an installed game. Accepted:

- a folder that does not exist or is empty;
- a folder with our manifest, or with `import-unfinished.txt`: that file is there from the start of a first import to its
  end, so a stopped import can go on. When the next one is of another copy, files of the game that this copy does not have
  are removed at the end (#1302): the game chooses its language by the names that are there. Other files stay;
- what an older version left unfinished (it wrote no such file): only upper-case `*.LBX` and `*.part` files, every archive
  equal to the one in the source, and at least one missing or half written. With a damaged manifest the set may be complete.

Anything else is refused with `target-not-ours`, also in a dry run, and nothing is written. Use an empty or a new folder.

**Over an earlier import: everything or nothing (#584).** When the folder holds an import already, new files are first
written to `import-new` below it and checked there; what is right already is not written again. Only when every file is
there do they take the places of the old ones, the manifest last. A stop, a full disk or a fault before that leaves the
old import as it was (the next run goes on with the files that wait there; the message of a full disk names what all files
still to come need); files of another copy that an older version left there go after the exchange (#1302); a fault during the exchange puts the old
files back, those that another program holds with the next start or import (#2544); and if the program is killed in the middle of the exchange, the next start of the game or the next import
ends it, or puts the old files back when a new one is damaged or missing (a power failure, a virus scanner). For that time the folder needs room for the changed files twice. Replaced files that could not be removed from
`import-old` go with the next start or import (#1530). While another program holds the manifest or a file that has to go back,
nothing is imported and nothing moves (`manifest-held`, `cannot-rename`, #1529); while another OpenMOO2 changes the folder, neither (`data-folder-busy`).
Before replacing the manifest, the importer checks the installed archives against the new list. A wrong size or checksum
causes `verify-failed` and starts rollback. The folder counts as unfinished even if only one new archive is still held beside the earlier files.
The states of the folder: [`first-start.md`](../design/first-start.md#an-import-over-an-earlier-one).

## Finding the game (`detect`, `run` without `--source`)

| Source | How |
|---|---|
| GOG, Windows | registry `HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1207661633`, value `path` |
| GOG, Linux and macOS (#33) | **Heroic**: `gog_store/installed.json` (entry with `appName` 1207661633, `install_path`) in `$XDG_CONFIG_HOME/heroic` (default `~/.config/heroic`), the Flatpak config `~/.var/app/com.heroicgameslauncher.hgl/config/heroic`, on macOS `~/Library/Application Support/heroic`. **Lutris**: game configs `*.yml` in `~/.config/lutris/games` (and the Flatpak `~/.var/app/net.lutris.Lutris/config/lutris/games`) whose slug or name is Master of Orion II or whose `service_id` is 1207661633; the folder of `exe`, `main_file`, `working_dir` or `prefix` or up to three levels above it that holds the LBX files. **Wine prefixes**: `$WINEPREFIX`, `~/.wine`, and the sub folders (two levels) of `~/Games`, `~/.local/share/wineprefixes`, Bottles, and on macOS CrossOver and Whisky bottles; in each `drive_c/GOG Games/*` and `drive_c/Program Files (x86)/GOG Galaxy/Games/*` (only folders named like Master of Orion II or with `goggame-1207661633.info`; Master of Orion 1 is skipped). **Unpack folders**: `~/GOG Games/*`, `~/Games/*`, `~/Games/Heroic/*` (same name test) |
| Steam | Windows: `HKCU\Software\Valve\Steam` `SteamPath` (also the machine-wide key); Linux: `~/.steam/steam`, `$XDG_DATA_HOME/Steam` (`~/.local/share/Steam`), the Flatpak Steam folder; macOS: `~/Library/Application Support/Steam`. In each: `steamapps/libraryfolders.vdf` (all libraries, new and old format) and `steamapps/appmanifest_410980.acf` (`installdir`) |
| a folder | `--source`: the retail CD content copied to a folder, an installed retail game, an install with the 1.50 patch. The data folder is searched up to 3 levels below the given one (e.g. `MPS/ORION2`) |
| an official 1.31 patch archive (#63) | `--source` with a `.zip` (English or German patch). Never the main source, wherever it is named: it holds only the changed files, not a whole game. Given alone it is laid over the game imported earlier (#584); without one: error `patch-only-source`. Only `*.LBX` members are extracted (to the scratch folder, removed afterwards); executables and readmes are never extracted or run. Own zip reader with its own deflate decoder (stored and deflate only; other methods: `archive-unsupported`; damaged archive: `archive-invalid`) |
| a disc image (#32) | `--source` with `.iso`, `.cue` or `.bin` (raw MODE1/2352 or MODE2/2352, with or without cue sheet), `.img` or `.ccd` (CloneCD), `.mds`/`.mdf` (Alcohol 120 %: the `.mdf` data file with or without its `.mds` descriptor next to it). The name of the image in a cue sheet may be UTF-8 or in the old encoding of Windows (1252), and only counts next to the sheet; without such a file the `.bin` with the sheet's own name is taken (#1049). ISO 9660 only (no Joliet or Rock Ridge; the game disc's plain names hold everything), first data track, audio tracks are ignored. The `*.LBX` files are extracted to a scratch folder first (`--scratch-dir`, else `$OPENMOO2_SCRATCH_DIR`, else the temp folder; about 330 MB for the retail CD) and removed when the command ends. NRG, CHD and the like: error `disc-image-unsupported`, convert to ISO or BIN/CUE |

The Linux and macOS locations are only read (never written); the paths are tested with synthetic folder trees
(`tests/content/sources_test.cpp`); the macOS ones follow the usual Electron/CrossOver/Whisky conventions and have not
been checked on a Mac (ADR 0010: no macOS package; the server only tries whether it compiles).

## Several sources and the English 1.31 texts (#34)

A French or German box CD of version 1.31 still carries the **1.30** English texts; the official English 1.31 texts
exist on English installs and in the GOG and Steam data. `import run` therefore takes several `--source` (or, without
`--source`, all installs it finds): **the first game is the main source** (an official patch is never one), all files come from it. Only if some of the six
English text files that exist under one name only (`HESTRNGS`, `HELP`, `IFONTS`, `WARNING`, `INSTALL`, `FILEDATA`,
all `.LBX`) are not the official 1.31 ones, the other sources are searched for them; a file is taken **only if its
SHA-256 is that of an official 1.31 English text file in the edition table** (profiles whose `english_texts` is 1.31).
The German digital data (GOG, Steam) is official 1.31 in its two German text files only (`HGSTRNGS`, `GER_HELP`);
its string table and help in English are the 1.30 ones, so a German copy gets the 1.31 English texts from the English
patch or an English source too (#628).
Never replaced: `DIPLOMSF/G/S` and `EVENTMSF/G/S`, because those names also carry the French, German and Spanish texts
of the box (an English install holds the English texts under them), and `README.TXT` (not an LBX, never imported).

The result says what the data holds: `english_texts` (`1.31`, or the older level `1.30`/`1.1`/`1.2`/`unknown`),
`english_texts_note` (a sentence), `text_files_replaced`, `text_source`; the manifest records `english_texts` and
`text_source`. Without an English 1.31 source the CD's files are imported and the note says that the English texts are
the 1.30 ones and how to get the exact ones; when a patch archive was already given, the note instead names the files that are in none of the given sources and does not suggest the patch again (#95). An unusable extra source is a note (`notes`), not an error. Order matters:
give the English install first if you want it to be the main source.

### An older copy and the official patch become version 1.31 (#584)

Give an older copy (1.1, 1.2, 1.30: a disc, an image, a folder) and the official 1.31 patch (its `.zip` or the unpacked
folder) as two `--source`, in any order: the whole patch is laid over the copy, file by file, as the patch does in an
installed game. Only the imported data changes, never the player's copy.

| Older copy | Patch | Result (`edition`) | From the patch | Texts |
|---|---|---|---|---|
| 1.1 | English | `cd-1.1-patched-en` | 27 files | English 1.31 |
| 1.2 | English | `installed-1.2-patched-en` | 26 files | English 1.31 |
| 1.30 | English | `cd-1.30-patched-en` | 17 files | English 1.31, German 1.30 (a note says so) |
| 1.30 | German | `cd-1.30-patched-de` | 15 files | German 1.31, English 1.30 (a note says so) |
| 1.30 | English and German | `cd-1.30-patched-en-de` | 20 files | English and German 1.31 |

The French, Italian and Spanish texts of a 1.30 disc stay as they are: the official patch exists in English and German
only (a note says so). Rules:

- A patch is used only when every one of its files is there and has the known hash. Otherwise the note
  `note-patch-changed` names the wrong files; an archive that is none of the known patches gets `note-patch-unknown`.
- It must fit: the German patch is for a copy with German texts, so it is not laid over 1.1 or 1.2 (`note-patch-unfit`).
  The outcome is worked out before anything is written; if it is not a 1.31 edition of the table, the patch is not used.
- In all these cases the import does what it does without a patch (the older data with its warning; single official
  texts as in the next section), and says it. There is never a mixture without a word.
- Later: `import run --source <patch>` alone lays the patch over the game imported earlier; the copy is not needed
  again. First one language and later the other gives the same data as both at once.
- A copy that is 1.31 of itself is not changed by this: there the patch supplies its texts only, as before.

The result fields `patched_from` (label of the older edition), `patch_source` and `patch_files` say what was done; the
manifest keeps `patched_from` (edition id) and `patch_source`. OpenMOO2 neither contains the patch nor says where to get
it: its files belong to the publisher.

### Official 1.31 patch archives (#63)

The official 1.31 patch archives (English, German) are accepted as extra `--source` (they are recognised by their
contents, edition ids `patch-1.31-en` and `patch-1.31-de`). Facts measured 2026-12-13 (names, sizes, hashes only):

| Patch | Contents | Notes |
|---|---|---|
| English | 27 `*.LBX`, `ORION2.EXE` (2612010 bytes, SHA-256 `4e11be14...c260419f`, the known English 1.31 EXE), `ORION95.EXE`, a readme | every LBX hash is already in the edition table; `HESTRNGS` and `HELP` equal the English 1.31 install |
| German | 17 `*.LBX`, `ORION2.EXE` (2612010 bytes, SHA-256 `e38efc27...a829`, the known German 1.31 build), `ORION95.EXE` | `HGSTRNGS` and `GER_HELP` equal the German 1.31 ones; the other LBX equal the box CD |

The English patch replaces two of the six English text files (`HESTRNGS.LBX`, `HELP.LBX`, taken by SHA-256 as above);
`IFONTS`, `WARNING`, `INSTALL` and `FILEDATA` are not in it, so a French or German box CD plus the patch still reports
English texts 1.30 (verified 2026-12-14) and the Classic warning stays until an English 1.31 install is added as a
source. That is about copies that are 1.31 themselves; an older copy gets the whole patch (above). A source with none of
the still missing files is no error: it adds a note, no text file is replaced (#83). The German patch likewise replaces `HGSTRNGS.LBX` and `GER_HELP.LBX` (result fields
`german_texts`, `german_texts_source`). A patch that matches nothing new is only ignored (a note).

**Classic text warning:** Classic mode is the official 1.31, so an import that leaves English texts at 1.30 (or
older) prints one message after the import: the English texts are not the final ones and the official 1.31 patch
(EN/DE) fixes that. A German game on data with German texts plays no English ones and shows nothing (the message
stays pending). It is shown once per data folder (marker `classic-texts-warning.shown`), in German when
`OPENMOO2_LANGUAGE` or the locale is German, otherwise English; dry runs do not show it. The player sees it from the
import screen after an import in English, else when Classic starts in English, never twice (#633); the tool only reports
it and does not mark it as shown. The result fields
`classic_texts_warning` (`yes`/`no`: the condition holds) and `classic_warning` (UTF-8 like all output of the tool; the message, empty if already shown or
not needed) carry it for `--json`.

## Damaged files: broken is not "another version" (#292)

A data file is judged twice: by its hash (is it a known version of the file?) and by its structure (is it an archive at
all?). The structure check reads only the header and the offset table of every `*.LBX` file, so it costs next to
nothing. A file whose own table points behind the end of the file (a cut-off download or copy), whose table is
truncated or faulty, that is far too short, that starts with another signature or that cannot be opened is
**damaged**. A file that merely has an unknown hash (a patch, a modification) passes the check and stays "with
differences": the import still works.

An archive or a disc image that would unpack to more than 1,000 files or 1 GiB (the retail disc: about 330 MB) counts as
damaged, and one the disk has no room for is refused: both before the first file is written (#1050). A cue sheet may name
its image in the old encoding of Windows (#1049).

A source with damaged files that the edition needs is **not imported from this source alone**: `run` stops with the
error `damaged-files` (exit 1; the message names the files and what helps), and `detect` shows `importable: no`,
`damaged_files` (count) and `damaged` (`NAME (reason code)`, comma separated; the codes are the `formats` LBX error
names: `offset-beyond-file`, `table-truncated`, `too-short`, `bad-magic`, `first-offset-in-table`,
`offsets-out-of-order`, `io`). **What helps:** give a second source that has a good copy of every damaged file (the disc,
another install) as a further `--source`; the importer takes exactly those files from there (only if the file is a
sound archive and its hash is a known one of the table), notes it in `notes` and lists the names in
`damaged_replaced`. Damaged files the edition does not use (extra files) are left out with a note. `--allow-unknown`
imports the damaged files as they are (with a note); without `--source` a damaged installation is skipped like an
unknown one and the next one is tried; so is one with a file that cannot be read (held by another program, no right to
read it, #1336).

**A file that is not there** counts the same when nobody can play without it (`content::needed_files()`, #1442, [`../design/first-start.md`](../design/first-start.md) "Needed files"): its
reason code is `missing`, and the message says that files are missing, not that they are damaged. Any other missing file is only named by the note `note-files-missing`.

## Older data (1.1, 1.2, 1.30) (#39)

All official versions are recognised (ADR 0001). **Versions 1.1 and 1.2 cannot be played without the official patch** (#1799): the files that came with 1.3
are missing; the import takes them, says so (`note-unplayable`), and the program says it at every start until the patch is added. Data older than 1.31 (`cd-1.1`, `cd-1.30`, `installed-1.2-en`) is
**imported, with a warning**: `detect` shows `pre_1_31: yes`, `differs_from_1_31` (files whose hash differs from the
official 1.31 CD data) and `missing_for_1_31` (files an English 1.31 game has that the source lacks); `run` repeats it
in `notes` (with the first differing names). The remake's Classic mode is built for 1.31 data, so such an import is a
fallback until the player adds the official patch (#584, above) or has a newer source; nothing is blocked (it is the
player's own data).
Measured on the owner's copies (2026-12-13): 1.2 (352 LBX, English only, no multilingual string tables): 284 files
differ, 21 missing; 1.30 CD: 54 differ, none missing; 1.1 CD content: 32 differ, 8 missing.

## Editions

Recognised by the SHA-256 of the LBX files against a table compiled into the program (names, sizes and hashes only,
generated by `scripts/gen_edition_table.py` from the owner's copies). The edition is the best-matching one; the verdict
`match` says how well:

| match | meaning | imported without `--allow-unknown` |
|---|---|---|
| `exact` | every file equals the edition's file: none missing, different or extra | yes |
| `close` | at least 90 % of the source's files and of the edition's files match (patched or modded install); missing files are named by the note `note-files-missing` and on the import screen (#1305) | yes, unless a needed file is missing (#1442) |
| `incomplete` | the files present match, but more than 10 % of the edition's files are missing | no |
| `unknown` | no edition matches well enough | no |

| Edition id | What |
|---|---|
| `cd-1.1` | retail CD content 1.1 (older than 1.31) |
| `installed-1.2-en` | English 1.2 install (352 LBX; older than 1.31) |
| `cd-1.30` | retail CD content 1.30 (all text sets; older than 1.31) |
| `cd-1.31` | retail CD content 1.31 (all text sets, English texts still 1.30) |
| `installed-1.31-en` | English 1.31 install, also with the community 1.50 patch (same LBX data) |
| `digital-1.40b-en` | GOG and Steam, English (1.31 data with seven 1.40b-era LBX revisions) |
| `digital-1.31-de` | GOG and Steam, German (official 1.31; English string table and help still 1.30) |
| `patch-1.31-en`, `patch-1.31-de` | the official 1.31 patch, English and German (no game of its own) |
| `cd-1.1-patched-en`, `installed-1.2-patched-en`, `cd-1.30-patched-en`, `cd-1.30-patched-de`, `cd-1.30-patched-en-de` | an older copy with the official patch over it, by the import or in the installed game (#584) |

`languages` lists the text sets present (a string table `H?STRNGS.LBX` per language: en, de, fr, it, es);
`original_language` is what the original in this folder starts in, read from its program or its installer's `LANGUAGE.INI` (empty: no installed copy, or it does not say);
the manifest keeps it, and the game takes it as the language of its texts until the player chooses one ([`../design/data-language.md`](../design/data-language.md), #1565).
`language_hint` is what the box or store sets by default (the game chooses the text language in its executable, not in
the data). `community_patch` is `1.50` when `ORION150.EXE` sits next to the data; `community_patch_build` is `1.51` when that file's
SHA-256 is the known one (`unknown` for any other file, empty without the patch), and `community_patch_overlay_lbx`
counts the `*.LBX` below `150/lbx` (24 in the add-on's own `150/lbx`). The executable is only hashed, never read; the patch is a pure
add-on, so the original LBX data stay the import source and `150/lbx` is not imported. The English and the German digital versions carry the same wrapper but different data, so the store is
not used for recognition. More editions: add their hashes to the table with the script (name = profile id, see its
docstring) and to `original/README.md`.

## Examples

```
openmoo2-tool import detect
openmoo2-tool import run --dry-run
openmoo2-tool import run --source "D:\Games\Master of Orion 2"
openmoo2-tool import run --source D:\ --source "C:\Downloads\patch.zip"
openmoo2-tool import run --source "C:\Downloads\patch.zip"
openmoo2-tool --json import detect --source ~/moo2
openmoo2-tool import verify
```

## Output (`--json`)

Success: `{"ok": true, "data": {...}}`, all values strings. Failure: `{"ok": false, "error": {"code": "...",
"message": "..."}}` (the message names the paths and values).

`detect`: `sources` (count) and per source `N` (from 1): `source.N.kind` (`gog`, `steam`, `folder`, `disc-image`, `patch-archive`), `.path`, `.origin`,
`.data_root`, `.edition` (id or `unknown`), `.edition_label`, `.match`, `.languages` (comma separated),
`.language_hint`, `.original_language`, `.community_patch`, `.community_patch_build`, `.community_patch_folder` (`yes` when `150/ENABLE.CFG` exists), `.community_patch_overlay_lbx`, `.files`, `.known_files`, `.bytes`, `.closest` (best edition with counts),
`.importable` (`yes`/`no`: can be imported on its own; `no` also for a copy with damaged files and for a patch), `.damaged_files`, `.damaged` (see above), `.patch` (the official patches in this source, by id), `.patch_wrong_files` (their files that are missing or changed), `.wanted_patches` (languages of the official patches that would bring this copy to 1.31), `.edition_english_texts`, `.pre_1_31` (`yes`/`no`), and for older data `.differs_from_1_31` and `.missing_for_1_31` (counts); `.error` instead when an automatically found source cannot be read.

`run`: `source` (folder, or the image with its volume name), `source_kind` (`folder`, `disc-image`, `gog`, `steam`, `imported` when a patch was laid over the game imported earlier), the edition fields as above (no prefix; the edition's English text level is `edition_english_texts`), `data_dir`, `dry_run`, `copied` (with
`--dry-run`: would be copied), `skipped` (already correct), `removed` (files of an earlier import the source no longer
has), `bytes_copied`, `manifest` (path, empty for a dry run), `patched_from`, `patch_source`, `patch_files` (empty when no patch was laid over an older copy), `english_texts`, `english_texts_note`, `text_files_replaced`, `damaged_replaced`, `text_source`, `english_texts_source`, `german_texts` (`1.31`/`1.30`, empty without German files), `german_texts_source`, `classic_texts_warning`, `classic_warning`, `notes` (` | ` separated). Without `--source` the discovered installations are tried
in order (GOG, Steam) until one imports. A failure while files are written (a full disk) ends the command.

`verify`: `data_dir`, `edition`, `edition_label`, `languages`, `files`, `ok`, `missing`, `different`. Fails with
`verify-failed` naming the files.

### Import manifest

`<data folder>/import-manifest.json`, written after a successful import, identical for an identical re-import (no
time stamps): `format` (1), `tool`, `source`, `edition`, `edition_label`, `match`, `community_patch`, `english_texts`,
`text_source`, `patched_from`, `patch_source`, `languages`, and
`files`: one line per file `{"name", "size", "sha256", "known"}` (`known` = the hash occurs in the edition table).
It is written one file per line; `verify` reads that layout.

### Error codes

`source-not-found`, `disc-image-unsupported` (NRG and other types, bad MDS), `archive-invalid`, `archive-unsupported` (zip methods other than stored/deflate), `patch-only-source`, `disc-image-invalid` (damaged image, not ISO 9660, raw sector without sync), `no-game-data`, `no-source-found` (exit 3), `unknown-edition`,
`io-error`, `verify-failed`, `damaged-files` (#292), `target-inside-source`, `target-not-ours` (#319), `no-manifest` (exit 3), `bad-manifest`, `usage` (exit 2).

## How it is built

Library: `src/content` (layer `content`, [ADR 0005](../decisions/0005-architecture-and-determinism.md); it needs only
`core`): `source.hpp` (discovery incl. Heroic/Lutris/Wine, VDF/ACF parsers), `prepared.hpp` (disc image extraction to a scratch folder), `edition.hpp` (table, `detect`), `importer.hpp` (`import_data`,
`verify_data`, manifest), `paths.hpp` (data folder). Command line: `src/cli/src/import_commands.cpp`. Each file is hashed
while it is copied and read back from the target afterwards; copies are written to `NAME.LBX.part` and renamed, so an
interrupted run leaves only `.part` files. Tests: `tests/content/importer_test.cpp` (synthetic folders and a fake edition
table); the disc readers live in `src/formats` (`disc.hpp`: ISO 9660, cue sheets, MDS descriptors, raw sectors; `zip.hpp`: zip reader and deflate decoder, fuzz target `fuzz_zip`; errors are values, bounded reads; tests `tests/formats/disc_test.cpp` build synthetic images, libFuzzer targets `fuzz_disc` (the parsers) and `fuzz_disc_open` (a cue sheet or descriptor with its data file, opened from a folder) with seeds from `tests/fuzz/make_disc_seeds.py`); disc, text and location tests: `tests/content/sources_test.cpp`. With `MOO2_IMPORT_SOURCES` set (entries `folder|edition-id|languages` separated by `;`, optional
`MOO2_IMPORT_WORK` for the scratch folder) the test also imports your real folders and checks edition, language,
verified copy and idempotence. Older copies and patches: `tests/content/older_copy_test.cpp` (made-up files, and the
built-in table by its hashes); with `MOO2_PATCH_CASES` (`game|patch[+patch]|edition-id`, separated by `;`) it also
imports your real ones and compares the result with the patch copied over the game by hand.
