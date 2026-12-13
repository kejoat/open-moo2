# Community 1.50/1.51 patch: what it installs and what it changes in the EXE

Status 2026-12-13 (issue #53). Own copy of the community 1.51 package (project: "MOO2 1.50 Project"), checked and
applied to a copy of the English 1.31 install. Static analysis plus a boot test; everything about game behaviour is
*hypothesis*. No game bytes, tables or listings here: names, sizes, counts and hashes only. Background and the
claimed changes: [`community-patches.md`](community-patches.md), [`community-tools.md`](community-tools.md).

## 1. The package (verified: tool results)

| | |
|---|---|
| File | `MOO2-1.51.zip`, 12,128,571 B, SHA-256 `dd30d7d5fe67e74e845b8f47cefdb858364bfadc5952922dc88dbd43748c171e` |
| Content | 143 files, 29.0 MB unpacked: `patch/` (128 files, the add-on), `install-win32.exe` / `install-linux` / `install-macosx` (launcher installers, Tcl/Tk; **never run here**), `src/` (launcher source, GPL2 text), `install.txt` |
| Security check | ZIP integrity test OK; Windows Defender custom scan of the archive and the unpacked tree: no threats; the site publishes no hash to compare. No program of the package was run |

## 2. How it installs

The documented manual method is a plain **file copy** of the contents of `patch/` over a complete 1.31 install, then
running `ORION150.EXE` instead of `ORION2.EXE` (DOSBox). It is a pure **add-on**: of the 128 files **none overwrites a
1.31 file**; `ORION2.EXE` and every original LBX stay untouched. `original/tools/install/build_patch150.py` does exactly
this reproducibly (checks the package hash, copies the 1.31-en install, adds the files, checks the 128 files against
`manifest-patch-1.51.sha256`; the package comes from `local/downloads/`, git-ignored):

```
py -3 -I original\tools\install\build_patch150.py --zip local\downloads\patch-1.51\zip\MOO2-1.51.zip [--force]
```
Result: `original/install/1.50-en/` (540 files, 412 from 1.31-en + 128). Verified: the script's output is byte-identical to a hand copy.

## 3. Files added (verified)

| Item | What |
|---|---|
| `ORION150.EXE` | 3,398,533 B, SHA-256 `0b645983826f82e542b430522d31011deb400636f34b0dd2349f02b610cddcfb`; version text "1.51" shown on the main menu (verified: headless boot to the menu, 2026-12-13) |
| root files | `ORION2.CFG` (launcher-generated mod list), `CHANGELOG_150.TXT`, `watch-save10.bat` (Windows helper, not used) |
| `150/` | `ENABLE.CFG` (enabled mods, default `150`), `USER.CFG`, `dosbox.conf`, `scripts/main/*.LUA` (10), `build/*.CFG` (11), `docs/` (manual PDF/XLS, parameter reference `PARAMETERS.CFG`, `config.json` 1.4 MB), `mods/` (maps, 150i "improved", ICE, melee, mirror, randtech, vdc, 120 and others), `lbx/` |
| `150/lbx/` | 47 LBX files, **none byte-identical to the same-named 1.31 file** (24 in the main folder and language subfolders `en de es fr it`, the rest under mods). Main-folder set: `COLSYSDI COMBAT DESIGN INFO NEWGAME RACESEL SHIPNAME TECHNAME` plus per language `ESTRINGS EVENTMSE` and for `en` also `HELP HESTRNGS MAINTEXT RSTRING0 SKILDESC TECHDESC`. Same size as 1.31 for most (text/field edits), different for `DESIGN` (+360 B), `NEWGAME` (-14,508 B), `RACESEL` (-1,152 B) |
| file types in `150/` | 50 `.CFG`, 47 `.LBX`, 18 `.LUA`, 3 `.TXT`, 2 `.PNG`, 1 each `.CONF .JSON .PDF .XLS` |

The patch therefore loads modified LBX copies from `150/lbx/` instead of replacing the original ones (hypothesis: the
EXE searches its own folder first; not tested which file wins).

## 4. EXE structure (verified: own LE parser `exediff.py`, `watcomdbg.py`, byte probes)

| | 1.31 | 1.40b23 | 1.50/1.51 |
|---|---|---|---|
| File | 2,612,010 B | 2,644,842 B | 3,398,533 B |
| LE layout | obj1 base 0x10000 size 0x158695 (345 pages), obj2 base 0x170000 | obj1 size 0x160695 (353 pages), obj2 base 0x178000 | **same as 1.40b23** (373 pages, entry point, both object sizes) |
| LE data end | 2,102,981 | 2,135,813 | 2,135,813 |
| Watcom debug block | 509,029 B appended | same 509,029 B | **kept: the first 509,029 B after the LE data equal the 1.40b23 block byte for byte** |
| Extra tail | none | none | **753,691 B after the debug block** |

So 1.50 is built **on the 1.40b23 binary** (same LE layout and debug block) with a changed code/data image and a new
appended blob. `watcomdbg.py` fails on it only because the debug block is no longer the last thing in the file
(it looks at the last bytes); the block itself is intact, a reader needs the end offset 2,644,842 (hypothesis: the tool
needs a `--end` option to cut at the known size).

**Appended extension (hypothesis from strings and headers):** the tail starts with a small header text ("Version 1.51",
"MOO2 1.50 patch", "This binary extension file is loaded on startup"), then native code and data of a **separate program
compiled with GCC 10 (Debian)**, containing **Lua 5.3.2** and an API of `rget_*/rset_*` functions for the game state
(players, leaders, nebulae, starting fields, ...) and `script_add_aux/script_del_aux`. It has its own `.text`/`.data`
sections. The format of this extension (loader, relocation, how the LE code calls it) is unknown and is the largest RE
item.

## 5. Diff overview (`original/tools/exediff.py`, static, hypothesis)

| Compared | obj1 (code) | obj2 (data) | fixups |
|---|---|---|---|
| 1.31 -> 1.50 | 8,691 differing bytes in 1,893 ranges (gap 2); plus 1,747 non-zero new bytes beyond the old image (the 0x8000 growth that 1.40 already had) | 632 bytes in 80 ranges | 25 only in 1.31, 17 only in 1.50, 1 retargeted |
| 1.40b23 -> 1.50 | **8,329 differing bytes in 1,841 ranges** | 365 bytes in 78 ranges | identical (0 differences) |

Reading: 1.40b23 differed from 1.31 in only 89 code patches (about 1,050 B); 1.50 changes **about 20 times more**
(about 1,840 ranges on top of 1.40b23) and the data object too. Since the fixup records are identical to 1.40b23,
no code moved: the changes are in-place edits and hooks (the 1.40 style) into the new tail extension. Not yet done:
classification into hooks, rule changes and strings; the data-object ranges (whether any rule table value changed) are
the first thing to check, because the 1.40 data object held no table change.

## 6. How the importer sees it (`openmoo2-tool import detect`, 2026-12-13)

`original/install/1.50-en` is recognised as **`installed-1.31-en`, "English 1.31 install (also with the community 1.50
patch)", match `close`, `community_patch: 1.50`, importable yes**: 373 files known, closest `370 match, 3 differ, 0
missing, 0 extra` (the 3 differences were not investigated; the importer already has the patch field, so a 1.50 profile
is already half there). A dedicated 1.50 profile would need: (a) detection by `ORION150.EXE` (hash above) plus the
`150/` folder; (b) the original LBX files are untouched, so the 1.31 import data stay valid, `150/lbx/` is an optional
overlay; (c) the EXE for rule values is not read (own rule tables), so nothing from the EXE; (d) version text "1.51"
and the 128-file patch manifest as evidence; (e) saves: 1.50.25 changed the save format (see `community-patches.md`);
a 1.50 save reader needs its own variant.

## 7. Follow-up RE scope (proposal)

1. EXE diff classification 1.40b23 -> 1.50 (1,841 + 78 ranges): Ghidra project for `ORION150.EXE` as for 1.40b23, group
   the ranges into hooks, rule fixes and data edits (medium, about 1 agent-day).
2. The appended extension: header, loader, call interface from the LE code, Lua API list (large, 2 to 3 agent-days).
3. Compare the 24 main-folder LBX with 1.31 (record level; text, stat and picture changes) and the `PARAMETERS.CFG`
   defaults against the 1.31 rule tables (small to medium).
4. Save format change (1.50.25) and the `ORION2.CFG`/`ENABLE.CFG` mod mechanism (small).

## 8. First results of issue #66 (work in progress, 2026-12-13)

Static tool results (own parsers on the files; nothing run in the game yet, so every behaviour statement is *hypothesis*).

### 8.1 Format of the appended extension (verified: tool result)

The tail after the kept debug block (file offset 2,644,842, 753,691 B) is:

| Offset in the tail | Size | What |
|---|---|---|
| 0 | u32 | size of everything after this 12-byte header (753,679) |
| 4 | u32 | length of the header text (77) |
| 8 | u32 | start of the image, counted from offset 12 (271,623) |
| 12 | text | three zero-terminated strings (version, product, "loaded on startup" note) |
| 12 + text | 24,686 x 11 B | relocation records `u8 type, u8 site space, u8 target space, u32 site offset, u32 target offset` |
| 12 + image start | 482,056 B | the extension image (i386 code and data of a GCC 10 build with Lua 5.3.2) |

Type 0 = absolute 32-bit address (the site holds the addend), type 1 = 32-bit PC-relative (the site holds -4). Spaces:
0 = extension image (offset from its load address), 1 = EXE data object (offset from 0x178000), 2 = EXE code object
(offset from 0x10000). Record counts by (type, site space, target space):

| Records | Meaning |
|---|---|
| 18,302 (0,0,0) | extension-internal absolute addresses |
| 1,357 (0,0,1) | extension reads/writes game globals (absolute data addresses) |
| 2,513 (0,0,2) | absolute code addresses used by the extension (among them byte stores into game code: run-time patching of instruction operands) |
| 1,168 (1,0,2) | calls from the extension into game routines |
| **1,277 (1,2,0)** | **game call sites redirected into the extension**: in the EXE these hold `call` with displacement -4 (a placeholder) until the loader fills them in |
| 46 (0,2,0) | absolute extension addresses stored in game code |
| 22 (0,2,1) | game code operands moved to other data-object addresses |
| 1 (0,1,1) | one data-object pointer to another data-object address |

`main` (0x10018) now starts with a call into the 1.40 cave (0x16971d, hypothesis: the loader). Of the 1,841 code diff
ranges against 1.40b23, about 950 are 1-4 byte call displacements (most of them the -4 placeholders above), 313 new
5-byte calls and 129 new jumps; the rest (about 440) are in-place edits still to classify.

### 8.2 Rule tables in the data object (verified: `ruletables.py diff 1.40b23 1.50`)

Unlike 1.40b23, the 1.50 file changes rule-table values: tech tier cost records 75-82 (15,000 -> 25,000), 5 tech flags,
36 weapon fields (mostly the two per-size bytes +24/+25; ids 31 and 37 get other damage values), the space of the three
starbase hulls (300/600/1,200 -> 400/800/1,600) and the exclusion groups of three cloak specials. Whether the
extension overwrites these at start from the configuration (the 1,357 data references above) is open: a live check
(`ruletables.py live`) against both the 1.50 and the 1.40b23 file values is the next step.
