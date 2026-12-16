# Community tools of the 1.50 project: map generator, Lua scripting, installation (research, 2026-12-13)

Status: **everything here is a community claim read from public pages and is a hypothesis. Nothing was verified in
the running original.** Text is in our own words; option, function and field names are quoted as short labels. No
binaries were downloaded or run. Refs #16. Context: [`community-patches.md`](community-patches.md),
[ADR 0001](../decisions/0001-reference-edition-and-import-sources.md).

Sources (authors: the "MOO2 1.50 Project" team, copyright notice 2016-2026 on their pages; mapgen credit to TF8,
Lua credit to Epirasque, both from the patch manual credits quoted in `community-patches.md`):

- [M] Map generator reference, https://moo2mod.com/mapgen.html (loaded)
- [L] Lua scripting reference, https://moo2mod.com/doc/150/scripting.html (loaded, page dated 2024-03-30)
- [I] Installation, https://moo2mod.com/doc/dist/installation.html (loaded)
- [V] Version check, https://moo2mod.com/doc/dist/check_version.html (loaded)
- [H] Version history, https://moo2mod.com/doc/history/versions.html (loaded)
- [P] Start page, https://moo2mod.com/ (loaded; links to the pages above and to the 1.51 manual)

**Important limit of the sources:** none of these pages documents the internals. [M] lists switches only; it gives no
star counts, placement algorithm or distribution tables. [I] does not describe how the launcher detects installs
(no registry keys, no checked files). The linked 1.51 manual (`manual/MANUAL_150.html`) and `parameters.html` were
not read for this document (out of scope of the three given pages; candidates for a follow-up). Where the task asked
for facts the pages do not give, this document says so instead of guessing.

## 1. Map generator ("mapgen")

### 1.1 What it is

An integrated, switch-driven generator and post-processor of the galaxy and the home systems. Switches are written as
`mapgen <switch> = <value>;` lines (configuration/script syntax). Its roots are the 1.40b23 command-line switches
(`/nonebula /nowh /nobh /noorion /nosplint /minstart /hugestart /richstart /goodstart /planets=`), which [H] says came
with b23 (2006) together with the Cluster galaxy shape. In 1.50 these were extended by many `-t*`, `-s*`, `-m*` and
`-b*` switches. Slash switches look like the 1.40 set; dash switches are the 1.50 additions (observation).

### 1.2 Options (all described as default off unless noted)

Galaxy switches ([M]):

| Switch | Effect (paraphrase) |
|---|---|
| `/nonebula`, `/nowh`, `/nobh` | no nebulae / wormholes / black holes |
| `/noorion` | no Orion system and no Guardian |
| `/nosplint` | no splinter planets unless one is guarded by a monster |
| `/monsters` | preferred monster count; default 255 means "random between 0 and 255" |
| `-ttoxic` | toxic planets become radiated |
| `-tupoor` | huge ultra-poor planets become poor, other ultra-poor become abundant |
| `-tlowg`, `-theavyg` | low / heavy gravity becomes normal |
| `-ttiny`, `-tsmall` | tiny becomes small/medium/large at random (medium if `-tsmall` also set); small becomes medium |
| `-sarti` | artifact planets stay but give no techs |
| `-shero` | stars holding a hero become brown; brown stars without hero become red |
| `-smarooned`, `-snatives`, `-ssplint` | marooned leader becomes pirate cache; natives become gold deposits; splinter becomes gem deposits |
| `-mgrav` | guarded rich/ultra-rich planets get gravity from the classic gravity table |
| `-mterraform` | guarded desert/tundra planets with natives become swamp |
| `-mmonst` | all guarded planets get normal gravity; guarded rich/ultra-rich (not Gaia) become terran |

Home-system switches ([M]):

| Switch | Effect |
|---|---|
| `/planets=#` | minimum planets per home system incl. the homeworld, 1 to 5, default 3, out of range falls back to 3 |
| `/minstart` | the free planet nearest the sun yields at least 2 per worker for a normal-gravity race |
| `/hugestart`, `/richstart`, `/goodstart` | that same planet becomes huge / rich / ultra rich with the homeworld's gravity; `/richstart` is ignored if `/goodstart` is set; the four switches stack |
| `-tflathw` | free home-system planets become abundant; sizes assigned large, large, large, medium; toxic/radiated become barren, Gaia becomes terran; gravity follows the homeworld (heavy homeworld: others normal except one heavy) |
| `-tfixedhw` | implies `-tflathw`; fixed set: large abundant swamp, large abundant arid, large poor tundra, medium poor terran |
| `-tgaia` | does not imply `-tfixedhw`; fifth planet becomes a small poor Gaia (medium poor terran for Free-research, Water-dweller, Pollution-proof races) |
| `-thugehw`, `-trichhw` | first free planet becomes huge / rich |
| `-tgoodhw` | implies both and also terran (the page spells one switch as `-trichw`, probably a typo) |
| `-bshowring=#` | planets within # parsecs of the homeworld are visible from the start (no default or range given) |

Other facts: the page shows portraits of the 11 races only as decoration; it names no star counts per galaxy size.

### 1.3 What it reveals about the original's own galaxy generation (hypotheses)

The page never describes the original generator. What the switch list implies about it:

- **H-MG1 Separate feature passes.** Nebulae, wormholes, black holes, Orion/Guardian, splinters and monsters are
  independent features that a patch can drop individually. Hypothesis: the original generator places each as a
  separate pass or flag. Verify: generate many 1.31 galaxies with fixed seed (if the seed is controllable) and check
  which features co-occur; find the placement routine in Ghidra by searching for the star-type constants.
- **H-MG2 Monster count is random 0..255 by default.** The default value 255 of `/monsters` is described as "random
  0 to 255", which suggests a count or probability byte rather than a table per galaxy size. The cap is surely far
  lower in practice (limited by guarded systems). Verify: count monsters over many generated galaxies per size and
  look for the byte in the generator code.
- **H-MG3 Guarded planets have special rules.** `-mgrav`, `-mterraform`, `-mmonst` mention a "classic gravity table"
  for guarded rich/ultra-rich planets, natives on desert/tundra, and terran/Gaia exceptions. Hypothesis: the original
  assigns guarded systems (monster, Orion guard, artifacts, natives) in a second pass that overrides normal planet
  generation. Verify: inspect guarded planets over many galaxies (gravity vs. richness, climate vs. natives).
- **H-MG4 Planet properties are independent tags.** Size (tiny..huge), richness (ultra poor..ultra rich), gravity
  (low/normal/heavy), climate (toxic, radiated, barren, desert, tundra, swamp, arid, terran, Gaia...) and specials
  (artifacts, natives, marooned leader, splinter, hero star colour) are separate fields. Fits the Lua planet and star
  tables in section 2.
- **H-MG5 Star colour encodes specials.** `-shero` ties a hero to brown stars and brown-without-hero to red stars.
  Hypothesis: the original gives some stars a hero as a special, the star colour is a separate attribute; brown stars
  are where hero specials appear in the original. Verify by reading star colour against the leader/hero list on
  generated maps (the 1.31 galaxy view shows star colours).
- **H-MG6 Home systems.** The default minimum of 3 planets per home system (range 1 to 5) is a patch statement; the
  original is described elsewhere ([S4] in `community-patches.md`) as sometimes having only the homeworld plus few
  planets, so "min 3" is likely a patch default, not the original rule. The `-tflathw` size order and the fixed
  layout are patch layouts, not original rules. The mention of "the unoccupied planet closest to the sun" and
  "the fifth planet" suggest home systems hold up to 5 planets in orbit slots (also matches Lua `orbit` field).
  Verify: count planets and slots in home systems over many 1.31 games.
- **H-MG7 Not available from the page:** star counts per galaxy size, placement rules (distance, density), planet
  counts per star, special frequencies. These must be found by RE (generator code) or by statistics over many
  generated 1.31 galaxies. The Lua universal context (section 2) and the `rget_*` raw API suggest the 1.50 patch can
  enumerate all stars/planets, which would make a statistics run easy **in the 1.50 build** (comparison build only;
  reference remains 1.31).

How to verify in the running 1.31 (plan, not done): start N new games per galaxy size with the headless DOSBox
setup, dump the galaxy from memory after generation (stars, planets, specials) using the REST API memscan, and tabulate.
Needs a known memory layout first (see section 2.4).

### 1.4 Generator features that fit remake options

Candidates (all optional, default off in the faithful mode): remove nebulae / wormholes / black holes / Orion;
monster count limit; no splinter worlds; home-system minimum planet count (1 to 5); stronger first free home planet
(rich, huge, ultra rich); "flat" or fixed home systems for balanced multiplayer; visibility ring around the
homeworld; planet normalisation (gravity, size, toxic, ultra poor); special replacement (natives, marooned,
splinter, artifacts); Cluster galaxy shape (1.40). Recommendation: implement the generator as a pipeline of
separately switchable passes, mirroring the original's structure once known, so that every switch above becomes a
pass option and faithful mode runs none of them.

## 2. Lua scripting

### 2.1 Facts from [L]

- Added in patch 1.50.7, called experimental by the authors; the original game has no scripting. Scripts cannot be
  interrupted (an endless loop needs a crash and restart).
- Language: a modified Lua 5.3. All numbers are integers; division by zero raises an error; `^` unsupported;
  `require`, `loadfile` and the whole math library are removed; `tostring` and `print` differ from standard (`print`
  writes to the game log `ORION2.LOG`).
- Loading: on the main screen, keys 0 to 9 run `MAIN0.LUA` to `MAIN9.LUA`; config parameters
  `newgame_postprocessor_script` and `pregame_script` take semicolon-separated file lists that accumulate.
- Contexts: **player** (main-screen keys; only observable objects returned, only owned objects modifiable),
  **universal** (right after new-game generation, or on the main screen with the "Lua cheat" enabled; full access),
  **pregame** (before race selection; only config and game settings exist), **combat** (during tactical combat).
  No general event hooks are documented: scripts run at fixed points (new game generated, before the game, key press,
  in combat), not on events such as turn end.
- API groups: utility (`get_conf`, `get_game`, `print`, `msgbox`, `get_milliseconds`, `get_memory_used`,
  `collectgarbage`, `get_coordinate_distance_between_stars`); players (`get_players`, `get_current_player_id`,
  `get_player_techs`, `get_player_fields`, `get_player_hyper_advanced_progress`, setters for techs and fields);
  stars and planets (get/set/del/add); colonies (`get_colonies`, `get_pop_info_of_colony`, `get_buildings_of_colony`,
  `get_build_queue_of_colony`; read only); ships (`get_ships`, `get_queued_ships`, `del_ships`); `get_leaders`;
  combat (`get_combat_info`, `get_active_combat_ship`, `get_combat_ships`, `get_combat_ship_weapons`,
  `get_combat_ship_specials`). From 1.50.18 an experimental "raw" API (universal and pregame only) with
  `rget_/rset_` for ships, leaders, nebulas (also add/del), players, techs, fields, starting fields and race picks.
- Data model ([L]): player table by id (name, traits, spies, population in transit); tech table by tech id with state
  0 unacquirable, 1 acquirable, 3 researched; tech-field table by field name with state 0 unavailable, 1 available
  later, 2 researchable now, 3 researched; star table by star id (name; the Antares star is excluded) plus an array
  of ids; planet table by id (fields `star`, `orbit`); colony table (field `planet`); population table (`pop` array
  with `job`, `race2growth`, `race2extra` as per-mille values per race); ship table (`design` with `name`, `x`, ...);
  leader table (`name`, `title`, `xp`).
- Limits: Lua memory is capped (overflow fails the script with a message box and may crash a multiplayer game);
  garbage is not collected unless `collectgarbage()` is called; returned tables start at index 0, may have gaps and
  are not real arrays (no `ipairs`, no `#`); `get_conf()` without argument returns a huge table, pass a section name
  (for example `"weapons"`); distances: 30 units per parsec; ships under construction or refit are not listed and
  cannot be deleted.
- Sandboxing: no formal sandbox is described. Safety comes from removing file and module access (`require`,
  `loadfile`, no `io`/`os` mentioned), integer-only arithmetic, and context-dependent visibility and write rights.
  Persisting script state in saves is not described.
- Example scripts named: `MIRROR.LUA`, `RANDTECH.LUA` ([L]); [P] lists mods using it (tech-tree mods, a
  miniaturization report on key 4, an "artificial advisor" on key 7).

### 2.2 What this suggests about the original's data structures (hypotheses)

- **H-L1 Id-keyed record tables.** Stars, planets, colonies, ships, leaders, players are indexed by small integer ids
  (0-based, with gaps) rather than pointers: the original likely stores fixed-size record arrays in the save and in
  memory (typical for 1990s DOS games), and the patch exposes them by index. Gaps suggest "unused slot" markers.
  Verify: look for arrays of equally sized records in a saved game (stride analysis) and match the counts to the
  galaxy.
- **H-L2 Planet to star link by id plus orbit slot.** A planet has a star id and an orbit number; a colony has a planet
  id. Hypothesis: planets are a global array, each holding star index and orbit (1..5), colonies a separate array
  pointing at planets. Verify in a save: find a known colony, follow the planet index.
- **H-L3 Population as list of jobs.** Colony population is a list of units each with a job (farmer/worker/scientist)
  plus per-race growth and "extra" per-mille values: the original likely keeps per-colony race population counters and
  a per-unit or per-count job split. Per-mille precision suggests growth is stored as fixed-point or per-1000 values.
- **H-L4 Tech states.** Tech state values 0, 1, 3 (acquirable/researched) and field states 0 to 3 are probably the
  raw bytes of the original's tech status arrays (2 unused for techs in [L]). Verify in saves: tech arrays with
  values from {0,1,3} and field arrays from {0..3}.
- **H-L5 Ship design nested in ship.** A ship record points to a design with name and a coordinate `x`; combat ships
  have separate weapon and special lists, so design and ship-instance are distinct structures.
- **H-L6 Nebulas, leaders, picks, starting fields are separate tables** in raw access: matches separate save sections.
- **H-L7 Distance unit 30 per parsec** is a likely original map coordinate scale (galaxy coordinates are integers).
  Verify via star coordinates in a save and in-game distances.
- **H-L8 Integer-only Lua** fits the original being fully integer (fixed point, per-mille), which matters for a
  bit-exact remake: the remake should use integer arithmetic for rules.

### 2.3 Lessons for a remake modding API (short)

Fixed, documented script points (pregame, new galaxy, per-turn, combat) with context-dependent visibility
(observable vs. everything) prevent cheating by default; integer-only numbers and no file or module access are an
easy, deterministic sandbox; add memory and instruction (time) limits which the patch lacks (no interrupt);
expose real arrays (0-based gaps cause pain); version the API; keep script state in saves; run scripts only on the
host in multiplayer or make them deterministic.

## 3. Installation and install detection (input for #7)

### 3.1 What the pages say

- [I] **Steam** and **GOG** versions need no 1.31 update; both are described as already containing the community
  build 1.40b23 ([V], [H]; confirms ADR 0001). Installation location: a writable folder (the GOG note says not
  under Program Files; example `C:\GAMES\MOO2`). The launcher only "auto-detects" GOG and Steam installs ([P], [I]);
  if detection fails the user names the game directory and the DOSBox path by hand. No registry keys, library
  folders, manifests or checked files are documented (not covered by any loaded page).
- **Retail CD (Windows):** full install to a writable folder, copy all CD files over it skipping conflicts, remove the
  read-only flag, unpack the 1.31 patch (`MOO2-1.31.en.zip`, German `MOO2-1.31.de.zip`) over it, then run the 1.50
  installer. Order matters (1.31, then 1.50). Linux/macOS: copy CD files into a new folder, make writable.
- **Required state of the game folder** ([P], [I]): the complete game directory with all data files next to the EXE
  (reading from other places is not supported). Errors mention missing `info.lbx`, `credits.lbx`, `diplomse.lbx`
  (CD files not copied) and `techname.lbx` (DOSBox mount must be the game root); `sound.lbx` must be writable.
- **Version detection** ([V], by priority): title screen text (e.g. "Version 1.50.18"); release source (Steam/GOG =
  1.40b23); CD copies are probably 1.1 or 1.2; otherwise the `ORION2.EXE` size as a rough rule:
  <= 2612009 bytes: 1.1/1.2 (1.2 is 2598945 bytes, 1.1 smaller); 2612010 to 2617457: 1.31; 2644842: 1.40 (b23).
  No hashes are given. Cross-check with our own table in `original/README.md` (sizes claimed here are hypotheses
  until compared with our hashed copies).
- **DOSBox handling:** original DOSBox is needed (`DOSBox.exe` / `dosbox` / `Boxer Standalone` or `dosbox` on
  macOS); the launcher writes DOSBox settings; the file `150/dosbox.conf` overrides launcher settings; the game
  directory root must be mounted as a drive; DOSBox crashes at start are cured by output `surface`, lag on Ubuntu with
  OpenGL by `overlay`.
- **What the 1.50 patch adds / needs:** add-on only, "all original files are preserved" ([P]); copies the contents of
  its `patch` folder into the game folder (the folder with `ORION2.EXE`): a new `ORION150.EXE` (started instead of
  `ORION2.EXE`), a `150/` subfolder with `ENABLE.CFG` (enabled mods) and `dosbox.conf`, backups of build lists in
  `150-backups`, and (from the community-patches research) `ORION2.BIN`, config and Lua files. It also modifies
  some existing data: `sound.lbx` must be writable (the patch edits it; see also the 1.50 changelog in
  `community-patches.md`). Whether it edits other LBX files is not stated on these pages.
- **Language handling:** the 1.50 package supports English, German, French, Spanish and Italian editions of 1.31
  ([P]); history: German since 1.3, French and Spanish with 1.31, Italian in the later Spanish+Italian build, and a
  combined five-language build with language chosen in Game Settings ([H]). The pages do not explain how the
  launcher determines the language (probably from the 1.31 files or the installer variant; hypothesis).
- **Launcher:** installer binaries per platform (Windows, Linux, macOS), switches to "normal mode" after installing,
  creates a desktop shortcut; build lists are edited via a menu, not by hand; multiplayer on Windows may need an
  administrator start.

### 3.2 What our importer (#7) must detect and accept (derived requirements)

1. Accept a folder that holds the game data files (all `*.lbx`, save slots optional) regardless of which executable
   is present (`ORION2.EXE`, `ORION150.EXE`, a 1.40 EXE) and regardless of read-only flags.
2. Recognise versions by data hashes, not by EXE size or title screen (EXE sizes differ per patch level and the
   community patch makes the EXE ambiguous); use the EXE size and hash only as an informational hint. Use the sizes
   above as a sanity check against `original/README.md`.
3. Treat Steam and GOG installs as 1.31 data + 1.40b23 EXE; treat 1.50 installs as 1.31/1.40 data with a few
   changed files (`sound.lbx` and perhaps others: hash mismatch must not mean "invalid", but "patched variant" with a
   list of known patched hashes).
4. Ignore the patch's own files (`150/`, `150-backups`, `ORION150.EXE`, `ORION2.BIN`, `*.CFG`, `*.LUA`).
5. Detect missing mandatory files with a clear error naming them (the pages name `info.lbx`, `credits.lbx`,
   `diplomse.lbx`, `techname.lbx`) and tell the user a CD copy must be complete.
6. Auto-detect candidate folders for GOG and Steam on the three platforms; the mechanism of the community launcher is
   undocumented, so we design our own (library manifests of the Steam client, GOG install registry entries or
   folders) and verify it on real installs. Always offer manual folder choice.
7. Do not require DOSBox or any mount; the remake reads files directly. Tolerate a nested `MOO2` folder level (as in
   `C:\GAMES\MOO2`).
8. Accept disc images and installed folders (ADR 0001); a CD-only install may contain the data inside a game subfolder.
9. Language: detect the language set from the 1.3x data variants; English default; do not assume that every edition
   carries all five languages (older single-language builds exist).

## 4. Findings for README / skill (to merge into `original/README.md` and skill `moo2`)

- Community map switches show the original's galaxy contains independent features: nebulae, wormholes, black holes,
  Orion plus Guardian, splinters, monsters, natives, marooned leaders, artifacts, hero stars (hypothesis, [M]).
- Monster count default 255 = random 0..255 in 1.50 (hypothesis, unknown for the original).
- Home systems: min 3 planets by default in 1.50 (range 1 to 5); up to 5 orbit slots (hypothesis).
- Cluster galaxy shape and the first map switches come from 1.40b23 (2006), not from the original ([H]).
- Lua API data model: id-keyed 0-based tables for players, techs (states 0/1/3), tech fields (0..3), stars, planets
  (star + orbit), colonies (planet), population (job, per-mille race growth), ships (design), leaders (name, title,
  xp), nebulas; 30 coordinate units per parsec; integer-only rules (hypotheses for save/memory layout).
- Version detection by `ORION2.EXE` size claimed by the community: 1.2 = 2598945, 1.31 in 2612010..2617457,
  1.40b23 = 2644842 bytes; compare with our hashes.
- Steam and GOG = 1.40b23 EXE, no 1.31 patch needed; 1.50 needs the complete game folder and a writable `sound.lbx`.
- Gaps: install-detection internals, generator algorithms and counts are not published on the loaded pages; read
  `manual/MANUAL_150.html` and `doc/150/parameters.html` next, then verify by experiment in 1.31.

## 5. Third-party LBX and savegame tools (research 2026-12-13, refs #17)

Read as references for [`formats/lbx.md`](formats/lbx.md) and [`formats/save.md`](formats/save.md). Everything they
claim is a hypothesis. Sources were read on GitHub and on the editor's site; nothing was cloned into the repo, built,
run or downloaded as a binary. Rule: **reading as a reference is fine; copying or translating code never; running only
after owner approval** (CLAUDE.md rule 4). "fmoo2-tool" and an LBX graphics viewer named in the task were not found
under the author MarcoKull (only the two LBX repos below exist) and nowhere else by GitHub search.

| Tool | URL | Author | Licence | Language | What it does | Last activity |
|---|---|---|---|---|---|---|
| liblbx | https://github.com/MarcoKull/liblbx | Marco Kull | GPL-3.0 | C++ | read/write LBX containers; format notes (PDF/TeX) incl. "unknown" areas | 2018-12 |
| lbx-tool | https://github.com/MarcoKull/lbx-tool | Marco Kull | GPL-3.0 | C++ (Qt GUI + CLI) | list, extract, add, replace, delete entries; edit the two unknown areas | 2019-01 |
| LbxExtractor | https://github.com/LouisIngenthron/LbxExtractor | Louis Ingenthron | GPL-3.0 | C# (.NET) | extracts entries of MOO2 LBX archives | 2022-12 |
| lbxplode | https://github.com/nickshanks/lbxplode | Tyler Montbriand (2003), fork by nickshanks | none stated | C | dumps entries, names WAV entries by type | 2025-08 |
| MoO2 savegame script | https://github.com/TomFinley-scratch/MoO2 | Thomas Finley (GitHub user TomFinley-scratch) | none stated (all rights reserved by default) | Python 2 | reads/edits planets, stars, players of `SAVEn.GAM`; notes file with offsets | 2015-01 |
| MoO2 savegame editor | https://www.sohryuasuka.de/editor.html | Dennis [Merediana] Preuss | unknown, closed-source binaries | Windows (Win32) | edits star systems, colonies, ships, diplomacy; versions 0.01 (1999) to 0.68 (2026-01) | 2026-01 |

Findings: the four LBX tools handle only the container (same layout as ours; the notes in liblbx confirm 2048-byte data
start and unknown padding for MOO2); none decodes images, palettes, fonts or text. Save layout: only the Python script
and its notes give offsets (see `formats/save.md`); the editor page documents nothing. The editor's version list hints
that the 1.50.25 line changed the save format.

How we may use them:

- Reference only: facts (layouts, offsets) are re-derived and verified by our own code and tests; prose is our own.
- GPL-3 sources (liblbx, lbx-tool, LbxExtractor): our implementation stays independent, no code, comments, names or
  structure copied. Unlicensed sources (lbxplode, the save script, the editor): no licence means no right to copy;
  facts only.
- Running anything (including the editor binaries) needs the owner's approval first; saves are never uploaded.

Credit line we would use (docs, not in code): "Container notes cross-checked against liblbx by Marco Kull; savegame
offsets first described by Thomas Finley's MoO2 scripts and Dennis Preuss' savegame editor; all re-verified by our own
tools."
