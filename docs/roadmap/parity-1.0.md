# Parity list for 1.0: Classic mode (bug-fix menu "None") against the original 1.31

Created 2026-12-16 from `main` 4319fb0 (issue [#162](https://github.com/kejoat/open-moo2/issues/162), decisions C6 and
C7 in [`../design/open-decisions.md`](../design/open-decisions.md), ADR [0012](../decisions/0012-testing-and-parity.md)).
Model: the a4 project's parity list. The list collects **every known difference** between the remake in Classic mode
with the bug-fix menu on "None" (= the original, bugs included, [#165](https://github.com/kejoat/open-moo2/issues/165))
and the official 1.31, the evidence that exists, and what is missing. Details stay in the linked docs; this file only
points to them. Keep it current: change a row in the same commit that changes the state. Check the counts with
`py -3 -I scripts/parity_status.py` (exit code 0 only when the release preconditions hold).

**Classes** (owner decision C6, 2026-12-15): **Blocker** = a rule or save difference, a crash or a wrong screen; must be
fixed (or verified equal) before 1.0. **Should** = cosmetic or timing; fixed before 1.0 or listed as a known issue in
the release notes. **Accepted** = a deliberate difference (for example the sidecar file, undefined behaviour); needs the
owner's approval. **States:** Blocker `open` / `fixed` / `verified`; Should `open` / `fixed` / `known issue`;
Accepted `pending` (waits for the owner) / `approved`.

**"Closed"** for 1.0 = no open Blocker, every Should fixed or a known issue, every Accepted row approved, and the
minimum coverage table (section 2) met. 1.0 is released when the checklist in section 3 holds **and the owner
triggers it**.

## 1. Differences

Most turn-loop rows come from the parity runs in [`../re/turn-sequence.md`](../re/turn-sequence.md) (sections 3, 3c, 7,
8) and issue [#141](https://github.com/kejoat/open-moo2/issues/141). Rows whose state is `open` have no evidence yet that
the remake equals the original; closing one needs a recording or an oracle run plus the fix, then the row is set to
`fixed` or `verified` with the evidence link.

| ID | Area | Difference | Class | State | Evidence |
|---|---|---|---|---|---|
| T1 | turn loop | Steps 12 and 13 (AI ship strengths input, ship design choice and the empire building plan) are hooks, not ports: the draws of the AI planner differ in 9 of 10 recorded turns, so the generator state diverges after them | Blocker | open | [turn-sequence 8](../re/turn-sequence.md), [#141](https://github.com/kejoat/open-moo2/issues/141) |
| T2 | turn loop | Step 17 (ship removal and owner shift after a colony ship lands) is not ported: the ship table shifts by one record in the original | Blocker | open | turn-sequence 8 (table contents), #141 |
| T3 | turn loop | Step 27 (crew experience byte of ships) is not ported | Blocker | open | turn-sequence 8, #141 |
| T4 | turn loop | Step 40 (star controller byte and masks of stars a ship reaches) and the free colony slot reservation byte after step 22 are not ported | Blocker | open | turn-sequence 8, #141 |
| T5 | turn loop | The discovery routine (one-shot star specials: cash finds of 50 and 100, markers) is not ported; treasuries of AIs differ by the finds | Blocker | open | turn-sequence 8 (part 3), #141 |
| T6 | turn loop | Step 41 (contact recalculation) is not ported; a poked contact survives in the remake and draws a wish roll the original does not | Blocker | open | turn-sequence 8 (step 44 row), #141 |
| T7 | turn loop | Step 26 victim pick in events: the victim weights read state of unported steps (draw `rnd(1)` against `rnd(4)` in one recording) | Blocker | open | turn-sequence 8 (step 26 row), #141 |
| T8 | turn loop | Fifteen of the 25 roles of the turn steps are still *hypothesis* (AI fleet pass, treaty values, war memory, blockade, ground pass, drive upgrade, event messages, bombardment and others): they need set-ups the recordings do not contain (a war, a treaty, a foreign ship in orbit, a gained drive, a bombardment) | Blocker | open | [turn-sequence 3c, 7](../re/turn-sequence.md), [#172](https://github.com/kejoat/open-moo2/issues/172) |
| T9 | turn loop | The AI fleet pass (step 14), AI fleet orders and the hypothesis steps listed in T8 are not ported to C++; the AI does not move fleets in a turn | Blocker | open | turn-sequence 8, #141, [#140](https://github.com/kejoat/open-moo2/issues/140) |
| T10 | turn loop | The AI data tables are rebuilt every turn (they are not in a save); equality with the original's persistent tables is checked only for the recorded turns | Should | open | turn-sequence 8 |
| T11 | turn loop | The refund of the id-11 building (half cost when no free planet is left) is from the static reading only; no recorded turn reaches it | Should | open | turn-sequence 8 (part 3) |
| T12 | turn loop | Battles in the turn (#187): step 25, the auto-resolve, the tactical set-up, AUTO battle and end of combat, the beaten colony are ported and match the oracle; the human plays the tactical battles by hand or with AUTO (orders match the original's code). The select-combat dialog, the colony popups, the bombing and the bombardment with Tactical Combat on are in the program and match the original. Open: the battle at the extra star, point defence with the sphere weapon, the ground combat screen | Blocker | partial | [combat](../re/combat.md), [#120](https://github.com/kejoat/open-moo2/issues/120), [#185](https://github.com/kejoat/open-moo2/issues/185) |
| T13 | turn loop | Council session dialogs (the human's vote and ruling answer) are hooks | Blocker | open | turn-sequence 8, [council](../re/council.md) |
| T14 | end of game | The score screen and the ending clips are not ported: after an end-of-game hit the remake only logs and goes on | Blocker | open | turn-sequence 8, [#129](https://github.com/kejoat/open-moo2/issues/129) |
| T15 | saves | The auto-save of the turn writes only with `--auto-save-dir`; there is no save-folder setting yet | Should | open | turn-sequence 8 (playable 2), [#178](https://github.com/kejoat/open-moo2/issues/178) |
| T16 | saves | The TURN button's rectangle is taken from captures; the original's mouse field was not examined | Should | open | turn-sequence 8 |
| N1 | new game | A new game's save differs from the original's in 266 to 295 of 208,000 bytes on average starts (all listed by field); the remaining differences are not yet explained or fixed | Blocker | open | [new-game-state](../re/new-game-state.md), [#182](https://github.com/kejoat/open-moo2/issues/182) |
| N2 | new game | The generator and the new-game state are verified for 12 recorded games (all four galaxy sizes) and 17 to 33 recorded tails; not for 25 seeds per size | Should | open | [galaxy-generator](../re/galaxy-generator.md), [new-game-sim](../re/new-game-sim.md) |
| N3 | new game | A new game started in the remake has no player orders (production, jobs, fleet moves, research are not commands yet) | Blocker | open | [#184](https://github.com/kejoat/open-moo2/issues/184) |
| N4 | new game | Advanced start games are compared for 2 to 8 players, all sizes and ages (equal in every draw, star, planet and colony); the colony step of an advanced start and its screens (#149) are the open rest | Should | open | new-game-sim, [#149](https://github.com/kejoat/open-moo2/issues/149) |
| N5 | new game | New-game screens part 3: credit roll end and loop, screen fades, custom race accept checks (the warning box is covered by a unit test only, not by a capture comparison) | Should | open | [new-game](../re/new-game.md), [#171](https://github.com/kejoat/open-moo2/issues/171) |
| R1 | rules | The bug-fix menu with the presets None / All / Recommended is not complete; "None" must reproduce the original including undefined values and endless loops (guards per site) | Blocker | open | [#165](https://github.com/kejoat/open-moo2/issues/165), [#166](https://github.com/kejoat/open-moo2/issues/166) |
| R2 | rules | The rules choice is only before a game starts; the Rules window is not built | Should | open | [#156](https://github.com/kejoat/open-moo2/issues/156) |
| R3 | rules | The star popup prints a value in the plural colony-ship line whose source is not yet identified | Should | open | [#167](https://github.com/kejoat/open-moo2/issues/167) |
| R4 | rules | Classic with only 1.30 English texts is not the 1.31 reference; the import warns and points to the official 1.31 patch | Accepted | pending | [ADR 0001](../decisions/0001-reference-edition-and-import-sources.md) |
| S1 | screens | Diplomacy screen: RE and read-only screen not finished | Blocker | open | [diplomacy](../re/diplomacy.md), [#186](https://github.com/kejoat/open-moo2/issues/186) |
| S2 | screens | Tactical combat screen and AUTO battles in the remake not finished | Blocker | open | [combat](../re/combat.md), [#185](https://github.com/kejoat/open-moo2/issues/185) |
| S3 | screens | Leaders screen part 2: system display, ship grid, star box flash, actions | Blocker | open | [leaders-screen](../re/leaders-screen.md), [#154](https://github.com/kejoat/open-moo2/issues/154) |
| S4 | screens | Star system popup: strip and gate tooltips, colour-0 bracket pulse, residual bracket pixels | Should | open | [star-system-popup](../re/star-system-popup.md), [#138](https://github.com/kejoat/open-moo2/issues/138) |
| S5 | screens | Ship design screen: the sixth design record (slot 5) is unverified in the original and the doc says "spy item" | Should | open | [ship-design-screen](../re/ship-design-screen.md), [#183](https://github.com/kejoat/open-moo2/issues/183) |
| S6 | screens | Planets list: star marker colours (stored mark byte or colonies) not decided | Should | open | [planets-list](../re/planets-list.md), [#155](https://github.com/kejoat/open-moo2/issues/155) |
| S7 | screens | Not yet built or not yet compared screens of the original's screen list (research, planets, fleets, colony and the others exist read-only; the full list and the per-screen pixel audit do not) | Blocker | open | [ui-screens](../design/ui-screens.md), section 2 (screens row) |
| S8 | screens | Intro and ending clips: own Smacker decoder exists; playing every clip of the player's data in the game flow is not verified | Should | open | [videos](../re/videos.md), [#57](https://github.com/kejoat/open-moo2/issues/57) |
| A1 | saves | Classic saves get a sidecar file next to the original files (random state, settings); the original files stay loadable by the original. Remake games use their own format, exportable to the original when they fit (#157) | Accepted | pending | [save-sidecar](../design/save-sidecar.md), [remake-save](../design/remake-save.md), [ADR 0007](../decisions/0007-saves.md) |
| A2 | tooling | Draw recording of a played 1.50 battle loses about 0.5 percent at the hook; only affects the comparison tool, not the game | Accepted | pending | turn-sequence 3b, 7 |
| A3 | rules | Undefined values and endless loops of the original are reproduced in Classic "None" or guarded with a documented value per site (list in #166) | Accepted | pending | [#166](https://github.com/kejoat/open-moo2/issues/166) |

## 2. Minimum coverage (C6) and what exists

Counts and states are read by `scripts/parity_status.py`. State `met` needs the evidence of the middle column on the
release candidate, run on the owner's PC (never on the runner VMs, ADR 0012).

| Area | Evidence for 1.0 | State | Exists | Missing |
|---|---|---|---|---|
| files round trip | every LBX of every supported source and test saves of 1.31 and 1.40b23 round-trip byte for byte; remake saves load in the original | partial | LBX container, picture, palette, font, text, sound and video readers with round-trip tests (`tests/formats/`); save reader and writer for 1.31 saves ([saves](../re/formats/saves.md), M5); `savecmp.py` | 1.40b23 saves round trip; a run over every LBX of every supported source; "remake save loads in the original" as a recorded check |
| random numbers | the generator matches over 10,000+ draws | met | `tests/sim/rng_test.cpp` against vectors from `moo2rng.py` (119 sequences, 1,428 draws); oracle check of the original's routine on 20,162 (state, n) pairs ([routine-oracle](../re/routine-oracle.md)) | none |
| single routines | every rule routine that can run alone passes the routine oracle with 1,000+ random inputs | partial | `original/tools/oracle/check_*.py`: combat (50 + 11 + more routines, 10,000 cases each), economy, research, diplomacy, diplomacy AI and talk, council, espionage, events, leaders, movement, ship design, AI colonies, buildings and planner, new game, end game | the remaining routines of the AI fleet pass, blockade, treaty values and the hypothesis steps (T8, T9); a list of all rule routines with their check (to count "every") |
| new games | same seed, same galaxy: 25 seeds per galaxy size, every start tech level at least once, few and many players | partial | `galaxygen_cases.py`, `newgame_cases.py`, `newgame_state_cmp.py`: 12 recorded games, all four sizes, 2 to 8 players, advanced starts | 25 seeds per size; every start tech level; byte-equal new-game state (N1) |
| turns, computer players only | 200 turns identical with an idle human on 8 galaxies (events, council votes, monsters, wars) | missing | `original/tools/turncmp/` (turn harness), 10 recorded single turns with draw order and table compare (3 with after-saves), `OPENMOO2_TURN_PAIRS` parity test | 200-turn recorded runs; the unported steps (T1 to T9); a driver that records and compares many turns in a row |
| turns with orders | 3 recorded games of 100+ turns (economy, war, spies, diplomacy) identical | missing | the original can be driven headless (`original/tools/headless/`, REST API); `end_turn` and `--turns` in the remake | player orders as commands (N3); recorded games with orders; a replay format |
| combat | a staged battle set with every weapon kind and special system, tactical and automatic, identical | partial | combat oracle checks (beam, missile, shield, special weapons, fighters, auto-resolve) with 0 mismatches; recorded battles in the turn pairs (ships, colony, bombed colony, played AUTO) | a staged battle set per weapon and system; tactical battles in the remake (S2); hand-played battle to its end |
| screens | pixel audit of every screen on a screen list at 640x480: no major difference, minor ones listed | partial | per-screen captures against the original in the RE docs (galaxy map, colonies, planets, fleets, leaders, research, star popup, ship design, new-game screens) | the screen list itself; one audit run with the counts per screen; screens S1 to S3, S7 |

## 3. Release checklist (C7)

1.0 is released when all of these hold and the owner triggers it ([`../design/open-decisions.md`](../design/open-decisions.md) C7).
The last item is the owner's decision and is not counted as a precondition by `parity_status.py`.

### Release checklist

- [ ] Every 1.0 scope item (C1, ADR 0013) is done and passed its independent test agent (CLAUDE.md rule 12).
- [ ] The parity list is closed (section 1 and 2: no open Blocker, Should fixed or known issue, Accepted approved, coverage met).
- [ ] A fresh install and import from every ADR 0001 source works on a clean Windows (Windows Sandbox) and Linux; the packages install and uninstall cleanly.
- [ ] The save-compatibility suite is green (ADR 0007).
- [ ] The mod security review is done and the parser fuzzing has no open findings (B4).
- [ ] No open `bug` with `prio:high` in milestone 1.0; other open 1.0 issues moved to `X.X` with the owner's OK.
- [ ] Player docs (install, import, options, modding) in English and German, third-party notices, credits including the community patch authors; the 1.50 team has been contacted (#14, before any release).
- [ ] The owner has played it and says "release".

## 4. Updating this file

- A new known difference gets a row in section 1 with a class and a link to the doc or issue that shows it; every row
  has an issue (CLAUDE.md rule 8).
- When a row is fixed, set the state and put the evidence (commit, test, recording) in the last cell; keep the row
  until the release (git keeps the history).
- When a coverage run is done, change the state of its row and write the run (date, commit, counts) in "Exists".
- Run `py -3 -I scripts/parity_status.py` before any release decision; `--json` gives the same data for tools.
