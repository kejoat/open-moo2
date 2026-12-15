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
| 3 | refresh the design record of ships under construction | static, not modelled |
| 4 | freighter top-up (section 4) | verified (oracle) |
| 5 | ship upgrade cheat: after stardate 0x88DB a draw (rnd(900) against a per-empire value, only with a data-pass value of at least 2 and rnd(population) of 9 or more) refits queued ships | static, not modelled |
| 6 | buying outright (section 5) | verified (oracle) |
| 7 | job assignment (section 2), with the building choices between its steps | jobs verified (oracle); the colony building choice verified (section 6) with the AI data pass tables (6a) and the can-build test; the empire building planner not modelled (needs the ship design routines, #131), its needs verified (6b) |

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
pressure flag Z (hypothesis: a wanted building's tech is known while the colony or its neighbours are weak; when Z holds and the
priority flag is 0 many weights are 0); the population, the colony's industry and food net, the planet's gravity class and kind.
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

Not ported (they feed only the AI fleet, design and planet-worth planners): ship strengths, travel turn tables, planet worths, stage weights, refit lists.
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

## 6c. Still open (#127 stays open)

- The empire building planner (queue forcing of ids 0x1A, 0x1B, 0x28, 8, 0x29, 0x1C, 0x18, 0x17 in a fixed preference order, colony ship / freighter / spy /
  transport items drawn with a six-way weight draw, refits of ships at the star, war-level and treasury scaling): it creates ships (designs, ship creation,
  refit costs) and waits for #131. The needs it reads are ported (6b).
- The ship strength, travel turn, planet worth and stage weight tables of the data pass, the surrender decision, the ship upgrade cheat and the design
  refresh of queued ships (section 1 steps 3 and 5).
- The address alignment of the colony table (section 7) is still a hypothesis.
- The generator draws of the planner cannot be placed between the saves of a turn pair (AI fleet moves and other steps draw too); the turn pairs check
  instead whether the picked item has a weight (section 8).

## 7. The library sort (verified (oracle))

The original's `qsort` orders equal items in an address-dependent way: below 16 items a shell sort with gaps 3 and 1 (the first pass
runs only over the chain of the first item); otherwise a three-way quicksort with the median of three (of three medians above 42
items) as pivot; an array of 4-byte records starting on a 4-byte boundary keeps the pivot as a copy, any other array (13-byte entries,
or pop lists at an odd address) swaps the pivot to the front. Because the colony table's address modulo 4 in the running game is not
known, the model assumes 0 (`COLONY_TABLE_ALIGN`; *hypothesis*: the turn pairs below reproduce the AI colonies with it, a pair
with ties between pops of different flags would show a difference).

## 8. Checks

`check_ai_colonies.py --only qsort|compare|queues|buy|jobs`, `check_ai_buildings.py --only can|score|choose|choose-real`, `check_ai_data.py` and `check_ai_needs.py` (`-n`, `--control`): library sort (record sizes 4 and 13, every address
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
| `src/ai_data.cpp` | `Ai::data_pass(num_stars)`: all tables of 6a (`AiData`), clears the arrival masks and surrender marks |
| `src/ai_needs.cpp` | `mean_ship_strength`, `compute_needs`, `compute_empire_needs`, `war_level` (6b); the ship strengths are an input (u16 per ship and empire), the needs table keeps the original's addresses (`AiNeeds`) |
| `src/ai_colonies.cpp` | `collect`, `new_tech_queues` (3), `freighter_cheat` (4), `buy_outright` (5), the job steps and the library sort of the pop lists (2, 7), `run_planners` (data pass, then every AI empire highest first) |

The library sort is `watcom_sort.hpp` (the same algorithm as the galaxy generator's); a pop list at an address that is a
multiple of 4 keeps the pivot as a copy, any other list and the 13-byte entries swap it to the front (`COLONY_TABLE_ALIGN`
0, as in the model). The numeric tables are rules; the weight formulas of 6 and the structure of the planner stay in the
code, like the research quirks. Differences to the model, none of them reachable with valid data: a ship with a negative
owner is skipped by the data pass and the needs pass (the model would index before its table), and every loop that the
original leaves open (the blockaded job loop of section 2, the farmer and buying loops) ends after a million rounds.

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

