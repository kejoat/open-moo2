# AI colony management (#122)

What the classic AI does to its colonies at the start of a turn, before the colony step of [`economy.md`](economy.md)
("Applying the turn"). Model: [`original/tools/ai_colonies.py`](../../original/tools/ai_colonies.py); oracle check:
[`original/tools/oracle/check_ai_colonies.py`](../../original/tools/oracle/check_ai_colonies.py). Labels: `ai_*` in
[`labels.csv`](labels.csv). Status per part: *verified (oracle)* = original routine and model compared on random states
(whole colony and player tables, generator state, entry table), *static* = read in the disassembly only.

## 1. Where it runs

In the turn sequence the planner pass sits after the leader and diplomacy steps and before the AI fleet moves and the
colony step. It visits every empire whose personality byte (+0x28) is not 100 (the human), **highest index first**. Per
empire, in this order:

| Step | What | Status |
|---|---|---|
| 1 | collect the empire's colonies (not under the blackout event, +6 clear) into 13-byte entries, blockaded colonies first | verified (oracle) |
| 2 | difficulty above Tutor and war level < 3: new-tech queue clearing (section 3) | verified (oracle) |
| 3 | refresh the design record of ships under construction (6d) | verified (oracle) |
| 4 | freighter top-up (section 4) | verified (oracle) |
| 5 | ship upgrade cheat: after stardate 0x88DB a draw (rnd(900) against a per-empire value, only with at least two colonies and rnd(population) of 9 or more) refits ships in orbit (6d) | verified (oracle) |
| 6 | buying outright (section 5) | verified (oracle) |
| 7 | job assignment (section 2), with the building choices between its steps | jobs verified (oracle); the colony building choice verified (section 6) with the AI data pass tables (6a) and the can-build test; the empire building planner verified (6c), its needs verified (6b) |

After all empires, every colony whose first queue item is 0xFFDB gets 0xFFFE (trade goods). The AI never changes its tax
rate (the tax popup is human only): the AI's bonus is the per-difficulty tax rate and production bonus of
[`economy.md`](economy.md).

## 2. Job assignment (verified (oracle))

Working entry per colony (13 bytes): colony index, number of fixed farmers (+1), fixed workers (+2), fixed pops (+3),
first unassigned index (+4), end of the unassigned range (+5), limit of the workers' range (+6), pollution (+7),
research-minus-industry value of the first unassigned pop (s16 +8) and of the last (s16 +10), a flag (+12). "Fixed" pops are
those of kinds 8 and 9. All pop changes are on the colony's own pop list, which is sorted with the library sort (section 7)
by comparators that rank pops by what they would produce (food in half units x 4, or x 3 for a flagged pop, times the
gravity factor; food halved):

1. **Required colonists**: pops of kinds 8 / 9 keep their job (a scientist of these kinds is released when the empire's
   research-fallback byte +0x59D is set); all other pops lose their working bit. Fixed pops are sorted first. The flag
   (+12) is set when fewer than half the pops count (race below 8, no tolerance pick, flagged only in integration states
   2..3), the empire has the no-food pick and its food net is not negative.
2. **Blockaded colony**: the rest are sorted by food minus industry. Without food per farmer: all become workers (scientists
   under a research event). Otherwise: while food (x 2) is below the upkeep groups, the next pop becomes a farmer (up to the
   farm limit); else the pop at the end becomes a worker.
3. **Unblockaded colony**: the rest are sorted by food + research - 2 x industry (research minus industry without food). Workers
   are taken from the end while the colony's industry x 2 is below the industry upkeep groups or fewer than ceil(pops / 5)
   workers exist (that quota is 0 under a research event). The unassigned range is sorted by research minus industry; the
   two values of the entry are kept.
4. **Research / industry balance** (empire): factors industry 10 (0 with the research fallback, 12 for personality 3), research 18
   + isqrt(-net BC) when net BC is negative (+2 for personality 4). While research x factor < industry x factor (unsigned
   32-bit compare): the entry with the largest first-pop value gets a scientist; otherwise the entry with the smallest
   last-pop value gets a worker; the colony and the empire are recalculated after each move. Ends when no entry is left.
5. **Building choices**: the empire planner (not modelled), then the colony choice (section 6) for each entry from the last.
6. **Industry sanity**: for a colony with trade goods in production (and no research fallback) or under a research event, the
   trailing workers become scientists.
7. **Extra farmers** (unblockaded colonies with food per farmer and a free farm slot): candidates are re-sorted by food worth.
   While the empire's food net or freighter capacity (+0x38) is negative: with spare capacity the candidate with the largest
   worth gets a farmer; without it the needy colony (food x 2 below the upkeep groups) with the largest worth. After each
   farmer the colony is recalculated, a candidate with no free pop or slot leaves the list. If capacity was ever short, a draw
   rnd(10) <= difficulty gives +5 freighters (+0x36). Without unblockaded colonies the empire's growth and specialty are
   refreshed instead.

The single-colony recalculation (colony step, the empire's food shipping, empire sums) also recomputes growth and specialty of
every colony that was short of food, then of the colony itself, so the growth numbers stored at the end of the planner belong to
the last such recalculation, not to the final job assignment.

## 3. New-tech queue clearing (verified (oracle))

Only above Tutor level and with war level below 3 (worst treaty byte towards a contacted empire: 4 = 1, 5 = 2, 6 = 3). For every
colony (last first) whose first queue item is empty, housing, trade goods or a repeat marker, or **all** colonies after the empire
gained a tech (flag +0x323): if the first item is a ship in mode 4 the whole step ends. A weight table of 50 bytes is built:
for each building the empire has the enabling tech for and the colony lacks, a weight (constant, or population + constant when
the population is above 2 or 4, or isqrt(pollution) + 8 for the two pollution buildings with pollution above 4); government
class 0 / 1 favours two buildings; building 25 (which offsets gravity) needs a planet gravity the race does not bear; "nothing" has weight 55. One
weighted draw: a building index clears the queue (ships released, mode 5) and becomes the first item. The tech and building ids and
weights are in `new_tech_queues` of the model.

## 4. Freighter top-up (verified (oracle))

When the freighter capacity left (+0x38) or the food net (+0xB0) is negative: rnd(50) <= 1 - difficulty x capacity (capacity
negative) gives +5 freighters; otherwise an empire with no freighters at all and difficulty above 0 gets 5.

## 5. Buying outright (verified (oracle))

Treasury reserve = 3/4 of the treasury, limited to 50..1500. Candidates: colonies of the empire with no carry (+0x12C), not
blockaded, first item a real item (code below 0xFFFD). Cost to buy: 2 BC per missing point down to half the item's cost, 5 down to
a tenth, 10 below that. A candidate needs cost + upkeep (+0xB4) < treasury and either a priority flag from the AI's data pass or
a treasury after the purchase of at least the reserve. Weight = min(1 + 1000 x n^2 / cost^2, 65535) with n the turns to
produce (clamped to 50). With priority candidates only those within 3/4 of the best priority weight stay, else all within 3/4 of the best
weight. One weighted draw picks the colony; the treasury pays and the carry becomes cost - progress (consumed by the colony step as
extra progress). Repeats until no candidate remains. The priority flags (byte 5 of 7-byte per-colony records) are written by the
AI data pass (section 6a; `Ai.priority` still takes them as input, default none).

## 6. Colony building choice (verified (oracle)) and what is still open

Model: [`original/tools/ai_buildings.py`](../../original/tools/ai_buildings.py), check:
[`original/tools/oracle/check_ai_buildings.py`](../../original/tools/oracle/check_ai_buildings.py) (`--only score|choose`).

**Who runs it.** A colony that is not blockaded, has pops and whose first queue item is "nothing yet" (0xFFDA), housing, trade
goods or empty gets a choice (`ai_assign_colony_building`); the empire planner (below) first sets such items.

**Weights.** Every id 1..48 the colony can build (`econ_can_build`) starts with weight 1, then `ai_building_score` replaces it
(ids 1, 11, 14, 18 and everything above 47 weigh 0; the weight is clamped to 1..1000, 0 when not positive). The score reads: n = 0
below a treasury of 1500, else isqrt(bc net / 64) capped at 10; four per-(star, empire) counters of the AI data pass (s0..s3) and the
7-byte colony record (r1 = population limit of the dominant race, r2 = no-food flag, r4 = tolerance flag, r5 = priority (enemy ship arriving), all from the data pass, 6a); the personality byte as five 0/1 flags (1, 3, 4, 5); a
flag Z = **something more urgent can be built**: a barracks (building 22 or 2) is missing although its technology is known and the government is one of the
forms 0 to 3, whose people grumble without one, or building 7 is missing although its technology is known and the planet's mineral class is below 3; while Z holds and the
priority flag is 0 about two thirds of the weights are 0 (*verified (oracle)* 2026-12-24, #920: six colonies, 30 to 37 buildings with a weight without Z, 10 to 14 with it; government 4
or mineral class 3 take the reason away); the population, the colony's industry and food net, the planet's gravity class and kind.
The formulas are listed in the model (one branch per id; ids with equal formulas share it: 8 and 41; 23 and 24; 26, 27, 42, 47; 5, 13
and 32; 20 and 31; 29 and 39; 21 and 43; 37 and 46). Typical shapes: weighted sums of the four counters (x1..x16) plus 10 x priority,
plus 1 x the empire's "freighter shortfall" for the transport ids, plus n, plus personality bonuses (2 for flag 5 at kind-1 planets,
etc.), constants for a few (5, 10, 11, 16, 100 for the capital planet).

**Draw.** Best = largest weight (at least 1); trade goods (index 50) gets 1; every weight with (6 - difficulty) x weight < best is
set to 0 (difficulty 4 is used for the human player's colonies); housing (index 49) gets isqrt(3 x (pop limit - pops)) when
3 x pops <= pop limit; one weighted draw over the 51 entries (sum of u16, rnd(sum), an entry equal to the rest is taken). A building index
deletes that item from every queue slot and becomes the queue head; 49 gives 0xFFFD (housing), 50 gives 0xFFFE (trade goods).
Verified twice: with the can-build test, the queue deletion and the conquered test as stand-ins on both sides, and with all three real (ported) routines: whole colony table, call list (stand-in run) and generator state equal in 604 random cases (4 saves x 150 variations + the base) for the draw and 604 x 6 colonies x 50 ids for the weights; negative controls (changed weight of one id, a flipped queue head) fail.

**Can-build test (0 / 1 / 2, verified (oracle)).** The draw takes only the answer 1. Building ids 1..48: the building's enabling tech (own numeric table `BUILDING_TECH`, one tech index per id) must be in state 3 for the owner and the colony must not have the building; then per-id rules: id 18 never; ids 20 and 31 only below government class 3 (government byte / 2); id 9 below class 3 and only when the capital's colony lacks it; id 46 only when the colony byte +0xDD is above 0 (else 2); id 11 needs a planet of kind 3 at the star (1 when one has no colony, 2 when only colonised ones exist); id 48 needs a planet of kind 1 or 2 at the star; id 17 only on planet type 8; id 37 on types 3..9 unless the planet has bit 1 of +0x10; id 44 on types 2..7; id 40 needs neither building 8 nor the flag +0x15F; id 8 no +0x15F; id 28 neither +0x14E nor +0x14D; id 24 no +0x14D; ids 5 and 32 no +0x143; id 3 is 2 when another colony of the owner at the star has it or has it queued; id 25 is 1 when a pop's race does not bear the planet's gravity class (low-g / high-g flags of the race), else 2; id 1 is 1 when a pop carries the marker bit or two different races live there under a government below class 3 (else 2); every other id 1. Design slots (-99..-50) and queued ships (<= -100): a kind 0 ship needs hull class below 2 or one of the shipyard flags (+0x15E, +0x13E, +0x15F), hull classes 4 and 5 also one tech each; kind 1 one tech; kind 2 the flag +0x14C and one tech; kind 4 one tech; the empire needs a ship range level and the byte +0x5A0. Special queue codes (s16): -38 and -37, -7 and -3..-1 yes, -15 one tech, -6..-4 one tech and room for one more pop of race 8 (1, else 2), everything else 0. Room for a pop: no population limit value v at or above the new pop's limit is already used up by the pops whose own limit is at most v (`room_for_another_pop`). Verified by the routine oracle on random variations (tech states, flags, queues, planet kinds, design slots, pop races): 604 cases x 5 colonies x 160 items, 0 mismatches, all three answers seen for every special item.

**Conquered test and queue deletion** (ported, verified inside the weight and draw checks): a colony is conquered when one of its pops belongs to another living empire whose treaty class towards the owner is 4..6; a picked building is removed from every queue slot (the slots behind move up, the last becomes 0xFFFF, a repeat marker that moves into the freed slot is squeezed out too).

## 6a. The AI data pass (verified (oracle), the tables the colony choices read)

Model: [`original/tools/ai_data.py`](../../original/tools/ai_data.py); check: [`oracle/check_ai_data.py`](../../original/tools/oracle/check_ai_data.py).
The routine runs once per turn before the planners and fills (all cleared first):

- **Ships en route**: for every ship of mode 0 (in orbit: its star), 1 (travelling: destination star, turns left) or 2 (move ordered: the star found by the
  ship's coordinates, searching the star table including its extra entry) with owner below 8: `enroute[star][owner][turns] = 1` for every other living
  empire (turns below 10), and `enroute_human[star][turns] = 1` for a human owner; then made cumulative (slot t + 1 is set when slot t is), so slot 9
  means "arrives within 9 turns".
- **Star ranges**: for every colony and every star within (range level x 90 / 2)^2 map units, no blocked lane between the two (bit field at star +0x1F): the
  empire's bit in the extended mask; within (range level x 30)^2 also in the inner mask.
- **Colony record (7 bytes)**: +0 dominant race (the race with the most pops when it has more than half of them, else the owner when it has at least a
  third, else the leader unless level with the owner), +1 its population limit on the planet, +2 = 1 when the dominant race or the owner has the "no food" pick
  clear, +4 = 1 when the dominant race has the tolerance pick clear, +5 = 1 when another empire's ship arrives within 9 turns, +6 = pops carrying the marker
  bit 10. Byte +3 is never written (always 0).
- **Star counters**: byte 0 = planets at the star; per empire (6 bytes): for a colonised star the other living empires by contact: with a colony within the
  45 x range level units of the star but none inside 30 x: +3; inside: by treaty class +1 (none), +0 (1..3), +2 (4..6); +4 = colonies of the empire within
  its range level in parsecs (also through the wormhole partner); +5 = 1 for an AI empire whose extended range holds the star when another empire's ship
  arrives there within 9 turns.
- **Empire info (0x3A bytes)**: +0 colonies, +2 the largest empire's colonies minus own, +4 blockaded colonies, +6 colonised stars, +8 blockaded colonised
  stars, +10 empires in contact, +12 empires known (contact, or both within extended range of a star with planets), +14 + k = known flag of empire k. The
  strength sums at +0x1A come from the ship strength routines (not ported).
- Star arrival masks (+0x34) are cleared; surrender marks (above 7 at +0x67 + empire) are cleared and, for two living empires, passed to the surrender
  decision (a hook in the model, a stand-in in the check).

Ported to C++ with part 4a of #141 (`Ai::strength_pass`, `Ai::planet_worth_pass`, sources `ai_power.cpp`, `ai_worth.cpp`): the ship strengths
(u16 per ship and empire for ships in mode 0..2 against every other living empire, sums into the empire info +0x1A + 4 foe and the
players' power block +0x5EC + 4 foe), the base and neighbourhood planet worth tables. Not ported (they feed only the AI fleet planners):
travel turn tables, stage weights, refit lists, the strengths against nebulae and planetary shields.
Verified by running the whole original routine with those parts as stand-ins on 404 random variations of 4 saves (ships, contacts, treaties, ranges, pop
races, masks, wormholes, blocked lanes): all tables above and the star table equal, the negative control fails.

## 6b. Empire needs (verified (oracle), ship strengths as input)

Model: [`original/tools/ai_needs.py`](../../original/tools/ai_needs.py); check: [`oracle/check_ai_needs.py`](../../original/tools/oracle/check_ai_needs.py).
The empire building planner reads one small table (0x19F234..0x19F4B4, labels `var_ai_needs_*`): per empire the colony ships (count, need flag, moving),
freight groups wanted, transports and wanted, spies and wanted, a 0x38-byte fleet record (warships by hull class 0..8, hull class + 1 wanted, counts,
weights) and 12 bytes of strength (total, without queued ships, wanted). The pass clears it, adds up every ship of mode below 5 (or 6) with owner below 8
(kind 0: warship with `mean_ship_strength` cut to 16 bits, kind 1: colony ship, kind 2: transport), adds up the spy bytes, then runs `compute_needs` for every
empire, last first (the generator draws follow that order). `compute_needs` looks at the empires the AI knows (all human empires while it has no contact)
and sets: the warship strength wanted (the strongest rival for personality 1, else halfway between the rivals' mean and strongest, minus its own; halved
without contact; zero with a treasury below 50 or income below 50; scaled by income, by the fleet records and, at peace, square-rooted; a rare random
bonus), the hull class wanted (largest rival class + 1 with a random 0..1), transports (needs the tech and a fleet weight above 1; up to halfway between the
rivals' mean and largest, capped by a third of (colonies + 2); none from 20 transports on), spies (up to the largest rival count, a draw against a
per-empire byte, a coin flip for personality 0; limited to 0x3F minus own spies), the colony ship flag and the freight groups ((4 - shortage) / 5).
Every formula is in `compute_needs`. `mean_ship_strength` is the mean strength against the human empires (no contact) or against the contacted ones, blended
with the weaker side by a per-difficulty weight when both humans and AIs are met. Verified on 1,604 random cases (the whole table and the generator state
equal; five planted model errors detected). The ship strengths come from the ship design routines (#131) and are an input of both sides in the check.
**Faults of these two passes** ([`original-bugs.md`](original-bugs.md) Q30 to Q33, Q35): a strength above 32767 counts as below zero, ships in the yards count 0, all spies of an empire are added up in a byte.

## 6c. The empire building planner (verified (oracle), verified live)

Model: [`original/tools/ai_planner.py`](../../original/tools/ai_planner.py) (`plan_empire`); checks:
[`oracle/check_ai_planner.py`](../../original/tools/oracle/check_ai_planner.py) (the whole routine in the emulator) and
[`turncmp/planner_live.py`](../../original/tools/turncmp/planner_live.py) (single calls in a running turn of the original). The routine runs inside the job
assignment (section 2) once per empire, after the data pass and the needs pass. It hands out the real work to the empire's idle colonies; the colonies
it leaves alone go to the colony building choice (section 6).

1. **Collect.** Colonies of the empire (highest index first) with +6 clear, at least one pop, not at the star of an active space anomaly event. A colony
   whose first queue item is a ship that is not a warship (kind other than 0), a queued item of the groups 0xFFF9..0xFFFC, or 0xFFFE (trade goods) is
   cleared (a queued ship is released: mode 5, destination -1) when the colony is blockaded, the AI colony record's priority byte (6a) is set, or the empire
   cannot pay its upkeep (treasury + income below the upkeep word). After that every colony whose head is housing (0xFFFD), trade goods or empty gets the head
   0xFFDA ("nothing yet") and joins the list; a trade goods head also triggers a recalculation of all colonies of the empire.
2. **Forced items.** A colony that is conquered (section 6) or, with war level above 0, at a star where a human empire's ship arrives within 9 turns takes the first
   item the can-build test accepts (answer 1 or 2) out of 0x1A, 0x1B, 0x28, 8, 0x29, 0x1C, 0x18, 0x17 and leaves the list.
3. **Outpost plan.** With a best colonisable planet (a hook in the model) and either no contact, or no war and some fleet strength, or a strength need below 10, or a treasury
   reserve above 1: worth = the planet's neighbourhood worth (6e; a quarter of it at war) plus min(worth / 2, 10 x the empire's colony gap); the plan is on when
   `base + rnd(700) < (reserve + 64) x worth` (base 100 for personality 2, else 200; reserve = isqrt(net income / 64) up to 10, 0 when the upkeep cannot be paid or the treasury is
   below 1500). The list is then sorted by industry worth (`industry + pops / 8 - upkeep`, 16 bits, ascending). With the outpost technology the best colony at the planet's star with worth above 12
   builds item 0x0B (unless its flag +0x141 is 1, then the plan just ends). With the colony ship technology (personality 2 has a 1-in-5 chance to count as one colony ship short of
   what it owns) and no more colony ships than that, the best colony with worth of at least 20 builds a colony ship when `rnd(100)` exceeds the empire's colony gap + 50: the ship is
   created at once (design slot 5 loaded with the colony ship design) and its queue code goes into the colony's head. A failed creation sets the "no ships" flag.
   **No ship at all without range and drive:** while the empire's range (+0x324) or drive speed (+0x5A0) is 0 the "no ships" flag is set from the start, so neither colony ship nor transport nor warship is ordered (*verified (oracle)* 2026-12-25, #1105, section 6c.1).
4. **Main loop**, best colony first. A colony in a money crisis (treasury + income below upkeep, income negative, industry above its upkeep) gets 0xFFDB and a
   recalculation. The three player words are read again for every colony (0xD1A51), so the recalculation of a trade goods head in step 1
   or of an earlier crisis colony counts (*verified*, AI lockstep 2026-12-17: turn 79 of the no-contact run). Otherwise a six-way integer weight array is drawn from: [0] warships = wanted strength x 1000 / (total + wanted) (doubled at war level above 0), [1] freighters
   (only without the priority byte and with the freighter technology, at most two per turn: (wanted + 5) x 100 - 200 x already made, divided by the war level squared at war), [2] a refit
   (always 0: the original's refit branch is dead code, not ported), [3] spies ((wanted + 10) x 100, divided by the war level squared), [4] transports ((wanted + 5) x 100, x 3/2 at war,
   needs the technology and no "no ships" flag), [5] nothing (333 at peace, 350 - 100 x war level at war). The draw repeats until the list shrinks (a failed branch zeroes its
   own weight). Result 5 or -1 drops the colony (it keeps 0xFFDA). The freighter, spy and transport branches need the colony unblockaded and an industry worth above 11 / 14 / 13;
   they queue 0xFFF1, 0xFFF9, and a transport (building 0x16 first when the colony lacks it, else a transport ship created at once from design slot 5 loaded with the transport design),
   and count the need down.
5. **Warship branch (weight [0]).** A nine-way short weight array: the five warship design slots 0..4, the hull class 5 design (5) and the ground items 0x28, 8, 0x29. With v =
   industry worth (+ isqrt(income) + isqrt(isqrt(treasury)) when income is above 5 and the treasury above 50): slot 0 weighs 2 when its design cost is within (2 war + 30) x v, and
   then slot 1 weighs 16 and slot 0 drops to 1 when slot 1's cost is within (2 war + 33) x v. Without the shipyard flag +0x15F the ground items get weights from the star's
   counters (6a, s0..s2) and the priority byte of the AI record of the list *position* (a quirk of the original), plus a bonus for an income gap, each gated by its technology and by its
   cost (asked at colony 0 of the table, another quirk) within a multiple of v. A colony that cannot build large ships adds (priority x k + 2) to the ground weights; one that can adds the larger
   designs when the hull class wanted (needs, 6b) is high enough and the costs fit: slot 2 = 32 (slot 1 divided by 5), slot 3 = 64 (slot 2 = 5), slot 4 = 100, the hull class 5 design 150. A 1-in-5 draw
   zeroes slot 0 when the empire has any fleet strength. A ship pick calls the ship creation (below), queues the ship, drops the colony and subtracts the ship's mean strength from the strength wanted;
   items 0x28 / 8 / 0x29 queue the item and subtract a weighted count of the star's counters instead.
6. **Ship creation** (`create_ship`): the first slot of the ship table that belongs to the same empire and is either dead (mode 5) or beyond the ship count; none gives -1 (so an empire without a dead slot of its own cannot
   create a ship, except empire 0 beyond the count). The slot is cleared, the design record of the slot copied in (99 bytes), owner, owner copy, star, coordinates, mode 0 and "no officer" set; with ship names
   on the game also numbers the ship by hull class (names are not modelled). The colony ship and transport designs (`load_support_design`): hull class 0, best known drive and armour (minus one above level 1), the colony ship has
   special 11, base cost 500 / 100 (government 0 and 1 pay two thirds / one third), speeds from the drive table.

Verified by running the whole routine in the emulator on random variations of four saves (empire kinds, treasuries and income, upkeep, technologies, treaties, design costs, queue words, industry, ship kinds and modes,
AI colony records, star counters, needs, ship strengths, en-route flags, planet worths) with stand-ins for the screen update, the best colonisable planet, the hull class 5 design and the two recalculations (their calls are
compared): all colony, ship and player tables, the needs table, the ship count, the calls, every weight array drawn and the generator state equal in 1,604 cases. Every branch above was reached (the check prints the coverage);
negative controls (a changed table byte, and the two quirks switched off) fail. **Live:** `planner_live.py` stops the running original inside the call (a spin loop in a stub at the call site), reads all tables before and after and
runs the model on the "before" state. In a real turn from a saved game an AI empire queued a warship from design slot 2 through the nine-way draw: the ship record, queue word, needs table and generator state equal; the other
calls (nothing to do; trade goods with a recalculation) were equal too. Tactical combat is switched on for the live run (ship naming is not modelled).

### 6c.1 When a computer empire builds its first warship (verified (oracle) 2026-12-25, #1105)

Three things must come together, and the first two explain why a pre-warp start is quiet for so long:

1. **It can fly:** range (+0x324) and drive speed (+0x5A0) above 0. A pre-warp empire starts with range 0 and no drive; both come with the first fuel and drive technologies. Until then it orders no ship of any kind.
2. **It knows somebody:** the count at +12 of its row in the data pass (6a: contact, or both within extended range of a star with planets). With range 0 it can know nobody.
3. **It wants one** (6b): its fleet is weaker than those of the empires it knows, or the small extra wish, one turn in ten (`rnd(10)`, `rnd(9)` for personality 1), which an empire that knows nobody never gets. Where nobody owns a warship the extra wish is the only one.

What does *not* make the difference: the home colony, its people and buildings, the treasury and the income are the same in the pre-warp and the average start (36 starts compared field by field).

Whole turns of the original from its own new games, nobody gives orders, 40 turns; per computer empire the first turn of each step ("-" = not within 40 turns):

| Start | Can fly | Knows somebody | First wish | First ship | First warship |
|---|---|---|---|---|---|
| average, level 0, 36 stars, ships taken away | 1 1 1 1 | 1 1 - - | 12 23 - - | 12 23 34 - | 12 23 - - |
| the same, range held at 0 | (speed only) | - - - - | - - - - | - - - - | - - - - |
| the same, speed held at 0 | (range only) | 1 1 - - | 13 28 - - | - - - - | - - - - |
| pre-warp, level 4, 20 stars | 9 11 11 14 30 | 6 6 6 6 6 | 40 6 33 13 30 | 18 18 17 15 32 | - 33 - - - |
| pre-warp, level 3, 36 stars | 20 9 20 21 38 8 | 21 6 21 22 39 6 | 21 12 21 32 39 7 | 22 12 21 29 39 15 | 22 12 38 - 39 31 |
| the same with the technologies, range and speed of an average start | 1 1 1 1 1 1 | 1 1 1 1 1 1 | 19 8 18 8 25 1 | 19 1 18 8 28 1 | 19 30 18 8 28 1 |

In all 52 empires of these and four more runs no ship came before 1 and no wish before 2. How long it takes is a matter of the galaxy (how near the homes are) and of the level (how fast the first technologies come): at level 0 in a wide galaxy a pre-warp start stays without a new warship for 80 turns and more.

## 6d. Design refresh and ship upgrade cheat (verified (oracle))

`refresh_queued_designs` (step 3): every colony of the empire whose first queue item is a queued ship of kind 0 gets the empire's current design record of the ship's hull class (hull class 5 = the hull class 5 design, loaded again while its
cost word is 0). `upgrade_cheat` (step 5, a thin wrapper over `ship_design_ai.ai_ship_upgrade_cheat`, the one model of the routine): after stardate 0x88DB, with a refit list (per empire 0xBBA bytes: a count, then (ship, desirability) pairs sorted by desirability, best last): a draw `rnd(900) <= 2 x (base[difficulty] + best
desirability)` (base 2, 10, 35, 50, 115), cleared when the empire has fewer than two colonies or `rnd(total population) <= 8`; it then refits ships from the best down, each at a star with no human ship arriving within 3 turns and no
colonised-mask bit of another empire, to the empire's current design of their hull class (free of charge), one per remaining draw point. The desirability per ship that fills the refit lists is ported (6g, `ai_tech.refit_desirability`). Both routines checked by the routine oracle with random lists (1,604 cases: ship table, list and generator state equal; control fails).

## 6e. Surrender step and neighbourhood planet worth (verified (oracle))

Model: `ai_data.may_surrender_star`, `surrender_star`, `neighbourhood_planet_worth`; check stages `surrender` and `worth` of `check_ai_planner.py`. The data pass clears surrender marks (6a); a mark above 7 is a request of empire p
to hand a star to empire mark - 8. When both are alive, `may_surrender_star` decides: p's capital is not at the star, neither empire's mark at the star already names the other, p's own mark is free, the star is in the normal range of the
receiver (a colonised star of the receiver within 30 x range level map units over an open lane, or the star's wormhole partner under the same test, or the same for an empire the receiver shares range with (treaty class 2)) and p keeps another
colonised star. `surrender_star` writes the marks (p's mark and every mark naming p now name the receiver; marks naming the receiver take over its own mark). Verified: the answers (about a third true) and the star tables equal in 1,604 random star tables x 30
requests. The neighbourhood worth (0xD3125) turns the base worth table (per empire and planet, 360 words each) into the table the planner reads: a colonised planet adds an eighth of the free worth of its neighbours at the star and a quarter of
its own colonies' worth, a free planet next to an own colony gets (size + 1) / 10 of its worth, one next to foreign colonies is divided by (their number + 2). Checked on random base tables (1,604 cases equal; control fails). The base worths
themselves are ported in 6g (`ai_worth.py`).

## 6f. What is still open

- The planner's refit weight is always 0 in 1.31 (dead code); that branch is not ported.
- The generator draws of the planner cannot be placed between the saves of a turn pair (AI fleet moves and other steps draw too); the turn pairs check instead whether the picked item has a weight (section 8), and the live harness
  above checks single calls.

## 6g. The planner helpers (#147, verified (oracle))

Every helper below is ported in its own module and compared with the original running in the emulator by
[`oracle/check_ai_helpers.py`](../../original/tools/oracle/check_ai_helpers.py) (`--only STAGE[,STAGE]`, `-n`, `--control`): random variations of four real
saves (empire kinds, technologies, flags, ships with random weapon slots, leaders, stars, planets, colonies) are poked into the emulator and the
model, the original routine runs, and answer, written tables and (where it draws) generator state are compared; every stage has a negative control (a
planted model error must fail).

| Helper (labels) | Model | Stage | What it is |
|---|---|---|---|
| ship strength rating (`ai_strength_*`, parts `ai_defence_value`, `ai_modified_weapon_strength`, `ai_strength_hits_modifier`, `ai_max_ship_hits`, `ai_current_ship_hits`, `ai_best_point_defence_weapon`, `ship_combat_bonuses`) | `ai_power.py` | `strength`, `powerparts` | below |
| bomb strength against a planetary shield (`ai_strength_vs_planet_shield`) | `ai_power.py` | `bombstrength` | four u16 per ship |
| travel turns between stars (`ai_travel_turns`, `ai_travel_turns_via`) | `ai_travel.py` | `turns`, `stopturns` | below |
| base planet worth (`ai_free_planet_worth`, `ai_colony_worth_to_player`, `ai_proximity_worth`, `ai_planet_worth_base`) | `ai_worth.py` | `uncolonized`, `colony`, `proximity`, `base` | below |
| stage weight (`ai_stage_weights`) | `ai_stage.py` | `stage` | the staging star choice |
| refit desirability (`ai_refit_gain`) and the AI technology table (`ai_empire_ratings`, also run by the research pass) | `ai_tech.py` | `refit`, `techrec` | below |
| top class design loader (`ai_make_top_class_design`) | `ai_planner.top_class_design_loader` | `check_ship_design_ai.py --only doom` | AI design routine for hull class 5, then the class name over the name field |

**Ship strength rating** (`strength_vs_shield`). Inputs: ship record (weapon slots at +0x1C + 8 j: id s16, count +3, modifier word +5, ammo +7;
shield +0x12, computer +0x15, crew level +0x71, officer +0x74, damage +0x7B / +0x7D), the foe empire and the foe's shield value. For every
slot with id above 0: a point defence weapon (id 0x1F) becomes the empire's best one and a bomb (0x1D / 0x1E) its best bomb, with three shots per
count (also id 0x1C, which counts as id 0x1B, and id 0x24); modifier bit 1 adds half the damage plus one, bit 2 gives half plus one instead; the damage minus the foe's shield (at
least 0) times the count; ids 0x22 / 0x0D and modifier bit 6 skip the shield and the attack scaling. Then by weapon kind: beam (0) times clamp(attack + 50 - foe
defence (+25 with any modifier), 10, 100) / 100; missile (1) three quarters only with ammo 2; torpedo (2) three quarters; bomb (3) nothing;
every slot then goes through the modifier table (percent per modifier bit 1, 2, 5, 7..14, at most 64000). The sum is scaled by 100 minus 10 per shield level
the ship's shield is **above** the empire's best (at least 10 percent; an older shield costs nothing: until 2026-12-27 this page said it the other way round, original-bugs Q37) and, with Tactical Combat on, by the structure left: percent = (100 - h) / 10 + h up to 100, (h - 100) / 4 + 100
above (h = maximum - damage), but at least 1 for a ship with any strength; capped at 64000. *Attack* = computer attack of the design (+50 with special
bit 5) + the officer's weaponry bonus ((level + 1) x 5, or x 7.5 for the improved skill) + the crew level attack + the empire bonus (+0x8A6); with Tactical Combat
off the owner's best computer and the empire bonus instead, after the ship has been brought up to the best equipment. *Foe defence* = 5 x the defence term of the foe's best
drive + the foe's bonus (+0x8A5) + 20 with the fast-ships pick. *Foe shield value* = the damage the foe's best shield takes off (sides 8 / 9: 6 / 8, 10..14: 0). *Maximum
structure* (Tactical Combat on) = design structure + armour hits, the monster values for sides 10..14; (off) the hull's flat value raised by the best armour percent. Rule tables (own names):

| Table | Values |
|---|---|
| `ai.drive_defence` per drive type 0..6 | 0, 6, 8, 10, 12, 14, 16 (times 5 in the defence value) |
| `ai.planet_shield_threshold` per planetary shield level 0..3 | 2, 7, 12, 22 (damage taken off a bomb; beams and torpedoes count half before) |
| `ai.monster_structure` sides 10, 11, 12, 13, 14 (ship byte +0x13 = 0 / 1) | 400 / 750, 500 / 2500, 500 / 2500, 300 / 1000, 500 / 1500 |
| weapon modifier percent per bit | `design.weapon_mod` column 1 (cost percent) of `design.rules` |
| crew attack by level 0..4 | `combat.crew` column 1 (0, 15, 30, 50, 75) |
| point defence flag | `design.weapon_flags` column 2, bit value 4; known technology, beam kind, largest damage, first on ties |

Bomb strength against a planetary shield: with Tactical Combat on, per slot count x (damage - threshold[level]) (damage halved for beams and torpedoes), summed; off: hull class
squared x 10 divided (rounded up) by the level + 1 (level 0 undivided); then x current / maximum structure, at most 64000.

**Travel turns.** `star_to_star_turns(empire, a, b)`: 0 at the same star; 1 when both stars carry the empire's bit in the star byte +0x3D (lane technology) or a wormhole
joins them; -1 when the empire has no drive speed (+0x5A0 = 0) or the lane is blocked (bit b of the 9 lane bytes at star +0x1F) unless both stars carry the bit of +0x3E (then speed + 3);
otherwise one movement step per turn (`movement.step_position`, with nebula pictures and slow zones of rival stars) from star a to star b is counted until the star is reached.
The data pass fills `[a][b][empire]` (bytes, 0xFF = not computed or unreachable) for the stars inside the empire's extended range. `turns_with_stop` (0xD3576) answers "turns with at most one
intermediate star" from a four byte cache per (a, b, empire) (best total and first hop inside the normal range, best total and first hop for any star, 0x48 = none): direct
if the table entry is within the speed ceiling, else the smallest sum of two table entries over a star of the extended range (no class 6 star, no mark 9 star, colonised by the empire or empty).

**Planet worth.** A free planet (planet +4 = 3): population = maximum population + 5 (technology +0x11A) + underground bonus; `third = (mineral factor + 1) x pop / 3`; race trait byte +0x8A0 (0, 0x32, 100,
0xCE): minerals x (75, 70, 65, 80) + third x (2, 3, 4, 1); plus food x 150 (x 75 with the poor food pick, none with +0x8B1); specials +0x500 (4), +0xA00 (5), +0x280 (10), +0x640 (11); times
(mineral factor + 7) x pop / 10; climate factor (100 - maintenance percent / 4) / 100 (and three quarters for the two extreme climates unless the race is water-dweller); gravity factor 18 + tech over 20 or 4 + tech over 6; then
/ 64. A colony: production of its dominant race (+0xDD / +0xDE / +0xDF, or the per-worker values of the asking empire) plus the empire picks, x 6 (x 3 and food x 6 / 2 with the poor food
pick), times (population room + 100 - pops) x (pops x (90, 85, 80, 95) + room x (10, 15, 20, 5)) / 100 with the same climate and gravity factors, government (x 3/2, 4/3, 6/5 for governments 0..2 with flag +0x13F),
specials +1000 / +2000, / 64, plus the proximity worth / 8 from difficulty 2 on (at least the proximity worth). **Quirk (verified): the no-food, poor-food, water-dweller and gravity flags of the colony worth are read from the player
record of the colony's dominant race (AI colony record byte 0), not from the empire asked about.** The stale-cache behaviour of the per-race production routines is not modelled
(the check clears the caches).

**AI technology table (21 bytes per empire).** Own values: best shield / armour / computer / fuel / planetary shield / drive level, weapon strength class (research cost of the weapon's field / 100) of the
best beam-like weapon (ids 1..13) and of the best of ids 14..20, troop ratings (byte and word from the ground troop block); then for every other living empire (descending) the lead counters
(+1, +3, +5 for shield / armour / computer: the difference when positive, three times for an empire in contact, `rnd(2) - 1` for equal values; +8 planetary shield only in contact and when positive; +0xD, +0xF weapon classes like
the first three; +0xA and +0x13 with contact); for every pass of that loop (also for itself and dead empires) +1 / +5 from the empire kind byte (+0x28: 1 gives both, 3 only +5) and +1 / +5 for personality 2; and +0x14 = 1 while the empire lacks the colonisation
technology (+0x1CF) and the free planet search finds none. The refit desirability is the sum of the ship's level gaps to this table: shield x 10, computer x 7, armour x 5, beam class x 8, missile / torpedo class x 6.

**Staging stars (`defensive_stage_points`).** Picks stars by descending weight (ties: highest star number), marks them in star +0x41, zeroes the weights of stars within one turn of a pick; without a pick the
best base weight among the empire's own stars that a rival's ship range reaches (range from the empire's speed upwards in steps of 3 up to 49), else among own stars within the empire's ship range of a rival's colonised star, else among all own stars.

## 7. The library sort (verified (oracle))

The original's `qsort` orders equal items in an address-dependent way: below 16 items a shell sort with gaps 3 and 1 (the first pass
runs only over the chain of the first item); otherwise a three-way quicksort with the median of three (of three medians above 42
items) as pivot; an array of 4-byte records starting on a 4-byte boundary keeps the pivot as a copy, any other array (13-byte entries,
or pop lists at an odd address) swaps the pivot to the front. The colony table's address modulo 4 decides which of the two happens;
it was read in the running game: 0x6D6044, a multiple of 4 (*verified* 2026-12-24, #920: two starts of the English
1.31 with two saves gave the same address). The model uses 0 (`COLONY_TABLE_ALIGN`), and the turn pairs below reproduce the AI colonies with it.

## 8. Checks

`check_ai_colonies.py --only qsort|compare|queues|buy|jobs`, `check_ai_buildings.py --only can|score|choose|choose-real`, `check_ai_data.py`, `check_ai_needs.py`, `check_ai_helpers.py` (6g) and `check_ai_planner.py --only planner,refit,surrender,worth` (`-n`, `--control`): library sort (record sizes 4 and 13, every address
modulo 4, 10,000 cases), the five pop comparators, new-tech queues + freighter top-up, buying (random treasuries, progress, flags) and the whole job
assignment of one empire (building choices stubbed in both), each on random variations of real saves (4 saves x 400 variations: 0
mismatches in every stage, 2026-12-15); the negative controls (a changed buy rate, a different pivot rule) fail. Segment register pushes of the library
routines and the memory-move routine are replaced in the emulator only (the flat model mishandles them).

**Turn pairs** (`economy_turn.py`, the planner now runs before the colony step, freighter top-up forced from the saves): the AI
colonies of the earlier unexplained cases are reproduced (jobs, progress, bought items). One AI colony remains: the building
it bought and completed changes its industry in the recalculation (the building's own effects are not modelled, see
[`economy.md`](economy.md)).

**Building choice on turn pairs** (`ai_building_pairs.py`, #127): the draw's generator state cannot be found between two saves, so the tool asks a weaker
question: for every AI colony whose queue head was empty, "nothing yet", housing or trade goods before the turn and holds a building, housing or trade goods
after it, does the model (colony pass, data pass, job steps, the ported can-build test and weights) give that item a weight above zero? On the 32 pairs of the
earlier checks and the consecutive saves of a long run: 9 new picks, all 9 with a weight. A small sample; every further pair of saves adds to it.

## 9. C++ port (issue #140)

The whole page except the empire building planner (6c) is implemented in `src/sim` (pure integer, no I/O) on the economy
state's tables as bytes (`sim/record_table.hpp`), in the models' arithmetic and order, so every byte can be compared with
them:

| File | Content |
|---|---|
| `sim/ai_rules.hpp`, `src/ai_rules.cpp` | `AiRules`: the numeric tables read from `data/rules/classic-1.31/ai.rules` (enabling technology per building id, buy rates, hull weights, strength bias, the new-tech queue rows and the gravity row, the weight of "nothing"), validated; also in `content::GameRules::ai` |
| `sim/ai.hpp`, `src/ai_buildings.cpp` | `Ai`: can-build test (0 / 1 / 2), `building_score` (the formula of every building id), conquered test, queue deletion, `choice_weights`, `choose_colony_building`, `room_for_another_pop` (6) |
| `src/ai_data.cpp` | `Ai::data_pass(num_stars)`: all tables of 6a (`AiData`), clears the arrival masks and surrender marks ; the hand-over itself: `give_up_beaten_stars` (`diplomacy_galaxy.cpp`), called before it in step 5 (2026-12-23) |
| `src/ai_needs.cpp` | `mean_ship_strength`, `compute_needs`, `compute_empire_needs`, `war_level` (6b); the ship strengths are an input (u16 per ship and empire), the needs table keeps the original's addresses (`AiNeeds`) |
| `src/ai_colonies.cpp` | `collect`, `new_tech_queues` (3), `freighter_cheat` (4), `buy_outright` (5), the job steps and the library sort of the pop lists (2, 7), `run_planners` (data pass, then every AI empire highest first) |

The library sort is `watcom_sort.hpp` (the same algorithm as the galaxy generator's); a pop list at an address that is a
multiple of 4 keeps the pivot as a copy, any other list and the 13-byte entries swap it to the front (`COLONY_TABLE_ALIGN`
0, as in the model). The numeric tables are rules; the weight formulas of 6 and the structure of the planner stay in the
code, like the research quirks. Differences to the model, none of them reachable with valid data: a ship with a negative
owner is skipped by the data pass and the needs pass (the model would index before its table), and every loop that the
original leaves open (the farmer and buying loops) ends after a million rounds. The blockaded job loop of section 2 **is** reached in play
(`original-bugs.md` L5): with no field left the original looks for a farmer for ever; ours gives the rest of the people work at once, in both modes (#879).

**Tests.** `tests/sim/ai_test.cpp` replays generated cases (`ai_cases.inc`, written by `original/tools/ai_unit_cases.py` from
the models: 30 random worlds with invented values and no game data: stars with orbits, coordinates, lanes and wormholes,
treaties, ranges, technologies, ships in all modes, queues) for ten stages (can-build, scores, weights, the draw, the data
pass, the needs, the library sort with the five comparators, queue clearing + freighters + buying, the job steps, the whole
planner with the data pass and the building choice): changed bytes of all tables, generator state and lists must equal the
models'. Every group has a negative control (a changed rule value, a wrong sort result or data pass byte makes it fail).
Data-gated (`tests/sim/ai_save_parity_test.cpp`): `original/tools/ai_save_cases.py --save-dir DIR --out FILE` writes, per
save, the data pass tables, the needs (invented ship strengths, fixed seed) and the planner of one turn (pass, data pass,
all AI empires, the generator state of the save); `OPENMOO2_AI_CASES=FILE MOO2_SAVE_DIR=DIR` runs the port on the same
saves. Result 2026-12-15: 136 and 362 distinct local saves, 0 differences; a perturbed case file fails.

**The worth of inhabited places and the memory of the jobs** (*verified (oracle)* 2026-12-24, #927): step 5 asks the output per head through the same routines as the
economy (0xDE0C6, 0xDED47, 0xDEDAB) and so fills their memory ([`economy.md`](economy.md) "Job memory"; its key is the place and the empire that **asks**). The pass goes from the last
empire to empire 0 and from the highest number to the lowest, so it ends with the lowest one in reach of empire 0. When computer players are in the game, step 13 calculates others
and nothing is left of it. Without them it lasts into step 22: AUTO BUILD then still calculates with the values from before a factory that has just been finished.
