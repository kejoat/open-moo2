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

All three start levels run the same set-up, in the original's order, with one random stream (issues #283 for the advanced start, #282 for
the pre-warp and average start). `build_new_game_save` works on the record tables as bytes (`sim::EconomyState`), runs the sim ports that the
original also runs at game start, writes the flat 208,000-byte file and parses it again (so every named field of the `SaveFile` equals its raw
bytes). The steps, *verified* on all recorded games below unless noted:

1. **Players** (identity, colour, picks in both blocks, treasury, one date per empire at +0x229, the AI choices of the personality draws: 4 draws
   per player after the players' own draws: personality from the race row `newgame.ai_race_roll`, then the weighted picks of the objective +0x28,
   the ship class mix +0x205 and the special-system theme +0x206; picks and difficulty change the weights).
2. **Pair relations** (`Diplomacy::init_pair_state`): the **start attitude** of every empire to every other by their two races
   (`diplomacy.race_attitude`: -24, -12, 0, 12 or 24), stored as the attitude (+0x617) and as the value it drifts to (+0x61F); no treaty, empty
   counters and marks. No draws.
3. **Per empire, in player order: its technologies, then its designs** (next section and "Designs"), drawn right after the personalities. The
   fields completed are 1 / 6 / 25 for pre-warp / average / advanced.
4. **Stars and planets** from the generator (reseeded with the galaxy seed). Star bytes the generator does not write: the eight 0xFF leader bytes,
   the eight 0xFFFF words, the marks at +0x64/+0x65 (all 72 slots) and +0x67 + n (one per empire). **Names:** star 0 (the guarded star) and the
   home stars get their own name by a copy that ends with the name's end mark, so the end of a longer drawn name stays behind it in the field.
5. **Colonies** with pops, buildings and garrison (`sim::set_up_start_colony`, [`advanced-start.md`](advanced-start.md) section 6): slot order = home
   colonies by star, then the advanced start's colonies in generation order. The **capital** depends on the government (6 and 7 have none).
6. **Leaders:** the leader file's 67 records, the three special leaders from the set-up draws, stranded heroes, the hire
   value (+0x32, 0x946B7: skill points by kind plus 1 / 3 / 4 per extra ability by the cost of its research field, below 1000 / below
   5000 / more), the offers of an advanced start. **Quirk:** an ability of no field (-1) sets the sum to 1 instead of adding 1, so leader 65 with
   such a drawn ability costs next to nothing. *Verified* 2026-12-23 (1 of 100 recorded new games).
7. **Ships:** the average start's fleets (`sim::start_ships`, names get " n" with Tactical Combat off, the per-hull counters at player
   +0x578 + 2 x hull), then in every game the monsters and the special star's guardian (six fixed record tails, verified on 33 recorded
   records; only name, star and position vary).
8. **Reserved colony slots** (`sim::star_controller_pass`, the turn's step 40 run once): every free slot has 0xFF at +1, but one slot per free planet
   at a star an empire holds alone with a colony ship, handed out round robin from empire `stardate mod empires`. So only an average start has
   any, and an empire whose home system has no other planet (kind 3) to settle gets none. (It is not a fixed number per empire.)
9. **Contacts, then the first jobs** of every colony from the highest slot down (`sim::set_first_jobs`, [`advanced-start.md`](advanced-start.md)
   section 7) and the guard bit of its star; ranges, drives and the whole colony calculation. The jobs are not the AI's job planner.
10. **Advanced start only:** exploration, freighters, fleets ([`advanced-start.md`](advanced-start.md) section 8).
11. **Marks:** star masks, the home stars' controller = their owner, the mark "artifacts used" (+0x70) **only at stars with a colony**, the citizen
    counters, the **reserved ship slots** (`sim::ship_slots_reserve`, the turn's step 35: two slots for owner code 8, the human's queued builds, then
    round robin).
12. Header, tail (events empty, history block, popup boxes, galaxy scalars and nebulae, message queue split, council start).

`opt.newgame.post_warp_start` (Remake, from 1.40b23) adds its technologies and new designs after step 11 of an average start.

### Designs

`ShipDesign::init_player_ship_designs` (the original's 0x54FBF):

- **Tactical Combat off:** the six strategic designs (hull class k in slot k), picture = hull x 8.
- **On:** slot 0 is a lightly armed scout of hull class 0 (the AI's design routine with a marker value; name = KENTEXT1 message 4,
  written over the start of a name of the race's list, whose rest stays behind it; the extra-range special once its technology is
  known), slots 1..4 are designs of the same routine: hull classes **0..3 for a human** below the advanced start, else 1..4. Slot 5 is empty
  for a human; a computer player gets hull class 5 with a name of its race's list.
- **Average start only:** the sixth design becomes the colony ship (a fixed record, cost 500 with the government discount).
- **Advanced start:** before every ship of the start fleets the designs of its empire are refreshed as after a technology gain:
  with Tactical Combat off every picture moves on by one (three ships: pictures hull x 8 + 3, the ships themselves show + 1, + 2, + 3), with it on a
  computer player's five classes are designed again (so its slot 0 is no scout any more).

The repairs of ship design chosen for the game (`fix.design.*`) act on these first designs too (#976, `start_new_game`), and those of the computer's research (`fix.research.*`) on the technologies of an advanced start (#995); without them both are the original's.
With the stream at the original's place the designs are equal byte for byte with Tactical Combat on as well: pictures, names, arcs and counts
(one recorded game per start level). Supply range (+0x324) and the AI choices +0x59F/+0x5A0/+0x5A2/+0x5C4 are set too.

The app marks the council winner as "none" (0xFFFF in memory, as the original's load routine does) and, with `--save-to`,
writes the new game once at the start and after every turn end.

### What changed for players of the remake (2026-12-19)

**A pre-warp or average game started with the same seed is not the game an earlier build of the remake made from it.** The galaxy, the empires' races
and the leaders are the same; different are the technologies a race with hidden or Random-research technologies may choose from, the designs with Tactical
Combat on, the first jobs, the attitudes of the empires to each other (they were all 0) and the name of the guarded star. Now it is the game the original
makes from this seed. Saved games are not touched: loading never runs the set-up, and no recorded reference case is made from a new game of the remake.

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

All start levels use this since #282. (Before, pre-warp and average starts drew a hidden technology per field from the galaxy seed, also in field 6, and
did not know the exclusions of step 1.)

## Rules found on the way

- **Monster ships:** the guardian is owner code 9 and sits at the special star; monsters are owner codes 10..14 (the kind of
  `rnd(5) + 9`); the table order is home fleets, monsters (last star first), guardian (average start); monsters, guardian,
  fleets (advanced start).
- **Artifacts mark:** +0x70 of a star says that its artifacts are used up. The earlier remake also set it at artifact stars nobody had settled, so the
  technologies for the first landing there were lost (the effect is read from the turn step that tests the mark, not seen in a game).
- **Nebula records:** the four records of the tail are not cleared when the generator gives a pass up and starts over, so a record of the failed pass can
  lie behind those in use (`GeneratedGalaxy::nebula_slots`); the count says how many are valid.
- **Autosave of a new game:** the original saves slot 10 at the end of the set-up, without asking for the switch "auto save" (0x12759, *static*; only the save every fourth turn asks for it, 0x13822), before the generator goes back to the seed and with an empty
  description; most recorded saves below are this file.
- **The first turn starts on the galaxy seed** (#946, *verified* 2026-12-24): the very last step puts the generator back to it, whatever the set-up drew. All 111 recorded saves
  made on the first map hold it, with one or several people at the computer. Until then the remake went on behind the last draw of the set-up, so the luck of every new game was another one than
  in the original from its first turn on. `build_new_game_save` writes the seed now and hands out the state before the reset (`setup_end`) for the comparison with the automatic save.

## Comparison with saves the original wrote after the same new game (2026-12-19)

Eleven saves at stardate 3500.0 written by the original 1.31 (English, headless DOSBox). Settings, race, banner and ruler name are read from each save,
the state is built and the pairs are compared (`tests/save/new_game_state_parity_test.cpp`, data-gated: `OPENMOO2_NEWGAME_SAVES`, `MOO2_LBX_DIR`,
`OPENMOO2_NEWGAME_OUT`; by field: `newgame_state_cmp.py`). **All record tables (colonies, planets, stars, leaders, empires, ships) and the generator behind the
last draw of the set-up (`setup_end`) are equal in every byte;** the header's generator is the galaxy seed since #946; what is left lies in the header and is not made by a rule of the new game:

| Save | Level, empires, Tactical Combat | Differing bytes before #282 | now | Description | Options | Other |
|---|---|---|---|---|---|---|
| `24c34f91` | average, 5, off | 231 | 80 | 0 | 43 | 37: last save slot 1, generator state set by the recording tool 4, its open popup 32 |
| `3580b233` | average, 5, off | 236 | 69 | 26 | 43 | 0 |
| `dd8c32fe` | average, 7, off | 246 | 68 | 25 | 43 | 0 |
| `86039d6d` | average, 5, off | 227 | 72 | 29 | 43 | 0 |
| `1e807e76` | average, 5, on | 359 | 67 | 24 | 43 | 0 |
| `3de75e74` | pre-warp, 5, off | 197 | 72 | 29 | 43 | 0 |
| `7e79e859` | pre-warp, 5, on | 307 | 68 | 25 | 43 | 0 |
| `f0619bb3` | advanced, 5, off | 90 | 68 | 25 | 43 | 0 |
| `11c37e1a` | advanced, 8, off | 113 | 69 | 26 | 43 | 0 |
| `012180f6` | advanced, 5, off | 97 | 74 | 31 | 43 | 0 |
| `13477d9b` | advanced, 5, on | 91 | 68 | 25 | 43 | 0 |

The **tables of 34 more new games** recorded from memory for the generator, the set-up and the 1.40b23 comparison are equal too: pre-warp, average and advanced, all
four sizes, all ages, difficulties 0 to 4, 2 to 8 empires, human races 0, 1, 2, 4 to 9, 11 and 12 (nine of them were recorded without the leader table). One byte of a star, its owner mark (+0x14), is compared by rule there: the set-up writes it before the contacts are known (only the human's own stars, with the
all-seeing pick every settled star), the first drawing of the map writes it again with the empires the human is in contact with (`save::star_mark`).

Every remaining difference and its reason:

| Where | Bytes | Reason |
|---|---|---|
| header +4 (description) | 24-31 | ten of the saves are the original's own autosave at the end of the set-up, whose description is empty; the remake writes "ruler, race, n colony" as the original does for a save by hand (equal in `24c34f91`; the plural form, H string 0xBD for every number but 1, outposts not counted: *verified* 2026-12-27 with a save by hand of an empire with three colonies) |
| header +0x45 .. +0xBF, +0xE1, +0xE4 | 43 | the network, modem and serial port set-up of the player's own settings file; the original never takes them from a save ([`formats/save.md`](formats/save.md) "Settings block"), the remake has no such settings and writes zeros |
| header +0x43 | 0-1 | slot of the player's last save, changed by every save and load |
| header +0x257 | 4 | these saves are the original's automatic save, written just before the generator goes back to the galaxy seed; saves made on the map are equal (#946) |
| tail 0x31B5A .. (popup boxes) | 0-32 | the recording tool had a popup open |

## Unknown fields (honest list)

Written as zero or as the constant seen in every recorded game (hypothesis for their meaning): the popup-box and history constants of the
tail, header +0x10C/+0x10E/+0x110, player +0x59F, +0xE5F (0x4F), `kPNoPending`-style marks (+0x59E, +0x5A1 = 0xFF), colony +0x12F = 4, star
+0x64/+0x65/+0x67... marks. Not met in a recording, only read from the program: the owner marks with the all-seeing pick in the save of the set-up, two empires of one
race (only the first one's home star would get the home name; the set-up never draws a race twice). Network games are not covered.

## Verifying

```
set MOO2_LBX_DIR=<data folder>          set OPENMOO2_NEWGAME_SAVES=<text file, one save path per line>
set OPENMOO2_NEWGAME_OUT=<folder>        openmoo2_tests "new game state: built from the settings*"
py -3 -I original/tools/newgame_state_cmp.py ORIGINAL.GAM OUT\NAME.mine.GAM [--detail player:0]
```

A headless end-to-end run (new game through the screens by input script, three turns with the TURN button, `--save-to`, reload with
`--load`, two more turns) is described in [`../tools/input-script.md`](../tools/input-script.md).
