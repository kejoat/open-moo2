# install: reference installs of Master of Orion II 1.31 (en, de, fr, it, es) and the 1.40b23 comparison install

`install_moo2.py` builds the **reference install** (official 1.31 DOS build, the owner's own CD content from
`original/cd/`) into `original/install/1.31-<language>/` (git-ignored, never commit), one folder per language.

```
py -3 -I original\tools\install\install_moo2.py [--language en|de|fr|it|es] [-v|-vv] [--force] [--write-manifest] [--target DIR]
```
[`--english-data DIR`: exact English install, `--german-data DIR`: exact German install; see the sections below.] `--language` defaults to **en**. The runner picks the install with `MOO2_INSTALL=1.31-de` (default `1.31-en`),
`play.ps1 -Language de` for the owner.

| Step | What |
|---|---|
| 1 | extracts the single RAR in `original/cd/` with 7-Zip into `local/tmp/install-stage/` (nothing runs from the archive) |
| 2 | picks all files of the CD root a DOS install needs (all 418 LBX incl. every language set, `ORION2.EXE`, `SETSOUND.EXE`, sound drivers, readmes) and drops the Windows parts (installer DLLs, `ORION95.EXE`, icons, `DIRECTX/`, `TEN/`, `FUNSTUFF/`) |
| 3 | generates the small config files (`ORIONCD.INI`, `DIG.INI`, `MDI.INI`; `LANGUAGE.INI` only for fr), byte-identical to what the original DOS installer and `SETSOUND.EXE` write |
| 3b | sets the language (below): fr = CD EXE unchanged; others = patched `ORION2.EXE` + the unmodified CD EXE as `ORION2.EXE.orig` |
| 4 | hashes everything (SHA-256) and compares with the committed `manifest-1.31-<language>.sha256` (461 files); the CD's `ORION2.EXE` must be `f9006a4e...ae744f4`; stops with the differing names otherwise |
| 5 | writes the install (file times kept), verifies it again from disk, writes `original/install/1.31-<language>.manifest.sha256` |

Running it again only verifies (`already matches the manifest`); `--force` rewrites all files. The old single install `original/install/1.31` (French) is replaced by `1.31-fr`. Extra files in the
install folder (saves) are ignored by the check. Verified 2026-12-13: three runs (create, verify, `--force`) gave an
identical manifest.

**Why extraction and not the DOS installer.** The CD's own `INSTALL.EXE` works in headless DOSBox (see
`docs/re/setup.md`) but is a mouse-driven graphical program that asks for a drive, runs `SETSOUND.EXE` and takes a
choice between a normal and a complete install; scripting it means timed clicks, and its output depends on that
click path. Its result is a plain file copy plus four config files, so extracting gives the same files
byte-identically, deterministically and in 5 s. The installer run is kept as the cross-check for the file set and
config bytes (all 113 files of its normal install were byte-identical to the CD).

## Language (details and evidence: `docs/re/setup.md`, section Language)

The text language is **not** chosen by `LANGUAGE.INI` but by a byte inside `ORION2.EXE`; the CD is a French box, so its
EXE says French. A plain extraction therefore boots French. For every language but fr the tool therefore **patches
`ORION2.EXE`** (this is a change the original installer does not make, it would ship a box-specific EXE):

- the language byte at file offsets 615156 and 1048607 (CD value 2; 0 en, 1 de, 3 es, 4 it) - exactly the 2 bytes in which
  the CD EXE differs from the English 1.31 EXE;
- the expected record size of the language's string table `H?STRNGS.LBX` (table at 1048247, stride 24), set to the size of
  the CD's own table: the CD ships 1.30-era tables for E/G/S/I, the 1.31 EXE would stop with "has an incorrect record
  size" otherwise.

The unmodified CD EXE is kept as `ORION2.EXE.orig` in the install (the runner prints a note when it exists); the tool
checks the old byte values before patching and aborts on any other EXE. Every language has its own manifest
(`manifest-1.31-<language>.sha256`, with both EXE hashes); `en`, `de`, `es`, `it` verified on screen (New Game screen
texts, 2026-12-13); two runs of en and de gave byte-identical screenshots. Open (hypothesis): minor text shifts from
the older string tables. There is no Polish set on the CD, so no `pl`.

## Exact German 1.31 (`--german-data`)

```
py -3 -I original\tools\install\install_moo2.py --german-data <German store install folder>
```
The folder (read only, never modified) holds a separately compiled official German 1.31 `Orion2.exe` (SHA-256
`e38efc27...a764a829`, checked), so the exact German install uses it **unpatched** and needs no CD: 453 DOS-install
files of that folder (store parts, DOSBox, launcher files and its DIG/MDI/ORIONCD/LANGUAGE INI are dropped) plus 4
generated files (`LANGUAGE.INI` = `1`+NUL as in the source) = 457 files in `original/install/1.31-de/`, manifest
`manifest-1.31-de.sha256`. No `ORION2.EXE.orig`, no size patch. Without `--german-data`, `--language de` is the
interim CD-patched variant in `1.31-de-interim/` (manifest `manifest-1.31-de-interim.sha256`). Evidence for choosing
the source's own EXE: `docs/re/setup.md`. Verified 2026-12-13: `MOO2_INSTALL=1.31-de` boots to "Version 1.31" and the
German New Game screen, two runs byte-identical.

Never patches anything else. The game's own writes (saves, `MOX.SET`) must not go into the install: the runners mount
`original/install/saves-1.31/` (play) or `local/headless/N/save/` (headless) as a DOSBox overlay drive.
Needs: 7-Zip (`C:\Program Files\7-Zip\7z.exe` or on PATH), Python 3. The tool finds the main repo folder by walking
up to `original/cd`, so it also works from a worktree.

## Exact English 1.31 install (`--english-data`, issue #21)

```
py -3 -I original\tools\install\install_moo2.py --language en --english-data "<GOG or Steam install folder>"
```
Result: the official English 1.31 file set. `ORION2.EXE` is the CD EXE with **only the 2 language bytes** set to 0 (no
string-table size patch; its SHA-256 must be `4e11be14...c260419f`, the EXE of an installed English 1.31 game, else the
tool stops), and 13 files come from the source, each checked against a built-in SHA-256 list: `HESTRNGS`, `HELP`,
`IFONTS`, `WARNING`, `INSTALL`, `FILEDATA` (`.LBX`), `README.TXT`, `DIPLOMSF/G/S`, `EVENTMSF/G/S`. Nothing else is taken
from the source (a GOG/Steam install holds 1.40b-era revisions of 8 other files, the CD's bytes are the 1.31 ones). The
other languages' sets are dropped (an English install has none). 412 files = 411 + `ORION2.EXE.orig` (the unmodified
CD EXE, kept). Committed manifest: `manifest-1.31-en.sha256`; every file of the source is found by name (root first, up
to 3 folder levels), a wrong hash stops with the expected and the found value. The per-file reasoning is the table in
`docs/re/setup.md`.

Without `--english-data` the tool builds the **interim** install (language bytes + a patched string-table size + the CD's
1.30 string table) and prints a warning; its manifests are `manifest-1.31-<lang>-interim.sha256` (en, de, es, it); the interim German install goes to
`1.31-de-interim/`.
`fr` is the CD's own language and unchanged (`manifest-1.31-fr.sha256`).

Verified 2026-12-13: install vs the English 1.31 installed game (comparison only): 407 of 411 game files identical; the
rest is `ORIONCD.INI` (generated), `FILEDATA.LBX` (padding noise), `GENWINFN`/`WININFIN.LBX` (that game keeps the disc 1.1
versions); two runs gave identical manifests; headless boot to the main menu and the New Game screen.

## Community 1.40b23 comparison install (`--v140-data`, issue #26)

```
py -3 -I original\tools\install\install_moo2.py --v140-data "<English GOG or Steam install folder>"
MOO2_INSTALL=1.40b23-en                     # headless runner: pick this install
```
Builds `original/install/1.40b23-en/` (411 files): the DOS game files of the folder **as shipped** (its `Orion2.exe` is the
community build 1.40b23, SHA-256 `7ae2ac2e...6e955b5`, checked, never patched; `RKERNEL.COM` and 7 LBX are the 1.40b-era
revisions) plus the generated `ORIONCD.INI`, `DIG.INI`, `MDI.INI` (same bytes as for 1.31; no `LANGUAGE.INI`). Store and
launcher parts (`goggame*`, uninstaller, `*.lnk`, DOSBox configs, manual, `CONNECT.BAT`, `ORION95.EXE`, ...) are dropped.
Committed manifest: `manifest-1.40b23-en.sha256` (names + SHA-256). Verified 2026-12-13: the three English store
snapshots (`digital-a-installed`, `digital-a-v131label-installed`, `digital-b-installed`; the last two were deleted
later as redundant) give the identical install.
**Comparison build only**: Classic mode follows 1.31; the behaviour differences are listed in
[`docs/re/fixes-140b23.md`](../../../docs/re/fixes-140b23.md).

## Community 1.50/1.51 patch (`build_patch150.py`)

Builds `original/install/1.50-en` = 1.31-en plus the patch add-on (file copy, nothing is run); details, hashes and the EXE analysis: [`docs/re/patch-150.md`](../../../docs/re/patch-150.md).
