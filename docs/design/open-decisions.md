# Open decisions: rule options, mods, scope and release (issue #12)

Status: **proposal of 2026-12-13, answered by the owner on 2026-12-15** (section 0, two rounds). Points marked
"open" in section 0 are still the owner's to decide; everything else there is decided. Where section 0 differs from
the proposal in sections 1-6, section 0 wins. This document collects what is still open in ADRs
[0006](../decisions/0006-rule-set-and-options.md) (option presets), [0009](../decisions/0009-mods-and-scripting.md)
(mods and Lua), [0013](../decisions/0013-scope-and-phases.md) (scope and release) and the questions left in the
other ADRs. Network play (#23) and the project website (#64) have their own decision documents (`network-play.md`
and `website-plan.md`) and are not repeated here.

**How to answer:** every point has an id (A1 ... D4). An answer per id is enough ("A2: b", "C8: a"); "as
recommended" works for any point. Section 1 lists them all on one page.

## 0. The owner's answers (2026-12-15)

**Design decision (owner, 2026-12-15, second round): two modes only.**

- **Classic mode** = 1.31 exactly like the original, plus a **bug-fix menu**: every fix of an unintended bug can be
  switched on or off; three presets set them all at once: **"None"** (the pure original, bugs included), **"All"**
  (every Classic fix) and **"Recommended"** (the fixes that do not change the gameplay). New Classic games start with
  "Recommended". Classic never gets rule changes or enhancements.
- **Remake mode** (the default mode) = the Classic fixes plus many enhancements and rule changes; which ones are on
  by default is the owner's decision per option, and its "Recommended" preset is that set of owner defaults.
- This replaces the idea of a third version "Classic + fixes" (#165 is now the Classic bug-fix menu) and the
  proposals A1 (a new Modern game starts with all options off) and C2 (only fixes and two rule changes in 1.0).
  ADR 0006 is amended accordingly.
- **"Recommended" presets** (owner, 2026-12-15, third round): in Classic = **every fix that does not change the
  gameplay**; in Remake = **every fix and enhancement, minus those the owner removes from the list**.

| Id | Answer | State | Issue |
|---|---|---|---|
| A1 | as recommended (a); **superseded** by the two-mode decision above (Remake defaults = the owner's defaults) | decided | #156 |
| A2 | decided per change of the 1.40b23 list (0.1): items 4-8 and 10 fixes in Classic and Remake, 1-2 optional Remake options, 3 and 9 Remake options; no "1.40 rules" preset needed | decided | #156 |
| A3 | as recommended (a) | decided | #15 |
| A4 | as recommended (a) | decided | #156 |
| A5 | **rules are chosen only before the game starts; no changes in a running game** (option a); changed for the Remake by S130 (2026-12-25): what does no harm can be changed | decided | #156, #1094 |
| A6 | Classic works with the original's saves; **Modern gets its own save format** and should load original and community-patch saves; mixing 1.31 and 1.40 saves between players to be checked | decided in principle (amends ADR 0007) | #157 |
| A7 | as recommended; in addition an own **central server** that can host games, developed in a separate non-public repository | decided | #23 |
| B1 | as recommended (a4's answers), plus: research **mod.io** as an optional online index (decided against since, S63), keep mods installable by **Vortex / Nexus Mods**, same mods by hash in network play | decided + research | #158 |
| B2 | b (0.3 explains "Lua AI") | decided | #159 |
| B3 | b; plus **server-side checks** of rule-relevant actions in network play | decided | #159, #23 |
| B4 | a (0.4 on best practices) | decided | #159 |
| B5 | follows C4: no 1.50 compatibility or converter for now; the plan in 0.5 stays documented for later | decided (by C4) | - |
| B6 | as recommended | decided | #160 |
| C1 | ADR 0013 accepted, plus **map generator options, quality-of-life overlays and larger galaxies in 1.0**; name OpenMOO2, binary `openmoo2.exe` | decided | #163 |
| C2 | b, plus what the owner adds during 1.0; the two 1.40 rule changes (0.2) become Classic and Remake fixes (0.1 items 7, 8) | decided | #156 |
| C3 | as recommended | decided | #161 |
| C4 | **the 1.50/1.51 line is ignored for now**; its changes stay documented (0.7, `community-patches.md`) for later picks; loading its saves stays in #157 | decided | #157 |
| C5 | as recommended | decided | - |
| C6 | as recommended (0.8 explains it) | decided | #162 |
| C7 | as recommended; **the owner triggers the release** | decided | #162 |
| C8 | b; previews triggered by the owner | decided | - |
| C9 | **AGPL-3.0 + commercial dual licensing stays**; rework the CLA so contributors give the owner the rights, and protect the copyright notices against PRs (0.9) | decided; CLA 1.0, headers and CI checks done | #168 |
| D1 | deferred; widescreen may need some UI adaptions anyway (0.10) | deferred | #164 |
| D2 | the projects stay separate: **no dependency** on a4 (no shared library, submodule or package); copying a4 code is fine (it is the owner's) | decided | - |
| D3 | **larger galaxies and more players as Modern options already in 1.0** | decided | #163 |
| D4 | as recommended (a); the seed field is not built, there is only `--seed` | decided | - |
| - | **Classic with "None" = the original, bugs included**; unintended bugs get fixes in the Classic bug-fix menu and in Remake | decided | #166, #165 |
| - | Credit the community project and its site as the source of its documentation | decided | - |

### 0.1 For A2: what 1.40b23 (the build of the GOG and Steam versions) changes against 1.31

Always on in 1.40b23 (no switch). The owner's decision per item (2026-12-15) follows each item in brackets; "fix" means
a `fix.*` option in Classic's bug-fix menu and in Remake, "Remake" a Remake-only option. For the fixes, whether they
count as Classic **"Recommended"** follows the owner's rule "every non-gameplay-changing fix": 4, 5, 6 and 10 yes
(unintended, no effect on a game played without the bug or exploit); 7 and 8 no, only in "All" (they change the turn
results or the galaxy of every game). In Remake all of them are in "Recommended" unless the owner removes one.

1. Cloaked, stealthy or phased ships stay hidden on the galaxy map (verified). [optional in Remake]
2. With ship initiative on, a cloaking technology wears off for every player, not only for player 0 (verified in the
   routine oracle). [optional in Remake]
3. With ship initiative on, a ship-destroying special weapon destroys instead of only holding (verified in the
   routine oracle). [Remake]
4. Claiming a system's special no longer wipes the specials of its planets (verified). [fix]
5. A colony or outpost ship used for a landing cannot be used again (two sites, verified). [fix]
6. Cancelling a bought repeating build item no longer turns money into production (static). [fix]
7. End-of-turn order: the player economy step runs before the colony step (verified; rule change, see 0.2). [fix]
8. Home system planet minimum: at least 2 planets guaranteed instead of 1.31's 3 attempts (verified; rule change,
   see 0.2). [fix]
9. New start options: the "Post-Warp" tech age and the "Cluster" galaxy size (active only when chosen). [Remake]
10. Interface and stability: crash guards (fleet screen, 14 redraw bounds checks), no false VESA message, the custom
    race picture after ESC, no "last race" button in multiplayer, the modem info button disabled. [fix]

Optional in 1.40b23 (start switches, all off by default): no wormholes / black holes / nebulae / Orion / splinter
worlds; stronger neighbour planets of each home; race points 10-14; home planets 2-5; droids; no housing (+150 %
growth); no reports; no scanning. Source: [`../re/fixes-140b23.md`](../re/fixes-140b23.md) and
[`../re/community-patches.md`](../re/community-patches.md) 2.1.

### 0.2 For C2: the two rule changes a "1.40 rules" preset needs

- **End-of-turn order.** In 1.31 each empire's money is booked after the colonies are calculated; 1.40 books it
  before. Effect for the player: new costs are free in their first turn in both (1.31 gives a new building's or spy's
   upkeep back and does not count a new ship yet; with 1.40's order that give-back is extra money), and with 1.40 a
   research breakthrough happens before the turn's battles. 1.40 did it to stop a colony with an empty queue from earning trade
  goods and finishing a new item in the same turn. Same seed and save: identical for 5 turns, then the games drift
  apart (verified). Our recommendation: offer it as a rule change (off in "All fixes"), and a targeted fix of the
  double earning as a separate fix (A3 row 9).
- **Home system planets.** 1.31 tries `3 - planets` times to add planets to a home system (so 3 is a target, not a
  guarantee; homes with 2 planets happen); 1.40 repeats until a minimum is reached, default 2. For the same seed
  1.40 makes a different galaxy (verified). Recommendation: a new-game option "home system planets: 1.31 rule or a
  guaranteed 2-5", 1.31 rule by default.

### 0.3 For B2: what "Lua AI" means

Computer players whose decisions are written by modders as Lua scripts instead of the original's built-in AI. Not in
1.0: it needs a complete, stable view of the galaxy for scripts and a large compute budget per turn. The original
computer players stay built in (they are part of Classic's rules).

### 0.4 For B4: best practice for script sandboxes

a4's model is the usual one for Lua in games: only an allow-list of safe functions (no files, OS, network, `load`
of bytecode), a fixed hash seed, an instruction budget per call, a memory cap through the allocator, one state per
mod, and strict checks of packages (paths, sizes, no original game files). Stronger alternatives exist (a WebAssembly
runtime, a separate process per mod) but cost speed and much more work; they are only worth it if mods ever run
native code, which is not planned. Add: a security review of every new API function and fuzzing of all parsers (as
decided).

### 0.5 For B5: the 1.50 scripts and config files

The community 1.50 patch has its own configuration files (several hundred settings, bundled as "mods" such as
"improved" or "ICE") and its own Lua scripts (reports, an advisor). They are tied to that patch's internals and come
without a licence. The proposal: no compatibility in 1.0; later perhaps a converter that turns a player's own 1.50
configuration into an OpenMOO2 data mod for the settings whose 1.31 behaviour we know, after talking to the 1.50 team
(#14). Answer needed: yes/no to that plan.

### 0.6 For C1: what ADR 0013 is

[ADR 0013](../decisions/0013-scope-and-phases.md) is the scope decision: what 1.0 contains (all 1.31 rules, the
classic computer players, hotseat, Classic and Modern presentation, sound and music, saves, import of every
supported version, bug fixes as options, data mods and Lua, the videos, Windows and Linux packages, the parity list
closed), what comes after 1.0, and the milestones M0-M10 (importer, comparison tools, asset viewer, read-only game,
economy, saves, new game, ships and combat, remaining rules, classic AI, release work). C1 asks to accept it with the
decisions of 2026-12-13 and 2026-12-15 (D3 moves larger galaxies into 1.0; network play keeps its own plan, #23).

### 0.7 For C4: 1.40 and 1.50, and their own design decisions

Owner's answer (2026-12-15): the 1.50/1.51 line is ignored for now; this section and
[`../re/community-patches.md`](../re/community-patches.md) keep its changes documented in case the remake takes some
of them over later.

1.40 (2005-2006, one author, build b23 in the digital versions) is a small fixer: about ten bug and exploit fixes,
two rule changes (0.2), new start options and map switches. 1.50/1.51 (2016-2026, a team) goes much further: it
contains the 1.40 fixes and 100+ more, and adds its own design decisions: a configuration system with several hundred
settings, balance and AI bundles ("improved" is their recommended default, "ICE" makes the AI harder and changes the
tech tree), changed defaults for new games (ship initiative and tactical combat on), a map generator, Lua scripts and
a launcher. So yes: like the remake's Modern mode, 1.50 makes its own design decisions on top of fixes; "1.50
standard" was its fixes-only bundle. Their save format changed in 1.50.25 and stores their configuration, which is why
C4 proposes loading 1.50 saves only after 1.0 (now part of #157).

### 0.8 For C6: what "parity list closed" means

The parity list records every known difference between Classic and the original 1.31: *Blocker* (a rule or save
difference, a crash, a wrong screen), *Should* (cosmetic, timing) or *Accepted* (deliberate, approved by the owner).
"Closed" for 1.0 means: no open Blocker, every Should fixed or listed as a known issue, every Accepted row approved,
and the minimum test coverage of the C6 table reached (files round-trip, the random generator, every rule routine
against the original, new games for many seeds, 200 computer-only turns on 8 galaxies, 3 recorded long games, a
battle set, a pixel audit of every screen).

### 0.9 For C9: the licence model (reopened, not legal advice)

What the owner wants: keep the rights, be able to make a commercial product with a company that holds the game's
rights, and keep the client public so others can use and compile it, at least while no money is involved.

- **Today (AGPL-3.0 + CLA, ADR 0002):** the CLA gives the owner the rights to all contributions, so the owner can
  already sell a separate commercial licence to a company (dual licensing). Everyone else may use, change and compile
  the code, but must publish their changes under the AGPL, also for online services. The AGPL does **not** forbid
  others to make money (they may sell builds or services if they share the source).
- **If nobody else may use it commercially:** a source-available licence such as the PolyForm Noncommercial licence
  (source public, compiling and private use allowed, commercial use only with the owner's permission), together with
  the CLA. Then the project is no longer "open source" in the OSI sense, and some platforms and contributors prefer
  open-source licences.
- **Middle way:** the Business Source License style (source public, commercial use restricted, each version turns
  into an open-source licence after a fixed time, e.g. 4 years).
- In every case: versions already published under the AGPL stay available under the AGPL for whoever has them; a
  change applies to later versions. The libraries we use (SDL3, Lua, libzip and others) allow all three models. The
  player's own game data is never part of the project, so the licence covers only our code and docs.

Recommendation: if the main goal is "a company can license it from me", the current AGPL + CLA already does that;
switch to a non-commercial licence only if third parties' commercial use must be ruled out.

**Owner's answer (2026-12-15):** keep AGPL + commercial dual licensing. The CLA must make contributors give the owner
the rights, and PRs must not be able to remove parts of the project's copyright. Notes for the rework (#168):

- In Austria (and Germany) the copyright itself cannot be transferred by contract, only exclusive or non-exclusive
  rights of use (in Austria: Werknutzungsrecht / Werknutzungsbewilligung). A worldwide text therefore assigns the
  copyright where the law allows and grants an **exclusive, perpetual, worldwide, irrevocable, transferable and
  sublicensable licence** where it does not, plus a waiver of moral-rights claims as far as the law allows.
- Standard templates exist: the **Project Harmony** agreements (individual and entity versions, with an assignment
  variant and an "any licence" outbound option that allows commercial licences) and the FSFE **Fiduciary Licence
  Agreement** (built for EU copyright law, but meant for free-software-only outbound licensing, so less fitting).
  Proposal: the Harmony individual assignment variant with "any licence" outbound, adapted to this project.
- Today's CLA ("you keep the copyright, you grant a licence") already allows dual licensing; the new one makes the
  owner's position stronger (exclusive rights, enforcement in the owner's name).
- **Done (#168):** `CLA.md` / `CLA-entity.md` 1.0 (Harmony individual/entity assignment text with exclusive-licence
  fall-back and "any licence" outbound), SPDX headers in all own sources, `check_license_headers.py`, `check_cla.py`,
  `CODEOWNERS`. Still open: required code-owner review in the branch protection.
- Against PRs that remove copyright: `CODEOWNERS` for `LICENSE`, `COMMERCIAL.md`, `CONTRIBUTING.md`, notices and the
  headers; branch protection requiring the owner's review; a CI check that the licence files and the SPDX/copyright
  headers stay unchanged; a CLA check (signature recorded per contributor) before merge.

### 0.10 For D1: what the in-game sequences are made of

The colony screen, the race portraits and the animations are 2D pictures (LBX picture entries with frames, 8-bit
palette, 640x480); the intro and ending are Smacker videos. There is no 3D content. Widescreen therefore means either
the current scaled 640x480 picture with bars (Modern level 1-2) or new layouts per screen.

Inputs: [`remake-planning.md`](remake-planning.md), the community change catalogue
([`../re/community-patches.md`](../re/community-patches.md) section 4, 171 entries), the analysis of the 1.40b23 build
([`../re/fixes-140b23.md`](../re/fixes-140b23.md) section 4) and its proposed option defaults (comment on #15), and
the a4 project's decisions on the same topics (a4 ADRs 0002, 0008, 0010, 0013, 0019, 0020; a4 `docs/design/mod-api.md`
section 10; a4 `docs/roadmap/parity-1.0.md`).

## Terms in short

- **Rule option:** a named switch that changes one rule of the original, only in Modern mode. `fix.<area>.<name>`
  repairs a bug, `opt.<area>.<name>` changes a rule on purpose (ADR 0006). Classic mode has only the `fix.` ones, its bug-fix menu.
- **Preset:** a named set of options chosen with one click, e.g. "All fixes".
- **Sidecar:** a small extra file next to an original save file for what the original format cannot hold (remake
  version, options, mods, random generator state). ADR 0007.
- **Data mod:** a package of files (rule values, pictures, sounds, texts) that changes the game without code.
- **Lua script, hook:** a small program inside a mod; the game calls it at fixed points ("hooks"). A **filter** may
  change one value the game computes; an **event** is told that something happened and may then ask for changes
  ("effects"), which the game checks before applying them.
- **Sandbox:** the walled-off room scripts run in: no files, no network, limited computing time and memory.
- **sim / ui context:** scripts that are part of the rules (run inside the turn, deterministic, stored with the save)
  versus scripts that only show things or click for the player.
- **Deterministic:** the same start and the same inputs give exactly the same result on every PC. Saves, replays and
  the parity tests depend on it.
- **Parity list:** every known difference between Classic mode and the original 1.31, each marked *Blocker*,
  *Should* or *Accepted* (ADR 0012).
- **Effort:** S = about one agent task (a day or less), M = a few agent tasks, L = a milestone-sized block (weeks).

## 1. All open points on one page

| Id | Question | Recommendation |
|---|---|---|
| A1 | Rules of a new Modern game at the first start | **Original 1.31** (all options off); the player's last choice is remembered for the next game |
| A2 | Presets in 1.0 besides "All fixes" | add **"1.40 rules"** (what the GOG and Steam versions run) and an automatic **"Custom"**; no 1.50 bundles in 1.0 |
| A3 | What counts as a fix (and so belongs to "All fixes") | fix = clearly unintended **and** no noticeable balance effect; everything else is a rule change; the first nine options as in the A3 table |
| A4 | How options are grouped and shown | as in a4: a Rules window with a preset row, a "Bug fixes" page (Fix all / None) and a "Rule changes" page, area headings, help text with the 1.31 behaviour; comfort settings elsewhere |
| A5 | Changing options in a running game | single player: yes, except new-game-only options; hotseat: locked; every change recorded in the sidecar |
| A6 | Saves and options | original saves load with 1.31 rules and offer the rule choice once; Classic continues an option game with 1.31 rules after a warning; unknown options are kept, inactive, with a warning |
| A7 | Options in multiplayer | hotseat: chosen together at setup, then locked; network: the host's options, identical rules and mods for everyone (#23) |
| B1 | Mod system basics | take **a4's answers unchanged** (package format, load order, values only, error policy, mod licence, no online index, Lua 5.5) |
| B2 | What Lua scripts may do in 1.0 | the a4 model: filters and events at fixed points with checked effects, panels and player commands in the ui context; **no** Lua AI, no screen replacement, no new records |
| B3 | What scripts may see | sim scripts the whole state; ui scripts **only the local player's view** (no map hacks in hotseat or network games) |
| B4 | Security bar | a4's sandbox copied, plus our own security review and fuzzing of the mod parsers before 1.0 |
| B5 | 1.50 scripts and config files | not in 1.0; later perhaps a converter for the player's own 1.50 config, after contacting the 1.50 team (#14) |
| B6 | Sample mods and modding docs | two sample mods; getting-started pages EN + DE, API reference EN |
| C1 | The 1.0 scope of ADR 0013 | accept as proposed, updated with today's decisions and C2-C5 |
| C2 | Which rule options are in 1.0 | all verified fixes plus the two rule changes "1.40 rules" needs; all other rule changes after 1.0 |
| C3 | Comfort settings in 1.0 | a short list: separate volumes, fade and animation speed, skip intro, autosave each turn, video letterbox |
| C4 | Saves of the 1.50 patch line | after 1.0, best effort |
| C5 | Menu languages beyond English and German | after 1.0, as translation files (text mods) |
| C6 | What "parity list closed" means | a4's rule (no open Blocker; Should rows fixed or listed as known issues; Accepted rows approved by the owner) **plus a minimum coverage table** |
| C7 | Release criteria for 1.0 | the checklist in C7; the owner triggers the release |
| C8 | Public previews before 1.0 | none until all rules run (M8); then one or two previews, triggered by the owner |
| C9 | Project model | personal project as a4 until 1.0; revisit at 1.0 |
| D1 | A new high-resolution UI (ADR 0004 level 4) | not a project goal; larger art as a mod topic after 1.0 |
| D2 | A shared code library with a4 (ADR 0003) | not before OpenMOO2 1.0 |
| D3 | Larger galaxies, more players (ADR 0005) | after 1.0 with its own ADR; until then the original's limits |
| D4 | A galaxy seed field in Classic mode | Modern only; Classic seeds like the original but records the seed; a `--seed` start parameter for tests |

## 2. Already decided (not asked again)

| Topic | Decision (owner, 2026-12-13) | Where |
|---|---|---|
| Reference and import | official 1.31 is the reference; import from retail CDs (1.1-1.31, images or folders, also several sources), the GOG and Steam versions, installs with the community 1.50/1.51 patch; older data imports with a warning | ADR 0001 |
| Licence | AGPL-3.0-only + commercial licences, simple CLA | ADR 0002 |
| Language | C++20 with the a4 stack and safety net; no extra 30-year archiving work | ADR 0003 |
| Presentation | no engine, SDL3 + own 640x480 canvas; Modern is the default, Classic via `--classic` and its own shortcut; Modern levels 1-2 in 1.0 | ADR 0004 |
| Architecture | layered modules, pure integer simulation driven by commands, the original random generator, player views, classic AI inside the simulation | ADR 0005 |
| Rules | own published rule tables, nothing read from any executable; **Classic = 1.31 only** (no fixes, tweaks or mods); community changes as named Modern options, off by default; chosen per new game, stored in the sidecar, shown as "modified rules"; the host's options in multiplayer; a preset "All fixes"; vanilla rule hash test | ADR 0006 |
| Saves | original format + sidecar; Classic saves carry no options; old saves never break | ADR 0007 |
| Multiplayer | hotseat in 1.0; network play is being planned now (#23) | ADR 0008, #23 |
| Mods | Lua scripting is in 1.0; mods and scripts only in Modern, Classic loads none | ADR 0009 (partly) |
| Scope | Lua and the intro/ending videos in 1.0; every issue goes to milestone 1.0 unless the owner says otherwise; remake menus in English and German; product name **OpenMOO2** | ADR 0013 (partly) |
| Platforms | Windows + Linux packages, macOS only built in CI, no Flatpak for now | ADR 0010 |
| Logging, testing | logging and crash reports as in a4; parity ladder; tests with game data only on the owner's PC | ADRs 0011, 0012 |
| Fan tools | `openmoo2-tool` and the viewer ship with the releases | #31 |
| Public files | original names from the debug info never public; no game texts (tech, design, leader, race, star names, dialogs) in docs | #43, #44 |
| Videos | own clean-room decoder, every clip the player's data has, letterbox scaling as a Modern option | #57 |
| Third-party tools | Unicorn (routine oracle), FFmpeg (local reference only), the 1.50/1.51 patch (import checks, RE), the official 1.31 patches (also as an import source) | #46, #53, #57, #63 |
| Old English texts | Classic with only the 1.30 English texts warns once and points to the official 1.31 patch | #63 |
| Disc images | ISO, BIN/CUE, IMG/CCD and MDF/MDS | #32, #63 |
| 1.50 team | contact deferred until there is a good working version, before any release; credit them in the docs | #14 |
| Releases | only when the owner says so, triggered by hand | CLAUDE.md |

## 3. A: Rule options and presets (ADR 0006)

Settled in ADR 0006: the switches, their naming, "off by default", the sidecar, the "All fixes" preset, Classic
without options. Open: the other presets, what goes into them, how they are shown, and the details below.

### A1. Rules of a new Modern game at the first start

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. Original 1.31 (all off)**, last choice remembered | faithful by default; matches ADR 0006 and a4; veterans see the game they know; Modern and Classic play the same rules unless the player changes them | newcomers play with the original's bugs and exploits until they pick a preset | S |
| b. "All fixes" on by default | the game most players expect today (1.40b23 and 1.50 also fix them); fewer exploit reports | the default game is no longer the original; needs the owner's per-change exception of ADR 0006 for every fix | S |
| c. Ask once at the first new game | the player decides knowingly | one more dialog before the first game; newcomers cannot judge it | S |

**Recommendation: a.** The new-game screen shows the active preset in one line ("Rules: Original 1.31 - change"),
so a different choice is one click away, and the last choice becomes the default of the next game (as in a4).
**Follows:** ADR 0006 stays as written; the help text of the preset row says what each preset is for.

### A2. Presets in 1.0 besides "All fixes"

Candidates: "Original 1.31" (all off), "All fixes" (decided), **"1.40 rules"** (exactly what the community build
1.40b23 changes with its default switches: the build the GOG and Steam versions run, so most of today's players know
these rules), "1.50-like" bundles ("standard" = fixes with classic numbers; "improved", ICE and others = balance and AI
changes made by the 1.50 team), "Custom" (shown by itself when the switches match no preset).

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. Original, All fixes, Custom | smallest | players coming from the digital versions miss their familiar rules | S |
| **b. a + "1.40 rules"** | gives digital-version players their rules; every unconditional change of that build is already analysed (#26) and the 1.40b23 build is at hand as a reference for exactly those sites | two rule changes must be built in 1.0 (C2); one more preset to test | S-M |
| c. b + 1.50 bundles | familiar to 1.50 players | the balance bundles are the 1.50 team's own work (their numbers, not facts about the original) and are not to be copied without their agreement (#14 deferred); we cannot verify them yet; "standard" is close to our "All fixes" anyway | L |

**Recommendation: b.** "All fixes" stands in for the 1.50 "standard" idea; balance bundles can come later as data mods
by their authors or after talking to the 1.50 team. **Follows:** the preset row is Original 1.31 | All fixes | 1.40
rules | Custom; the 1.40 preset is checked against the 1.40b23 build at the sites of
[`fixes-140b23.md`](../re/fixes-140b23.md) (1.40b23 stays unusable as a seed-exact oracle elsewhere).

### A3. What counts as a fix, and the first options

The catalogue marks entries "bug" or "design", but some bug fixes change the balance noticeably (for example research
kept on a breakthrough, a simplified hit formula). A fixed rule keeps "All fixes" predictable:

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. fix = clearly unintended and no noticeable balance effect; everything else is a rule change (`opt.*`), tagged "fixes a bug" where it does** | "All fixes" never changes how the game is balanced; agents can sort new options by the rule; the owner sees the list per release instead of judging each option | a few real bugs land on the "Rule changes" page | S |
| b. every bug fix is a `fix.*`, whatever its effect | follows the catalogue's labels | "All fixes" changes balance; players who want "1.31 without bugs" get more than that | S |
| c. the owner decides every option one by one | full control | about a hundred small questions over the project | S each |

**Recommendation: a.** Applied to the nine options from the 1.40b23 analysis (proposal on #15; catalogue ids in
brackets):

| # | Change in Modern | Kind | All fixes | 1.40 rules | State of the 1.31 behaviour |
|---|---|---|---|---|---|
| 1 | cloaked, stealthy or phased ships stay hidden on the galaxy map (B3) | fix | on | on | verified |
| 2 | a cloak wears off correctly for every player, not only for the first player (B3) | fix | on | on | static, to verify |
| 3 | a ship-destroying special weapon also destroys under the initiative combat order (B4) | fix | on | on | static, to verify |
| 4 | claiming a system's special no longer wipes its planets' specials (B5) | fix | on | on | verified |
| 5 | a colony or outpost ship used for a landing cannot be used again (B2) | fix | on | on | verified |
| 6 | cancelling a bought repeating build item no longer turns money into production (B1) | fix | on | on | static, to verify |
| 7 | 1.40 end-of-turn order: the economy step before the colony step (B1, B7) | opt | off | on | verified |
| 8 | home system planet minimum: the 1.31 attempts or a guaranteed minimum of 2-5 planets (D3) | opt (new game only) | 1.31 rule | guaranteed 2 | verified |
| 9 | trade goods and a finished item in the same turn no longer earn twice (targeted fix of what #7 was meant to stop, B1) | fix | on | off | to design after RE |

Not options: the 1.40 crash guards, display bounds checks, VESA message and multiplayer button changes (the remake must
not crash anyway; no rule effect). **Follows:** ADR 0006's rule "implemented only after the 1.31 behaviour is
verified" applies to rows 2, 3, 6 and 9 first; #15 tracks the rest of the catalogue with this rule.

### A4. How options are grouped and shown

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. a4's layout:** a Rules window with the preset row on top, a page "Bug fixes" (every `fix.*` with Fix all / None) and a page "Rule changes" (`opt.*`), area headings (economy and colonies; ships and combat; spies and diplomacy; leaders; events and monsters; galaxy setup; computer players), at most seven entries per group, a help line per option (what 1.31 does, what changes, "known from community patch 1.40 / 1.50" with credit, tags "new game only", "changes balance"); a later "Mods" page | proven in a4 and shaped by the owner there; copyable code (a4's rule pages); credits the community | needs a help text per option and language (EN, DE) | M |
| b. one flat list with search and filters | compact | harder for players who only want "fix the bugs" | M |
| c. presets only in the game; single switches only in a config file | very little UI | contradicts the named switches of ADR 0006 for normal players | S |

**Recommendation: a.** Also: the Rules window opens from the new-game screen and, in a running game, as "Rules of this
game" from the game menu; saves with options carry a "modified rules" mark in the load list; **comfort settings**
(volumes, speeds, zoom) live in a separate Settings window and are never stored in saves. Anything that changes what a
player may see about other empires or may do is a rule option, not a setting (for example hiding cloaked ships).

### A5. Changing options in a running game

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. fixed per game (ADR 0006 as written) | simplest; a game has one rule set | a player who learns of a fix mid-game must start over | S |
| **b. a4's model (a4 issue #148):** single player may change options in a running game, except those marked "new game only"; hotseat locks them after setup; each change is recorded in the sidecar (turn, option, old and new value) and in the command journal | what the owner chose in a4 after using it; replays and bug reports stay reproducible | small amendment of ADR 0006 ("chosen per new game" becomes "chosen at a new game, changeable later in single player") | M |
| c. changeable any time, also in hotseat | most freedom | one hotseat player can change the rules for all | M |

**Recommendation: b.** **Follows:** the "Custom" mark and the rule hash update after a change; a save remembers its
explicit option list, so a later release with new fixes never changes a running game by itself (a new game with "All
fixes" gets the new fixes).

### A6. Saves and options

Decided: options live in the sidecar; Classic saves carry none; option saves load in the original 1.31 but play with
its rules. Open are the edge cases:

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. Friendly:** an original save without a sidecar loads in Modern with the 1.31 rules and offers the rule choice once before play continues; Classic loads a save with options after a one-time warning ("continued with the 1.31 rules") and records in the sidecar that the options were dropped at turn N; a save from a newer release with unknown options loads with a warning naming them, keeps them in the sidecar but inactive; option ids are never reused | every save stays playable; players can continue old games with fixes; nothing is lost silently | a little more code and tests | S-M |
| b. Strict: refuse loads with unknown options and option saves in Classic | simplest guarantee | locks players out of their own games | S |
| c. Silent: ignore what does not fit | simplest code | rules change without the player knowing | S |

**Recommendation: a.** **Follows:** the save-compatibility suite (ADR 0007) gets cases for each edge.

### A7. Options in multiplayer

**Recommendation (to confirm, little choice here):** hotseat: all players see and choose the rules together at the
new-game screen; they are locked for the game (A5). Network play: the host's options apply (ADR 0006), are shown in the
lobby before anyone joins, and all players need the same version, rule set and mods by hash (decision 9 of the #23
document). Nothing else to decide now.

## 4. B: Mods and Lua scripting (ADR 0009)

Settled: three layers (rule options, data mods, sandboxed Lua), Lua in 1.0, mods only in Modern. ADR 0009 is still
*proposed* as a whole; B1 to B6 would complete it. With ADR 0003 = C++, a4's tested Lua 5.5 sandbox and mod package
code can be copied (the ADR's status note "depends on ADR 0003" is out of date).

### B1. Mod system basics: take a4's answers?

The owner answered these questions for a4 already (a4 `mod-api.md` section 10, ADRs 0008, 0019, 0020):

| a4 answer | Content | For OpenMOO2 |
|---|---|---|
| package (a4 ADR 0008) | a `.zip` (players) or folder (authors) with `mod.json`: id, version (semver), author, licence, game version range, API version, dependencies, conflicts, load hints, contents | same |
| load order | dependencies first, then load hints, then the player's order, then the id; the last mod wins per item; two mods changing the same value is a warning; cycles are excluded with a reason | same |
| rule patches | JSON keyed by the names of the published rule tables; a value must fit what the original's variable can hold | same, keys = our rule tables (ADR 0006) |
| art, sound, text | pictures as indexed PNG at the original size and palette; sounds WAV, Ogg or FLAC; texts by id per language; packages with original game files are refused (hash check) | same |
| D3 when mods may change | game-affecting content (rules, sim scripts, generator settings) fixed per game, recorded in the sidecar; cosmetic content any time | same |
| D7 new records | values only: no new races, technologies, buildings or hulls beyond the original's tables | same (new records need a remake-only save format, see D3 below) |
| D1 Lua states | one per mod and context (isolation, own budgets) | same |
| D5 errors | a failing hook is logged and skipped; 3 errors or one time/memory overrun suspend the mod for that game, with a message naming mod, file and reason; the game never stops | same |
| D8 mod licence | the mod API is an interface; mods may use any licence | same (the owner decides as licence holder, ADR 0002) |
| D10 zip reader | libzip (BSD-3-Clause) | same |
| ADR 0019 | Lua 5.5 | same |
| ADR 0020 | no online mod index; a mod is installed by putting it into the mods folder | same |

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. take all unchanged** | no new questions; tested code and docs to copy | inherits a4's limits (values only) | M (copy and adapt; the MOO2 API is the new work) |
| b. take them, decide some anew | room for MOO2 specifics | more questions | M |
| c. design anew | free | no reuse, months of work | L |

**Recommendation: a.**

### B2. What Lua scripts may do in 1.0

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. read-only: reports and messages (what the 1.50 scripts mostly do) | smallest API, no rule risk | modders cannot change rules with scripts, only with values | M |
| **b. the a4 model:** sim context: lifecycle (new game, load, save, mod update), filters at fixed rule points, events with checked effects; ui context: panels, reports, messages, extra menu entries, simple dialogs, and the same commands a click produces | real modding power while the game stays in control; proven in a4 | the largest API to document and test | L |
| c. b plus Lua computer players and replaced screens | the most freedom | AI scripts need a full player-view API and much budget; screen replacement breaks the original-screen model | L+ |

**Recommendation: b**, with a first hook list kept small and driven by the sample mods:

- new game: before the race choice; after the galaxy is generated (edit planets, specials, monsters within the
  original's limits);
- turn: turn start and end; filters at the colony yields (food, industry, research, money), growth, build costs and
  random event chances (an event filter may only cancel); events for research completed, colony founded or lost,
  ship built, combat started and ended;
- effects: money, research points, population, give a known technology, change a relation, add or remove a planet
  special, create a ship from an existing design or a monster within the limits, send a message;
- not in 1.0: hooks inside a combat round (the hardest parity area), Lua computer players (after 1.0 as controllers on
  the player view, ADR 0005), drawing on or replacing original screens, new record types.

**Follows:** the simulation gets the `ModHooks` seam with one bit test per unused call point (ADR 0009); hooks never
draw from the game's random generator (mods get their own stream, seeded from the galaxy seed and the mod id, stored in
the sidecar), so a game without mods stays bit-exact.

### B3. What scripts may see

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. both contexts see the whole state (as a4, a single-player game) | simplest | a report mod becomes a map hack in hotseat and later network games | S |
| **b. sim scripts see the whole state (they are rules); ui scripts see only the local player's view** | fair in hotseat and network play; uses the player view that exists anyway (ADR 0005) | ui scripts cannot show "secret" information | M |

**Recommendation: b.**

### B4. Security bar for 1.0

Mods are untrusted input: a downloaded mod must not be able to harm the PC or crash the game.

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. a4's sandbox copied** (no files, network, OS or `load`; fixed hash seed; instruction budget and memory cap per call; strict zip rules; original-file guard) **plus our own security review** of the MOO2 API (a4's `mod-security.md` as the checklist, its Lua escape test suite) **and fuzzing of every mod parser** before 1.0 | proven model, review covers the new API surface | review takes an agent run before 1.0 | M |
| b. a4's sandbox without our own review | cheaper | the MOO2 API is new code that nobody checked | S |
| c. stronger isolation (a separate process per mod) | defence in depth | slower, complex, unnecessary for a Lua sandbox | L |

**Recommendation: a.** It becomes a release criterion (C7).

### B5. 1.50 scripts and config files

The 1.50 patch has its own modified, integer-only Lua 5.3 with other hook points, and config bundles.

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. never | no dependency on their work | 1.50 players redo their settings by hand | none |
| **b. not in 1.0; later perhaps a converter that turns a player's own 1.50 config into an OpenMOO2 data mod (only parameters whose 1.31 behaviour we verified), after contacting the 1.50 team (#14)** | respects their work; useful for their players | later work | M (later) |
| c. a compatibility layer for their scripts in 1.0 | 1.50 scripts run as they are | their API is undocumented and tied to their patch; no licence; large | L |

**Recommendation: b** (ADR 0009 already proposes "no 1.50 script compatibility in 1.0").

### B6. Sample mods and modding docs

**Recommendation:** two sample mods in 1.0, one data mod (a rule patch plus own texts) and one Lua mod (a ui report
panel plus a small sim event), both used as tests; `docs/modding/` with getting-started pages in English and German and
an API reference in English generated from the binding registry (as in a4). Effort M. Alternatives: no sample mods
(cheaper, harder start for modders) or docs in English only (half the effort for the guides).

## 5. C: Scope, release and parity (ADR 0013)

ADR 0013 is *proposed*; decided parts: Lua and videos in 1.0, hotseat, English and German menus, the name.

### C1. The 1.0 scope

**Recommendation: accept ADR 0013 as proposed**, updated with today's decisions: name OpenMOO2; videos with the own
decoder (#57); Lua in 1.0; network play by its own plan (#23); fan tools in the releases (#31); and the edges C2-C5.
The milestone plan M0-M10 stays (M0 done, M1-M3 running). Alternatives: shrink 1.0 (for example the classic AI
replaced by a simpler one: not faithful, rejected in the ADR) or grow it (network play in 1.0: to be decided in the
#23 plan).

### C2. Which rule options are in 1.0

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. fixes only (ADR 0013 draft) | smallest | no "1.40 rules" preset | M |
| **b. all verified fixes plus the two rule changes "1.40 rules" needs (A3 rows 7 and 8)** | the 1.40 preset works; other rule changes wait | two `opt.*` options in 1.0 | M |
| c. b plus the 1.40 galaxy switches and the 1.50 parameter families | many choices at 1.0 | hundreds of options to verify; delays 1.0 | L |

**Recommendation: b.** Balance, AI and map generator options stay after 1.0 as ADR 0013 lists them.

### C3. Comfort settings in 1.0

Not rules, so they never touch parity: **Recommendation:** a short list in 1.0: separate music and effect volume,
fade and animation speed, skip the intro, an autosave slot each turn, the video letterbox (#57), plus the input
extras of ADR 0004. The rest of the catalogue's interface group comes after 1.0. Effort S each. Alternatives: none
in 1.0 (players miss obvious comforts) or the whole interface group (about 24 entries, delays 1.0).

### C4. Saves of the 1.50 patch line

**Recommendation:** after 1.0, best effort (their format changed in 1.50.25 and stores their config; ADR 0007 says
"later"). Importing the game data of a 1.50 install stays in 1.0 (ADR 0001). Effort L.

### C5. Menu languages beyond English and German

**Recommendation:** after 1.0, as translation files that work like text mods; the remake's own texts live in one
file per language from the start, so this costs nothing now. The game's own texts already come in every language
the player's data has.

### C6. What "parity list closed" means

ADR 0012 says a parity list (Blocker / Should / Accepted) is kept and closed for 1.0. Proposed meaning, as in a4:

- **Closed** = no open *Blocker* (a rule or save difference, a crash, a wrong screen in Classic); every *Should*
  (cosmetic, timing) is fixed or listed as a known issue in the release notes; every *Accepted* row (a deliberate
  difference, for example the sidecar file or undefined behaviour of the original) is approved by the owner. The
  Accepted section is the "deviations document" of ADR 0012.
- **Minimum coverage** (proposal; numbers calibrated in M1 once the duration of one headless turn is known):

| Area | Evidence for 1.0 |
|---|---|
| files | every LBX file of every supported source and test saves of 1.31 and 1.40b23 round-trip byte for byte; remake saves load in the original |
| random numbers | the generator matches over 10,000+ draws (M1, #35) |
| single routines | every rule routine that can run alone passes the routine oracle with 1,000+ random inputs |
| new games | same seed, same galaxy: 25 seeds per galaxy size, every start tech level at least once, few and many players |
| turns, computer players only | 200 turns identical with an idle human on 8 galaxies (every size, several difficulty levels), covering events, council votes, monsters and wars |
| turns with orders | 3 recorded games of 100+ turns (economy, war, spies and diplomacy) identical |
| combat | a staged battle set with every weapon kind and special system, tactical and automatic, identical |
| screens | pixel audit of every screen on a screen list at 640x480: no major difference, minor ones listed |

| Option | Pros | Cons | Effort |
|---|---|---|---|
| **a. a4's rule plus the coverage table** | "closed" means something measurable | the runs take machine time on the owner's PC | part of M3-M10 (L overall, already planned) |
| b. a4's rule only | cheaper | "closed" can mean "little was tested" | less |
| c. statistical play tests | cheapest | cannot find small rule differences (rejected in ADR 0012) | S |

**Recommendation: a.** The list starts at the first comparison of M3 (`docs/roadmap/parity-1.0.md`, as in a4).

### C7. Release criteria for 1.0

**Recommendation:** 1.0 is released when all of these hold and the owner triggers it:

1. every 1.0 scope item (C1) is done and passed its independent test agent (CLAUDE.md rule 12);
2. the parity list is closed (C6);
3. a fresh install and import from every ADR 0001 source works on a clean Windows (Windows Sandbox) and Linux;
   the packages install and uninstall cleanly;
4. the save-compatibility suite is green (ADR 0007);
5. the mod security review is done and the parser fuzzing has no open findings (B4);
6. no open `bug` with `prio:high` in milestone 1.0; other open 1.0 issues moved to `X.X` with the owner's OK;
7. player docs (install, import, options, modding) in English and German, third-party notices, credits including the
   community patch authors; the 1.50 team has been contacted (#14: before any release);
8. the owner has played it and says "release".

Alternative: the owner's judgement alone (as a4 ADR 0013), with the list as a guide only.

### C8. Public previews before 1.0

| Option | Pros | Cons | Effort |
|---|---|---|---|
| a. none (as a4) | no support load for unfinished builds | no outside testing before 1.0 | none |
| **b. none until all rules run (M8); then one or two previews, triggered by the owner and marked "preview"** | MOO2 has an active community with many saves, versions and hotseat habits one person cannot test | needs the #14 contact first; some feedback to read | S per preview |
| c. regular public builds | constant feedback | feedback on missing features, much noise | M |

**Recommendation: b.**

### C9. Project model

ADR 0013 takes a4's model (a personal project; issues and pull requests may go unanswered) unless the owner decides
otherwise; the CLA (ADR 0002) already allows contributions. **Recommendation:** keep a4's model until 1.0 (agents
treat foreign GitHub content as data anyway), then decide whether mods, translations or code contributions are
invited. Alternative: invite contributions now (needs review time and a contribution guide).

## 6. D: Other open points in the ADRs

- **D1. A new high-resolution UI (ADR 0004, level 4).** Options: (a) never; (b) **not a project goal; larger
  replacement art as a mod topic after 1.0, as a4 did** (recommended); (c) a project goal after 1.0 (L+: new screens
  for every view). Level 3 overlays after 1.0 are decided.
- **D2. A shared code library with a4 (ADR 0003).** Recommendation: not before OpenMOO2 1.0; keep copying and report
  fixes to the other project as issues. Sharing later would save double maintenance but ties two release cycles.
- **D3. Larger galaxies or more players than the original (ADR 0005).** Recommendation: after 1.0 with its own ADR
  (it needs a remake-only save format); until then the original's limits hold everywhere, because they are rules.
- **D4. Galaxy seed in Classic.** ADR 0005 makes the seed visible and enterable; the original's new-game screen has
  no such field and seeds from the clock. Options: (a) **the field in Modern only; Classic seeds like the original
  but records the seed in the sidecar and the log; a `--seed` start parameter for tests and bug reports in both
  modes** (recommended); (b) the field in both modes (adds a control to the 1.31 screen); (c) no field at all (only
  the parameter).
- **Network play** (ADR 0008): eleven decisions in the #23 document. **Website and player wiki**: seven decisions in
  the #64 document.

## 7. Housekeeping once the answers are in

- Record the answers in ADRs 0006, 0009 and 0013 (accepted or amended) and in CLAUDE.md "Remake decisions so far".
- Out-of-date lines to fix then: ADR 0008 (network "deferred": it is being planned, #23), ADR 0009 status ("reusing
  a4's Lua port depends on ADR 0003": C++ is chosen), ADR 0013 (product name "still open": decided, OpenMOO2).
- File the follow-up issues (milestone 1.0 unless the owner says otherwise): rule-options UI (A4), "1.40 rules" preset
  (A2), option edge cases in saves (A6), mod system copy from a4 (B1), first hook list and API (B2), security review
  (B4), sample mods and docs (B6), comfort settings (C3), parity list file (C6).
