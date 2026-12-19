# The game state of a new game (issue #182)

Status 2026-12-19. How the remake turns a finished new-game set-up (human choices, computer players' races and AI
personalities, galaxy, start fleets) into the **same record tables a loaded save has**, so that `sim::run_turn` can end
turns on it and the writer can save it. Own words and own names ([`labels.csv`](labels.csv)); no listings, no game texts
(names of races, rulers, stars, ships, leaders and monsters come from the player's data at run time). Companions:
[`new-game-sim.md`](new-game-sim.md) (the draws), [`galaxy-generator.md`](galaxy-generator.md), [`advanced-start.md`](advanced-start.md),
[`formats/save.md`](formats/save.md) (the layout). Code: `src/save/src/new_game_state.cpp`
(`save::build_new_game_save`), wired into `app::start_new_game`; the comparison tool is
[`original/tools/newgame_state_cmp.py`](../../original/tools/newgame_state_cmp.py).

## What is built, in this order

An **advanced start** runs the same parts in the original's order instead (technologies and designs per empire, colonies with buildings, leader offers, contacts, first
jobs, exploration, freighters, fleets; `Builder::advanced_start`, rules in [`advanced-start.md`](advanced-start.md) sections 5 to 8). The list is the pre-warp and average start.

`build_new_game_save` works on the record tables as bytes (`sim::EconomyState`), runs the sim ports that the original also
runs at game start, writes the flat 208,000-byte file and parses it again (so every named field of the `SaveFile` equals its raw bytes):

1. **Players** (identity, colour, picks in both blocks, treasury, stamps, the AI choices of the personality draws).
   *Verified:* the new **AI initialisation** (4 draws per player after the players' own draws: personality from the race row
   `newgame.ai_race_roll`, then the weighted picks of the objective +0x28, the ship class mix +0x205 and the special-system
   theme +0x206; picks and difficulty change the weights) equals the original for all 31 empires of 5 recorded games.
2. **Stars and planets** from the generator (the generator is verified byte for byte: 0 differences in the planet table of all
   five recorded games). Star bytes the generator does not write: the eight 0xFF leader bytes, the eight 0xFFFF words, the
   marks at +0x64/+0x65 (all 72 slots) and +0x67 + n (one per empire), the artifact flag +0x70.
3. **Research set-up:** field 0 done, the chain starts researchable, the app states by the legal rule (below), one hidden app
   made selectable in every field without a selectable app, then the six start fields completed (1 / 6 / 25 start techs for
   pre-warp / average / advanced). *Verified for average:* the 19 known technologies of every empire equal the recorded games.
4. **Designs** (`ShipDesign::init_player_ship_designs`, the original's 0x54FBF; corrected 2026-12-19, issue #256):
   - **Tactical Combat off:** the six strategic designs (hull class k in slot k), picture = hull x 8.
   - **On:** slot 0 is a lightly armed scout of hull class 0 (the AI's design routine with a marker value; name = KENTEXT1 message 4,
     written over the start of a name of the race's list, whose rest stays behind it; the extra-range special once its technology is
     known), slots 1..4 are designs of the same routine: hull classes **0..3 for a human** below the advanced start, else 1..4. Slot 5 is empty
     for a human; a computer player gets hull class 5 with a name of its race's list.
   - **Average start only:** the sixth design becomes the colony ship (a fixed record, cost 500 with the government discount, verified on 17
     empires).
   - **Advanced start:** before every ship of the start fleets the designs of its empire are refreshed as after a technology gain:
     with Tactical Combat off every picture moves on by one (three ships: pictures hull x 8 + 3, the ships themselves show + 1, + 2, + 3), with it on a computer player's
     five classes are designed again (so its slot 0 is no scout any more).
   *Verified 2026-12-19* (1.31 English, headless, twelve new games of both settings and all three start levels): with the option off the
   designs and the ships of the pre-warp and average starts are equal **byte for byte**; with it on all 108 recorded designs are results the
   design routine can give (pictures, names, arcs and counts are random there). Supply range (+0x324), the AI choices
   +0x59F/+0x5A0/+0x5A2/+0x5C4 and the "knows itself" bytes are set too.
5. **Colonies:** slot order = home colonies by star, then the advanced start's colonies in generation order; the home colony
   has 8 pops, 3 infantry, buildings 9 (not for Random-research races), 22 and 40; the pop list is kept in the order farmers,
   workers, scientists; the jobs come from the AI job planner (`Ai::jobs`), which equals the original for 2 of 5 colonies
   exactly and for the farmers of all five (see differences).
6. **Leaders:** the leader file's 67 records, the three special leaders from the set-up draws, stranded heroes, the hire
   value (+0x32: skill points by kind plus 1 / 3 / 4 per extra ability by the tier of its research field), the initial
   offers (advanced start) from the sim port. *Verified:* the leader table of the three average-start games has **0 differing
   bytes** (all 67 records, the three special leaders and the hire values included).
7. **Ships:** the start fleets (`sim::start_ships`, names get " n" with Tactical Combat off, the per-hull counters at player
   +0x578 + 2 x hull), then monsters and the special star's guardian (six fixed record tails, verified on 33 recorded
   records; only name, star and position vary).
8. **Derived values:** star marks (visited, guard, controller, presence masks), the colony calculation, the header, the
   tail (events empty, history block, popup boxes, galaxy scalars and nebulae, message queue split, council start).

The app marks the council winner as "none" (0xFFFF in memory, as the original's load routine does) and, with `--save-to`,
writes the new game once at the start and after every turn end.

## Start technologies (issue #283)

Read from the original's routine (`player_init_tech`) and ported as `sim::start_technologies`. It runs per empire in player order
**right after the AI personalities** (the stream of [`new-game-sim.md`](new-game-sim.md) goes on), and each empire's technologies are followed by
its own designs before the next empire's turn:

1. The first field of each of the eight chains can be researched, field 0 is done, its apps are known. Every other app except those of field 6 is
   selectable when it is **legal** for the empire; a Random-research empire only gets apps of cost-50 fields and of field 23. Legal: not one of the
   `newgame.excluded_apps` (morale buildings with government 6, pollution technologies for the pollution-proof, food technologies for the no-food
   trait), with Tactical Combat off only apps with the flag, app 0x34 only with the race 13 option.
2. Of field 6 only the form that follows the own **government** is selectable (`newgame.government_apps`); this is no draw.
3. A field without a selectable app draws one: `rnd(apps of the field)`, again until the app is legal.
4. The six start fields, with all their legal apps. An advanced start goes on to 25 fields: each is the choice a computer player would make
   ([`research.md`](research.md) 4.2; the human counts as a computer player with objective 1 meanwhile). The chosen field is done, the next one of its chain
   can be researched, the chosen app is known (a Free-research empire knows all legal apps); field 6 raises the government by one.

The remake uses this for the **advanced start**. The pre-warp and average starts still take the older approximation (draws from the galaxy seed, a
drawn app of field 6, no exclusions); their state is unchanged by #283.

## Rules found on the way (verified on 5 recorded games unless noted)

- **App states at the start:** an app of field 0 is known (3); an app of field 6 (four apps) starts hidden for everybody and
  the hidden-app pick makes one of them selectable (a different one per empire: random); every other app is selectable (1)
  when it is legal, an app of field 0x4A **is** selectable (the field no chain reaches), the others are 0. Legal = flag 1
  (with Tactical Combat off), app 0x34 only with the race 13 option on; **Random-research** empires only get the apps of
  cost-50 fields and of field 23. Field states: 1 everywhere, field 0 = 3, field 0x4A = 0, the first field of each of the
  eight chains = 2 (the start fields then become 3 and their successors 2).
- **Free slots are reserved per empire** (colony byte +1, ship byte +0x63): the original recomputes both every turn (a save
  one turn later differs); the remake reserves 6 colony slots per empire in rounds and, for ships, the pattern seen in all
  recorded games (two slots of owner code 8, a run for the human of 7 per colonised star, then rounds of the other empires with the human
  once per round after the run); this is a hypothesis for the length of the run and the colony reservation.
- **Monster ships:** the guardian is owner code 9 and sits at the special star; monsters are owner codes 10..14 (the kind of
  `rnd(5) + 9`); the table order is home fleets, monsters (last star first), guardian (average start); monsters, guardian,
  fleets (advanced start).

## Comparison with saves the original wrote after the same new game (2026-12-16)

Five saves at stardate 3500.0 written by the original 1.31 (English, headless DOSBox, harness saves) with five different
settings: 5 players medium (seed 0x6B1ED453), 5 players medium (0x6B1F0EF8), 7 players large (0x13572468), 5 players medium
advanced start (0x2468ACE0), 8 players small advanced start (0x5A5A5A5A); human races 5, 5, 8, 5, 7. Settings, race, banner and ruler name were read from each save
(`tests/save/new_game_state_parity_test.cpp`, data-gated: `OPENMOO2_NEWGAME_SAVES`, `MOO2_LBX_DIR`,
`OPENMOO2_NEWGAME_OUT`), the state built, and the pairs compared with `newgame_state_cmp.py`.

| Save | Differing bytes of 208,000 | Region summary |
|---|---|---|
| average, 5 players (two games), 7 players | 266 / 271 / 295 | planets 0, leaders 0, tail 0 (one save 32 bytes: a popup the harness had open), ships 10-14, stars 6-7 |
| advanced, 5 players | 90 (1,893 before #283) | colonies, planets, ships and leaders 0, stars 12, players 10, header 68 |
| advanced, 8 players | 113 (2,304 before #283) | colonies, planets, ships and leaders 0, stars 6, players 38, header 69 |

**Advanced starts (2026-12-19, issue #283), verified on 13 games** (2 to 8 players, all sizes but the largest, difficulties 0 to 4, one with Tactical
Combat on): four saves (90 / 113 / 91 / 97 differing bytes, before 1,843 / 2,218 / 2,274 / 1,792) and the memory tables of nine more new games
recorded for [`advanced-start.md`](advanced-start.md). **Colonies with their jobs and buildings, planets, ships, leaders, technologies, designs, contacts, command points and the explored
stars are equal in every byte.** Left are the header and tail rows below, the star names (+0x00..+0x0E), the start attitudes at player
+0x617..+0x626 and, in the memory tables only (taken at the name prompt, not on the map), the owner mark +0x14 of stars the human does not own. The
data-gated parity test checks exactly this.

Every remaining difference and its reason:

| Where | Bytes | Reason |
|---|---|---|
| header +4..+0x24 (description) | 30 | harness saves have none; the remake writes "ruler, race, n colony" (plural form: hypothesis) |
| header settings block (+0x45.. modem strings, port numbers, some switches) | ~40 | the player's own settings file; the original copies it, the remake writes the option defaults it knows (12 switches, the volume pair) and zeros elsewhere |
| header RNG state +0x257 | 4 | the original saves the state after 195 to 32,092 further draws (the user interface draws after the galaxy); not reproducible; the remake saves the state after its own modelled draws |
| colony +1 of free slots | 20-48 | reserved slots are refilled every turn by the original (hypothesis, above) |
| colony pop list / +8, +0xB, +0xE9..+0xF9 | 20-40 | the AI job planner gives workers where the original has scientists in 3 of 5 colonies (the empire-wide research / industry balance sees another state); the derived economy bytes follow |
| star +0..+5 | 6-7 | the special star's name (not in any data file the remake reads) and the human's renamed home star |
| player +0xAA, +0xAC, +0xAE, +0xB2 | 3-5 players | follow from the job split |
| player apps (+0x119 .. +0x1EA, 4-70 per empire) | | the remake draws the hidden apps from the galaxy seed and leaves out the exclusions; the original's place in the stream is known since #283 ("Start technologies"), not used for these start levels yet |
| player designs with Tactical Combat on | pictures, names, some weapon arcs and counts | drawn right after the technologies of each empire in the original (#283); not used for these start levels yet |
| player +0x617..+0x626 | 0-32 per game | the start attitude of every empire to every other, twice (+0x617 and +0x61F), from the race-pair table of the program (`tbl_race_pair_relations`, values -24, -12, 12, 24): left 0 |

**Measured for pre-warp and average starts (2026-12-19, trial build, not in the program; issue #282):** with every start level sent through the original's order
(`start_technologies`, `set_up_start_colony`, `set_first_jobs`, contacts) the eight recorded pre-warp and average games differ in 98 to 188 bytes instead of 197
to 361: ships, planets and leaders 0 (also with Tactical Combat on), in the colony table only the reserved slots (+1), in the empire table only the start attitudes. It also settles two
rules the present builder has wrong for them: the capital depends on the government (6 and 7 have none), not on the Random-research trait, and the artifact
mark +0x70 belongs only to stars with a colony.

## Unknown fields (honest list)

For the advanced start the positions of all draws are known (technologies and designs before the galaxy, leader offers inside it, the
fleets' designs after it); what follows about draws is about the other two start levels. Written as zero or as the constant seen in every recorded game (hypothesis): the popup-box and history constants of the
tail, header +0x10C/+0x10E/+0x110, player +0x59F/+0x5A2/+0x5C4 (8), +0xE5F (0x4F), +0x7C7, +0x7C8, +0x7CB (0xFF), the
per-empire arrays +0x7E4, +0x7F6, +0x837, +0x897 (0xFF), `kPNoPending`-style marks (+0x59E, +0x5A1 = 0xFF), colony +0x12F = 4
and +0x130 = 3 (integration state, infantry), star +0x64/+0x65/+0x67... marks. The set-up routine's own random draws after the
galaxy (hidden apps, design pictures, leader offers) are modelled in a plausible order but their position in the stream is not
known, so the remake's choices in those fields differ from the original's for the same seed.

## Verifying

```
set MOO2_LBX_DIR=<data folder>          set OPENMOO2_NEWGAME_SAVES=<text file, one save path per line>
set OPENMOO2_NEWGAME_OUT=<folder>        openmoo2_tests "new game state: built from the settings*"
py -3 -I original/tools/newgame_state_cmp.py ORIGINAL.GAM OUT\NAME.mine.GAM [--detail player:0]
```

A headless end-to-end run (new game through the screens by input script, three turns with the TURN button, `--save-to`, reload with
`--load`, two more turns) is described in [`../tools/input-script.md`](../tools/input-script.md).
