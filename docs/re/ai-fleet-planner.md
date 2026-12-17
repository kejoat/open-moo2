# AI fleet planner (#192)

What the classic AI does with its ships every turn: turn step 14 (`ai_fleet_pass`, after the empire building planner of
step 13 and before the settling pass of step 15) gives every computer empire's fleets their missions (attack and
invasion, colony ships with escorts, defence of threatened stars, transports, idle fleets, gathering) as movement
orders, then moves the monsters. The tables it reads come from the AI data pass of step 5 ([`ai-colonies.md`](ai-colonies.md)
6a; the parts only the fleet planner reads are in section 2 here). Status marks: *verified (oracle)* = the original routine
and the model compared on random variations of real saves in the routine oracle, *static* = read in the disassembly only.

Models: [`original/tools/ai_fleets.py`](../../original/tools/ai_fleets.py) (pass, planner order, shared state) and its parts
`ai_fleet_data.py`, `ai_fleet_attack.py`, `ai_fleet_colony.py`, `ai_fleet_defence.py`, `ai_fleet_misc.py`. Checks:
`original/tools/oracle/check_ai_fleet*.py` on the shared set-up `oracle/fleet_harness.py` (the original's whole data pass
runs for real in the emulator, then one planner routine on both sides; every game table, the planner tables and the
generator state are compared). C++: `src/sim/include/openmoo2/sim/ai_fleets.hpp`, `src/sim/src/ai_fleet*.cpp`.

## 1. The pass and the planner order

The pass visits every empire, **highest index first**, whose personality byte (+0x28) is not 100 (human) and whose
drive counter (+0x5A0) is not 0; an empire without the pick byte +0x8BC is skipped while the event of slot 9 runs. Per
empire (`ai_fleet_planner`) in this order:

| # | What | Section |
|---|---|---|
| 1 | the colonisable planets inside the extended range (free, kind 3) with their neighbourhood worth, sorted by worth | 4 |
| 2 | star marks: every star colonised by an empire the planner treats as an enemy (player +0x80E + k) gets all ten turn marks | 6 |
| 3 | monster marks: per star the owner of a monster in orbit | 6 |
| 4 | planets already claimed (colony ships on the way, outpost bases queued) leave the list | 4 |
| 5 | invasion plan (target planet player +0x7C7, owner +0x7CA): the fleet at the staging star goes; war is declared when due | 6 |
| 6 | attack missions, kind 6 (with the bonus argument 2) | 3 |
| 7 | defence of threatened stars | 5 |
| 8 | attack missions, kind 1 (2) | 3 |
| 9 | colony ships | 4 |
| 10 | attack missions, kind 2 (2), then kinds 6, 1, 2 (0) | 3 |
| 11 | transports | 6 |
| 12 | idle fleets | 6 |
| 13 | gathering, when the empire info word +0x18 equals +0x0A or the difficulty is 0 | 6 |

After all empires the monsters move (section 7).

## 2. Data pass tables the planner reads

*Verified (oracle) 2026-12-17*: model `ai_fleet_data.data_pass` (the parts of [`ai-colonies.md`](ai-colonies.md) 6a via
`ai_data.compute`, then `data_tables`), check `oracle/check_ai_fleet_data.py`: the original's whole routine 0xD3D34 runs
for real (stand-ins only for the heap allocation, the screen update and the surrender hand-over 0xE4AB3, whose calls
are counted against the model's surrender test) on random variations of real saves (ship kinds, missions, places,
modes, hiding and any-star specials, nebula stars, treaty classes, human / dead empires, ranges, colonised masks,
surrender marks, outpost bases, Tactical Combat on and off); every table below, both planet worth tables, the ship /
player / star / colony / planet / leader tables and the generator state equal in 2,010 cases (6 saves), negative
controls fail. Layout of every table: `DATA_TABLES` in `ai_fleets.py` (the original allocates all 25 blocks first,
the base worth table is a fixed block).

Order of the pass (each step reads only what the steps before wrote):

| # | Step | Tables |
|---|---|---|
| 1 | clear the empire info, strength, nebula strength, bomb, `at_star`, en-route and sighting tables | |
| 2 | ship loop, last ship first, modes 0..2 (negative mode bytes pass too): place = star +0x65 (mode 0), +0x65 - 500 with turns left +0x6D (mode 1), the star at the ship's position (mode 2, the extra map record counts); places at or beyond the star count are skipped | |
| 2a | per living foe (not the owner), only for a ship of kind +0x11 = 0: strength against ships (0x5EF17) into `strength` and added to the owner's info +0x1A + 4 foe, strength in a nebula (0x5EF09), the four bomb strengths (0x5F379, written again for every foe); owner below 8 and turns below 10: `at_star[star][owner][foe][turns]` += the nebula strength at a nebula star (star +0x6F) else the normal one | `strength`, `strength_neb`, `bomb`, `at_star`, info +0x1A |
| 2b | per living foe, owner below 8: en-route mark (6a); the sighting mark `visible[star][owner]` = 1 unless the owner has the pick +0x8BB or one of the specials 0x1F, 6, 0x17 works on the ship (0x5D3DB) | `visible` |
| 3 | player +0x5EC + 4 foe: cleared for every empire, then the sum of `strength[ship][foe]` over the empire's ships | player table |
| 4 | per star, turn 0..8: `at_star[..][t + 1]` += `at_star[..][t]` (strength there within t turns), en-route cumulation | `at_star` |
| 5 | star range masks (6a); `turns[a][b][p]` = travel turns 0xFFBD6 for a, b both in p's extended range, else 0xFF; the cache of 0xD3576 is set to 0xFF | `turns`, `stop_cache` |
| 6 | `ship_turns` and `ship_turns2` set to 0xFF; per ship in mode 1: `[ship][destination]` = turns left (destination 0x1003F2, flat index), and when the ship can still be ordered (0xFF6BE) for every other star of the owner's extended range the eta of a trip plan for the ship alone (0xFF799, 0xFF = none) | `ship_turns`, `ship_turns2` |
| 7 | colony records, star counters, empire info counters (6a); base planet worth 0xD302E, neighbourhood worth 0xD3125 | `colony_info`, `star_info`, `info`, worth tables |
| 8 | empire ratings 0xDC47C (100 rnd(2) draws in a 5-empire game; the free planet flag calls the best free planet search 0xD8C79, which may reset an outpost base queued at a star without a free planet to "nothing") | `tech` |
| 9 | warship list: ships of kind 0, owner below the empire count, mode below 3, mission +0x7F not 4 (last ship first); a ship in orbit gets its refit gain (0xD33D1) in `refit_gain` and, when not 0, an entry (ship, gain) in its owner's refit list (the gain is also written into the next free slot when it is 0) | `ship_list`, `refit_gain`, `refit_list` |
| 10 | each empire's refit list sorted by ascending gain (library sort, comparator 0xD356F); `fleet` set to 0xFF; the list sorted by 0xD3318 (owner, then stars before other places by star number, then x, then y); `fleet[owner][place]` = first list index at the star (place below 0x48) or, for every other place, at the slot of the star count | `refit_list`, `ship_list`, `fleet` |
| 11 | `reach` cleared; per listed ship (last first): place as in step 2 (a place at or above 1000 = the star at its position), any-star flag = special 0xB; per foe (not the owner) and star s of the foe's extended range or the ship's own star: t0 = turns left + 0xD3576(owner, place, s, any-star flag); `reach[s][owner][foe][t]` += the ship's (nebula) strength for every t from t0 to 9 | `reach`, `stop_cache` |
| 12 | `colony_worth[planet][owner]` = the base worth of every colonised planet to its owner | `colony_worth` |
| 13 | star value and threat (below) | `star_value`, `star_threat`, `stop_cache` |
| 14 | stage weights 0xDBE84 per empire, last first (weights = `star_threat`, which it zeroes around each pick; base = `star_value`) | star +0x41, player +0x59E |
| 15 | surrender step and the arrival mask clearing (6a) | star table |

**Star value and threat** (per star with any colonised bit +0x38, per empire e with a colony there):

- best colony of e at the star: the planet with the highest `colony_worth` (compared as a signed word);
- hostile empires of e: every other empire while e is at war (treaty class 4..6 towards anyone) with nobody, otherwise
  only the human empires;
- threat = sum over hostile q and stars t with q's strength there now (`reach[t][q][e][0]`) of that strength / (turns + 1),
  turns = 0xD3576(q, t, star, any star), counted only below a limit: 8, or 1 / 4 when q has fewer than a fifth of e's
  colonised stars (info +6; 1 when q has exactly one);
- value = (sum of `colony_worth[k][e]` over every other planet k within 2 turns of the star (0xD3576(e, star, star of k,
  in range))) / 16 + the best colony's worth;
- `star_value` = value, `star_threat` = ((threat + 7) / 8) x ((value + 7) / 8) (unsigned 32-bit).

**Quirks** (kept in the model where they change a compared table, otherwise kept safe and noted): the info sums of
monster ships (owner 8 and above) are written behind the empire info table (into the star counters, which are cleared
afterwards); a ship whose place gives no star (mode 2 away from a star, a negative mode byte) indexes star -1, so the
en-route, `at_star`, sighting and `reach` writes and the 0xD3576 calls land before the tables (the model skips them;
none of the tested saves has such a ship); a colony owner -1 behind a planet would write into the previous planet's row
of `colony_worth`; an owner byte above the empire count leaves the ship off the list. The ratings model had a wrong
troop term for large products (word wrap before a floor division instead of a 32-bit product with C division), fixed.

**C++** (`AiFleets::data_tables`, `src/sim/src/ai_fleet_data.cpp`, after `Ai::data_pass` and `Ai::strength_pass`, which
now also keeps the nebula and bomb strengths and the base planet worth): every table above, the stage marks and the
ratings with their draws (`AiFleets::empire_ratings`, needs `AiFleetEnv::design / combat / research`; also the table
of turn step 16). Not ported: the surrender decision (`Ai::data_pass` still only clears the marks). Test
`tests/sim/ai_fleet_data_test.cpp`: a small world, and the data-gated comparison with the model on the player's saves
(`original/tools/ai_fleet_data_cases.py`, optionally with random variations): 119 saves (17 + 102 variations) equal
(2026-12-17).

## 3. Attack missions

## 4. Colony ships

## 5. Defence

## 6. Invasion plan, transports, idle fleets, gathering

## 7. Monsters

## 8. C++ port and checks
