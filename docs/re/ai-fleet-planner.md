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
  `fix.ai.strong_ships` stops it at the top, and takes the best colony's worth unsigned (#2031).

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

*Verified (oracle) 2026-12-17*: `check_ai_fleet_attack.py` (stages `defence`, `attack`, `target`: 800, 800, 699 random cases) on
4 saves, 0 mismatches; C++ `ai_fleet_attack.cpp` + `Ai::planet_defence` / `Ai::orbital_base` (`ai_planet_defence.cpp`)
equal to the model on 146 generated cases (`ai_fleet_attackcolony_test.cpp`, data-gated).

**Attack missions** (`ai_attack_missions` 0xD97EE, arguments: category `kind` 1, 2 or 6 and a pop limit `x`, 2 or 0 in
the planner's calls): for every star, highest first, where the fleet index (`fleet` table, data pass) has an entry of
the empire, `ai_attack_from(star, no target, kind, x)`.

**One fleet** (`ai_attack_from` 0xD94B3):
1. The group (`ai_fleet_group` 0xD93F8): the ship of the fleet index and the following ships of the warship list while
   they belong to the empire and are at that star; a ship with mission +0x7F = 5 is skipped unless the star is the
   empire's staging star (player +0x59E). The first ship is always taken.
2. Every colony, highest slot first, of an owner the empire treats as a target (`ai_fleet_hostile` 0xD7669: not itself,
   treaty state 4..6 and the per-pair bytes +0x80E, +0x62F, +0x637 clear) - or, with a target structure, of the
   owner named in its word +0: skipped when its star is marked weak in this call, is outside the empire's normal range,
   or the group's trip there fails or takes 10 turns or more. Otherwise `ai_target_score` gives the score and writes the
   colony's category; the score is kept for category `kind` (category 1 also copies planet, worth and value of the
   working copy into a given target structure when the score is a new best and the copy's planet word is not -1);
   a positive score of another of the three categories is zeroed. A score of a category other than 1, 2 and 6 would be
   kept without counting as found (a quirk of the code; `ai_target_score` never returns one with a positive score).
3. Nothing found, or a target structure given: done (the invasion plan of section 6 uses the call only for the scores).
4. Scores below 2/3 of the best (`3 x score < 2 x best`) are cleared over all 250 slots, then a weighted draw
   (0xFE92D, `rnd(sum)`) picks the colony; the fleet index entry of the star becomes -1, the group gets the trip to the
   colony's star (`plan_trip` + `set_destination`) and every ship mission +0x7F = the picked colony's category.

**Score of a colony** (`ai_target_score` 0xD8ED2; owner `o`, star `s`, trip `turns`):
- A colony whose pop count (+0xA) is below `x`, without byte +6 and with the empire's byte +0x27 not 1, is skipped (score
  0) when one of its pops (+0xC + 4 k, low nibble) is of the empire's own race.
- Fleet strength `fs` = sum of the group's data pass strengths against `o` (the nebula table when the star has byte
  +0x6F), bomb strength `bombs` = sum of the bomb table at the colony's planetary shield level (0..3: buildings 23, 24,
  28), size = sum of `1 << hull class`. Without a target structure and with size above 150: `fs = max(fs / 150 x size,
  fs)` (32-bit).
- Rival power `R` = the reach table `[s][o][empire][turns]` plus the ships the colony can finish in time: up to seven
  queue entries while treasury (player `o` +0x32) + progress (+0x125) is positive and fewer than `turns` were counted;
  an entry -(ship + 100) of a warship (ship kind 0) counts when its cost (+0x5E) fits into the progress (the progress
  shrinks by it) or the price to buy it (0xE1002) fits into the treasury (treasury shrinks, progress 0); it adds the
  ship's strength against the empire computed now (0x5EF17).
- Too weak: `bombs + fs == 0` or `4 R > 3 fs` (32-bit): the star's marks of the turns from `turns` to 9 are set
  (`star_marks`), the call's weak flag of the star too, score 0.
- `base` = `ai_target_colony_value` (0xD8D11): `(owner's base worth x a + own base worth x b) / 6` of the planet with
  (a, b) by the treaty state: 6 (6, 0), 4 (4, 2), otherwise (5, 1); one step towards the own worth when the empire has
  the pick +0x8B8 and the owner has not. `h` = `ai_target_margin` (0xD8DE1): 0 when the treaty state is outside 4..6
  and the empire's byte +0x27 is 4 or 5, else 1.
- `B` = orbital base strength (0x5F804) + `R`, `G` = ground defence (0x5F747), both 16 bits. If `B < fs + h` and
  `G < bombs + h` (unsigned): category 1; `fs, B` become 3, 1 when `3 B < fs`, 1, 1 when `fs` is 0; `bombs, G` the
  same; without a target structure category 6 when `fs` = 3 and `B` = 1; values of 0x10000 and above are shifted down
  8 bits pairwise; score `= base x fs / B x bombs / G x isqrt(100 n) / 10` with `n` = the owner's colony stars within
  the empire's supply range of the star (`ai_rival_stars_near` 0xD8E52, lane not blocked). With a target structure its
  word +8 = `fs x 100 / B x bombs / G`; when the threshold word +2 is not below it the score is 0, else words +4 / +6
  = planet and base worth.
- Else category 2: `fs, R` become 3, 1 when `3 R < fs`, 1, 1 when `fs` is 0; score `= base x fs / (2 R)`; when the star
  has the owner's bit in +0x2A, the owner's byte +0x2B + o must hold exactly the empire's bit, else 0.
- Arrival in one turn or less: score + score / 6; at most 0xFFFF. All products and quotients are unsigned 32-bit.

**Planet defences** (16 bits, at most 0xFA00; the foe is the attacking empire):
- Ground defence (0x5F747): building 26 (0x5F524: 90 with Tactical Combat off, else `2 x max(0, best missile damage
  - foe shield) x (300 / space of one launcher with 5 shots)`, best missile = the known kind-1 weapon with the largest
  damage, 0x56BFA), building 27 (0x5F5A3: 120, else `max(0, 1.5 x best beam damage - shield) x (225 / space of one
  heavy beam)`, x 3 with weapon flag 8), building 42 (+200 Tactical Combat off, +500 on), building 47 (0x5F64C: 120,
  else `(max(0, point defence damage - shield) x w1 + max(0, bomb damage - shield) x w2) / 2` in 16 bits with
  (w1, w2) = (32, 24) with technology 83, (0, 24) with technology 31, else (40, 0)); the sum is taken in 16 bits.
- Orbital base (0x5F804, kind 1 building 40, 2 building 8, 3 building 41, none 0; 0x5EB72): hit chance = computer
  attack (+ race bonus) + 100 - the foe's defence value, 10..100; with Tactical Combat off the beam and missile counts of
  hull class kind + 5, else from its space: a quarter of half the space for beams, a quarter for heavy beams (1.5 x
  damage), the other half for missiles with 20 shots; `beams x max(0, damage - shield) x chance / 100 + heavy x ... +
  missiles x max(0, missile damage - shield)`; Tactical Combat on: x hits modifier of the base hit points (rules
  `ai.base_hits`: 150, 60, 90, 120 for kinds 0..3) / 100 (at least 1), x 75 / 100.

**Quirks** kept by the port: the target structure is copied into a local working copy whose planet word carries over
between colonies; the first ship of a fleet is taken even with mission 5; the pop limit test reads the pops at
+0xC + 4 k.

## 4. Colony ships

*Verified (oracle) 2026-12-17*: `check_ai_fleet_colony.py` (stages `list`, `dispatch`), 1,600 random cases of 4 saves
(800 per stage), 0 mismatches, every branch reached; C++ `ai_fleet_colony.cpp` (+ `Ai::free_planets`,
`Ai::drop_claimed_planets`) equal to the model on 146 generated cases.

**The colonisable list** (0xD76B8 + the library sort with 0xD7662, then 0xD7764; C++ `Ai::free_planets` /
`Ai::drop_claimed_planets`, shared with turn step 13's `best_free_planet`): every planet, highest index first, with
colony -1 and kind 3 at a star of the empire's extended range, with its worth (neighbourhood worth table 0x17B558),
sorted by worth ascending (the best last; equal worths in the library sort's order). Then, unless the empire knows the
technology of player +0x172: each own colony ship (kind 1) on its way (mode 1) that may not be re-ordered
(`ship_can_order` 0xFF6BE) removes the last list planet at its destination star; and for an AI empire each own colony
with queue head 0x0B (outpost base) removes the last planet at its star, or gets queue head 0xFFFE when there is none.

**Dispatch** (`ai_colony_ship_dispatch` 0xD896F): the colony ships (kind 1) are split into the own ones that may get
orders and the others (any owner, alive). Then from the best planet down, while planets and own ships are left:
- the star is "alone" when no other empire's extended range holds it and the empire's claim counter (star info +6 +
  6 x empire) is 0. Alone and no monster in orbit (0xD892B): at difficulty 2 and above, at difficulty 1 for
  personality 2, or inside the normal range, the own ship with the shortest trip goes (`ai_nearest_colony_ship`
  0xD7B48 with `ai_trip_via_colony` 0xD7923: the direct trip, else via the own colony star with the shortest total);
- otherwise `ai_colony_escort` (0xD7FF7) with the turns of the other colony ship that heads there (0xD87BB: one in orbit
  at once, else the fewest turns left; 0x7FFF none); when no own ship was sent, that other ship leaves the list.
- Own ships left over go to staging stars (star +0x41 bit of the empire, not colonised +0x2A): once per ship the list is
  shuffled (0xFE9B5), sorted by the smallest turn-0 reach of the rivals whose normal range holds the star (0xD8847,
  ascending), and the ship goes to the first star from the end its trip reaches.

**Escort** (`ai_colony_escort` 0xD7FF7): threat per turn = strength against the empire of the other sides' ships at the
star (turn 0) or arriving (turns left 0..9, `ai_star_threat` 0xD7C04) and its running sum; rival reach per turn = sum
of the reach table of every empire that is not at treaty state 1..3 (humans always count). Each own colony ship, last
first, is a candidate:
- in orbit at a star with an own fleet: fleet ships are added one by one, each time the group's trip (via a colony
  star) is planned; it is taken when the trip takes fewer than 10 turns and fewer than the best so far, the group's
  strength (`ai_ship_strength_at` 0xD7D53, low 16 bits signed) is above the running threat two turns after arrival,
  not below the arrivals of every later turn, and not below both the rival reach at arrival and the strength of the
  whole fleet there. Without a rival colony ship within 10 turns and without a threat by turn 9, ships are added until
  twice the group's strength reaches the fleet's and only that group is tested. The escorts get mission 4 and leave the
  fleet index (the entry moves past them, or -1 when all go).
- on its way to the star already (500 + star): taken when its turns left are below 10, the rival's and the best, and the
  strength of every own ship at the same place is above the running threat at arrival and every later arrival; the
  ship keeps its course (nothing is moved).
- in flight elsewhere: the same with the trip via a colony star; the ship and all own ships at its place (each gets
  mission 4) are sent.

**Ship worth at a star** (`ai_ship_strength_at` 0xD7D53): against a monster in orbit the smaller of the strength now
(0x5EF17 / 0x5EF09 in a nebula) and the weakest rival; else `((min + 2) x n + sum - 1) / (2 n)` over the rivals whose
extended range holds the star and whose normal range does too (or human); else the same over the met empires (empire
info +0xE + foe) with `n` = the met count +0xC; else hull class + 1.

**Quirks** kept by the port: `ai_trip_via_colony` puts every ship of the group back at the first ship's place after the
second trip plan; a group in flight contains the colony ship twice (it is also one of "the ships at its place"); the
fleet list refresh of a colony ship order (0xA1C0D: weapon slot 0 = 0xFFFF and +0x24 = 0 for ships of kind 1 and 4) is
part of every move order. *Verified (oracle) 2026-12-18* with the routine running for real: 400 cases, 0 mismatches. The
first checks replaced it by a stand-in, which hid the write from the reference cases (#230).

**Player view** (the rules above in short, *verified (oracle)* with them): a computer empire sends colony ships first to the best free planets nobody
else can reach; contested planets only get a colony ship when an escort strong enough to beat everything that can
arrive comes along, so planets a rival's colony ship is already heading to are often left to it. Colony ships without a
target wait at staging stars.

## 5. Defence

*Verified (oracle) 2026-12-17*: `ai_defence_moves` 0xD9F85 and its callees against `ai_fleet_defence.py`
(`check_ai_fleet_defence.py`, 800 random variations of 4 saves after the real data pass, every branch reached, 0
mismatches; C++ `ai_fleet_defence.cpp`, data-gated `ai_fleet_defence_parity_test.cpp` equal on 30 cases). Planner step 7,
once per AI empire `p`. Everything works on a ten-turn horizon (turns 0..9).

**Threat records** (one per threatened star, the original's 0x3F-byte record: star, a 16-bit mask, the first turn, ten
u32 threat values, per empire a flag and its first turn). Stars from the last down; only stars colonised by `p` (star
+0x38 bit `p`). Per other empire `e` (last first): skipped unless the en-route table has `e` at the star by turn 9
(`enroute[star][e][9]`) and `e` is either en route there already at turn 0 or visible there (`visible[star][e]`). The
first turn `t` with an en-route entry; mask bit `e`, record first turn = min, flag and `t` for `e`, and for every turn
from `t` on the threat adds `at_star[star][e][p][turn]` (u32, wrapping). After all empires, every turn from the record's
first turn on with threat 0 gets 1.
Monsters: every ship with owner 8 or more and the byte +0x14 set that is in orbit (mode 0) of or flying to (mode 1:
place - 500, mode 2: place - 1000) a star colonised by `p` adds its strength against `p` (0x5EF17, live) to the entry
[star][owner - 8]; a sum of 0 becomes 1. The entry's turn starts at 0 and only a smaller remaining trip time could lower
it, so it stays 0 (quirk: a monster on its way counts as already there). Then per class 6..0 and star (last first) with
an entry: mask bit 8 + class, first turn = min(first, 0), the strength is added from the first turn on.
With at least one record the assignment below runs; the empire is *weak* when its info word +6 (colonised stars) is 3 or
less.

**Defenders** (0xD99D8): the ship list of the data pass from the end; ships of `p` that may be ordered (0xFF6BE) with
mission (+0x7F) 0, 2, 3, 5 or 7, and ships that may not be ordered when their destination star has a record.

**Stars given up** (0xD983F, once, records from the last): a record is hopeless when in every turn the summed threat of
its flagged empires (`at_star[star][e][p][turn]`) is at least the smallest strength `p` can bring there against one of
them (`reach[star][p][e][turn]`; no flagged empire, i.e. monsters only, is never hopeless). A hopeless record is removed
(the later ones move up) and its star gets all ten star marks, except when the empire is weak and it is the only record
left.

**Assignment rounds** (0xD9A7E). Each round: every defender (in list order from the end) looks at every record (from the
last): its strength there (0xD7F34: the smallest of its table strengths against the record's empires, the nebula table at
a nebula star, and of its live strengths against the record's monster classes; 0x7FFF for none) and its travel turns
(at a star: 0xD3576 from that star with the first hop; in flight or with a fresh order: 0xD383F, the per ship cache of
the best intermediate star). Turns of 10 or more do not count. The record with the fewest turns wins; on equal turns the
first turn from there on where either record has a threat decides: the new record wins when the old one has none there,
or when its assigned / threat share is smaller (0xFEB70, an exact fraction comparison). The winner's assigned strength
gets the defender's strength (as a signed 16-bit value) from its arrival turn on.
Then per record (from the last): it is *covered* in a turn with a threat (or when even turn 9 has none) where the
assigned strength is at least the threat; the first such turn is `first_cover`, and `need` is the first covered turn
where assigned > 4 x (threat + 2) (10 when none). A record never covered makes the round fail unless the empire is weak;
a failed round drops the **last** record (not necessarily the uncovered one) and starts again.

**Moves** (after the first round that does not fail): per defender with a chosen star whose first hop is known and that
may be ordered: plan the trip to the first hop; it goes only when its arrival turn (trip +4) is at most `need`. Then
mission 5. A defender that would arrive before `first_cover` stays: one parked at a star (mode 0) gets no order, one with
a fresh order (mode 2) is stopped at the star it stands on (place = that star, mode 0), one in flight (mode 1) is still
redirected. Every other defender gets the move order (0xFFD08) and the fleet index entry of its present star is cleared.

**Quirks and original bugs** (kept in Classic):
- *Undefined value*: for a record that is never covered while the empire is weak, `first_cover` is not written and the
  moves read a stack byte some earlier routine left there. Emulated planner runs show mostly 0, sometimes small positive
  values (a positive value larger than the trip's turns keeps a parked defender home). The model and the C++ port take
  0xFF (the defenders go, as with 0); the oracle check hands the real stack bytes to the model.
  *2026-12-23*: nothing between two empires of one pass writes there, so an empire finds what the round of the empire
  before it left (its first covered turns, 0xFF for a dropped record); the C++ port carries the bytes on within a pass
  and starts every pass with 0xFF. What screens and earlier turns left before the first empire is not modelled:
  no fixed value fits (in one recorded game turn 11 needs a small positive byte, turns 10 and 12 need 0 or 0xFF; #235).
  *Three more turns of one recorded game* (#410, 2026-12-23): every read of the byte (0xD9F5B) was caught in the emulated turn. In turns 95, 102 and 103
  the first unset read is the same one: empire 6, the record of star 46, a ship parked at star 10 that would need 2 turns. In the recording it stays, so
  the byte was 3 or more; with 0 or 0xFF it leaves, as in a fresh load of turns 95 and 103 in the original. With this one byte set, the remake gives turns
  102 and 103 with every compared byte equal, random state included (screen marks such as old spy reports are never compared; in turn 102 the
  council votes had to be entered by hand; since #481 `human_cmp.py` answers the council itself). Another unset read in turn 103 (empire 5, star 12, 3 turns) must be 3 or less. Turn 95
  needs the same byte: with it set by a patch in the memory of the running original (3, before the empire's planner runs) and the recorded answers, the
  original gives the recorded save again with every compared byte equal, random state included (*verified* 2026-12-23). What still differed in the remake was
  our own fault in another step: a technology captured with a colony in step 25 ([combat.md](combat.md) "Ownership change").
  *2026-12-28, verified in the running original (English 1.31, #2049)*, the 72 bytes read at every entry of 0xD9A7E in 15 runs of four games:
  - **The colonies list was opened since the last turn:** always the same 72 small numbers (1 for the stars 0 to 16, then 1 to 7), whatever game it is and whatever screens came after the list
    (planets, fleets, leaders, races, info, a build screen or a colony out of the list). A parked defender whose trip is shorter stays, and may be sent to attack.
  - **Started or loaded afresh and not opened:** 0 everywhere, the defenders go as with 0xFF. Five other screens change nothing.
  - **A later turn without the list:** left over from the turn before (parts of addresses), no rule: *open*.
  **Classic** follows the first case (`AiFleets::bytes_after_colonies_list`): the list gives the order `SeeColoniesList` once a turn, the journal beside the save keeps it, the original's file
  knows nothing of it (recordings hold games of the Remake only). In the two others it takes 0xFF. A game loaded with our notes remembers the visit; what the original's stack holds after loading in a running program was not looked at.
  **The Remake** always takes 0xFF: what the player looks at must not change the plans of the computer empires. Proof: the same save played with and without the visit, each equal in every byte
  to the original, and fifteen recorded turns that nobody could explain before: series G1 turns 12, 15, 20, 22 and 36 and A2b turn 11 equal from the recorded clicks,
  G1 turns 95 to 103 with the visit added to the save after the orders. Still not: G1 turns 29 and 40 (the third case), G2 78, T2 50 and 54, T3 57.
- A defender between stars (no star at its position) clears fleet index entry -1 of its empire, which is the previous
  empire's last entry; for empire 0 the original writes two bytes in front of the table (left out in model and port).
- The rounds drop the last record, not the uncovered one; monsters on their way count from turn 0.
- The star index the planner passes to 0xD9A7E is not used there; 0xD99D8 gets it through the unchanged register.

C++: `AiFleets::defence` and its helpers in `src/sim/src/ai_fleet_defence.cpp` (own port of 0xD3576 and 0xD383F on the
fleet tables; live strengths through `Ai::live_strength`, which writes the strategic equipment back like the original).

## 6. Invasion plan, transports, idle fleets, gathering

*Verified (oracle) 2026-12-17*: `check_ai_fleet_misc.py`, about 790 variations of 4 saves per routine, 0 mismatches
(stages `marks`, `invasion`, `transports`, `idle`, `gather`). Model `ai_fleet_misc.py`, C++ `ai_fleet_misc.cpp`.

**Star marks** (0xDB3E5): the planner's star mark table holds ten bytes per star, one per turn ahead (1 = do not plan
to be there at that turn). For every empire k (last first) with the enemy byte player +0x80E + k set, every star
colonised by k (star +0x38 bit k) whose first mark is still 0 gets all ten marks. The planner then fills the monster
table: per star the owner of the last monster (owner 8 and above) in orbit there.

**Invasion plan** (0xDB257): the target planet (player +0x7C7, -1 none) and its owner (+0x7CA; nothing writes it: 0 from the
start of a game, -1 after the first plan was used, [`diplomacy-audience.md`](diplomacy-audience.md)).
   (When the target's owner is nobody (-1), step 3 asks for the ships of the empire with the next lower number, and the
   declaration works on entry -1 of every list: a treaty of its own with the last empire ends on one side only (#1256),
   and writes go in front of the empire table, which the port leaves out; seen once in the oracle in 6000 turns.
   `fix.ai.secret_attacks` notes the owner when a plan is made; with it a number that is no empire declares nothing.)
1. While the empire's war level (0xD1006, worst treaty 4..6 towards a contacted empire) is above 0, the target is
   dropped (-1) and nothing else happens. The treaty with the target's owner is not looked at: a plan goes on during a peace or a pact with him, and the war begins when the fleet has
   arrived. (That a campaign can lock a treaty is ours, the original has nothing like it; the plan does not ask about the lock either, #2550 Q2.)
2. If the target planet's colony still belongs to the recorded owner and the fleet index has a fleet at the staging
   star (+0x59E): the fleet (0xD93F8: the ships of the index entry while they belong to the empire and stand at that
   star; ships on mission 5 only at the staging star) gets a trip plan to the target's star; when the plan is possible
   every ship gets mission 6 (+0x7F), the move order is given and the index entry is cleared.
3. War is declared on the owner (0x51078, `diplomacy.md` section 4) when the planning empire has strength against that
   owner at the target's star next turn (data table `at_star`, turn 1). This also happens when step 2 found no fleet.
   The original keeps the plan and can declare war even if the colony is gone or belongs to someone else (Q43).

`fix.ai.plan_owner` drops the plan before steps 2 and 3 if the recorded empire no longer owns
the colony. Ships already on their way keep their orders. The switch is on in new games of the Remake (S203) and off in Classic.

In a Remake campaign a treaty lock with the recorded owner makes the plan wait before step 2 (#2591), unless
`fix.ai.plan_owner` has dropped it before. An ordinary truce still lets the fleet leave as in the original.

**Transports** (0xDA99C), the empire's ships last first:
- warships (kind 0) with mission 1 (attack) or 6 (invasion) fill two per-star arrays: 1 for a fleet in orbit, else the
  smallest turns left + 1 of a fleet on its way there; a fleet in orbit also records its star as the star to follow
  from there;
- transports (kind 2) in orbit at a star the empire has colonised land at the first colony there (orbits 4..0) that
  belongs to the empire, is not being founded (+6 = 0) and needs troops (colony info +5 set, or troops +0x130 below
  twice the info +6): from difficulty 2 for every AI, at difficulty 1 only for a personality-1 empire. Landing
  (0xED6B7): while the troops are below the limit (planet size table 5, 10, 15, 20, 25 / 10, 20, 30, halved without
  the pick +0x8BD, at least 1) the transport leaves the game (0xA163A) and adds 4 troops; then the empire sums are
  recalculated (0xE2710). Every transport still in the game is listed.
- the listed transports in orbit, lowest ship number first: (a) with an attack or invasion fleet in orbit at their own
  star they stay with it (a move order to that star; the rules for a later arrival of the fleet never apply there);
  (b) else every star with attack / invasion fleets is a candidate when the turn mark of each fleet's arrival is clear
  (unless it is 11 or more turns away, or the own star's arrival value is below 2); with the next stop (0xD7923) the
  transport would arrive in t turns: before a fleet it gets the value "attack fleet's arrival - 1" and waits (no order
  when that star wins), else its value is t when t is below 10 and turn t is not marked (an attack-only star later
  than the attack fleet is skipped); the smallest value wins and the transport goes to that stop; (c) else to the
  staging star when that star's last mark and its +0x2A bit are clear and the trip is possible; (d) else, only when its
  own star has the turn-1 mark, to the own colonised star without the last mark with the shortest trip, where a star
  with the star info byte +6 + 6 x empire set counts 24 turns less.

**Next stop** (0xD7923): the trip plan to the star when it is possible (stop = the star, turns = its eta); else every
own colony star (colonies last first, not the fleet's star, not the target) whose trip is possible is tried as a stop:
the fleet is put there for a second trip plan and put back, the smallest sum of both etas wins.

**Idle fleets** (0xDA485):
1. The stars that need ships: own stars with mask +0x41 (set by the staging weights, `ai-colonies.md` 6g) and no mark
   at turn 9. The sum of their threats (data table `star_threat`) times (war level + 1) is added to the staging star's
   threat, in 32 bits; `fix.ai.strong_ships` stops the result at the top (#2031).
2. Warships (kind 0, mode 0..2) without mission 1, 2, 4, 5, 6 or 7: those that may get orders (0xFF6BE: in orbit or
   ordered; on the way only with the lane technology or near a supply star) are free; the others add their strength
   (0xD7D53, below) to their destination when that is one of the stars.
3. One star: every free ship (last first) goes to its first hop towards it (0xD3576 from orbit with the any-star answer
   for ships with special bit 11, 0xD7923 on the way), mission 3; while event record 26 runs and the empire lacks
   +0x8B9 only trips of at most one turn are ordered.
4. Several stars: the free list is shuffled (one draw per ship), then each round picks the star with the smallest ratio
   of collected strength to threat (0xFEB70 fraction comparison; on a tie the higher threat), and the free ship that
   reaches it first: a ship already there, else the fewest turns below 255 (2 while event 26 runs). That ship gets
   mission 3 and the move order to its first hop; its strength is added to the star. When no ship can reach the star the
   round ends without an order.

**Strength at a star** (0xD7D53): against a monster at the star its strength against that monster (but at most the
smallest strength below), else ((min + 2) x n + sum - 1) / 2n over the n rivals whose extended range covers the star
(and their normal range or they are human), else the same over the empires of the empire info flags +0x0E + k with
the count info +0x0C, else the hull size + 1. Nebula stars (+0x6F) use the strengths without shields.

**Gathering** (0xDAFD4, only when the empire info +0x18 equals +0x0A or at difficulty 0): candidates are warships in
orbit with mission 0 or 3; a star is skipped where any ship of the empire is, goes or was ordered to. Stars last first
inside the extended range that the empire has not visited (+0x33), at difficulty 0 only uncolonised ones: the
candidate (inside the normal range unless it has special bit 11) with the fewest turns below 10 from the turn table
where no enemy strength (0xD7C04) has arrived by then goes there with mission 7. The move order is given even when
the trip plan fails (eta 255).

**Quirks** (all reproduced by the model and the port):
- 0xD7923 only looks at a stop while the best sum so far is above the trip's ok byte (1), and puts every ship of the
  fleet back to the first ship's place.
- Transports: the "24 turns less" bonus is a byte subtraction, so for trips below 24 turns it wraps to 232 and more:
  the bonus star is then the worst choice. Two tests read the arrival array of the transport's own star where the
  candidate star was meant; the mark of an empty slot is read one byte before the star's ten marks (index -1 is the
  planner's stack, 0 in practice).
- Idle fleets: when no ship can reach the chosen star, the original means to drop that star but copies a byte of the
  star-to-entry table (never read again) and shortens the list, so the **last** star is dropped and the same star
  may be chosen again in the next round.
- 0xFEB70 divides by zero when a star's threat is 0 in one branch (seen twice in 4,700 variations; the original's
  divide fault; the C++ port counts a fault and treats the star as not better).
- Gathering orders a move even when the trip plan failed.
- Every move order of a list with a colony or outpost ship clears their target (+0x1C = -1, +0x24 = 0) through
  0xA1C0D; the movement port records this as the effect `ship_refresh`, the fleet pass applies it.

## 7. Monsters

*Verified (oracle) 2026-12-17*: `check_ai_fleet_misc.py --only monsters`, about 790 variations of 4 saves with roaming
monsters, breeders and free slots, 0 mismatches. Model `ai_fleet_misc.monster_moves`, C++ `AiFleets::monster_moves`.

After all empires, every ship with owner 8 and above and the roaming byte +0x14 set, last first:
- on its way (mode 1) it marks its destination as taken;
- in orbit, a **breeder** (owner 13) marks its star, and its counter +0x61 goes up by one; at 30 it starts again at 0
  and, while fewer than 4 breeders live (counted once per pass when the first breeder has a target), a new breeder is
  created at the same star: the design 0x57D14 (variant 1: hull 3, drive of side 13, roaming, name from the player's
  data), the ship slot 0x100010 (the first slot with owner byte 8 that is free or above the ship count; none: no new
  monster), a message 0x12 with the star to every empire, counter 0. A breeder only moves on when a second breeder is
  already at that star;
- every other roaming monster in orbit, and the second breeder at a star, picks a target (0xDB6D2) and gets a trip plan
  and move order (also when the plan fails); without a target it leaves the game (0xA163A) with message 0x13.

**Target** (0xDB6D2): every colony star that is not the monster's star and not taken by another monster; per star the
kind of owner (empire with +0x8B9 set or not), the distance in parsecs and the best owner value (fourth root of the
treasury +0x32, + +0x5EA, + +0x5E8 / 4, + 4 x +0x60C). The stars are sorted (library qsort): stars with only owners
of the +0x8B9 kind last, then by distance / 8, the higher owner value of the other kind, of the first kind, the
distance. Of the first 7 stars closer than 15 parsecs one is drawn: the k-th replaces the pick with chance 1/k
(`rnd(k) == 1`).

**Quirks:** without a target the breeder count stays unset, so a breeder is born even then and the count is not
redone in that pass; an unset owner value is read for a colony of a dead empire (never in play; the port counts a
fault); the creation routine only reuses slots whose owner byte is 8.

## 8. C++ port and checks

**Whole pass (verified (oracle)).** [`check_ai_fleets.py`](../../original/tools/oracle/check_ai_fleets.py) runs the original's
turn step 14 (0xDBB29) or one planner (0xDB47E) after the real data pass and the model (`ai_fleets.fleet_pass` /
`planner`, composed from the part models) on the same state: 600 cases of 6 saves (difficulty 0..4, hyperspace flux on and
off, the mutations of the part checks); every game table, the fleet index, both trip caches, the generator state and the
monster messages equal (2026-12-17). The defence planner's read of unwritten stack bytes (section 5) is the only input
taken from the original: the check captures them at each call of 0xD9A7E. One case was skipped: a mode-2 ship away from
every star makes the data pass index star -1 (original bug, section 2). Control: without the colony ship dispatch the
check fails.

**C++.** `AiFleets` (`ai_fleets.hpp`) works on the economy tables of `Ai` with the movement port for trips and move
orders; one file per part (`ai_fleet_data.cpp`, `ai_fleet_attack.cpp`, `ai_fleet_colony.cpp`, `ai_fleet_defence.cpp`,
`ai_fleet_misc.cpp`, planet defences in `ai_planet_defence.cpp`), each compared with its model by a data-gated test
(sections 2 to 7). In the turn loop (`turn.cpp`): step 5 runs `Ai::data_pass`, `Ai::strength_pass`, then
`AiFleets::data_tables` (which also draws the 100 empire ratings, so step 5 no longer calls the `ai_ratings` hook); the
tables live in `TurnState::ai_fleet_data` until step 14, which runs `AiFleets::fleet_pass`. A war the invasion plan
declares goes through `Diplomacy::declare_war` at once (same player table and generator); monster messages and wars are
turn effects (source `ai_fleets`). The event the pass tests is the hyperspace flux (`diplomacy.flux_state` 2, 4 or 6).
Recorded turn pairs (`turn_parity_test.cpp`, the three recordings with after-saves): the step-5 draws match natively
(100/100, 92/92), step 14 draws nothing there (as recorded) and changes no byte the original does not.

## 9. Long runs (2026-12-17, #192)

Tool: [`original/tools/ai_turn_counts.py`](../../original/tools/ai_turn_counts.py) prints per turn, for the computer
empires only, the colonies, war pairs (treaty class 4..6 either way), ships in transit or ordered (`mov`), warships by
hull class, colony ships, other ships (outposts, transports, scouts), ships queued or under construction (`que`, mode 6)
and ships created since the previous row (`new`). It works on any save (`stats SAVE...`), runs a new remake game through
the menus (`new`) or a save (`load`) for N headless turns, and the original is driven by
[`ai_turns_original.py`](../../original/tools/ai_turns_original.py) (turncmp harness, headless DOSBox, the human does
nothing; a leader offer that blocks the map is rejected by a click). Local main with the fleet planner (#192), ship
creation (#195) and step 35's slot reservation (#141 part 5); classic mode, `--headless`, one save per turn.

**Remake, 100 turns, five remake-started galaxies and the original save `long-t01` (4 computer empires):**

| Run | Computer empires | Colonies at turn 0 / 50 / 100 | Ships created in 100 turns | Warships at turn 100 (destroyer / cruiser; frigates are the start ships) | War pairs | Ships in transit, summed over turns 1-50 / 1-100 |
|---|---|---|---|---|---|---|
| wA (3 empires) | 3 | 3 / 6 / 6 | 0 | 0 / 0 | 0 | 5 / 5 |
| wB (7 empires) | 7 | 7 / 14 / 14 | 2 (queued 3) | 0 / 0 | 0 | 37 / 37 |
| wC (6 empires) | 6 | 6 / 12 / 16 | 24 | 7 / 1 (+13 transports etc.) | 0 | 65 / 88 |
| wD (4 empires) | 4 | 4 / 10 / 17 | 31 | 13 / 2 | 1 (turn 20) | 58 / 90 |
| wE (2 empires) | 2 | 2 / 4 / 5 | 8 | 1 / 0 | 0 | 29 / 30 |
| rL (`long-t01`) | 4 | 4 / 8 / 9 | 10 | 6 / 2 | 0 | 88 / 99 |

Result: **new warships, transports and colony ships do appear** (wC, wD, wE, rL: first destroyers between turns 8 and 40,
cruisers from turn 50, kind-2 transports at the home stars); colony ships found their colonies within 1 to 4 turns as
before. Two galaxies (wA, wB) create nothing in 100 turns; no empire met another there.

**Neither contact nor the fleets at the start decide whether a computer empire builds warships** (*verified (oracle)* 2026-12-25, #1038: the original's own turns from its own new games, 13 runs, nobody gives orders; an earlier version of this page said "without contact no warship"):

| Start | Turns | First warship | First contact |
|---|---|---|---|
| average, no contact at all, every empire with its 2 warships; the person with 0, 2 or 8 | 40 | turn 5, all three runs | none |
| the same galaxy, the computer empires have none; the person with 0 / 8 | 40 | turn 13 / 5 | none |
| another average galaxy, the same five set-ups in the same order | 40 | turns 13, 9, 3, 4 and 1 | turns 3, 3, 3, 28, none |
| pre-warp | 150 | turn 86 | turn 123 |
| pre-warp with the technologies of the average start | 45 | none | none |
| average with the technologies of the pre-warp start, no warships | 45 | turn 6 | none |

**What decides is range and drive** (*verified (oracle)* 2026-12-25, #1105, [`ai-colonies.md`](ai-colonies.md) 6c.1): an empire orders no ship while its range (+0x324) or drive speed (+0x5A0) is 0, and without range it knows nobody and so never wants a warship. A pre-warp start begins with range 0 and no drive; its colony, treasury and income
are those of the average start. (The run "pre-warp with the technologies of the average start" had left these two values at 0.) The person's own warships do not bring the first one forward while he knows nobody either: a ship's strength is its mean against the empires its owner knows, so eight of them count 0, and the turns 13 and 5 above
can only be other dice. How long a pre-warp start stays quiet depends on the first two technologies and on how near the homes are: first warships in turns 12 to 39 at levels 3 and 4, turn 86 above at level 0. So 70 or 100 quiet turns after such a start are no fault. Idle warships stay in orbit
(mission 0): the attack, defence and gathering missions need a war level or a threatened star, so over 100 turns only
colony ships and early scouts move (`mov` is 0 from about turn 15 on) and one war was declared (wD, turn 20).

**Original, same save `long-t01` (19 turns, the run stops where a dialog the harness does not know appears):** no warship
and no colony ship is completed in 19 turns (one other ship at turn 7); queued ships: 1, 4, 4, 4, 4, 4, 4, 3, 4, 5, 5, 5,
6, 6 over the first 14 turns, then 6 (turns 15-19). The remake from the same save: 1, 1, 2 queued from turn 2, then 2
(10 ships created in 100 turns). Shape equal: ships appear in the queues from the second turn and are not finished
within 20 turns, colonies grow 4 -> 8 in turn 1 in both, the number of moving ships per turn matches (the original 1 to
8, the remake 1 to 8 until turn 15), no wars, no warship done. Differences: the original queues 4 to 6 ships at the homes
of its four empires, the remake 1 to 2; in the first turn already the saves differ (AI research choice and a redesign
of one empire's ships, the generator state ends differently), so every later draw of the planner differs: the planner's
choice itself is oracle-checked (the ship item weights and the empire needs), the divergence starts in the research / design
steps before it. Not chased further here: an exact draw-for-draw comparison needs the original's recorded draw sequence of
this save (`turn_seq_export.py`), which does not exist for this run.

**Open points of the first round, all answered:** the first-turn research and design difference (9.2), the remaining dialogs and the idle warships (9.1), a galaxy
started in the original with the same seed (equal in every record, [`new-game-state.md`](new-game-state.md)).

### 9.1 The original over 92 to 125 turns (2026-12-17, #192 part 2)

`ai_turns_original.py` now dismisses every dialog that blocked the earlier run: a leader offer (REJECT), the "research
completed" screen and the research choice of the human (first field), ambassador messages (a click), tech-trade offers
("Forget It"), treaty offers ("Reject"), colony screens that open behind them (RETURN) and the home star name of a first
turn (Enter). It tells a map overlay from a full screen by the hash of the map's title and button bar and finds the research
choice by its header; the human does nothing else. Two starting points, original and remake from the same save:

| Start | Empires / colonies | Original (turns) | Remake (same turns) |
|---|---|---|---|
| `long-t01` (no empire meets another) | 4 AI, 4 -> 8 colonies | 125 turns: contacts 0, wars 0, colonies 8, warships 8 start frigates + 6 destroyers, 1 cruiser, 1 battleship, 9 other ships (outposts, transports), 4 to 6 ships queued; fleets in transit 5 to 8 in turns 1 to 15, then 0 to 2; first destroyer turn 8 | 110 turns: contacts 0, wars 0, colonies 9, 6 destroyers, 2 cruisers, 1 battleship, 15 other ships; same shape (idle from turn 15, first destroyer turn 8) |
| an early save with 14 contact pairs (4 AI, 16 colonies, 2 start fleets each) | 4 AI, 16 -> 19 colonies | 92 turns: 1 war pair in turn 2, 2 from turn 3 on and no new war; 8 battleships and 4 frigates idle in orbit, "other" ships 0 -> 12 (transports), 2 to 7 queued, fleets in transit 4 -> 0 from turn 15; **first attack in turns 52 to 56** (5 to 6 fleets in transit, battleships 9 -> 5, frigates 4 -> 2, three transports lost, one cruiser appears), afterwards idle again | 100 turns: war pairs 1 (turn 2), 2 (turn 5), 3 at times, 4 declarations in 100 turns, battleships 8 -> 10, other ships 0 -> 25, fleets in transit 0 to 2 except a spike of 32 and 16 at turns 93 to 98 (an attack: **no losses**, the battle search is not ported) |

Result: **the original behaves the same way**. Without contact (the first start) no empire ever sees another and no war is declared in 125 turns; with contact the AI empires pair up in two wars in the first turns and keep
them, build transports (invasion plan) but almost no warships, and leave the warships in orbit for about 50 turns until an
attack mission finds a hostile colony inside the supply range that the fleet beats (section 3; the defence missions need a
threatened star, section 5, the gathering mission only an own fleet elsewhere). So the idle warships and the single war per
100 turns are not a missing part of the planner. What differs: the original's attacks end in battles with losses (turns 52 to
56), the remake's arrive (turns 93 to 98, a different draw sequence) and nothing happens, because the battle search of turn step
25 is not ported (9.2); the timing of the first attack is chance in both.

Remake-started galaxies re-run with the fixes (100 turns each): the two without contact (3 and 7 computer empires) still
build no ship at all (the ship queues stay empty or hold a ship that is never finished); the one with contact (6 empires)
builds 24 ships (12 start frigates, 6 destroyers, 1 cruiser, 12 transports and others) and has one war pair at turn 100. The
`long-t01` original does queue and finish warships without contact, as the runs above do; the start fleets do not decide it (*verified (oracle)* 2026-12-25, table above).

### 9.2 Differences found and fixed (same session)

Method: one turn of the remake from each consecutive original save (`original/tools/ai_lockstep.py`: turn k of the remake
from the original's save k, compared with the original's save k + 1 on the AI player records and the ship classes), and the
recorded draws of single original turns (`turn_seq_record.py`, `--states` per step) against the remake's generator state at
the start of every step. On the first start (14 turns of the original) the AI records of all four empires were byte-equal in 3 turns before the
fixes and in 6 after them (turns 2 to 5, 7 and 13); the turns that still differ are turn 1 (the artifact, below), turns 10 to 12
(one AI empire's research completion and redesign, the same kind of shifted draw) and a few single bytes of the history block
(+0x5A1, +0xE6A). The differences found were:

1. **The app's turn rules had no combat tables** (`make_turn_rules` did not copy `TurnRules::combat`): the empire rating
   table of the data pass (step 5 and, since 9.2.2, step 16) reads the ground armour levels from them and so rated every
   empire as level 0. The pair terms then drew `rnd(2)` for more pairs: 64 draws in a 5-empire game where the original
   draws 56, and the table fed the fleet planner's refit gains. Fixed (`r.combat = g.combat`); the standalone test of the
   data pass used the complete rules, which is why no check saw it. After it the generator states at steps 6 to 25 equal
   the original's recorded ones.
2. **Step 16 drew nothing** in the real turn loop (the 100 / 56 `rnd(2)` of the rating table that open the research pass
   existed only as the test hook). `ai_research_pass` now builds the table again (`AiFleets::empire_ratings`), exactly as
   the original does after the planners, with the same draws. Without them every research choice, event and design of the
   rest of the turn ran on a shifted stream: this was the divergence of the first turn noted for `long-t01` (AI research
   choice and a redesign differ).
3. **Artifact stars (special 10)**: the original runs the empire's ship design update inside every gained technology (the
   AI's design rolls follow each pick, 44 or 47 draws per gain), not at the research check of step 31. The port gained all
   technologies first and ran the updates later. `Research::artifact_count` / `artifact_gain_one` let the turn loop run the
   update between the gains (`design_updates_for_gains`, shared with step 31). Checked: the recorded turn of `long-t01`
   (an AI empire gains two technologies from an artifact star) gives, with the draws of the battle search added by hand,
   the original's two technologies, all five designs and the generator state byte for byte.

Left in the first turn of `long-t01` at that time (and the cause of every other residual draw difference): **the battle
search of step 25 was not ported** (it is since #187 part 4; section 9.3 has the lockstep after it). Its list shuffle and the opponent picks (`rnd(k)` ... `rnd(1)` for the k stars with ships of several
empires, then k times `rnd(1)` for a single opponent, 22 draws for k = 11, 16 for k = 8) are missing from the turn loop, so
the generator is short of them in every turn, and a real battle (wars between AI empires) is not played at all. That is
the work of the battle port (turn step 25, `combat_ai_target` and the battle list); until then the remake matches the
original in distribution, not draw for draw, from the second step 25 on. Smaller leftovers: the cached strength value of an
empire (`ai_strength`) after gains from an artifact, and the news records of a discovery.

### 9.3 Lockstep over the whole no-contact run (2026-12-17, #192 part 3)

With the battle search of step 25 ported (#187), `ai_lockstep.py` on the no-contact run (`long-t01`: 14 saves of the first
original run, then the 110 saves of its continuation, one save per turn, 123 turn pairs) left two differences in the first 13
turns. Both were traced with a recorded original turn (`turn_seq_record.py`) and the turn parity test:

1. **Command points used one too low** (player +0x3C, the turn in which an AI completes a ship): the original ends turn step 31
   with a pass over the ship table (0x100828) that clears the "new this turn" flag (+0x80) of every ship whose owner is a
   computer empire, so the second colony pass (step 34) counts the new ship (hull class + 1). The remake kept the flag.
   Fixed at the end of `player_economy_step`. *Verified* (the turn equals the original's save afterwards).
2. **Design slot name and picture of an empire with the Random-research pick** (the turn of a breakthrough): inside the gain
   routine (0xE4204) the design lists are recomputed, which runs the AI's design update with its rolls (`rnd(20)`, `rnd(8)`,
   `rnd(100)`), **before** the Random-research reveal of a hidden application of the field draws its `rnd(1)`; the remake
   gained first and updated the designs after the whole research check, so its reveal took the draw of the first design
   roll and every roll after it was one position early (the picture roll gave 0 instead of 6, and with it the name). Fixed:
   `ResearchState::on_design_lists` runs the design update at the point of the gain (`with_research_designs` in the turn
   loop, used by step 31 and by the artifact gains of the star discoveries). *Verified*: all draws of the recorded turn equal,
   the player table equal.

The lockstep then showed the next difference in the third turn of the continuation, and the same pattern in many later
turns (building upkeep +0xB8, BC +0xAE, the treasury and one history byte): **completed buildings were never added**. The
production step reported the completion as an effect, but nothing applied the original's building routine (0x13FD9) or its
queue closing (0xBAA3B), so the presence byte stayed 0 (no upkeep, no effect) although the item left the queue. Ported
(`Economy::add_building`, `Economy::close_queue_gaps`, switched on by the turn loop with `use_building_routines`; the oracle
cases of the production step keep them off because the routine oracle stubs both):

- every building gets its presence byte except ids 17, 37, 44 and 48, which change the planet instead: 17 turns an
  effective type 8 planet into type 9 (food per farmer follows the climate table) and drops id 44 from the queue; 37 raises
  the base food by 1 and sets bit 2 of the planet's +0x10; 44 terraforms by the effective type (2 by the orbit: the two
  inner orbits give 3, the two outer 4, the middle one `rnd(2)`: 1 gives 3, else 4; 3 -> 7; 4 -> 6; 5, 6, 7 -> 8; the food byte
  follows the climate table and the terraform count +0xC rises); 48 turns the star's outermost gas giant (size 4), else its
  outermost asteroid field (size 3), into a planet (kind 3, type 2, normal gravity, richness 2, picture `rnd(3) - 1`, farm
  slots and population base by size, `economy.size_farms` / `economy.size_pop_base`);
- replacements: 8 removes id 40, 41 removes ids 8 and 40, 23 removes 24 and 28, 24 removes 28 (presence byte cleared and the
  item deleted from the queue); 13 removes 32 and 5 and **refunds their full cost** when present;
- 9 makes the colony's planet the capital (player +0x29) and deletes id 9 from the queues of the empire's other colonies; 11
  clears the empire's bit in the star's +0x35; 2 and 22 set the tanks / infantry at once to the barracks limit, at most 2 / 4
  (never lower), and reset the training counter;
- 3, 8, 14, 40, 41 and 45 rebuild the star's summary masks (0xE5296), 45 also recounts the travel turns of every other
  empire's fleet in flight (0x10041C); 8, 23, 24, 26, 27, 28, 40, 41 and 42 clear the star's hold mask (+0x36);
- the queue closing: one pass over the seven slots squeezes out each empty slot once (two empty slots in a row leave one),
  then leading repeat markers are dropped.

*Verified (oracle)* 2026-12-24 (#920): 139 states in which every colony finishes a building in the turn, all 48 kinds, technologies and races varied, step 22 of the original and ours
equal byte for byte.

**Result (Windows debug build, classic, one remake turn per original save):**

| Series | Turn pairs | AI player records byte-equal | First difference |
|---|---|---|---|
| no contact (`long-t01` + continuation), main 36122b7 | 13 (first run only) | 11 of 13 | turn 7 (command points), turn 11 (design name) |
| no contact, fixes 1 and 2 | 123 | the first 15 turns; 71 of 123 | turn 16 (a building completed) |
| no contact, with the building routine | 123 | **the first 68 turns**; 87 of 123 | turn 69: a random event of kind 0 (technology found) |
| no contact, with events and the leader assignment (#210, #211) | 123 | **the first 78 turns**; 88 of 123 (83 with equal ship and leader records, before 76) | turn 79: step 13, the colony building choice of one AI (below) |
| no contact, four more causes fixed (fixes 3 to 6 below) | 123 | **all 123** (draws and generator too) | none |
| no contact, with the steps and fixes 7 to 12 | 123 | **all 123** | none |
| with contact (an early save, 4 AI, 14 contact pairs; 91 turns from its second save) | 91 | 11 of 91 | turn 1 |
| with contact, all fixes | 91 | **68 of 91**, the most this series allows (below) | turn 1: the player's answer to a message |
| with contact, **step comparison** against the original's code (below) | 91 | **all 91 turns equal in every step** (all tables, draws) | none |

The four causes of the differences from turn 79 on:

3. **The money test of the empire building planner** reads treasury, income and upkeep again for every colony (0xD1A51); the remake kept the
   values of the start, and one AI made a colony building choice where the original sets trade goods (turn 79).
4. **The deficit sale** of step 31 was missing ([`economy.md`](economy.md) "Deficit sale"; nine turns).
5. After the last empire of step 13 every left queue head 0xFFDB becomes 0xFFFE, trade goods (0xD6F9C; turn 99 on).
6. **The citizen recount** of step 19 stopped at 25 pops per colony.

With contact (2026-12-18):

7. The star count event reads its phase as a signed word ([`events.md`](events.md), slot 30).
8. A colony calculated twice in a row works with remembered job values ([`economy.md`](economy.md) "Job memory").
9. A leader's recalculations and gifts run inside the step ([`leaders.md`](leaders.md)).
10. The steps 32, 33, 38, 39 and 43 were missing ([`turn-sequence.md`](turn-sequence.md) section 8).
11. A technology completed in step 31 left the best drive, speed and supply range (+0x59F, +0x5A0, +0x324) of the empires as they were;
   the gain routine (0xE4204) updates them (0x10038C) right after the ship designs.
12. The invaders' step 3 was missing ([`rule-tables.md`](rule-tables.md) 2.1i).

**What the count with contact can reach.** Between two turns of the recorded game the player also acted (the script answers messages
and gives orders), which a headless turn cannot know. How many turns that concerns is measured, not assumed: the **original's own turn
code**, run on the same saves in the routine oracle with the nebula pictures of the player's data, reproduces the computer empires of the
next save in **68 of 91** turns (no contact: 123 of 123), and the remake fails on the same 23. In these the save differs by a cleared
message and the memory of refused offers (+0x657, +0x827, +0x828; 17 turns), by a technology that both the human and a computer empire
have gained (6 turns, *hypothesis*: an exchange the player accepted) or by a battle of the human (2 turns, *hypothesis*: fought on the
screen); some have two of them. In all 91 turns the program's empire
records equal the end state of the original's code (design names left out: the oracle has neutral ones).

An earlier measurement without the nebula pictures gave only 19 of 91 for the original's code and was misleading: without them fleets take
other courses and every later draw differs.

The steps 4, 7 and 49 came later (#172, 2026-12-19, no difference in any of these turns); the messages of the steps are not compared
([`turn-sequence.md`](turn-sequence.md)).
