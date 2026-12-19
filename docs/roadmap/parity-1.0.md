# Parity list for 1.0: Classic mode (bug-fix menu "None") against the original 1.31

Created 2026-12-16 from `main` 4319fb0, brought up to date 2026-12-19 from `main` c6d00ec5 (issue [#238](https://github.com/kejoat/open-moo2/issues/238)) (issue [#162](https://github.com/kejoat/open-moo2/issues/162), decisions C6 and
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
| T1 | turn loop | Steps 12 and 13 (AI ship strengths, ship design choice, empire building plan): ported; 10 of 10 recorded turns draw for draw | Blocker | verified | [turn-sequence 8](../re/turn-sequence.md) part 4a, [#141](https://github.com/kejoat/open-moo2/issues/141) closed |
| T2 | turn loop | Step 17 (ship removal and owner shift after a colony ship lands): ported; ship table byte-equal after one whole turn | Blocker | verified | turn-sequence 8 part 5, #141 |
| T3 | turn loop | Step 27 (crew experience byte of ships): ported, per-ship deltas equal the recordings and the order runs | Blocker | verified | turn-sequence 8 part 5, #141 |
| T4 | turn loop | Step 40 (star controller byte, masks of stars a ship reaches) and the free colony slot reservation byte: ported; star and colony tables byte-equal | Blocker | verified | turn-sequence 8 parts 4b and 5, #141 |
| T5 | turn loop | Discovery routine (one-shot star specials, cash finds of 50 and 100, markers): ported; treasuries equal. Specials 7 (joining colony) and 10 (artifacts) are from the static reading only (no recorded turn reaches them) | Blocker | verified | turn-sequence 8 parts 3 and 5, #141 |
| T6 | turn loop | Step 41 (contact recalculation): ported | Blocker | verified | turn-sequence 8 part 4b, #141 |
| T7 | turn loop | Step 26 victim pick of events: ported, events with their hooks and effects run in the turn | Blocker | verified | turn-sequence 8, [#210](https://github.com/kejoat/open-moo2/issues/210), [events](../re/events.md) |
| T8 | turn loop | Roles of the turn steps still *hypothesis*: 4 of 25 (`event_messages`, `frame_stack_pop`, `council_speech_pick`, the progress-bar use of `turn_progress_slices`), each with no observable effect; the event messages are part of [#225](https://github.com/kejoat/open-moo2/issues/225). Proposal: class Should | Blocker | open | [turn-sequence 3c, 7](../re/turn-sequence.md), [#172](https://github.com/kejoat/open-moo2/issues/172) |
| T9 | turn loop | AI fleet pass, fleet orders and the steps once listed as hypothesis: ported and compared. No-contact series 123 of 123 turn pairs equal (draws and tables), with-contact series 91 of 91 equal in every step | Blocker | verified | [ai-fleet-planner 9.3](../re/ai-fleet-planner.md), turn-sequence 3c, [#192](https://github.com/kejoat/open-moo2/issues/192) |
| T10 | turn loop | The AI data tables are rebuilt every turn (they are not in a save); equality with the original's persistent tables is checked on the 123 + 91 recorded turn pairs only | Should | open | ai-fleet-planner 9.3, turn-sequence 8 |
| T11 | turn loop | The refund of the id-11 building (half cost when no free planet is left) is from the static reading only; no recorded turn reaches it | Should | open | turn-sequence 8 (part 3) |
| T12 | turn loop | Battles (#187): auto-resolve, tactical set-up, AUTO battle, played battles (orders match the original's code), select-combat dialog, colony popups, bombing, bombardment, the battle at the extra star, the ground combat screen are in the program and match the oracle and the captures. Open: battles with monsters ([#228](https://github.com/kejoat/open-moo2/issues/228), in progress), the ground combat screen's troop icons and rocks ([#229](https://github.com/kejoat/open-moo2/issues/229)), the animations of the tactical screen (G11) | Blocker | open | [combat](../re/combat.md), [#120](https://github.com/kejoat/open-moo2/issues/120), [#185](https://github.com/kejoat/open-moo2/issues/185), [#187](https://github.com/kejoat/open-moo2/issues/187) closed |
| T13 | turn loop | Council session: the human's vote and ruling answer are screens with commands (council chamber, vote menu, answer menu); the screens equal captures outside the animated chamber | Blocker | verified | [council](../re/council.md), [council-screens](../re/council-screens.md), [#207](https://github.com/kejoat/open-moo2/issues/207) closed |
| T14 | end of game | Score screen, hall of fame and the ending clips are ported (the score screen's icon rows use an own fixed stream: only counts and races match) | Blocker | verified | [hall-of-fame](../re/hall-of-fame.md), [videos](../re/videos.md), #207 closed, #129 |
| T15 | saves | The auto-save of the turn writes only with `--auto-save-dir`; the game menu with save and load is being built | Should | open | turn-sequence 8 (playable 2), [#236](https://github.com/kejoat/open-moo2/issues/236) (in progress), [#178](https://github.com/kejoat/open-moo2/issues/178) closed |
| T16 | saves | The TURN button's rectangle (543,436 92x36) is taken from captures; the original's mouse field was not examined. The button also has a keyboard path in the original (key T), see G1 | Should | open | turn-sequence 8 |
| N1 | new game | A new game's save differs from the original's in 266 to 295 of 208,000 bytes on average starts (all listed by field with the reason: harness header fields, RNG state, hidden-app picks, design pictures, AI job split); 1,893 and 2,304 bytes on advanced starts | Blocker | open | [new-game-state](../re/new-game-state.md), [#182](https://github.com/kejoat/open-moo2/issues/182) closed |
| N2 | new game | The generator and the new-game state are verified for 12 recorded games (all four galaxy sizes); not for 25 seeds per size | Should | open | [galaxy-generator](../re/galaxy-generator.md), [new-game-sim](../re/new-game-sim.md) |
| N3 | new game | Player orders as commands: production queue, buy, colonist jobs, research, ship moves, colonise and outpost answers, star name, diplomacy proposals exist. Missing orders are rows G2, G4 to G7 | Blocker | fixed | [commands](../design/commands.md), [#184](https://github.com/kejoat/open-moo2/issues/184) closed |
| N4 | new game | Advanced start: generator, extra colonies and fleets equal in every draw, star, planet and colony; the colonies' buildings and bonus pops, command points and start fleets differ (see N1 table) | Should | open | [advanced-start](../re/advanced-start.md), [new-game-state](../re/new-game-state.md), [#149](https://github.com/kejoat/open-moo2/issues/149) closed |
| N5 | new game | New-game screens part 3 (home star name prompt, credit roll loop, custom race checks) are built; open: the fade between screens, the warning box of the custom race (unit test only, no capture) | Should | open | [new-game](../re/new-game.md), [#171](https://github.com/kejoat/open-moo2/issues/171) closed |
| R1 | rules | The bug-fix menu with the presets is built; 30 of the 51 registered options are implemented, 21 are stubs (greyed out, in no preset). "None" must reproduce the original including undefined values and endless loops | Blocker | open | [#165](https://github.com/kejoat/open-moo2/issues/165), [#166](https://github.com/kejoat/open-moo2/issues/166) closed, [#239](https://github.com/kejoat/open-moo2/issues/239) (in progress) |
| R2 | rules | The Rules window (rules chosen only before a game starts) is built, with German texts and the remembered last choice | Should | fixed | [rule-options](../design/rule-options.md), [#156](https://github.com/kejoat/open-moo2/issues/156), [#194](https://github.com/kejoat/open-moo2/issues/194) closed |
| R3 | rules | The star popup's plural colony-ship line prints the first four bytes of the line buffer, reproduced in Classic with the fix `fix.popup.colony_ship_count` off (the real count with it on) | Should | fixed | [#167](https://github.com/kejoat/open-moo2/issues/167) closed |
| R4 | rules | Classic with only 1.30 English texts is not the 1.31 reference; the import warns and points to the official 1.31 patch | Accepted | pending | [ADR 0001](../decisions/0001-reference-edition-and-import-sources.md) |
| S1 | screens | Diplomacy screen, audience scene and race report are built and equal captures; actions are commands; whole audiences replayed against the original, saves and pictures equal (#249). Open: the network audience (#23) | Blocker | fixed | [diplomacy-screen](../re/diplomacy-screen.md), [diplomacy-actions](../re/diplomacy-actions.md), [#186](https://github.com/kejoat/open-moo2/issues/186), #188, #189, #190 |
| S2 | screens | Tactical combat screen: built and playable (AUTO and by hand). Flights, turns and beams are animated. Open: missiles, fighters, explosions, boarding, the options panel (G11) | Blocker | open | [tactical-combat-screen](../re/tactical-combat-screen.md), [#185](https://github.com/kejoat/open-moo2/issues/185) closed |
| S3 | screens | Leaders screen: system display, ship grid, fleet icons and flash are built; hire, pool, dismiss, assignment and the offer after a turn work (G6). Open: small items in the document's list | Blocker | fixed | [leaders-screen](../re/leaders-screen.md), [#154](https://github.com/kejoat/open-moo2/issues/154) closed |
| S4 | screens | Star system popup: tooltips and pulse equal captures (#138). Star special line (#235), guard panel, pressed CLOSE and the facts of a planet (#250) drawn | Should | fixed | [star-system-popup](../re/star-system-popup.md), [#138](https://github.com/kejoat/open-moo2/issues/138) closed |
| S5 | screens | Ship design screen: slot 5 is the colony ship design record and unreachable (verified); editing is G5 | Should | fixed | [ship-design-screen](../re/ship-design-screen.md), [#183](https://github.com/kejoat/open-moo2/issues/183) closed |
| S6 | screens | Planets list star marker colours: decided, the original recomputes them from the colonies | Should | fixed | [planets-list](../re/planets-list.md), [#155](https://github.com/kejoat/open-moo2/issues/155) closed |
| S7 | screens | Per-screen pixel audit: the screen inventory (section 2) lists every screen of the original with its state; this check of 2026-12-19 is the first audit of all buttons and keys (findings in G1 to G13); the counts per screen against captures stay open | Blocker | open | [ui-screens](../design/ui-screens.md), section 2 (screens row) |
| S8 | screens | Intro and ending clips: own Smacker decoder, all 11 clips equal a one-time reference decode; the intro and the ending clips play in the game flow. Not run live: the council victory clip and the five event clips | Should | open | [videos](../re/videos.md), [#57](https://github.com/kejoat/open-moo2/issues/57) closed |
| G1 | map controls | Galaxy map: done 2026-12-19: zoom with its frame, the original's keys in Classic, clicks while a box is open, re-routing in flight. Left: F4 with two or more relocations, the distance mode of F9, the quick save of F10, the setting keys Alt + F1 and following; the star box closes when the turn ends | Should | open | #242, [galaxy-map](../re/galaxy-map.md) |
| G2 | map controls | Right panel boxes: a click on the money box (tax rate box with 0 to 50 percent and ACCEPT), the command box (command summary) and the freighter box (scrap question or notice) did nothing; there was no tax rate order. Built with the orders and the help windows of the five pictures | Blocker | fixed | findings.md G2, #243, galaxy-map.md "The boxes behind the panel values" |
| G3 | screens | Colony screen: title, population line, production panel, system panel, military icons, officer, morale faces and the names under the pointer are drawn; 23 captures of 13 kinds of colonies equal in every pixel compared | Blocker | verified | [colony-screen](../re/colony-screen.md), [#244](https://github.com/kejoat/open-moo2/issues/244) |
| G4 | screens | Colony screen: selling a building, the system panel's planets, next and previous colony, colonists in hand, the box that sends them to another colony, LEADERS; captures of 30 steps compared, 8 orders equal in the save | Should | fixed | [colony-screen](../re/colony-screen.md) "Orders on the screen", [#245](https://github.com/kejoat/open-moo2/issues/245) |
| G5 | orders | Ship design can be edited (sizes, counts, boxes, name, CLEAR, BUILD) and ships are refitted through the design screen; compared with the original byte by byte and pixel by pixel | Blocker | fixed | #246, [ship-design-screen](../re/ship-design-screen.md) |
| G6 | orders | Leaders: HIRE, POOL, DISMISS, the assignment to a colony or ship and the offer after a turn are commands; 10 recorded games byte-equal, 55 pictures equal. The original has no spy orders beyond the mode strip of the race relations screen | Blocker | fixed | [leaders-screen](../re/leaders-screen.md) "Actions", #247 |
| G7 | orders | Fleet panel and fleets screen give every order of the original: move and split, engage, transport, portal attack, colonise and outpost; scrap, relocate, leaders, fleet arrows, filters, name line, ship data, damage bars. Orders and the turn after them byte-equal (#248, #255). The window with all data of a ship opens from the fleet panel, the fleets and leaders screens and the scan of a battle (#268). Open: the relocation lines on the galaxy map | Should | fixed | #248, [fleet-panel](../re/fleet-panel.md), [fleets-screen](../re/fleets-screen.md), [ship-window](../re/ship-window.md) |
| G8 | diplomacy | Audience menu: exchange of technology with both pickers, systems as demand and gift, counter-offers, last words and surrender: replayed audiences equal the original in pictures, generator steps and saves | Should | fixed | #249, [diplomacy-audience](../re/diplomacy-audience.md) |
| G9 | screens | Star system popup: facts of a planet on a right click, guard panel, pressed CLOSE, the viewer's maximum population. Seven facts boxes and the guard panel equal captures; open: a few dark colours in one planet mix | Should | fixed | #250, [star-system-popup](../re/star-system-popup.md) |
| G10 | screens | Colonies list: every row reacts, colonists move between jobs and colonies with the original's questions and refusals, map box, morale faces, event and no-farming texts, help pages. 16 list captures and three orders equal; blockade, event and 25-transport refusals from the code only | Should | fixed | #251, [colonies-list](../re/colonies-list.md) |
| G11 | screens | Tactical screen animations and effects: ship flight, turns and beams with their sounds are built (frames equal the original's). Open: missiles, fighters, explosions, boarding, the hover pulse; options panel; their sounds | Should | open | findings.md G11, #252, [tactical-combat-screen](../re/tactical-combat-screen.md) |
| G12 | screens | Research box and build screen leftovers: right click help box, header detail screen, advisor dialog, pressed button frames; build screen animated item preview, hover pulse, confirmation for special pops, REFIT confirmations. All built and compared with captures (2026-12-19, 0 pixels differ; the help box of a technology followed with #274, English and German); the item preview does not move in the original | Should | fixed | #253, #274, [research-screen](../re/research-screen.md), [build-screen](../re/build-screen.md) |
| G13 | map | Small drawing differences on the galaxy map: 3 pixels of the TURN button edge, the highlighted star name, gate icons and flags beside stars, the fleet selection blink, the second stardate text (option dependent), black hole frame phases | Should | open | findings.md G13, #254, [galaxy-map](../re/galaxy-map.md) |
| M1 | game menu | GAME button, game menu with save, load, settings and leaving; Continue and Load in the main menu | Blocker | open | [#236](https://github.com/kejoat/open-moo2/issues/236) (in progress) |
| M2 | screens | INFO button and its screen | Blocker | open | [#237](https://github.com/kejoat/open-moo2/issues/237) (in progress) |
| M3 | map | Values in the right panel of the galaxy map (money, command points, food, freighters, research) | Blocker | open | [#240](https://github.com/kejoat/open-moo2/issues/240) (in progress) |
| M4 | turn | Turn reports: messages of random events, invaders, risings, lost transports | Should | open | [#225](https://github.com/kejoat/open-moo2/issues/225) |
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
| single routines | every rule routine that can run alone passes the routine oracle with 1,000+ random inputs | partial | `original/tools/oracle/check_*.py`: combat (50 + 11 + more routines, 10,000 cases each), economy, research, diplomacy, diplomacy AI and talk, council, espionage, events, leaders, movement, ship design, AI colonies, buildings, planner and the whole AI fleet pass (300 cases), new game, end game, battle search of step 25 (44 cases) | a list of all rule routines with their check (to count "every"); the four roles of T8 |
| new games | same seed, same galaxy: 25 seeds per galaxy size, every start tech level at least once, few and many players | partial | `galaxygen_cases.py`, `newgame_cases.py`, `newgame_state_cmp.py`: 12 recorded games, all four sizes, 2 to 8 players, advanced starts | 25 seeds per size; every start tech level; byte-equal new-game state (N1) |
| turns, computer players only | 200 turns identical with an idle human on 8 galaxies (events, council votes, monsters, wars) | partial | `original/tools/turncmp/` (turn harness), 10 recorded single turns with draw order and table compare, `OPENMOO2_TURN_PAIRS` parity test; `ai_lockstep.py`: one remake turn from each original save, no-contact series 123 of 123 turn pairs equal, with-contact series 91 of 91 equal in every step ([ai-fleet-planner 9.3](../re/ai-fleet-planner.md)) | the same on 8 galaxies and 200 turns; a driver that records and compares many turns in a row; series with monsters and council votes |
| turns with orders | 3 recorded games of 100+ turns (economy, war, spies, diplomacy) identical | missing | the original can be driven headless (`original/tools/headless/`, REST API); `end_turn` and `--turns` in the remake; order cases against the original (`OPENMOO2_ORDER_CASES`, 3 cases of 2026-12-16), diplomacy actions (18 + 24 live cases) | recorded games with orders; a replay format; the missing orders G2, G6, G7 |
| combat | a staged battle set with every weapon kind and special system, tactical and automatic, identical | partial | combat oracle checks (beam, missile, shield, special weapons, fighters, auto-resolve) with 0 mismatches; recorded battles in the turn pairs (ships, colony, bombed colony, played AUTO) | a staged battle set per weapon and system; tactical battles in the remake (S2); hand-played battle to its end |
| screens | pixel audit of every screen on a screen list at 640x480: no major difference, minor ones listed | partial | the screen inventory below; per-screen captures of the original compared in `tests/ui/*_data_test.cpp` (cases in `local/refs/ui-*`, run by `original/tools/reference_suite.py`) | one audit run with the counts per screen; the gaps G1 to G13 and M1 to M3; shrinking the ignore rectangles listed in `findings.md` of the check of 2026-12-19 |

### Screen inventory (checked 2026-12-19, issue #238, `main` c6d00ec5)

Every screen and popup of the original that the remake has or still lacks. "Equal" = a data-gated test compares it with
captures of the original (outside the pointer and animation rectangles). Buttons and keys of each were clicked in the
remake and, where the remake does nothing, in the original; the findings are rows G1 to G13.

| Screen or popup | Remake | Open rows |
|---|---|---|
| main menu | built; Continue and Load dimmed, MULTI PLAYER does nothing (network play is issue #23) | M1 |
| new game: options, rules window, race, custom race, ruler name, banner, star name prompt | built, equal | N5 |
| galaxy map (stars, nebulae, fleets, lines, names, bottom bar) | built, equal outside the right panel readouts and 3 pixels of the TURN button edge | G1, G2, G13, M1, M2, M3 |
| research box (readout click) | built, pick sends the command, equal | G12 |
| star system popup | built, equal | G9 |
| fleet panel (fleet icon click) | built, all orders | G7 |
| colony screen | built, equal, with its boxes; the notices on entry are open (#257) | G4 |
| build screen and its boxes, REFIT popups | built, equal | G12 |
| colonies list | built, equal | G10 |
| planets list | built; sort, restrictions, SEND with questions and boxes | none found |
| fleets screen | built, all orders | G7 |
| leaders screen | built (both pages) with all orders | |
| diplomacy screen, audience scene, race report | built, with every order | - |
| ship design screen | built, with editing and refits | - |
| landing scene, colonise questions, star name prompt | built, equal | none found |
| tactical combat screen and AUTO, target and colony popups, ground combat screen | built | G11, T12 |
| council screens, score screen, hall of fame, ending clips | built | none found |
| game menu, INFO screen | not built | M1, M2 |
| tax rate box, command summary, freighter box of the map's right panel | built, equal | none found |
| multiplayer screens | not built (issue #23) | |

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
