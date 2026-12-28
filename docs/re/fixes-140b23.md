# What the unconditional logic edits of 1.40b23 do (issue #26)

Status 2026-12-13. Follow-up of [`exe-diff-131-140b23.md`](exe-diff-131-140b23.md) section 4.3, which listed 11 sites
where the community build 1.40b23 changes game logic without a command-line switch. This file says what each edit does,
which community fix it is, what a player notices, and whether the difference was **verified** in the running game
(headless DOSBox Staging 0.83.1, test config, no sound, no window; exact English 1.31 install `1.31-en` against the
comparison install `1.40b23-en`, see [`../../original/tools/install/README.md`](../../original/tools/install/README.md))
or is **static** (read in Ghidra, hypothesis). Code is described in own words; routine names are own names
([`labels.csv`](labels.csv)); no listings, no game data. The full code diff, not only the 11 listed sites, was re-read:
**3 more unconditional rule edits** (items 12-14) and two UI/cosmetic ones (15, 16) turned up (section 3).

## 1. Summary

| # | Site (VA, both builds) | Own name of the routine | Community fix (changelog 1.40, catalogue id) | Status |
|---|---|---|---|---|
| 1 | 0x44d44 | `combat_turn_update` | tech #209 reverts only for player 0 (B3) | 1.31 side **verified** (oracle), 1.40 side static |
| 2 | 0x756ec | `fleet_screen_icon_list` | crash guard, probably the ship-leader crash (A2) | static |
| 3 | 0x7809b | `fleet_box_selected_ids` | cloned colony/outpost ships (B2) | **verified** (synthetic state) |
| 4 | 0xb2f2d | `colony_build_screen_input` | repeat-build cancel after purchase (B1) | 1.31 side **verified**, 1.40 side static |
| 5 | 0xe98f6 | `system_special_reset` | artifact planet loses its bonus (B5) | **verified** |
| 6 | 0xffda5 | `ships_set_destination` | cloned colony/outpost ships (B2) | **verified** (synthetic state) |
| 7 | 0x5dc67 | `galaxy_map_hide_undetected` | tech #255 / Cloaking / Phasing visible on the map (B3) | **verified** |
| 8 | 0xf036e | `mp_setup_screen_fields` | Modem "Comm Info" button disabled (F7) | static |
| 9 | 0x10ca0, 0x7a9cb | - | **not a 1.40 edit**: the two language bytes of the French CD EXE (2) vs. English (0) | verified earlier (#18) |
| 10 | 0x5cafa | `race_selection_screen` | ESC from Custom Race shows "Last Race" (E23) | static |
| 11 | 0x14609f, 0x1461c6 | `vesa_detect`, `vesa_total_memory` | false VESA message (A10) | static |
| 12 | 0x13742-0x13770 | `turn_end_sequence` | credit cheat fix and its rule change (B1, B7) | **verified** |
| 13 | 0x7b12d, 0x7b1f6 | `home_planet_minimum` | improved home systems, `/planets` default 2 (D3) | **verified** |
| 14 | 0x48c01, 0x48c0e | `tactical_combat_main` | tech #113 with ship initiative (B4) | 1.31 side verified (oracle), 1.40 side static |
| 15 | 0x5bede, 0x5cc51 | `race_selection_draw`, `race_selection_screen` | "Last Race" removed from multiplayer, E23 (F7, E23) | static |

Also unconditional but without rule effect: the redraw bounds checks (A1, 14 sites in the video code), the "Post Warp"
and "Cluster" entries of the setup screen (D1, D2: only active when chosen), and two writes into the name field of star
0 (item 16 below). `RKERNEL.COM` (A11) is a separate file. Every other 1.40 code edit is switch-controlled and off by
default (exe-diff section 4.3).

## 2. The 11 listed sites

### 1. Combat turn update (0x44d44)

- **1.31:** at the end of a combat turn the routine walks over all combat ships and, **only for ships of the player
  passed in**, resets the weapon-fired state and advances the cloak state machine (cloak animation states, a 10-step
  counter after which a phased ship falls back to normal cloaking). With ship initiative on, the tactical combat calls
  this update with player 0 only (see 0x48bf5), so only player 0's ships get these updates (verified in the routine
  oracle, 2026-12-18, [`tactical-ai.md`](tactical-ai.md) section 19).
- **1.40b23:** the owner test is removed (6 bytes NOP): every ship is updated on every call.
- **Player view:** with ship initiative on, tech #209 of non-player-0 ships never wears off in 1.31 (*verified*, oracle 2026-12-18). Without it every ship's counter goes down once per turn of its **own** side
  (*verified* oracle 2026-12-24: ten own turns, [`combat.md`](combat.md) H22), because the routine runs once per side and asks for the owner; without that test (1.40b23) it would count on both sides' turns
  and last five (follows from the code, not run).
- **Mapping:** changelog "tech #209 bug" (B3).

### 2. Fleet screen icon list (0x756ec)

- **1.31:** walks a fleet's ship chain (table at 0x18f5d4, 5-byte entries) until the index -1.
- **1.40b23:** stops at any negative index (`jz` -> `jle`).
- **Player view:** none in a sound game; guards against a garbage head (for example no fleet selected) that would walk
  random memory. **Mapping:** most likely the "ship leader crash" (A2, viewing ship leaders without ships). Static.

### 3 and 6. Consumed colony and outpost ships (0x7809b, 0xffda5)

- Ship status byte (ship record +0x64): 0 in orbit, 1 and 2 moving, 5 = slot unused / ship consumed (written when a
  colony or outpost is founded and when a ship is removed), 6 = transport pool (verified in memory 2026-12-13).
- **1.31:** the list of selected ships of the fleet box takes every ship whose selection flag is set; the move order
  then overwrites the status of every listed ship with "moving".
- **1.40b23:** the list skips ships with status 5 (item 3, cave 0x169169), and the move order leaves status 5 untouched
  (item 6, cave 0x16915c).
- **Verified 2026-12-13** (synthetic state, both builds, same save): fleet box of the starting fleet open with all 3 ships
  selected, the colony ship's status set to 5 in memory without a list rebuild, then a destination star clicked.
  1.31: the colony ship is moving again with the frigates (status 2, ETA 2); 1.40b23: it stays consumed (status 5).
  A normal colonisation in 1.31 rebuilds the fleet list right away (checked: the colony ship disappears from the box),
  so the exploit needs a stale list; the exact player recipe is not known (hypothesis).
- **Player view:** in 1.31 a colony or outpost ship can, through a stale fleet list, found a colony and fly on
  ("cloned" ships). **Mapping:** "Cloned cships and opships" (B2).

### 4. Build queue: repeat after purchase (0xb2f2d)

- **1.31:** in the colony build screen, removing or moving queue entries is refused for slot 0 when the item was bought
  this turn (colony record +0x12c non-zero).
- **1.40b23:** the same refusal also for slot 1 when slot 1 holds the "repeat" marker (-10) (cave 0x169020).
- **Player view:** 1.31 lets you buy a repeating item and then cancel the repeat: item and marker go, the bought production stays and counts for the next item (*verified* DOSBox 2026-12-24, 1.31:
  50 points bought for 200 BC, another item in the queue has 50 + the turn's production after the turn). **Mapping:** "Repeat Build bug" (B1).

### 5. Claimed system specials (0xe98f6)

- Star record +0x28 holds the system's one-shot special. The discovery routine (`system_discoveries_at_star`) handles
  2 and 3 (cash finds of 50 and 100 BC), 7 (a colony joins), 8 and 10 (ancient artifacts with free technologies); other
  values seen in saves (4, 5, 11 at Orion) are handled elsewhere (static). When a player's ship claims it, the byte
  becomes a marker 50/60/70/80/90 + player. At the next end of turn the reset routine clears the marker **and the planet
  specials of all planets of that system**.
- **1.31:** this runs for every marker from 50 up. **1.40b23:** markers from 90 (artifacts) only reset the marker, the
  planet specials stay.
- **Verified 2026-12-13** (same save and seeds): (a) marker 90 plus an artifacts planet poked in: 1.31 clears the planet
  special after one turn, 1.40b23 keeps it; marker 50 with a gold planet: both clear it. (b) Natural AI case: an AI
  frigate arrives at an artifacts system and claims it (marker 91); one turn later 1.31 has removed the artifacts planet
  special, 1.40b23 keeps it. (c) Human case: closing the arrival report resets the marker, so the planet keeps its
  special in **both** builds.
- **Player view:** in 1.31 a computer player (and, per the changelog, a LAN player whose opponent ends the turn first)
  loses the research bonus of an relic home one turn after looting it; a human in single player keeps it.
  **Mapping:** "Arti planet bug" (B5).

### 7. Cloaked ships on the galaxy map (0x5dc67)

- **1.31:** the map hides an enemy ship if its "stealth value" exceeds the viewer's best scanner value (scanner range
  minus distance in parsecs; 1000 at the same spot). Stealth value: 500 for the racial stealth ability, plus 500 for each
  of tech #255, tech #121 and tech #209, **but read from the bit field of damaged specials** (ship +0x76)
  instead of the installed specials (+0x17).
- **1.40b23:** also gives 500 when any of the three is installed (+0x17 bit 6, +0x19 bit 7, +0x1a bit 7; specials are
  numbered alphabetically from 1, so these are 6 tech #121, 23 tech #209, 31 tech #255, which fits the
  colony ship's bit 11 tech #146; hypothesis for the names).
- **Verified 2026-12-13:** save with an AI frigate in flight one parsec from Sol. Without the cloaking bit both builds
  show it (visible-fleet list and screen). With the bit set, 1.31 still shows it (icon with "eta 1"), 1.40b23 hides it.
- **Player view:** in 1.31 stealth and cloaking devices do nothing on the galaxy map (only a damaged device hides the
  ship, which is the bug); in 1.40b23 such ships are invisible to long-range scans. **Mapping:** "tech #255 bug" and
  "Cloak techs bug" (B3).

### 8. Multiplayer setup screen (0xf036e)

- **1.31:** the button with hotkey C is created when a connection-type word equals 1 (or a second one equals 1).
- **1.40b23:** the first test compares with 2, so the button is not created for value 1.
- **Player view:** the modem "Comm Info" button disappears (the patch reused its room). **Mapping:** F7. Static, UI only.

### 9. Language bytes (0x10ca0, 0x7a9cb)

Not a 1.40 edit. The comparison in exe-diff used the French CD EXE; these are its two language bytes (French 2 vs.
English 0, `docs/re/setup.md`). Against the exact English 1.31 EXE the code diff has 87 ranges, not 89.

### 10. Race selection: "Custom" picture (0x5cafa)

- One path of the race selection screen created the 14th race button with a picture pointer from another slot
  (1.31 data 0x193840); the other path already used the "Custom" slot (0x1937d8). 1.40b23 retargets the first path to
  0x1937d8 (the only retargeted fixup of the build). **Player view:** after making a custom race and pressing ESC the
  button shows "Custom" instead of "Last Race". **Mapping:** E23. Static (the simple ESC from the picture step shows
  "Custom" in 1.31 too; the full custom-race path was not run).

### 11. VESA detection (0x14609f, 0x1461c6)

- **1.31:** compares the 32-bit result of the VBE call with 0x4F. **1.40b23:** compares only the low byte.
- **Player view:** on some cards 1.31 reports a missing VESA driver; both builds boot in DOSBox Staging. **Mapping:** A10.
  Static.

## 3. Unconditional edits that were not in the list

### 12. End-of-turn order (0x13742-0x13770)

- The end-of-turn routine calls about 40 steps in a fixed order. 1.40b23 moves one step, the **player economy step**
  (`turn_player_economy_step` 0xe4f49: per player maintenance and income into the treasury, statistics, research
  breakthrough check, known-tech cost), from after the colony calculations to **before** the colony step
  (`turn_colony_step` 0xe3fdc) and thus before the battle search, events and colony calculations. Ten call targets
  rotate by one place; nothing else changes.
- **Verified 2026-12-13:** same save, same per-turn seeds, 8 turns in both builds: identical for 5 turns; in turn 6 an
  AI player whose income fell from 9 to 6 BC in that turn gets +6 BC in 1.31 and +9 BC in 1.40b23 (treasury 195 vs.
  198), after that the games drift apart. With an artifact find in the same turn, the RNG state after the turn already
  differs (the economy step and the movement step both draw random numbers, in the other order).
- **Player view:** in 1.40b23 the treasury grows by the income of the **start** of the turn (verified): new costs
  such as buildings, freighters and spies are free in their first turn ("free cash"), and a research breakthrough
  happens before the turn's battles (static: the research check is part of the moved step). Per the changelog this
  stops a colony with an empty queue from earning trade goods and finishing a new item in the same turn.
- **1.31 itself, verified 2026-12-23** (played turns of the English 1.31, start save 3500.1 with more money, a bought
  item): new costs are free in their first turn **there too**. A bought spy: 2600 -> 2612 BC = the income calculated
  after the build (15 gross, with the 3 BC of the trade goods the colony falls back to, less 4 upkeep, of which 1 the
  spy) plus 1 BC that the completion gives back. A bought battleship 4 command points over: 6400 -> 6412 BC, the 10 BC
  of its upkeep not charged yet, the trade goods counted. A completed building likewise gets its upkeep back
  (static), and a new freighter fleet pays 5 BC (static). Both turns in the remake: Classic None books the original's sums, 2612 and 6412; with
  `fix.turn.economy_step_first` they are 2609 (the start-of-turn income 9) and 6409. There the remake does **not** copy
  1.40b23: with the income booked first nothing was taken for a new building, freighter fleet or spy, so their
  completion pays no money back (#495; 1.40b23 keeps the payment, static: the step only moves).
- **What else moves with the step** (static, 2026-12-28; our program did the same until #2003, #2006 and #2007): the count of what the known technologies are worth, so finds, conquests and gifts of the same turn are missing
  in the graph and the ranking of the news; the warning of a nearly empty treasury and the mark for missing food or freighters, which then judge by the turn before; and a lucky research event can meet a field that was
  finished a moment earlier in the turn. The remake leaves the first two at the place of 1.31 and draws another event in the third case.
  **Mapping:** "Credit cheat fix" and "Credit cheat rule change" (B1, B7).

### 13. Home system planet minimum (0x7b12d, 0x7b1f6)

- **1.31:** if the home system has fewer than 3 planets (body type "planet", not asteroid belts or gas giants), the
  generator makes exactly `3 - count` attempts; each picks a usable orbit and either generates a new body there or
  turns the body in it into a planet. Every attempt makes a planet, but the orbit pick also accepts orbits that already
  hold a planet (a quirk, [`galaxy-generator.md`](galaxy-generator.md), verified 2026-12-15, #70), which then is only
  rolled again; so 3 is a target, not a guarantee (the 1.31 samples had homes with 2 planets and 4 bodies).
  **1.40b23:** repeats the attempts until the count reaches the `/planets=` value, default **2**: one other planet is
  guaranteed, but no attempt is made towards a third.
- **Verified 2026-12-13:** with the fixed-seed option (data 0x18b27c poked at the main menu, so both builds generate
  from the same galaxy seed), 4 of 4 seeds gave different galaxies (other Orion position, other home systems); a
  recording of all `rnd()` calls of seed 0x11111111 showed the first difference at call 8196, inside this step (1.31
  creates one more planet, 1.40b23 has stopped).
- **Player view:** home systems differ for the same seed. In the 4 sample galaxies both builds gave every home system
  2 to 5 planets (1.31: 52 home planets in total, 1.40b23: 49). **Mapping:** "Improved home systems" / `/planets=` (D3).

### 14. tech #113 with ship initiative (0x48c01, 0x48c0e)

- In the combat loop used when ship initiative is on (the branch taken when the word at 1.31 data 0x175853 is non-zero,
  set from the option byte 0x191be9 at the set-up; the branch sorts the ships by initiative), 1.31 calls the tech #223 damage
  step for both sides; 1.40b23 calls the tech #113 step first and then the tech #223 step at both places
  (cave 0x1694b9).
- **Player view:** with ship initiative on, a ship caught by a tech #113 is destroyed instead of only held.
  **Mapping:** "tech #113 with INI bug" (B4). The 1.40 side is static; the 1.31 loop is verified in the routine oracle
  ([`tactical-ai.md`](tactical-ai.md) section 19). (exe-diff 4.3 grouped these two calls with the redraw fixes.)

### 15. Race selection extras (0x5bede, 0x5cc51)

- The selection test "index == 13" becomes "index >= 13", and the creation of one race button (the "Last Race" button)
  is skipped when a menu-state value (1.31 data 0x191a08) is 15 or more (multiplayer paths, hypothesis).
- **Player view:** no "Last Race" button in multiplayer race selection. **Mapping:** F7 / E23. Static, UI only.

### 16. Name field of star 0 (0x7bba7, 0x9237b)

- 1.40b23 keeps its switch state (`/noreport`, `/noscan`, `/nohousing` bits) in byte +0xe of star 0 (Orion) and sets
  byte +0xd to 0: once during galaxy generation and around every star-rename input box. Without switches the byte is
  0, so a star-0 name of 14 or 15 characters is cut to 13 (cosmetic; static). Not to be reproduced.

## 4. Consequences for the remake

**Classic mode follows 1.31 at every site above** (and ignores the 1.40 switches): owner-filtered combat update,
`-1`-terminated walks (with own bounds checks), consumed ships revivable by a stale list, repeat-cancel allowed,
claimed system specials wipe all planet specials of the system, cloaking bits read from the damaged-specials field,
the 1.31 end-of-turn order, `3 - count` rounds of the home planet minimum, the 1.31 initiative combat loop, 1.31 UI.

**Modern mode may offer these as options** (suggestion; the decision belongs to ADR 0006 / #15):

| Option | Suggested default in Modern | Why |
|---|---|---|
| Cloaking/stealth/phasing hide ships on the galaxy map (B3) | on | plain bug fix |
| tech #209 wears off for every player (B3) | on | bug fix |
| tech #113 destroys with ship initiative (B4) | on | bug fix (1.31 itself fixed half of it) |
| Looted relic homes keep their bonus (B5) | on | bug fix |
| Consumed colony/outpost ships cannot move (B2) | on | exploit fix |
| No repeat-cancel after purchase (B1) | on | exploit fix |
| Economy step before the colony step (B1, B7) | off | fixes one exploit but adds "free cash" in the first turn of new costs and moves breakthroughs before combat; better a targeted fix of the double counting |
| Home system planet minimum N (D3) | 1.31 rule | 1.40's default 2 is weaker than 1.31's 3 attempts; offer 2-5 with a guaranteed loop |

Not applicable: VESA (A10), redraw bounds (A1), multiplayer button changes (F7), the fleet-list crash guard (A2, the
remake must not crash anyway), the star-0 name bytes.

**Rule for parity tests:** never use the 1.40b23 build as an oracle at these sites. More than that: with the same seed
1.40b23 builds a **different galaxy** (item 13) and its RNG stream drifts from 1.31 whenever the economy step and a
later step both draw random numbers (item 12), so a 1.40b23 run is no seed-exact reference for new games or for turn
processing at all. The parity oracle is the exact 1.31 install only.

## 5. How the checks were run (reproduce)

- Installs: `install_moo2.py --english-data <folder>` (1.31-en) and `--v140-data <folder>` (1.40b23-en); runner
  `original/tools/headless/headless.ps1` with `MOO2_INSTALL=1.31-en` / `1.40b23-en`.
- Memory (DOSBox Staging 0.83.1, both builds): code VA + 0x224000 = linear; 1.31 data VA + 0x21e000 = linear, 1.40b23
  data = 1.31 data VA + 0x8000 + 0x21e000. Tables are pointers in data globals (labels `*_ptr`); a save file holds the
  same tables byte for byte (colonies at file offset 0x25d, planets 0x162e9, stars 0x17ad3, players 0x1aa0e, ships
  0x21f58, 500 x 0x81 bytes), so a test state is prepared by editing a copy of a save (never in `original/`).
- Same start: load the same 1.31 save in both builds (1.40b23 loads 1.31 saves), write the same value into `rng_state`
  before each turn, end the turn, compare the tables. New galaxies: write a seed into `rng_fixed_seed_option` at the
  main menu (it seeds the new game too). `rnd()` recording: a 5-byte jump at 0x124814 into a stub in free conventional
  memory that stores n, caller and result (as in [`rng.md`](rng.md)).
- The driver scripts were throw-away (local, not committed); every step above is a REST memory read/write, a click or a
  key press of `headless.ps1`.

## Appendix: the two extra entries of the options screen (D1, D2; static, 2026-12-19, #239)

Both are a marker on top of an entry 1.31 has (option-state area, data offset 0x4dd: +1 "Post Warp", +2 "Cluster"), so
the settings bytes of the save keep the values of that entry.

- **Post Warp** = tech level *average* (1) with the marker. Clicking the box goes average, post warp, advanced. At the
  end of the new-game routine (1.31 0x1278a, before the last reseed) the cave code calls the gain-a-technology routine
  (0xe4204) for every empire with a list of 23 technology numbers, before that with 5 more when Tactical Combat is on;
  then it writes four research field states: fields 3, 4 and 21 = 3 (done), field 20 = 2 (can be researched). The 28
  numbers are the table at data offset 0x802. The start fleets are built before, so they are those of an average start.
- **Cluster** = galaxy size *large* (2) with the marker. The generator runs with size class 3 (71 stars, its grid and
  splinter limit), but the size set-up (0x8cf09) gives it the extent of large (1011 x 800), placement scale 15,
  whole-map scale 20 and zoom step 3.

Remake: two options instead of hidden entries: `opt.newgame.post_warp_start` (the same technologies and field states at
an average start, then the ship designs once more) and `opt.galaxy.star_cluster` (every size above small on the map of
the next smaller size at three quarters of its scale; for huge these are the numbers above, except that the nebulae use
the whole map instead of the 506 x 400 pixel corner).
