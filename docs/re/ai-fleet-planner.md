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

## 3. Attack missions

## 4. Colony ships

## 5. Defence

## 6. Invasion plan, transports, idle fleets, gathering

*Verified (oracle) 2026-12-17*: `check_ai_fleet_misc.py`, about 790 variations of 4 saves per routine, 0 mismatches
(stages `marks`, `invasion`, `transports`, `idle`, `gather`). Model `ai_fleet_misc.py`, C++ `ai_fleet_misc.cpp`.

**Star marks** (0xDB3E5): the planner's star mark table holds ten bytes per star, one per turn ahead (1 = do not plan
to be there at that turn). For every empire k (last first) with the enemy byte player +0x80E + k set, every star
colonised by k (star +0x38 bit k) whose first mark is still 0 gets all ten marks. The planner then fills the monster
table: per star the owner of the last monster (owner 8 and above) in orbit there.

**Invasion plan** (0xDB257): the target planet (player +0x7C7, -1 none) and its owner (+0x7CA).
1. While the empire's war level (0xD1006, worst treaty 4..6 towards a contacted empire) is above 0, the target is
   dropped (-1) and nothing else happens.
2. If the target planet's colony still belongs to the recorded owner and the fleet index has a fleet at the staging
   star (+0x59E): the fleet (0xD93F8: the ships of the index entry while they belong to the empire and stand at that
   star; ships on mission 5 only at the staging star) gets a trip plan to the target's star; when the plan is possible
   every ship gets mission 6 (+0x7F), the move order is given and the index entry is cleared.
3. War is declared on the owner (0x51078, `diplomacy.md` section 4) when the owner has strength at the target's star
   next turn (data table `at_star`, turn 1). This also happens when step 2 found no fleet.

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
   threat.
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
