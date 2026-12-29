# Remake planning: research, options and recommendations (issue #12)

Status: **proposal, 2026-12-13, partly decided (see the next section).** The owner decides; every recommendation
below that is not listed there is a suggestion with its reasons. The draft decisions are ADRs [0003](../decisions/0003-language-and-build.md) to
[0013](../decisions/0013-scope-and-phases.md). Most are accepted since; 0009 is still *proposed* (each ADR says its status). Binding inputs: ADR
[0001](../decisions/0001-reference-edition-and-import-sources.md) (reference 1.31, import sources, community changes
only as options) and ADR [0002](../decisions/0002-license-agpl-dual.md) (AGPL-3.0-only + commercial licences).

Facts about MOO2 below are marked *verified* (observed in the running original) or *hypothesis* (static inspection,
community claims, our inference), as everywhere in this repository. Community claims come from
[`../re/community-patches.md`](../re/community-patches.md) and [`../re/community-tools.md`](../re/community-tools.md).

## Owner decisions 2026-12-13

Settled (recorded in the ADRs named):

1. **Classic = the original's latest official version (1.31) only**, never fan-patch behaviour: no fixes, tweaks or
   mods. The Remake (Modern) mode may offer changes from the fan patches, each optional and off by default (0006).
2. The program **starts in Modern/Remake mode**; Classic via the start parameter `--classic` and a separate
   "Classic" start menu shortcut, as in a4 (0004).
3. **Lua scripting and the intro/ending videos are in 1.0**; every issue and scope item goes to milestone 1.0 unless
   the owner says otherwise (0009, 0013).
4. **Network multiplayer:** own planning session later (issue #23, deferred); hotseat stays as proposed (0008).
5. **Platforms as in a4:** Windows + Linux packages; macOS only built in CI, not packaged or tested (0010).
6. **Languages:** English and German first for the remake's menus; game texts come from the player's data (0013).
7. **Tests that need the original game data run on the owner's PC** (headless DOSBox or Windows Sandbox), never on
   the self-hosted runner VMs; CI runs only tests without game data (0012).

Decided later the same day: **ADR 0003 = C++20 with the a4 stack** (the fact-checked comparison
[`language-comparison.md`](language-comparison.md) recommended Rust by a moderate margin; the owner chose C++ because
the proven, long-lived classic-game remakes are C++ and no mature Rust remake exists); **rule values come from our own
published rule tables**, never read from the player's executable (ADR 0001/0006 amendment pending); product name
**OpenMOO2**.
The recommendations and questions below are the original proposal; where they differ from the list above, the list
wins.

## Executive summary

| # | Topic | Recommendation (proposed) | Main reason | ADR |
|---|---|---|---|---|
| 1 | Language, build | superseded by [`language-comparison.md`](language-comparison.md) (**Rust** recommended under the owner's priorities); originally: **C++20, CMake + vcpkg, the a4 toolchain and safety net**; copy a4's game-independent modules (about 25-30k lines) instead of sharing a library for now | proven end to end by a4 1.0 with the same owner, licence and agent workflow; biggest head start | 0003 |
| 2 | Engine, rendering | **No engine: SDL3 + own 640x480 8-bit indexed canvas** (a4's presentation code); Classic mode pixel-exact, Modern mode = integer zoom + widescreen only where it changes no rule | pixel and palette fidelity are easiest when we draw like the original | 0004 |
| 3 | Architecture | strictly layered; a **pure, integer-only, command-driven simulation** whose state mirrors the original's save records; the original RNG ported bit-exact; a per-player *view* layer from day one | parity tests, saves, replays, hotseat and later network play all fall out of it | 0005 |
| 3b | Rules and options | every number in a **rule set** read from the player's own files; community fixes as named **options**, off by default; amend ADR 0001 so an official EXE found in the source may be read | vanilla by default, fixes switchable, no game data shipped | 0006 |
| 3c | Saves | original `SAVEn.GAM` read **and** written + a small sidecar file; old saves never break | same model as a4; original saves (also 1.40b23) load | 0007 |
| 4 | Multiplayer | **1.0: hotseat.** Later (1.x): **host-authoritative** LAN/Internet (the host runs the game, clients see only their view), async long games on top; no compatibility with the DOS network code | no desyncs, hidden information stays hidden, mods run only on the host | 0008 |
| 5 | Modding | a4's three layers: rule options → data mods (zip/folder + `mod.json`, JSON rule patches) → **sandboxed Lua 5.5** at fixed hook points (reused from a4); no 1.50 script compatibility in 1.0 | reuse, determinism, safety; Lua is what the MOO2 community already knows | 0009 |
| 6a | Platforms, packaging | Windows + Linux with release packages (Inno Setup, AppImage as in a4); macOS builds in CI, packages only if the owner wants them | same as a4; macOS signing costs time and money | 0010 |
| 6b | Logging, crash | **adopt a4 ADR 0003 unchanged**, reuse its code; MOO2-specific state summary in crash reports | proven; nothing game-specific in it | 0011 |
| 6c | Testing, parity | a4's ladder of evidence adapted to a turn-based 32-bit game: format round-trips, a 32-bit routine oracle, **turn-by-turn state comparison** with the original in headless DOSBox, pixel audit | "identical" is proven, not claimed | 0012 |
| 7 | Scope, phases | **1.0 = the complete single-player game + hotseat, faithful 1.31 rules, fixes as options, import of all ADR 0001 sources**; network play, Lua, new UI screens, better AI after 1.0; remake milestones M0-M10 run alongside RE phases 1-5 | a playable, faithful game first; everything else builds on it | 0013 |

**Questions for the owner** (each ADR lists its own):

1. Stack: Rust (recommended by [`language-comparison.md`](language-comparison.md) under the owner's priorities) or
   C++20 + SDL3 with a4 code copied?
2. Rule values: may the importer read rule tables from an official executable it finds in the player's source (DOS
   1.31/1.40b or the Win95 1.31 build present in the digital versions)? This needs a small amendment of ADR 0001.
3. Scope of 1.0: hotseat only (network after 1.0)? Lua scripting in 1.0 or 1.1? Intro and ending videos in 1.0?
4. Network model for later: host-authoritative (recommended) or lockstep?
5. macOS release packages: yes or no? Flatpak/Flathub in addition to AppImage?
6. Product and binary name (neutral, without the trademark, as a4's "OpenA4"), and the languages of the remake's own
   menus (English + German as in a4?).
7. Default presentation: Modern (native aspect ratio, integer zoom) with Classic 640x480 as an option, as in a4?

## 1. Starting point

### 1.1 What MOO2 is, technically

| Fact | Evidence | Consequence for the remake |
|---|---|---|
| DOS game, 32-bit protected mode: MZ + DOS/4G extender + LE image (~2.4 MB); separate Win95 build `ORION95.EXE` (PE, MSVC) on the same CD | static, `original/README.md` | far more code than a4's ~1,000 functions (hypothesis: several thousand); the routine oracle runs in 32-bit flat mode (simpler than a4's 16-bit segments, no EMS) |
| Compiler Watcom C | hypothesis (stub text only) | Watcom passes arguments in registers; if the rules use x87 floating point anywhere, the remake must reproduce it exactly (check in RE phase 3) |
| 640x480, 256 colours | hypothesis (manual, screenshots) | own 8-bit indexed canvas, like a4 |
| Data in `.LBX` archives: container layout and round trip verified on 770 archives; ~6.5k image, ~4.3k text/record entries, 96 WAV; 11 Smacker videos with `.LBX` extension | static, [`../re/formats/lbx.md`](../re/formats/lbx.md) | importer and asset readers can start now |
| LBX pictures (RLE/raw frames, delta + key frames, palette parts, translucency), palettes (font archive entries + picture parts) and fonts decoded; three screens reproduced pixel for pixel | verified 2026-12-13, [`lbx-images.md`](../re/formats/lbx-images.md), [`lbx-palettes.md`](../re/formats/lbx-palettes.md), [`lbx-fonts.md`](../re/formats/lbx-fonts.md) | the asset viewer (M2) and the renderer can port `lbxgfx.py`; DOSBox shows 6-bit colours as `round(v*255/63)` |
| Music: the large WAV entries in `STREAM`/`STREAMHD` are probably the soundtrack | hypothesis (sizes only) | if true, no MIDI/OPL synthesizer is needed (a4 needed one for floppy music) |
| Saves `SAVEn.GAM`: fixed-size record tables (stars, planets, colonies, players, ...) addressed by index | third-party hypothesis, [`../re/formats/save.md`](../re/formats/save.md) | the simulation state can mirror these records 1:1 |
| Random numbers: 32-bit LCG (multiplier 1103515245, increment 12345) with rejection sampling; seeded from the clock at a new game | community claim H1 | port bit-exact; store the seed/state with the game; much simpler than a4's real-time term in every draw |
| Rules are integer arithmetic (per-mille values, integer-only Lua in 1.50) | hypothesis H-L8 | integer-only simulation, as in a4 |
| Turn-based strategy (simultaneous orders in network games: hypothesis), turn-based tactical combat, hotseat up to 8, modem/serial 2, IPX network up to 8 | reviews and manual, hypothesis | turn structure makes lock-step comparison and network play easier than in a real-time game |
| Community patches: 167 catalogued changes (1.40b23, 1.50/1.51), a 1.50 config system with several hundred parameters, Lua scripting, map generator switches | community claims | a ready backlog of optional fixes; the 1.50 parameter list is a checklist of what should be a rule value |
| Most players own the digital versions (1.31 data + 1.40b23 DOS EXE + the official 1.31 Win95 EXE) | static, [`../re/install-layouts.md`](../re/install-layouts.md) | the importer must take those installs; their saves (1.40b23) should load |

### 1.2 MOO2 compared with a4

a4 (A IV Network$) is a real-time 16-bit game with a daily tick, isometric map and few rules per object; its remake
reached 1.0 (tag `v1.0.0`, 2026-12-09) with C++20 + SDL3. MOO2 differs in ways that matter for planning:

- **Bigger and more rule-heavy:** hundreds of techs, ship parts, races with picks, leaders, spies, diplomacy, events,
  monsters, race 13, the Orion guardian, a galaxy generator, tactical, strategic and ground combat, and a computer
  opponent that is part of the rules. The reverse engineering (RE) is the bottleneck, as in a4, only larger.
- **Turn-based:** no frame timing in the rules; the state between turns is a complete, savable snapshot. This makes
  parity tests (compare after every turn) and multiplayer much simpler than in a4.
- **32-bit flat code:** the oracle setup is simpler; the Watcom register convention and possible x87 use are new.
- **Living community and community patches:** players know 1.40b23/1.50 behaviour; the remake must make clear which
  rules it plays (ADR 0001: 1.31 by default, the rest as options).

### 1.3 Comparable projects (what they chose)

| Project | Game | Language / base | Data | Multiplayer | Modding | Notes for us |
|---|---|---|---|---|---|---|
| 1oom | MOO1 (1993) | C, SDL1/SDL2/Allegro backends | player's original LBX (v1.3) | not stated on the pages read | PBX patch files | vanilla incl. bugs is the stated philosophy; AI kept as close to the original as possible; classic UI and a text UI on one engine |
| OpenOrion2 | MOO2 | C++ | player's data | none | none | partial savegame viewer, no gameplay |
| OpenMOO2, 2ooM | MOO2 | Python / C++ | player's data | none | none | stalled |
| Remnants of the Precursors | MOO1-like, new art | Java | own assets | none | some | shows the other route: a new game, not a remake |
| fheroes2 | Heroes II | C++, SDL2 | player's data | hotseat | limited | active, regular releases (1.1.18, Nov 2026) |
| VCMI | Heroes III | C++, SDL, Boost | player's data | client/server, lobby server with relay | JSON mods | **every game, also single-player, runs through a server; AI acts as a player through the server** |
| Freeciv | Civilization-like | C | own | client/server, server holds all state | rulesets + Lua | thin client by design, for security |
| FreeOrion | MOO-like 4X | C++ + Python | own | client/server | content scripts (FOCS), Python AI | AI as a separate scripted client |
| OpenRA | C&C RTS | C# | player's data | deterministic lockstep | YAML rules + Lua missions | lockstep needs perfect determinism; desync hunting is a known cost |
| OpenXcom | X-COM | C++, SDL | player's data | none | YAML rulesets, own script language (OXCE) | rules as data, mods folder |
| OpenTTD, OpenRCT2 | TTD, RCT2 | C++ | player's data | lockstep with desync tooling | NewGRF + Squirrel / JS plugins | a4's role models |
| Unciv | Civ V-like | Kotlin, libGDX | own | async turns by uploading saves (Dropbox or own server) | JSON mods | cheapest way to long online games |
| Julius / Augustus | Caesar III | C, SDL2 | player's data | none | none | the vanilla project and the "improved" project split into two forks; options inside one project avoid that |

Pattern: every project that runs on the player's original data and aims at vanilla fidelity uses its own small
engine on SDL (C or C++), except OpenRA (C#). Engines such as Godot or Unity appear only in new games or loose
remakes.

## 2. Programming language and build tooling

This section is the original proposal. The owner then set the priorities for the language choice (longevity, no
player prerequisites, speed, AI agents, a4 reuse only a small bonus); the fact-checked comparison
[`language-comparison.md`](language-comparison.md) recommended Rust; the owner decided for **C++20** (ADR 0003).

### 2.1 Criteria

Fidelity (exact integer widths and wrap-around), reuse of a4, safety of AI-written code, how well coding agents work
in it, Lua embedding, SDL3 access, build speed, long-term stability, size of the shipped program, licences
(AGPL-compatible).

### 2.2 Options

| Option | Pros | Cons |
|---|---|---|
| **C++20 + CMake + vcpkg (a4 stack)** | about 25-30k lines of a4 code reusable at once (section 2.3); the same safety net (sanitizers, warnings as errors, clang-tidy, fixed-width types, no floats in the simulation) already built and proven; best Lua binding (sol2, with a4's deterministic Lua 5.5 port); the language of all comparable fidelity remakes; owner and agents know the workflow | memory and undefined-behaviour bugs are possible (mitigated by the safety net and the comparison tests); slower builds than C# or Go |
| Rust (cargo; `sdl3` bindings; `mlua` for Lua) | memory safety by the compiler; good tooling; the compiler's strict checks catch many agent mistakes; growing use for exactly this kind of careful port | nothing from a4 reusable; game libraries churn (Bevy breaks its API about every 3 months, 0.18 in Jan 2026); Lua sandbox patches would be redone; owner maintains two stacks; data-structure-heavy game state fights the borrow checker |
| C# / .NET 10 LTS (SDL3-CS or FNA; NativeAOT) | fast build/test loop; agents write good C#; OpenRA precedent; integer types exact; the a4 planning review had recommended it | no a4 reuse; garbage collector and runtime size (NativeAOT helps); Lua via NLua/MoonSharp less controllable than a4's patched Lua |
| Zig 0.16 | small, C interop | pre-1.0, breaking changes each release (0.16 changed I/O fundamentally in Apr 2026); too young for a multi-year project |
| Go | agents work very well in it (simple language, fast `go test`; recommended for agents by e.g. A. Ronacher, 2025) | weak game/SDL ecosystem, cgo for SDL and Lua, garbage collector; no reuse |
| Kotlin/Java (libGDX), Python | Unciv, RotP precedents; Python for tools | JVM runtime; Python too slow and hard to ship; no reuse |

On "the best language for coding agents": public benchmarks do not give a clean ranking for C++, Rust or C#;
performance correlates mostly with how common the language is, and experienced practitioners now argue that the
language matters less than fast, deterministic tests and clear feedback loops (sources 14-17). For this project the
feedback loop is the comparison test against the original, which works in any language. That makes reuse the
deciding factor.

### 2.3 What of a4 can be reused

a4's `src/` has about 158k lines. Game-independent (reusable with renames):

| a4 module | Lines | Reuse for MOO2 |
|---|---|---|
| `core` (logging, crash handler, SHA-256, version) | 2.5k | as is |
| `platform` (SDL3 window, events, audio device, frame pacing, file dialogs, restart) | 3.9k | as is |
| `render` (indexed framebuffer, scaling, presentation, display effects/shaders, edge fill, focus view) | 6.2k | about half; the isometric map, camera and satellite view are A4-only |
| `formats` (CD images ISO9660/CUE/BIN/MDF, WAV, PNG, palette, indexed image) | 6.8k | about half; A4's own sprite, font, text and video formats are not needed |
| `content` (importer, drives, edition identification by hashes, virtual file system, FLAC) | 5.8k | most of it; MOO2 edition manifests are new |
| `mods` (manifest, semver, resolver, zip read/write, VFS layers, rule patches) | 5.5k | most of it |
| `scripting` (Lua 5.5 sandbox, lint, storage, hook plumbing) | 5.3k | sandbox and plumbing; the API is game-specific |
| `save` (sidecar), `cli`, `viewer` | 13.6k | patterns and some code |
| `sim`, `world`, `mapgen`, `editor*`, `ui`, `app` | ~110k | no (A4's game); patterns only (commands, rule options, widget base) |
| outside `src/`: CMake presets and options, vcpkg overlay ports (deterministic Lua), CI workflows and merge scripts, silent-test setup, Inno Setup/AppImage packaging, website (Astro Starlight), headless DOSBox and oracle tooling (method; the oracle itself must become 32-bit) | | yes |

How to share:

| Option | Pros | Cons |
|---|---|---|
| **(a) Copy and adapt** (snapshot of the modules, own namespace, a note of the a4 commit) | no coupling: a4 1.0 stays stable; MOO2 can change anything; one repository per agent task | fixes must be ported by hand between the two |
| (b) Shared library repository (consumed through a vcpkg overlay port or a git submodule) | one fix helps both | every change needs CI and releases in three repositories; a4 must follow MOO2's needs; agents work across repositories |
| (c) One repository for both games | shared CI | mixes two products, licences and histories; not wanted |

Recommendation: **(a) now**; extract a shared core (b) later only for modules that stay unchanged in both projects
for some months (candidates: `core`, `platform`, `mods`, `scripting`). Same owner and same licence, so copying is
legally simple; third-party code inside the modules (Lua overlay patches, etc.) keeps its notices.

Original recommendation: C++20 + CMake + vcpkg with the a4 safety net, a4 code copied, with Rust as the strongest
alternative. Under the owner's priorities the comparison now recommends **Rust**
([`language-comparison.md`](language-comparison.md), ADR 0003).

## 3. Engine, framework and rendering

### 3.1 Options

| Option | Pros | Cons |
|---|---|---|
| **Own engine on SDL3** (a4's `platform` + `render`) | exact control of every pixel and palette entry; headless runs for tests; tiny dependency set; reuse | own UI widgets (needed anyway for the original screens) |
| Godot 4.6 (MIT; GDScript, C#, or C++ via GDExtension) | editor, UI toolkit, export to web/mobile/consoles (consoles via third parties), large community | engine floats and its own scaling/timing; indexed palettes need custom shaders; the simulation would live in a GDExtension anyway; headless parity tests and agent work in scene files are harder; Godot 3→4 showed migration costs; no a4 reuse |
| C# frameworks (MonoGame, FNA on SDL3) | proven 2D, NativeAOT | implies C# (section 2) |
| Bevy (Rust) | modern ECS | pre-1.0, frequent breaking releases |
| raylib | very simple | duplicates what SDL3 already gives; no reuse |
| Unity, Unreal | tools | proprietary runtimes, poor fit with AGPL and with pixel-exact 8-bit drawing |

**Recommendation: own engine on SDL3** (ADR 0004). SDL 3.4 (Jan 2026) is current and stable; a4 uses SDL_Renderer
with a software fallback for headless runs and an optional GPU shader path (a4 ADR 0015, a4 design
`gpu-presentation-and-shaders.md`). Dear ImGui only for debug and developer tools, never for the game UI.

### 3.2 Rendering and the "look"

- **Classic canvas:** 640x480, 8-bit indexed, palettes from the player's data, palette effects (fades, cycling if the
  original has them), the original bitmap fonts. The reference for pixel comparisons (by palette index).
- **Scaling:** whole-number zoom by default (sharp pixels), optional smooth scaling and the optional shader chain
  (CRT and the like) copied from a4.
- **Modern presentation, four levels** (each later level is optional):
  1. *Scaled classic*: the 640x480 screens at integer zoom, centred, bars filled (a4's edge fill or plain colour).
  2. *Widened classic*: screens with a scrollable view (galaxy map; hypothesis: maybe the background of tactical
     combat) use the extra width; panels keep their size and anchor; never wider than the rules allow (the combat
     grid is a rule and stays as it is).
  3. *Hybrid*: classic screens plus native-resolution text overlays and tooltips for quality-of-life information
     (exact numbers, sortable lists), off in Classic.
  4. *New UI*: redesigned high-resolution screens (colony and fleet lists, design screen). Large effort, needs own
     art or a vector UI; not planned before 1.0.
- **Recommendation:** levels 1 and 2 for 1.0 (Modern as the default as in a4, Classic as an option and as the test
  reference), level 3 for selected screens in 1.x, level 4 only if the owner wants it later.
- **Video:** the 11 Smacker files (intro, endings) can be played with libsmacker (LGPL-2.1, usable from AGPL code) or
  an own decoder; a4 deferred its videos after 1.0 (owner question 3).
- **Sound and music:** WAV entries in `SOUND`/`STREAM*` (hypothesis: music too) through the a4 audio path; if the
  player's install has the store soundtrack (MP3 folder of the Steam version, a GOG extra), it could be offered as an
  alternative music source (option, later).

## 4. Architecture

### 4.1 Layers (proposed module names follow a4)

`core` (fixed-width math, RNG, hashing, logging) < `formats` (pure readers/writers: LBX, images, palettes, fonts,
texts, saves, Smacker) < `sim` (game state, rules, turn processing, combat, classic AI; no I/O, no clock, no floats) <
`content` (importer, edition by hashes, virtual file system with mod layers) < `save`, `mods`, `scripting` <
`render`, `ui`, `audio` < `app` (game), `cli` (headless tool for tests, dumps and comparisons), `viewer`. `platform`
is the only module that talks to SDL3. A later `net` module sits next to `app`. Lower layers never link higher
ones (checked in CI, as in a4).

### 4.2 The simulation core

- **State mirrors the original's records** (stars, planets, colonies, players, ships, designs, leaders, ...) with the
  original's capacities and field widths (hypothesis from the save layout: 72 stars, 360 planets, 250 colonies, up to
  8 players). Reading and writing original saves then is a copy, and turn-by-turn diffs with the original are
  field-by-field. Larger galaxies or more players (mods, Modern options) would need remake-only saves: decide later.
- **Commands:** every player action is a command (research choice, build queue, colony jobs, ship design, fleet
  orders, diplomacy, spies, tactical combat actions). The UI, the hotseat switcher, AI controllers, tests, replays
  and later the network all produce the same commands. Every command is validated by the simulation, never trusted.
- **Turn processing** in the original's order (to be found in RE phase 3: "every main-loop step named").
- **Determinism:** integer-only rules with explicit wrap-around helpers; no unordered-container iteration in rules; no
  threads, no wall clock in the simulation; the same results on Windows and Linux, with and without sanitizers.
  Floating point only if the original uses it, then reproduced exactly (RE check).
- **Random numbers:** the original generator ported bit-exact (community claim H1: LCG with rejection sampling). The
  remake picks the seed at a new game (shown as a "galaxy seed", can be entered) and keeps the generator state in
  the save (in the original's field if the save has one, else in the sidecar), so a loaded game continues the same
  sequence. Every draw site is counted in parity runs. To be verified: where the original seeds, whether anything
  else (time, mouse) feeds the generator, whether the save holds the state.
- **Player view:** what each player knows (explored stars, known techs, spy reports, other empires' visible fleets)
  as its own layer from the start. The UI reads through it; non-classic AIs and network clients see only it.
- **Classic AI inside the simulation:** the original's computer players are part of the vanilla rules (they draw
  random numbers in between other rules and may use information a human does not have: hypothesis). They are ported
  as a part of `sim` at their original place in the turn, bit-exact. Later AIs use the player view and issue commands
  like a human (VCMI and FreeOrion work this way). AI "cheats" such as production bonuses per difficulty are rule
  values.

### 4.3 Data import layer (ADR 0001)

- Reuse a4's importer (`content`): disc images (ISO, BIN/CUE), installed folders, the digital installs (registry and
  library detection per [`../re/install-layouts.md`](../re/install-layouts.md), GOG `cloud_saves`), the 1.50-patched
  folders (patch files ignored, changed files accepted as known variants), hash manifests per edition (hashes only,
  no data), clear errors listing missing files.
- Import once into the remake's own data folder (as a4), so a store update or uninstall cannot break the remake; the
  player's saves are copied or read in place on request.
- Text languages: all sets present in the data (English, French, German, Italian, Spanish, Polish in 1.3x).
- **Rule values:** see 4.4.

### 4.4 Rule set and options

- **Rule set:** every number an option or mod may change (costs, yields, weapon data, event odds, AI tables, map
  generator tables, ...) is a named value. Vanilla values come from the player's own files, never from this
  repository (CLAUDE.md rule 1; a4 did the same with its EXE tables).
- **Where the values live is unknown yet:** some are probably record tables in LBX files (`NDATA`, `HERODATA`,
  `PLAYSPEC`, `RACESTUF`, ... are record tables: hypothesis), others only in the executable. ADR 0001 says the import
  must not depend on the executable because community patches replace it. But every supported source still holds an
  official executable: the digital versions ship the official 1.31 Win95 build next to the 1.40b23 DOS EXE, 1.50
  installs keep the original `ORION2.EXE`, retail CDs carry their own DOS and Win95 EXEs (static, hypothesis for all
  retail variants). Options: (A) read tables from any known official executable in the source through per-build
  offset tables, with the documented 1.3 changes applied for 1.1/1.2-only sources; (B) ship the values (conflicts
  with rule 1); (C) require a 1.31 executable. **Recommendation: (A)**, with ADR 0001 amended from "must not depend
  on the executable" to "must not require a particular executable" (owner question 2).
- **Options:** named switches (`fix.<area>.<name>` for bug fixes, `opt.<area>.<name>` for design changes), all off in
  Classic; presets ("Classic 1.31" default, "Classic + all fixes", later community-inspired bundles built only from
  facts). Chosen per new game, stored in the save sidecar, shown as "modified rules"; in multiplayer the host's
  options apply. The catalogue of 167 community changes is the backlog; an option is built only after the Classic
  behaviour it changes is verified, so "off" is defined.
- **Vanilla guarantee:** with default settings and no mods the effective rule set hashes to the vanilla hash (test).

### 4.5 Saves

Original `SAVEn.GAM` read and written (1.31 layout; 1.40b23 saves are expected to be the same: to verify) plus a
sidecar next to it for everything the original has no field for (remake version, options, mods with hashes, RNG
state if needed, view settings). Vanilla saves load in the original under DOSBox (tested). Old saves never break
(versioned sidecar, migrations, a compatibility test suite). 1.50-line saves (format changed in 1.50.25, stores
config): import later, best effort. Same model as a4 ADR 0006.

## 5. Multiplayer

The original offered hotseat (up to 8), modem/serial (2) and IPX network (up to 8). Today the community plays
1.40b23/1.50 over IPX tunnels in DOSBox. Talking to original DOS clients is not a goal: it would tie the remake to
the original's network protocol and its bugs.

| Option | How | Pros | Cons |
|---|---|---|---|
| A Hotseat | players take turns at one PC | cheap with a command-driven simulation; in the original | local only |
| B Deterministic lockstep | every PC runs the full game; only commands are sent; state hashes detect desyncs (OpenRA, OpenTTD) | little traffic; reuses the determinism we need for parity anyway | every PC holds all secrets (map hacks); any nondeterminism (mods, Lua, compilers) desyncs; desync hunting is costly |
| C Host-authoritative | the host runs the game; clients send commands and receive their player view (Freeciv, VCMI) | hidden information stays on the host; no desyncs; mods and Lua run only on the host; a dropped player can rejoin; the same executable can run as a dedicated server | per-player view serialization (the player view exists anyway); slightly more traffic (irrelevant for a turn-based game) |
| D Async turns | turns exchanged through a server or as files (Unciv, play-by-email) | long games without everybody online | combat between humans must be automatic or deferred |

**Recommendation (ADR 0008):** **1.0: hotseat** (A), with the architecture network-ready (commands, player view,
serializable state). **After 1.0: host-authoritative LAN/Internet play (C)** with direct connect first (relay or
lobby later), interactive tactical combat between humans run on the host, a timeout that falls back to automatic
resolution; then **async long games (D)** on top of the same host code. Network input is untrusted: the same command
validation as the UI, size limits, no code or mods sent over the network (all players need the same mods, checked by
hash; no automatic downloads, as in a4 ADR 0020).

## 6. Modding and scripting

- **Three layers as in a4** (ADR 0009): (1) built-in rule options, (2) data mods: a `.zip` or folder with `mod.json`
  (id, version, dependencies, conflicts), rule patches in JSON validated against a published schema, replaced or added
  pictures, sounds and texts, map generator settings; never original game files (validator checks known hashes),
  (3) **sandboxed Lua** at fixed hook points.
- **Lua 5.5** through a4's deterministic port (fixed hash seed, no `io`/`os`/`debug`, instruction budget per call,
  memory cap, integer-safe helpers), so mods cannot harm the PC, cannot crash the game and keep saves reproducible.
  Hooks (candidates): before race selection, after galaxy generation (the 1.50 points), turn start/end, colony
  production, research completed, combat start/round, reports and UI panels (a separate UI context that may only
  issue commands).
- **The 1.50 scripts are not compatible** (different API, modified integer-only Lua 5.3); a compatibility layer is
  not planned for 1.0. If wanted later, only with the 1.50 team's agreement (their pages state no licence).
- **Map generator as a pipeline of passes**, each community map switch an optional pass (community-tools.md 1.4).
- Alternatives considered: no scripting (fewer risks, less reach); Luau (MIT, built for sandboxing with an interrupt
  hook, but another dialect and no reuse); JavaScript (OpenRCT2 style); Python (FreeOrion; hard to sandbox, heavy); an
  own small language (OXCE). Lua wins by reuse and because the MOO2 community already uses it.

## 7. Platforms, packaging, logging, testing

### 7.1 Platforms and packaging (ADR 0010)

Windows 10/11 x64 and Linux x64 (also the Steam Deck) with release packages; macOS compiled and unit-tested in CI,
packages only if the owner wants them (signing and notarisation need a paid developer account; the 1.50 project's
macOS path is said to be poorly maintained, so demand exists). Packages as a4 ADR 0018: Inno Setup (per-user,
portable option) and AppImage; Flatpak/Flathub as an option (fheroes2 is there). Import screen on the first start;
fully scriptable silent install and import for tests. Per-user data folder and portable mode (a4 ADR 0012). Mobile
and web are possible with SDL3 later but need a touch UI.

### 7.2 Logging and crash reports (ADR 0011)

Adopt a4 ADR 0003 unchanged and reuse its code: levels, per-module levels at run time, location and values in every
error, breadcrumbs, crash handler with stack trace and minidump, support bundle. MOO2 state summary: turn/stardate,
player count, galaxy seed, options, mods, save hash, edition.

### 7.3 Testing and parity (ADR 0012)

| Level | MOO2 method |
|---|---|
| Formats | byte-identical round trips of all LBX (done in Python), saves, images, texts |
| Routines | 32-bit oracle: the original's LE code in an emulator (Unicorn, flat 32-bit mode) with DOS/4G and DOS calls stubbed; thousands of random inputs per routine |
| Turns | start the original and the remake from the same save, the same seed and the same orders, process a turn, compare the complete state (saves plus memory snapshots); first with an idle human player (AI and turn processing only), then with recorded orders |
| New game | same seed → same galaxy, for many seeds and all sizes (needs seed control in the original: memory write after start, or a small test patch kept as `<exe>.orig`) |
| Combat | staged battles from prepared saves, tactical and automatic |
| Screens | pixel audit by palette index at Classic 640x480 |
| Remake features | an independent test agent per feature, headless and silent |

Clean room (a4 ADR 0009): decompiler output, dumps and test vectors stay local; public are addresses, own names,
layouts, formulas in own words and hashes. CI runs everything without game data plus a game-data guard; game-data
suites run locally (or on the owner's runners if he allows game data there: separate decision).

## 8. Scope and phase plan (ADR 0013)

### 8.1 Proposed 1.0

- The complete single-player game with official 1.31 rules (all races and custom races, techs, galaxy generation,
  colonies, ship design, movement, strategic, tactical and ground combat, spies, diplomacy, leaders, events,
  monsters, council, race 13, Orion, all victory conditions) and the classic computer opponents.
- Hotseat multiplayer.
- Original screens in Classic and Modern presentation (levels 1-2), original sound effects and music; videos if
  cheap (owner question 3).
- Saves in the original format + sidecar; original and digital-version saves load.
- Import from every ADR 0001 source; all text languages of the data; remake menus in English and German (proposal).
- Rule options: the verified bug fixes of the community catalogue (groups A and B, some E) as switches, off by
  default, with a "fix all" preset; data mods.
- Windows and Linux packages; logging and crash reports; the parity list closed.

### 8.2 After 1.0 (1.x, order by the owner's priorities)

Network play (host-authoritative), async long games, Lua scripting (unless in 1.0), balance and AI options (catalogue
groups C and D), map generator options (G2), quality-of-life overlays (presentation level 3), an improved AI,
galaxy/scenario editor, larger galaxies, macOS packages, HD art packs, new UI screens (level 4), mobile.

### 8.3 Phases: how the remake connects with the RE roadmap

The RE roadmap ([`../roadmap/README.md`](../roadmap/README.md)) stays; phase 6 "Planning" is this document plus the
owner's answers. Remake milestones then run **alongside** RE phases 1-5, each subsystem in the a4 order: RE → spec in
own words → code from the spec → comparison test.

| Milestone | Content | Needs (RE) | Done when |
|---|---|---|---|
| M0 Skeleton | a4 infrastructure copied (CMake/vcpkg, core, platform, CI with sanitizers, game-data guard), LBX reader in C++, importer core with edition hashes | phase 0, `lbx.md` | CI green on Windows + Linux; importing the reference CD and both digital layouts gives a verified data folder |
| M1 Comparison tooling | 32-bit oracle, turn gate / save-based turn comparison in headless DOSBox, RNG port with seed control | phases 1-3 (partly) | the RNG matches 10,000 draws; one scripted turn comparison runs |
| M2 Asset viewer | images, palettes, fonts, texts, sounds, (videos) | phase 4 (LBX entry types) | every image matches a DOSBox capture |
| M3 Slice A: read-only game | load an original save; galaxy map, colony and planet screens; Classic + Modern | phase 4 (saves) | pixel-exact on the chosen screens of 3 saves |
| M4 Slice B: economy | population, food, production, research, money, build queues for the human player | phase 5 (economy) | the player's colonies equal the original's after N turns |
| M5 Saves | full read/write + sidecar | phase 4 | all saves round-trip; remake saves load in DOSBox |
| M6 New game | galaxy generator, races, picks, home systems | phase 5 | same seed → same galaxy for N seeds × sizes |
| M7 Ships and combat | design, movement, strategic, tactical and ground combat | phase 5 | staged battles identical |
| M8 Remaining rules | diplomacy, spies, leaders, events, monsters, council, race 13, victory | phase 5 | multi-turn runs identical with an idle human |
| M9 Classic AI | the original AI, bit-exact | phase 5 (AI) | long AI-only runs identical on N galaxies |
| M10 → 1.0 | options, data mods, hotseat, audio/video, packages, parity list | all | parity list closed; fresh install from every source on Windows and Linux |

M0 needs no rules and can start as soon as the owner accepts ADRs 0003-0004. The RE order should follow the
milestones (economy first, AI last); the AI and tactical combat are the largest RE blocks.

## 9. Main risks

| Risk | Mitigation |
|---|---|
| RE volume (larger program, AI and combat) | slice-first order, routine oracle, turn comparisons, independent research and implementation agents |
| Floating point or hidden timing in the rules | check early in RE phase 3 (x87 instructions in rule code, clock reads); if found, reproduce exactly or define "identical per sequence of inputs" as a4 did |
| Rule tables only in the executable | ADR 0006 option (A); confirm in RE phase 3/4 where the tables are |
| Save format unknowns (RNG state, tails of the file) | save diffs per action in RE phase 4; sidecar for what the original lacks |
| Fork pressure: players want 1.50 behaviour, purists want 1.31 (Julius/Augustus split) | every community change as an option with presets; clear "modified rules" display |
| Legal: the game is still sold; the trademark | no assets or code from the game, neutral product name, facts only from community pages, credit the patch authors |
| Plausible but wrong agent-written code | comparison evidence required for every rule, the a4 safety net, independent test agents |

## 10. Sources

Web pages and search results consulted on 2026-12-13 (summaries in our own words; secondary sources are marked as
such in the text where they matter):

1. 1oom (MOO1 engine recreation): <https://github.com/1oom-fork/1oom>, philosophy:
   <https://github.com/SupSuper/1oom/blob/master/PHILOSOPHY>
2. OpenOrion2: <https://github.com/nextghost/openorion2>; OpenMOO2: <https://github.com/mimi1vx/openmoo2>; 2ooM:
   <https://sourceforge.net/projects/toom/>; overview: <https://osgameclones.com/master-of-orion-2>
3. Remnants of the Precursors: <https://rayfowler.itch.io/remnants-of-the-precursors>,
   <https://www.gamingonlinux.com/2022/01/remnants-of-the-precursors-is-a-modern-take-on-master-of-orion-out-now>
4. fheroes2: <https://github.com/ihhub/fheroes2>, release 1.1.18:
   <https://www.gamingonlinux.com/2026/11/heroes-of-might-and-magic-2-project-fheroes2-version-1-1-18-is-out-now/>
5. VCMI code structure and networking: <https://vcmi.eu/developers/Code_Structure/>,
   <https://vcmi.eu/developers/Networking>
6. Freeciv architecture: <https://longturn.readthedocs.io/en/latest/Coding/architecture.html>, Lua:
   <https://freeciv.fandom.com/wiki/Lua>
7. FreeOrion: <https://github.com/freeorion/freeorion>
8. OpenRA: <https://github.com/OpenRA/OpenRA>; lockstep desync practice: OpenTTD
   <https://sources.debian.org/src/openttd/15.1-1/docs/desync.md>, Factorio <https://wiki.factorio.com/Desync>
9. OpenXcom rulesets and OXCE scripts: <https://ufopaedia.org/index.php/Ruleset_Reference_Nightly_(OpenXcom)>,
   <https://www.ufopaedia.org/index.php/Script_(OpenXcom)>
10. Unciv multiplayer: <https://yairm210.github.io/Unciv/Other/Multiplayer>
11. Julius / Augustus: <https://github.com/bvschaik/julius>, <https://github.com/Keriew/augustus>
12. MOO2 multiplayer modes: <https://en.wikipedia.org/wiki/Master_of_Orion_II:_Battle_at_Antares>,
    <https://www.giantbomb.com/games/3030-14956/>
13. SDL 3.4.0: <https://discourse.libsdl.org/t/announcing-sdl-3-4-0/65438>
14. A. Ronacher, "Agentic Coding Recommendations" (2025): <https://lucumr.pocoo.org/2025/6/12/agentic-coding/>;
    "Fast and Hard Code" (2026): <https://lucumr.pocoo.org/2026/8/22/fast-hard-code/>
15. Go for AI-assisted engineering (Google): <https://developers.googleblog.com/en/why-go-is-an-ideal-language-for-ai-assisted-software-engineering/>
16. LLM performance by language: <https://hackernoon.com/lite/comparing-llms-coding-abilities-across-programming-languages>,
    <https://arxiv.org/pdf/2410.16292>
17. Multi-agent code generation review: <https://arxiv.org/pdf/2604.16321>
18. Godot 4.6: <https://godotengine.org/releases/4.6/>
19. Bevy 0.18: <https://bevy.org/news/bevy-0-18/>
20. .NET 10 LTS: <https://devblogs.microsoft.com/dotnet/announcing-dotnet-10/>; FNA NativeAOT:
    <https://fna-xna.github.io/docs/appendix/Appendix-A:-NativeAOT-on-PC>
21. Zig 0.16: <https://ziglang.org/news/0.16.0-released/>
22. libsmacker (LGPL-2.1): <https://libsmacker.sourceforge.net/>
23. Luau sandbox: <https://luau.org/sandbox>
24. Lua 5.5: <https://www.lua.org/manual/5.5/readme.html> (versions and sol2 state: a4 ADR 0019)

a4 project documents (read-only, `C:\Repository\game-a4networks`): `docs/plan.md`, ADRs 0001-0020,
`docs/design/mod-api.md`, `docs/design/gpu-presentation-and-shaders.md`, the `src/` layout, `CMakeLists.txt`,
`vcpkg.json`; method notes in the skill `dos-game-re` (`remake-lessons.md`, `parity-oracle.md`).
