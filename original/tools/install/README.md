# install: reference installs of Master of Orion II 1.31 (en, de, fr, it, es)

`install_moo2.py` builds the **reference install** (official 1.31 DOS build, the owner's own CD content from
`original/cd/`) into `original/install/1.31-<language>/` (git-ignored, never commit), one folder per language.

```
py -3 -I original\tools\install\install_moo2.py [--language en|de|fr|it|es] [-v|-vv] [--force] [--write-manifest] [--target DIR]
```
`--language` defaults to **en**. The runner picks the install with `MOO2_INSTALL=1.31-de` (default `1.31-en`),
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

Never patches anything else. The game's own writes (saves, `MOX.SET`) must not go into the install: the runners mount
`original/install/saves-1.31/` (play) or `local/headless/N/save/` (headless) as a DOSBox overlay drive.
Needs: 7-Zip (`C:\Program Files\7-Zip\7z.exe` or on PATH), Python 3. The tool finds the main repo folder by walking
up to `original/cd`, so it also works from a worktree.
