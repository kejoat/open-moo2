# Fleet movement (issue #132)

How ships move between stars in the 1.31 original: the trip planner (arrival time, speed, supply range), the move order,
the per-turn step, the arrival, and the per-turn recomputation of other empires' arrival times. Model:
[`original/tools/movement.py`](../../original/tools/movement.py); every routine named below was compared with the
original in the routine oracle (`original/tools/oracle/check_movement.py`: whole ship / star / player tables and the
random state, 3 seeds x 1500 random worlds, 0 mismatches; a negative control with changed rule values fails; the random
state is never touched by any of these routines). Routine addresses and own names: [`labels.csv`](labels.csv) (rows
with `#132`, `#136`, `#137`). Tests: `original/tools/tests/test_movement.py`. Live check: section "Live pairs". *Verified (oracle)* unless
marked otherwise.

Units: map coordinates are integers, **30 units = 1 parsec**. A "star number" below 72 is a star; the star table has one
**extra record** at index `star_count` that the move screen uses as a free point on the map (a move "to a point").

## Ship fields used (save.md "Ship table")

| Field | Meaning in the movement code |
|---|---|
| `mode` +0x64 | 0 in orbit, 1 in transit, 2 move ordered (becomes 1 at the next pass), 9 retreat (ordered back, see Retreat pass); others (5 free, 6 queued) are not moved |
| `star_or_trip` +0x65 | star number in orbit; **500 + star** in transit; **1000 + star** for a fresh order (the pass subtracts 500 first) |
| `x`, `y` +0x67 / +0x69 | position in map units |
| `trip_flag` +0x6B | **"ignores nebulae"**: set by the order when the fleet has an officer with a navigation bonus (see below); the program only asks for 0 or not 0 |
| `trip_speed` +0x6C | **speed of the trip in parsecs per turn** (earlier docs called it "trip turns"); 0xFF = arrives at once (gate, wormhole, jump) |
| `trip_left` +0x6D | **turns left** until arrival (a byte: it is decremented every pass and wraps from 0 to 255) |
| `officer` +0x74, `ai_task` +0x7F | the pass clears `ai_task` of every ship that is not moving |

## The per-turn step (0xebb0c)

One turn of a trip is the position after at most `speed` steps along the straight line to the star (`speed` 0 counts as 1).
Let d = (dx, dy) be the vector to the star and `dist` = floor(sqrt(dx² + dy²)) (integer square root, largest result 0xFFFF).
For step i = 1, 2, ... up to `speed`:

* if 900 i² >= dx² + dy² the ship is at the star (arrived, stop);
* otherwise the point is start + ceil(i x 30 x |d| / dist) per axis, in the direction of d (the ceiling uses the **floored**
  `dist`, so a long diagonal can run a unit further than the exact value; both coordinates are written as 16-bit words);
* then two stops: the point lies inside a **nebula** picture (only when the ship does not ignore nebulae): the turn ends
  there; or the point is within 90 units (squared distance < 8101) of the destination star and that star has a colony
  with the flagged building of another empire (star bytes +0x39, a bit other than the ship's owner): the turn ends there.
  A nebula hit skips the zone test of that point.

Because the next turn starts from the point where the last one stopped, inside a nebula or a rival's zone every turn
moves only one step (1 parsec, 30 units), and the ceiling then gives a first point of 30 units or fewer.

**Nebula test** (0xeba3a / 0xeb9c8): the nebulae are up to four pictures; the point is inside nebula k when
cell = ((x - nx) / 3, (y - ny) / 3) (C division, truncating toward zero) has no negative part, lies inside the picture
(width x height cells of 3 units) and the picture's value there is above 5. The pictures are not in a save (they are rebuilt
from the nebula picture files at load), so the remake takes them from the player's own data.
(Truncation means a point up to 2 units left of / above the picture counts as its first cell. Original behaviour, kept in Classic.)

## The movement pass (0xffeea)

Run once per turn for ship slots 0 .. `ship_count`-1 in this order:

1. In game mode 2 / 3 (byte 0x191F3A) every star's `arrived` mask (+0x34) is cleared first.
2. A ship with mode 1 or 2: if `star_or_trip` >= 1000 subtract 500; the destination is `star_or_trip` - 500.
   If `trip_speed` is 0xFF the ship is put on the star, otherwise it takes the step above. `trip_left` falls by 1.
   If the position now equals the star it **arrives**, otherwise it is mode 1 (in transit).
3. Any other ship: `ai_task` = 0.
4. The ship icons are rebuilt (writes a derived byte of every star, not part of the movement).

**Arrival** (0xffdda): mode 0, `star_or_trip` = the star, the ship stands on the star's position, `ai_task` = 0, the star's
`hold` mark (+0x36) is cleared. For empires 0..7: if the star's special is 11 (the one-shot special star) and nobody has
visited it, the first-visit effect runs (listed in the model as `special_star`); a ship of kind 1 or 4 clears its empire's
bit in the star's +0x35 mask (the colonise question comes again); the empire's bit is set in the star's `visited` (+0x33) and `arrived` (+0x34) masks when it was
not visited yet; the empire's "moved" flag (0x1A3124) is set; for the human empire (`control` 100) the star byte +0x66 is
cleared. A ship of owner 13 gets its +0x61 word set to 0. Arrival order is the ship slot order; there is no interception
or blocking in the movement code itself (battles are searched afterwards, see combat.md).

## The trip planner (0xff799) and the move order (0xffd08)

`plan_trip(ship list, destination star)` fills a 14-byte structure the screens and the AI read (field names are ours):
`blocked` +0, `no_drive` +2, **`eta`** +4 (turns; 0xFF none), `ok` +5, `out_of_range` +6, `ignore_nebula` +7, **`speed`** +8,
`range_gap` +9, `wormhole` +0xA, `lane_b` +0xB, `gate` +0xC, `refused` +0xD. For the first ship's owner (`o`):

1. **Refusal**: while the hyperspace-flux event runs (byte 0x192BF6 is 2, 4 or 6) an empire without the fast-ships trait
   (+0x8BC) may not order a move to a star: `refused` = 1, nothing else.
2. **Group data**: the supply range of the group is the **smallest** range of its ships (empire range +0x324; x 1.5 with design
   special bit 11; 255 for owners 8 and above). The group's position is the first ship's. The **navigation bonus** is the
   best of the officers (only officers that have arrived, timer 0): an officer with special-skill bit 9 gives level / 3 + 1,
   with bit 8 level / 4 + 1 (levels 0..5, leaders.md); any bonus > 0 sets `ignore_nebula`.
3. **Jump**: if the destination is the extra record and the star the group stands at has the jump mask bit of `o` (+0x40),
   eta 1, speed 0xFF, ok.
4. **Supply range** (owners 0..7): the destination must be a star of the empire, within range x 30 units of one (not over a
   lane blocked by a black hole), or the far end of a wormhole the empire has visited, within range of one; otherwise the
   same test for each **ally** (treaty state 2). When it fails `out_of_range` = 1 and `range_gap` = the parsecs (rounded up)
   from the nearest own colony star (not behind a blocked lane).
5. **Lanes** (owners 0..7): at a star, `wormhole` = the star's wormhole partner is the destination; `gate` = both stars
   have the bit of `o` in +0x3D; `lane_b` = both have it in +0x3E (the trip then goes **3 parsecs a turn faster**); a lane
   marked blocked (+0x1F bit set, a black hole near the lane) sets `blocked` unless the officer bonus, a wormhole or a gate
   applies. Between stars (the group is not on a star) `blocked` is the black-hole segment test 0xeb7fd (the path passes
   within 45 units of a black hole, see below).
6. **Eta**: with a gate or wormhole eta = 1 (0 when already there) and speed 0xFF. Otherwise, with parsecs per turn `v` of
   the empire (best drive, below; 1 for owners 8 and above): steps = v + officer bonus (+3 with `lane_b`); eta = the number of
   one-turn steps (the step above, nebula test off when the officer bonus is > 0) from the group's position until it stands on
   the star. `v` = 0 (no drive) sets `no_drive`.
7. **Failure** (`eta` = 0xFF, `ok` = 0): `blocked` without `lane_b` / `gate` / officer bonus; or out of range; or `v` = 0 and
   the star is not where the group already is. Otherwise `ok` = 1 and `speed` = steps (0xFF for gate / wormhole).

`set_destination` (0xffd08) copies `eta`, `ignore_nebula` and `speed` into every ship (`trip_left`, `trip_flag`, `trip_speed`)
and sets the mode: **0** when the eta is 0; **2** and `star_or_trip` = 1000 + star when the group is at a star
(`star_or_trip` < 72) or already has an order (> 999); **1** and 500 + star when the group is between stars (a redirect). With
a ship of kind 1 or 4 in the group the fleet list is refreshed.

## Black hole path test (0xeb7fd; #136)

For a trip that starts between stars, `blocked` is set when the straight path from the group's position to the destination star
passes within **45 units** of any star of colour class 6 (black hole). A start equal to the destination is never blocked. The
holes come from the list routine 0xeb7c5 (every star below the star count with class 6); each is tested with the segment-versus-
circle test 0xeb531 (the galaxy generator's lane test, `galaxygen.lane_near`, with the same halving against 32-bit overflow);
any hit blocks, the order of the holes does not matter. Ported as `movement.path_near_black_hole` (the former hook and the
oracle stand-in are gone). *Verified 2026-12-15*: the routine oracle runs 0xeb7fd directly (`bhpath`, points between and around the
map, start = end now and then; about 20 % of the cases are blocked) and through the planner, 0 mismatches over 1500 cases on two
seeds; the negative control (radius 40 in the model) fails.

## Turn order of the end-of-turn sequence (0x136b3; *verified*, [`turn-sequence.md`](turn-sequence.md))

The movement pass 0xffeea runs early; later come, in this order: the battle search 0xe9d62 (it ends with the retreat pass), the
leader / event steps, the **supply recall 0xed8bf**, and last the contact recalculation 0xeb192. So ships ordered back by a
battle leave in the same end-of-turn sequence, one turn of the new trip is taken in the **next** pass.

## Retreat pass (0xe6e52; #137, *oracle-verified 2026-12-15*)

`movement.retreat_pass`. From the last ship slot to the first:

1. **A ship standing on the extra map point** (star number = star count, e.g. a ship that jumped to the free point and was left
   there): it goes to a random star that has the empire's bit in the jump mask (+0x40), chosen by reservoir sampling (stars
   scanned last to first; the k-th candidate replaces the pick when rnd(k) = 1; one pick per empire per pass); position and star
   become the star's, mode 0. With no such star the ship is lost (its leader is released when its timer byte is above 0,
   otherwise the leader is lost).
2. **A ship in mode 9** (retreat): it takes every lower-numbered mode 9 ship of the same empire at the same star along (all get
   `ai_task` 0). The target is the **nearest own colony star** (0xe6bcd, see above; no pick = failure). The planner 0xff799 is run for
   the group and, when it accepts, the order 0xffd08 sets the trip and the ships become **mode 1, `star_or_trip` = 500 + star**
   (they move in the next pass). Failure (no colony star, or the planner says "not ok"): all ships of the group are **lost**,
   lowest slot first: the leader of each is released when its timer byte is above 0, otherwise lost (state 0xFE); the slot becomes
   free (mode 5). Reason code of the message: 2 for no target or not allowed (out of range, blocked lane without bonus, no
   drive), 1 when the planner refused because of the hyperspace flux event.
3. **Other ships**: an owner 8 ship in orbit is removed (the invaders' deployed counter 0x19119E of its hull size falls by one: call at 0xE71BF -> 0x6485F, #1766); a ship of owner 10 (always) or 11, 12, 14
   (when rnd(2) = 1) in orbit with the flag +0x14 set is removed (a state update of that monster side follows).
4. At the end one message record is added per empire (last to first) and star (extra point to star 0) with losses: type 14, star,
   reason, ships lost, leaders lost; the icons are rebuilt.

Because the planner is the same, a retreating fleet needs the colony star to be reachable with the group's range, drive and
lane flags; a fleet whose nearest colony is behind a blocked lane or out of the group's range dies.

## Supply recall (0xed8bf, 0xed7a3, 0xed82f; #137, *oracle-verified 2026-12-15*)

`movement.recall_pass`. Every end of turn, for every empire from the last to the first: for every star the supply test 0xff5f8 is
run twice, with the empire's range `r` (+0x324) and with (3 r + 1) / 2; then **every ship of the empire in orbit (mode 0)** is ordered
back (mode 9) when its star fails the second test, or fails the first and the ship does **not** have design special bit 11 (the
extended-tank special, 1.5 x range). Then the retreat pass above runs (it also handles the mode 9 ships of battles). So **a
fleet that is parked beyond the supply range is called home** the turn the range shrinks (a colony lost, a blockade changing
the lane flags): the old statement "ships are never stopped for range" holds only for ships in flight and for the order check.
(Ships in flight arrive; they are recalled afterwards if they stand outside the range.)

## After an arrival (static reading plus live check)

* **Exploration**: the movement pass sets the empire's bits in the star's `visited` and `arrived` masks (arrival, above). For the human
  empire the `arrived` mask makes the next screen refresh show a report of the star (0xfd95a, 0xc8d56) and clears the bit.
  *Verified live 2026-12-15* (GUI move order, below): after the turn the star's `arrived` bit was cleared and `visited` set.
* **Colony ship landing**: arrival does not colonize. A colony ship that arrives at a star with a free planet makes the game open a
  planet-selection popup (title names the colony ship and the system) for the human at the next refresh (*verified live 2026-12-15*, the turn click does not
  finish before the popup is closed); a computer empire settles in turn step 15 (0xE67F6, before the ships of this turn move: a
  colony ship or a building 11 at a star it holds alone; [`turn-sequence.md`](turn-sequence.md); an older note named the spies' routine by mistake).
  **With a colonise order** (planets list, ship word +0x24 = 1, +0x1C = planet; #202, *verified live 2026-12-17*, English 1.31): a ship
  that is **on its way** and arrives in the turn gets no planet popup; after the turn the game asks a question naming the
  preselected planet (YES / NO). YES founds the colony on that planet at once (colony slot reserved for the empire, planet and star
  marks, the ship record freed: mode 5, +0x1C = 0xFFFF, +0x24 = 0, star word 0xFFFF), the colony screen opens on the new colony and
  leaves it with an empty queue (trade goods, last-completed item -1). A ship that **already sits at the star** when the order is
  given never arrives: three turns later the colony ship still had the order and no colony existed. The question, YES and NO for
  the colony ship and the outpost ship: [`colonise-question.md`](colonise-question.md). The remake's turn founds nothing; the
  question (`sim::colonise_questions`) and the answer command `ColoniseShip` do.
* **Contact**: not an arrival effect. The pair contact and the "known" markers are recomputed every turn from the colonies and their
  ranges (0xeb192, `contact_recalc`; diplomacy.md); fleets meeting at a star do not create contact (*verified (oracle)*
  2026-12-24, #920: all 15 ships of five empires put at one star changed no contact).
  The test is the supply test (`supply_range_ok`, 0xff5f8) with one and a half times the range: a black hole near the line cuts contact off, a visited wormhole and an ally's colonies count
  (*read* in our port, 2027-01-01; in our program a black hole did cut it off).
* **Combat trigger**: the battle search 0xe9d62 builds per star the presence of every empire (ships in orbit with a flag per ship kind,
  colonies, ships arriving this turn), keeps the stars where more than one empire is present, shuffles them, and per star
  lets the human choose a target (select-combat dialog) or the AI choose (0xe7dca) before calling the battle outcome 0xe938c; the
  loser's ships get mode 9 (0xe6caa) and leave in the retreat pass at the end of the search (combat.md section 8). Ported and *verified (oracle)*
  ([`turn-sequence.md`](turn-sequence.md) section 9).

## Speed and range of an empire (0x10038c, run whenever a technology is gained and at the set-up of a new game; no other caller)

* **Parsecs per turn** (`+0x5A0`) = by the best drive the empire knows (drive 1..6 -> 2, 3, 4, 5, 6, 7 parsecs; the engine
  table's last column), +2 with the fast-ships trait. `+0x59F` = the best drive number.
* **Supply range** (`+0x324`, *formerly mislabelled `ai_strength` in save.md*) = by the best fuel cell known (tech state 3): 4, 6,
  9, 12 or 255 parsecs (unlimited), 0 without. Rule values: [`rule-tables.md`](rule-tables.md), tables `engines`, `fuel_cells`.
* The original keeps no fuel per ship; the only "fuel" is this range test at order time (*verified (oracle)* 2026-12-24, #920:
  the moves of 31 ships changed their mode, star word, place, turns left and the computer's mission byte, nothing else). **A ship that is already on its way is never stopped for range**, only the order is refused; ships parked beyond the range are recalled each turn (section Supply recall).

## Recomputed eta (0x10041c)

Called (four callers, all read 2026-12-24) when building 45 is finished or lost and when a colony changes its owner, by surrender or conquest.
**Not** when a colony with it is destroyed: the numbers stay too high ([`original-bugs.md`](original-bugs.md) R220, `fix.fleets.turns_after_lost_colony`, #2263).
With an empire number it refreshes the others: for every ship of another empire in mode 1 or 2
(last to first) `trip_left` = the number of one-turn steps from its present position with its own `trip_speed` and nebula flag.
So the arrival turns shown for fleets follow a speed or building change at once. A ship in a wormhole or a gate (`trip_speed` 0xFF) is counted the same way, so
a nebula on the straight line gives it too many turns; it still arrives with the next pass (kept, [`original-bugs.md`](original-bugs.md) V204). The movement pass itself is called once from the end-of-turn sequence (0x136b3).

## Live pairs

`original/tools/movement_pairs.py BEFORE AFTER [--turns N]` applies the model's pass to the before save of a turn-harness pair and
compares every ship that was moving with the after save (mode, position, trip field, turns left). *Verified 2026-12-15* (headless
instance 5, 1.31 EN, saves from the fleet-icon experiments: human fleets with orders, in transit and AI fleets; ordinary turn
clicks with the RNG state pinned):

| Pairs | Moving ships | Position, mode, trip and turns left equal | Position equal |
|---|---|---|---|
| five older one-turn pairs (start of a game, AI scouts) | 17 | 17 | 17 |
| fleet save, turn 1 (human ships ordered / in transit, AI ships, 15 moving) | 15 | 7 | 14 |
| the same, turn 2 (7 moving) | 7 | 6 | 6 |

All human ships equal in every turn. The AI ships differ only in mode / trip field / turns left: the AI gives a ship that has just
arrived a new order **in the same turn, after the move** (visible as mode 1 and a new trip number in the after save at the star
position the model computed), and AI orders given before the move change the trip (one ship of turn 1: its target changed). One
ship in turn 2 moved 1 parsec instead of 3: it started next to a nebula, which the model does not have (pictures are not in saves);
the 1-parsec crawl is the rule above. Multi-turn comparison (`--turns`) is only meaningful for ships nobody re-orders.

### Live move order and interception (#137, 2026-12-15)

*Move order through the GUI* (headless instance 5, start save at the first turn, scripted clicks through the REST API): a click on the
fleet icon at the home star opens the fleet panel, a click on a ship icon marks it, a click on a star sends the marked ships
there (the ships leave the panel and a dashed line is drawn). The saved state before the turn shows the order as the model
predicts: mode 2, 1000 + star, speed 2, 2 turns left; the model's trip planner (`plan_trip`) on that save returns the same eta and
speed. After turn 1 the ships stood at the position the model computes, after turn 2 they were in orbit at the star
(`movement_pairs`: 7/7 and 2/2 moving ships equal in position, mode, trip and turns left, both turns). Star masks after arrival: `visited` set, `arrived` consumed by the arrival popup.

*Interception*: no meeting test exists in the movement code and none showed in the live case: an AI ship was edited onto a
point from which its one-turn step ends exactly at the human fleet's end point; after the turn both stood at the **same point
between stars**, nothing happened (no dialog, no stop, no battle), and the model equalled the game for every moving ship. Fleets
can therefore pass or share a point in deep space unhindered; battles are only searched at stars.

### Move order from the fleet panel (verified 2026-12-17, #184, English 1.31, headless)

A click on the fleet icon at a star opens the fleet panel (frame, a row of ship icons with all of them **marked**: a blue
background; a click on an icon unmarks it and darkens the background; ALL marks every ship; CLOSE; the colonise button with a
colony ship). With ships marked, **moving the pointer over a star shows the trip**: a dashed line and the distance in the
panel's status line ("5 parsecs"); the line and the text are **red when the planner refuses the trip** (out of range: a star
5 parsecs away with range 4) and a click then orders nothing. A click on a star within range sends the marked ships: they
leave the panel, the saved records show mode 2, trip word 1000 + star, speed and turns left as the planner returns
(start save: two marked ships to a star 3.7 parsecs away: speed 2, 2 turns), and a **colony ship's word +0x1C becomes 0xFFFF**
(its target planet was 0). CLOSE with nothing sent changes nothing. The remake's command `MoveShips` reproduces the records
after the order byte for byte and the ships' mode, trip and position after one turn (`OPENMOO2_ORDER_CASES`, case m1).
Gap of the turn port found here: **every ship's crew experience (+0x72, u16) grows by one in the original's turn** (1 to 2 for
the three start ships); the remake's turn leaves it.

The fleet panel that issues the order is described in [`fleet-panel.md`](fleet-panel.md).

## C++ port (issue #139)

`sim/movement.hpp` (`Movement`; sources `movement*.cpp`) ports the whole model (step, arrival, movement pass, supply range, black hole
path, officers, empire speed and range, trip planner, move order, recomputed arrival times, retreat pass, supply recall) in pure integer
code; the numbers are the rule tables `movement.rules` (docs/tools/rule-tables.md) and `leaders.rules`. The state is the original's record
layout as bytes (players, ships, stars with the extra map point record, leaders, colonies, planets) plus the nebula pictures, which come
from the player's own data. Parity: `original/tools/movement_unit_cases.py` writes `tests/sim/movement_cases.inc` (60 invented worlds,
about 5600 operations, each with the model's result, changed bytes, effects, random state and the empires' moved flags), replayed by
`tests/sim/movement_test.cpp` with negative controls on the rule values; endless trip loops are an error flag in both. Data-gated:
`original/tools/movement_save_cases.py` + `tests/sim/movement_save_parity_test.cpp` run seven stages (pass, empires, etas, plan, order,
recall, retreat) on real saves; *verified 2026-12-15*: 124 saves, 868 stages equal; changed drive and fuel values fail it. Not in a save and
therefore fixed in that run: the nebula pictures (none) and the hyperspace-flux switch (off).

## Not covered / open

* Not run live: a move order from between stars across a black hole (needs a redirect of a ship in flight by GUI; the path test itself is
  oracle-verified, see Black hole path test).
* Monster roaming and the AI's choice of destinations (AI planners call the planner above like the human screens do).
* Retreats are ported (section Retreat pass); the **order in which battle losers of different stars retreat** follows the ship slots
  (last to first) in one pass at the end of the battle search; combat tests have only covered single battles live.
