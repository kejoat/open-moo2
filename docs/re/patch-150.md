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
| `150/lbx/` | 47 LBX files, **none byte-identical to the same-named 1.31 file** (24 in the main folder and language subfolders `en de es fr it`, the rest under mods). Main-folder set: `COLSYSDI COMBAT DESIGN INFO NEWGAME RACESEL SHIPNAME TECHNAME` plus per language `ESTRINGS EVENTMSE` and for `en` also `HELP HESTRNGS MAINTEXT RSTRING0 SKILDESC TECHDESC`. Same size as 1.31 for most (text/field edits); the 1.50 file is larger for `NEWGAME` (+14,508 B: three more pictures) and smaller for `DESIGN` (-360 B) and `RACESEL` (-1,152 B); entry-level comparison in section 8.9 |
| file types in `150/` | 50 `.CFG`, 47 `.LBX`, 18 `.LUA`, 3 `.TXT`, 2 `.PNG`, 1 each `.CONF .JSON .PDF .XLS` |

The patch loads modified LBX copies from `150/lbx/` instead of replacing the original ones: the configuration maps each
LBX name to a path, there is no folder search (verified live, section 8.9).

## 4. EXE structure (verified: own LE parser `exediff.py`, `watcomdbg.py`, byte probes)

| | 1.31 | 1.40b23 | 1.50/1.51 |
|---|---|---|---|
| File | 2,612,010 B | 2,644,842 B | 3,398,533 B |
| LE layout | obj1 base 0x10000 size 0x158695 (345 pages), obj2 base 0x170000 | obj1 size 0x160695 (353 pages), obj2 base 0x178000 | **same as 1.40b23** (373 pages, entry point, both object sizes) |
| LE data end | 2,102,981 | 2,135,813 | 2,135,813 |
| Watcom debug block | 509,029 B appended | same 509,029 B | **kept: the first 509,029 B after the LE data equal the 1.40b23 block byte for byte** |
| Extra tail | none | none | **753,691 B after the debug block** |

So 1.50 is built **on the 1.40b23 binary** (same LE layout and debug block) with a changed code/data image and a new
appended blob. The debug block is no longer the last thing in the file; it is intact and ends at file offset 2,644,842:
`watcomdbg.py ORION150.EXE --end-offset 2644842` reads it (verified 2026-12-15: 8,598 globals, the same counts as
1.40b23; without the option the tool says to pass it).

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

**Update 2026-12-15 (issue #76):** `openmoo2-tool import detect` now hashes `ORION150.EXE` and reports
`community_patch_build` (`1.51` for the SHA-256 in section 3, `unknown` for any other file), `community_patch_folder`
(`150/ENABLE.CFG` present) and `community_patch_overlay_lbx` (24 `*.LBX` in `150/lbx` of the 1.51 add-on). The edition stays
`installed-1.31-en` (the LBX data are the 1.31 ones; the patch is a pure add-on and its overlay is not imported). The 3
differing files (370 match) are the same on a plain 1.31 English install, so they do not come from the patch.

## 7. Follow-up RE scope (proposal)

1. EXE diff classification 1.40b23 -> 1.50 (1,841 + 78 ranges): Ghidra project for `ORION150.EXE` as for 1.40b23, group
   the ranges into hooks, rule fixes and data edits (medium, about 1 agent-day).
2. The appended extension: header, loader, call interface from the LE code, Lua API list (large, 2 to 3 agent-days).
3. Compare the 24 main-folder LBX with 1.31 (record level; text, stat and picture changes) and the `PARAMETERS.CFG`
   defaults against the 1.31 rule tables (small to medium).
4. Save format change (1.50.25) and the `ORION2.CFG`/`ENABLE.CFG` mod mechanism (small).

## 8. Results of issue #66 (2026-12-13 to 2026-12-15)

Static results come from own parsers on the files and a disassembly of the 1.50 code object with the extension
relocated the way the loader does it (local only, never committed). Live results come from headless DOSBox runs of
`ORION150.EXE` on a copy of the English 1.31 install (`original/install/1.50-en`, headless instances 5 and 6, DOSBox
Staging 0.83.1, test config, 2026-12-14/15). Configuration experiments used a `150/USER.CFG` on the per-instance
overlay drive, so the install stayed untouched. Addresses are 1.40b23/1.50 VAs (code object 0x10000, data object
0x178000); own names with the prefix `v150_` are listed in `labels.csv`.

### 8.1 Format of the appended extension (verified: tool result and loader code)

The tail after the kept debug block (file offset 2,644,842, 753,691 B) is:

| Offset in the tail | Size | What |
|---|---|---|
| 0 | u32 | size of everything after this 12-byte header (753,679) |
| 4 | u32 | length of the header text (77) |
| 8 | u32 | start of the image, counted from offset 12 (271,623) |
| 12 | text | three zero-terminated strings (version, product, "loaded on startup" note) |
| 12 + text | 24,686 x 11 B | relocation records `u8 type, u8 site space, u8 target space, u32 site offset, u32 target offset` |
| 12 + image start | 482,056 B | the extension image (i386 code and data of a GCC 10 build with Lua 5.3.2) |

Spaces: 0 = extension image, 1 = EXE data object, 2 = EXE code object, each as an offset from the run-time base of
that space. The loader writes `base[target space] + target offset` into the site (type 0) or that value minus the
site address (type 1); it never reads the old site bytes. A type-1 site is the displacement of a `call`/`jmp`, so the
CPU lands 4 bytes after `base + target offset`: the records carry the destination minus 4 (verified live: all 1,277
game-to-extension sites point to image + offset + 4). Record counts by (type, site space, target space):

| Records | Meaning |
|---|---|
| 18,302 (0,0,0) | extension-internal absolute addresses |
| 1,357 (0,0,1) | extension reads/writes game globals (absolute data addresses) |
| 2,513 (0,0,2) | absolute code addresses used by the extension (among them the instruction operands it rewrites from the configuration, section 8.4) |
| 1,168 (1,0,2) | calls from the extension into game routines |
| **1,277 (1,2,0)** | **game call/jump sites redirected into the extension**; in the file they hold displacement -4 (a placeholder) |
| 46 (0,2,0) | absolute extension addresses stored in game code |
| 22 (0,2,1) | game code operands moved to other data-object addresses |
| 1 (0,1,1) | one data-object pointer to another data-object address |

### 8.2 The loader (verified: static reading, confirmed by the patch's own log)

- `main` (0x10018) starts with a call to `v150_loader_entry` (0x169722, in the 1.40 code cave) instead of its jump.
  The stub pushes five message strings and three constants (with the call-over-string trick) and calls
  `v150_ext_loader` (0x169580), then jumps to the original continuation of `main`.
- `v150_ext_loader` opens its own EXE (`argv[0]`, read-only), seeks to the **fixed offset 2,644,842**, reads the
  12-byte header, allocates the rest on the C heap, reads it, and fails with a fatal message if any step fails
  (file-open, seek, read and allocation messages; two cdecl-to-register thunks `v150_read_thunk` 0x16954e and
  `v150_seek_thunk` 0x169566 wrap the run-time library calls).
- Run-time bases: the code base is its own return address minus 0x1d (the call sits at code offset 0x18); the data
  base is the dword at code offset 0xbd (an instruction operand that holds a data address) minus 0x99. So the loader
  needs no help from the extender. The image base is `buffer + image start`.
- It applies all relocation records, then calls the extension start routine (image + 0x22a26) with (argc, argv, image,
  image size, data base, code base).
- The patch writes `ORION2.LOG` (overlay drive): "sections .bin=0043f53f .data=00396000 .text=00234000" = image, data
  and code bases at run time; the data/code bases equal the DOSBox linear placement measured by `ruletables.py live`.
- 151 calls of the game's fatal-error exit routine (0x126487) now go to `v150_fatal_exit_hook` (0x16957b), a jump into
  the extension; that handler checks the return address against four start-up call sites and then ends in its own
  error routine (hypothesis: logs the message to `ORION2.LOG` before exiting).

### 8.3 Call interface between the game and the extension (static)

- **Game to extension:** 1,277 sites. 747 are existing calls whose target moved into the extension (same opcode, new
  displacement), 336 are new calls written over other instructions, 135 new jumps (detours) and a few in the cave.
  The targets are small hand-written stubs: they redo the replaced instructions, keep the game's register state
  (`pusha`/`popa`, or the Watcom register convention EAX, EDX, EBX, ECX) and call GCC-compiled C functions.
- **Extension to game:** 1,168 relative calls into game routines, through small cdecl-to-register thunks where the
  game routine takes register arguments; the extension image starts with a setjmp/longjmp pair in the register
  convention.
- **Shared state:** the extension reads and writes game globals by absolute address (1,357 records) and keeps its
  own data in the image (flags, configuration values, Lua state).
- **Run-time code patching:** besides the relocation, the start routine writes configuration values into
  instruction operands of the game (section 8.4).

### 8.4 What the patch changes at start (verified live)

Method: `ruletables.py live 8091 --build 1.50 --also 1.40b23` and a dump of both objects at the main menu and in a
started game, compared with the file and with the same dump of the unpatched 1.40b23 (instance 6).

- **Rule tables:** every table catalogued in `ruletables.py` holds the **1.50 file values** in memory, at the main menu
  and after a new game was started (all 66 bytes where the 1.50 file differs from 1.40b23 hold the 1.50 value).
- **Rewritten at start:** the food-per-farmer block is doubled (0,0,0,2,2,4,4,2,4,6 instead of 0,0,0,1,1,2,2,1,2,3:
  the 1.50 rules count food in half units, the configuration says the same), 5 bytes of two AI/stock race definition
  tables of the race customisation module (data 0x1801c8, 0x180a71..0x180ae1) change, one rendering flag is cleared.
- **62 instruction operands** (73 bytes) are rewritten from the configuration (code bytes that equal 1.40b23 in the
  file but hold other values live), e.g. screen fade speed 10 -> 25, cloak animation speeds 1/2 -> 2/4, boarding and
  self-destruct routines (18), Antaran ship design builders (16), a monster design builder (2), AI personality setup
  (5), fighter garrison strength 10/4/6 -> 5/2/3, a spy roll threshold 60 -> 80, two branch switches in colony
  creation (`jne` -> `jmp`), ship order limits.
- **When:** all of this happens at program start; the code object is byte-identical between the main menu and a
  started game.
- **Proof that the configuration drives it:** a `USER.CFG` on the overlay with `screen_fade_speed = 30`, one building
  cost changed (60 -> 70), the space of the first starbase hull (400 -> 444) and one food value (2 -> 4) gave exactly
  these values in memory after a restart (instruction operand 0x1e, buildings record 35, hulls record 6, food block
  entry 3).

So the 1.50 file values are the defaults, and the configuration (built-in defaults of the extension, `ORION2.CFG`, the
enabled mods, `USER.CFG`) overwrites the tables and operands at every start. The patch writes the merged
configuration to `EXTRACT.CFG` (3,713 lines, 22 sections) on each start.

### 8.5 Classification of the 1.40b23 -> 1.50 code diff (static, automatic)

1,841 ranges (gap 2): 747 retargeted calls and 7 retargeted jumps into the extension, 336 new calls and 135 new jumps
into the extension (hooks written over other code), 2 other relative sites, 2 absolute extension addresses, 16 ranges
in the cave (loader), and **596 ranges with in-place edits** (585 without any extension relocation, 11 next to an
absolute extension address):

| Edit kind | Ranges | What |
|---|---|---|
| fatal exit redirected | 151 | calls of the fatal-error exit routine -> `v150_fatal_exit_hook` |
| other call/jump retargets | 52 | 29 call retargets inside the game (mostly the end-of-turn order, section 8.7), 23 jump target changes |
| changed constants | 120 | immediate values and structure offsets (examples below) |
| instructions removed | 77 | bytes replaced by `nop` |
| branch changes | 69 | conditions changed or turned into unconditional jumps |
| rewrites | 127 | other instruction sequences |

Ranges of all classes by area (module of the routine, in own words; 132 modules in all): tactical combat (setup,
fire, missiles, movement, specials, AI, drawing; about 550), colony calculation, buildings and planet screens (about
240), network play (93), ship design (82), main screen and menus (76), research (59), leaders (58), ship setup (47),
animation and file helpers (44), fleets (35), random events (32), turn processing (25). Examples of changed constants: the
missile stack limit in combat setup 30 -> 99, four bomb-hit comparisons now test one value, a colony value
multiplier in the AI planet evaluation halved (75 -> 38, 150 -> 75), three new-game default bytes (among them the
tactical-combat-off flag 1 -> 0, so tactical combat is the default: static), a larger part of the player record in
two network messages (offset 0x117 size 0xd4 -> offset 0xc4 size 0x127; buffer limits changed with it), a ship-record
test moved from byte +0x31 (== 0) to byte +0x1f (== 0xff) at nine places.

### 8.6 Data-object diff 1.40b23 -> 1.50 (78 ranges, static)

| Group | Ranges | What |
|---|---|---|
| file names and version | 16 | the settings file `MOX.SET` becomes `150.SET` (1.50 keeps its own settings), other names with the "MOX" prefix get "150", the version text becomes "1.51" |
| rule tables | 41 | `ruletables.py diff 1.40b23 1.50`: tech tier records 75-82 cost 15,000 -> 25,000; 5 tech flags; weapons: mostly the strategic damage pair (+24/+25, see 8.10) and two tactical damage pairs; starbase hull space 300/600/1,200 -> 400/800/1,600; cloak exclusion groups of three specials |
| leader skill data | 2 | two values in the leader skill table |
| starting relations | 1 | one race pair 0 -> -12 |
| help index lists | 18 | four u16 lists of help topic ids reordered (and their sizes): hypothesis, sorted to match the changed texts |

### 8.7 End-of-turn order (static)

The turn routine calls its steps in a fixed list. 1.50 changes the list: an extension step runs first; the first of
the two colony recalculations moves from after the out-of-range ship check to right after spies, before player and
colony changes are applied; the evolution upgrade step moves from the start to after the battle search; the ship experience step is replaced by an extension
step after the random event roll; the per-player random leader offer runs through the extension. Effect for players
(hypothesis): production and research use freshly computed colony values, and evolution happens after combat.

### 8.8 Lua API (static)

Lua 5.3.2 with only the base, table, string and debug libraries (no io, os, package, math, utf8; no `loadfile` or
`dofile`): the scripts cannot touch files. Six registration tables, 64 functions:

| Table | Functions |
|---|---|
| core (11) | `msgbox print tostring tonumber random set_seed get_seed get_conf get_game get_memory_used get_milliseconds` |
| game state, mostly read (17) | `get_player_techs get_player_fields get_player_hyper_advanced_progress get_players get_pop_race_info get_ships set_ships del_ships get_queued_ships get_stars get_coordinate_distance_of_stars get_planets get_colonies get_pop_info_of_colony get_buildings_of_colony get_build_queue_of_colony get_leaders` |
| raw records (5) | `rget_techs rget_fields rget_starting_fields rget_picks rset_picks` |
| raw records, write (3) | `rset_techs rset_fields rset_starting_fields` |
| map and records, write (23) | `set_player_techs set_player_fields set_stars add_stars del_stars randomize_star upgrade_star_guarded_by_monster set_planets add_planets del_planets set_game` and `rget/rset/rdel/radd` for ships, leaders, nebulae, players |
| combat (5) | `get_combat_info get_combat_ships get_active_combat_ship get_combat_ship_weapons get_combat_ship_specials` |

The core and read tables are registered for every script, the write tables in the load and new-game contexts, the
combat table in a combat context (hypothesis from the registration code). Scripts come from the configuration
(`main.lua`, `pregame_script`, `newgame_postprocessor_script`; the patch ships `MAIN0..9.LUA`). Other name tables
in the image map the configuration keywords (about 120 lists of field, item and section names).

### 8.9 LBX files and the overlay order (verified live)

The configuration maps every LBX name to a path: `name.lbx = \150\lbx\FILE.LBX;` uses the patch copy, `= 0` the
original file in the game folder, a leading `?` makes the entry optional. `ORION2.CFG` sets the main-folder copies;
`USER.CFG` is applied last. Live check: with `racesel.lbx = 0;` in `USER.CFG` the race selection screen showed the
original button picture again (one label spelled as in 1.31) while the 1.50 description text stayed. So there is no
folder search: the mapping decides.

Entry-level comparison with 1.31 (English install; counts only):

| File | Entries 1.31 / 1.50 | Differing entries |
|---|---|---|
| `COLSYSDI` | 66 / 66 | 3 |
| `COMBAT` | 90 / 90 | 1 |
| `DESIGN` | 72 / 72 | 3 (one picture inserted at 44, the following shifted) |
| `INFO` | 26 / 26 | 2 |
| `NEWGAME` | 30 / 33 | 3 pictures inserted after entry 22 (new choices), the rest shifted |
| `RACESEL` | 138 / 138 | 6 |
| `SHIPNAME`, `TECHNAME` | 1 / 1, 6 / 6 | 1 each (text corrections) |
| `en/ESTRINGS HESTRNGS RSTRING0` | 1 each | 1 each |
| `en/EVENTMSE` | 152 / 152 | 23 |
| `en/HELP` | 17 / 17 | 10 |
| `en/MAINTEXT` | 14 / 14 | 11 |
| `en/SKILDESC`, `en/TECHDESC` | 2, 4 | 1, 3 |
| `de/es/fr/it` `ESTRINGS` / `EVENTMSE` | 1 / 152 | 1 / 95-99 (vs the 1.31 install of that language) |

### 8.10 Configuration vs our rule tables (verified: values compared)

The configuration sections mirror our rule tables column by column; with the default configuration every value
equals the 1.50 file value (`EXTRACT.CFG` compared with `ruletables.py`):

| Configuration keyword | Our table / block | Result |
|---|---|---|
| `hull <name> = 14 values` | `hulls` (all 14 columns in our order) | equal to 1.50; vs 1.31 only the starbase space differs |
| `building <name> = id tech cost upkeep f14` | `buildings` | equal (48 rows), also vs 1.31 |
| `shield`, `computer`, `drive` (speed full/empty + parsecs), `fuel_cells`, `armor` | `shields`, `computers`, `engines`, `fuel_cells`, `armor` | equal, also vs 1.31 |
| `weapon <name> = number tech kind sub space cost mods dmg_min dmg_max smin smax flags` | `weapons` | the last pair is our `b24`/`b25`: the patch names them strategic damage minimum/maximum (hypothesis for our column names) |
| `tech_field <name> = id prev tech1 cost level` | `tech_tier_cost` | cost and level equal 1.50 (82 rows); 74 also equal 1.31 |
| `pop_climate`, `production_worker_base`, `pop_bonus_subterranean`, `pop_max` | `climate_pop_percent`, `mineral_output`, `subterranean_pop`, `planet_size_arrays` (last 5) | equal |
| `food_farmer_base` | `climate_food` | twice our values (half-food units) |
| `race_pick`, `antaran_fleet`, `ai_ship_design`, `ai_race_variant_table`, `race_personality` | RACESTUF pick costs, `antaran_fleet`, `ai_ship_design`, `ai_race_roll`, `temper_*` | not compared value by value yet |

This is an independent confirmation of our column layout; the 1.50 keywords are a useful name list for the columns
still named `f*`/`b*`.

### 8.11 Save format of 1.50 (verified on one save each)

- A 1.50 save (`SAVE1.GAM`, new game, turn 1) is **223,107 B**; 1.31 saves are 208,000 B. The first 208,000 B follow
  the 1.31 layout (the u16 counts at 0x25B, 0x162E7, 0x17AD1, 0x1AA0C and 0x21F56 and the star table read as in
  `formats/save.md`).
- **Appended block** (15,107 B here) at offset 208,000 (verified: parsed to the last byte, 2026-12-15). Layout: `u32 0x12e`,
  `u32 0`, one chunk `u32 length (1) + 1 byte (0)`, then records `u32 id, u32 length, payload`:

  | Id | Length | Payload |
  |---|---|---|
  | 1, 2 | 4 | version text "1.51" (two copies) |
  | 3, 4, 5 | 1 | one byte each, 0 here (flags, meaning unknown) |
  | 6 | 9 | nine small values (4,4,3,2,2,0,0,0,0 here) |
  | 7 | 0 | empty |
  | 8 | 16 | zeros here |
  | 9 | 14,977 | **snapshot of the active rule data**: first the start-up rule values (many equal the configuration's rule tables and ranges of the EXE's data object, found by byte search), then the strings of the started configuration (mod name, description, format strings, the LBX name mapping with `\150\lbx\...` paths) |
  | 10 | 1 | one byte, 1 here |

  Hypothesis: the game stores the rules it was started with so that a loaded game keeps them and can offer the
  loaded-configuration prompt; the string part shows the 1.50 file mapping of text and picture archives.
- Loading: in 1.50 the load list shows a 1.31 save with "no description" and a garbage date, and LOAD on it did
  nothing; the 1.50 save loaded with the same clicks (observed once, 2026-12-15). **1.31 loads a 1.50 save** (verified
  2026-12-15, headless, copy of the new-game turn-1 save in the overlay of an unpatched 1.31 English install: listed with
  its stardate, loaded and showed the home-star-name prompt and the normal main screen; the appended block is ignored).
  Only turn 1 was tried; a later save with 1.50-only rules would still run on 1.31 rules (hypothesis).
- Save names stay `SAVEn.GAM` (shared with 1.31 in the same folder); settings go to `150.SET` (553 B, as `MOX.SET`).
- Mod enabling: `150/ENABLE.CFG` lists `enable <mod id>;` lines (default `150`), included by `ORION2.CFG`; mods are
  found under `scan_mods = \150\mods` by their `mod_id`; `USER` is enabled last.

### 8.12 Mapping to the catalogue in `community-patches.md`

Only the entries this RE found evidence for (static = code/data read, live = seen in memory):

| Catalogue | Evidence | Status |
|---|---|---|
| B20 (cloak interplay) | exclusion groups of three specials set (data) | static, values live |
| B24 (satellite/starbase table) | starbase hull space 300/600/1,200 -> 400/800/1,600 | static, values live |
| B26 (hyper-advanced cost) | tech tier records 75-82 cost 15,000 -> 25,000 | static, values live; record meaning hypothesis |
| B29 (strategic combat mismatches) | strategic damage pair of 16 weapon records changed, 13 of them now equal the tactical damage (38 of 46 records equal, 24 before) | static, values live |
| B35 (missile stacks up to 99) | combat setup limit 30 -> 99 | static |
| B38 (flyer values) | tactical damage of two weapon records changed | static, values live; which record is which: hypothesis |
| B7 / B12 (order of turn steps) | colony recalculation added before production; evolution after combat | static, effect hypothesis |
| C/E switches (configuration) | 64 operands rewritten from the configuration, e.g. `screen_fade_speed`, `anim_speed_cloak` | live, two verified by value |
| D (food in half units) | food block doubled at start | live |

### 8.13 What Modern could offer as options (#15; Classic never takes them)

1. The 1.50 rule-table values as one optional preset: hyper-advanced tier cost, starbase hull space, strategic damage
   values, flyer damage, cloak exclusions, tech flags (each a separate option in our rule tables).
2. Half-food units (allows the patch's half values for food bonuses).
3. Recompute colony values before production in the turn order; evolution after combat.
4. Missile stack limit 99.
5. The configuration-driven switches of the catalogue (sections C/E of `community-patches.md`), mapped to our own
   rule-table names, not to the patch keywords.
6. Data-driven LBX overlays per mod (our own mapping file, never the patch's).
7. A Lua-like scripting hook for new-game/map generation, sandboxed the same way (no file access).
8. Fatal-error log file (`ORION2.LOG`-like) - already covered by our logging concept.

### 8.14 Open points

- The 273 rewrites, branch changes and removals are mapped to catalogue areas ([`patch-150-edit-map.md`](patch-150-edit-map.md)),
  not decoded one by one (old versus new behaviour).
- The extension's hook stubs (about 470 targets) are not named; the configuration keyword is known for about 45 of the
  rewritten operands (section 8.15), unresolved for the rest.
- The appended save block: meaning of records 3 to 8 and 10 (flags and small values); whether a later 1.50 save with
  changed rules loads correctly on 1.31.
- The 1.50 network message layout (larger player-record part) and the ship-record field change (+0x31 -> +0x1f).

### 8.15 Configuration keyword behind the rewritten operands (static, hypothesis; issue #76)

Method: the extension keeps a table of 64-byte records, one per configuration keyword (name pointer at +0, the storage
of the parsed value at +20, size in bytes at +32 and more). At start the extension code copies values from that storage
into game code operands (a patch routine takes the operand's code address and the value). The relocation records of the
extension list every code address the extension uses, so for each rewritten operand the nearest preceding storage read
names the keyword (or the record whose storage block contains the read value, for structured keywords). The patch's
keyword names are its own identifiers (not game text). Resolved by this method: 45 of the 62 operand groups; two were
already verified by value (screen fade speed 10 -> 25, cloak animation speeds).

| Keyword (record) | Operands | Old -> new (hypothesis for the meaning) |
|---|---|---|
| `screen_fade_speed` | 1 | 10 -> 25 (verified) |
| `anim_speed_cloak` | 2 | 2 -> 4 and 1 -> 2 (verified) |
| `board_range` | 8 operand groups in boarding checks (about 14 bytes) | range 4 -> 12 and a mode 1 -> 3; the order of the operands matches the boarding-range switch of the catalogue (D26) |
| `ship_communication_range` | 2 | 5 -> 6 and 2 -> 3 |
| `spy_roll_success_threshold` | 1 | 60 -> 80 (matches the catalogue's spy threshold, D28) |
| `first_pop_to_production` | 2 | two `jne` turned into `jmp` in colony creation (branch switches) |
| `ground_defense` (record fields) | 5 | fighter garrison strength 10/4/6 -> 5/2/3 and nearby ground-defence constants |
| `race_pick` (fields) | 5 | pick-cost constants 1/2/20/40/25 -> 2/4/25/50/20 (pick valuation, D4) |
| Antaran ship design builders (frigate, destroyer, cruiser, battleship, titan; offensive/defensive records) | 16 | colour/value bytes 0x0f/0x01 -> 0x10 and weapon-slot setup; the five tiers and the avenger monster design each have a record |
| `lander_ship_cost` | 1 | 0 -> 100 |
| `missile_ammo_x2`, `fixed_research_cost`, `missile_base_ammo_basis`, `growth_rate_bonus`, `council_frequency`, `menlo_research_points`, `freighters_cash_bonus`, `skill_cost_commando` | 6 | several keywords share one operand's candidate list: the exact pairing is not resolved; the old/new values (5 -> 2, 1 -> 0, 9999 -> 1,000,000, 5 -> 0, 150 -> 0) point to missile ammo (D22), the research-cost fix (D13), a council frequency, the freighter cash bonus (D16) |

Unresolved (about 17 operand groups, all hook-like pairs such as a call target replaced by a stub address and four
fixed constants): the extension writes them from code paths that do not read a keyword storage directly (for example
through helper tables); next step is to trace the helper that the extension's start routine calls for them.
The full per-operand list with VAs is local only (`local/tmp/patch150-re2/opmap2.json`).
