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
| 7 | job assignment (section 2), with the building choices between its steps | jobs verified (oracle); the colony building choice verified (section 6), the empire building planner not modelled |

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
AI data pass (not modelled; the model takes them as input, default none).

## 6. Colony building choice (verified (oracle)) and what is still open

Model: [`original/tools/ai_buildings.py`](../../original/tools/ai_buildings.py), check:
[`original/tools/oracle/check_ai_buildings.py`](../../original/tools/oracle/check_ai_buildings.py) (`--only score|choose`).

**Who runs it.** A colony that is not blockaded, has pops and whose first queue item is "nothing yet" (0xFFDA), housing, trade
goods or empty gets a choice (`ai_assign_colony_building`); the empire planner (below) first sets such items.

**Weights.** Every id 1..48 the colony can build (`econ_can_build`) starts with weight 1, then `ai_building_score` replaces it
(ids 1, 11, 14, 18 and everything above 47 weigh 0; the weight is clamped to 1..1000, 0 when not positive). The score reads: n = 0
below a treasury of 1500, else isqrt(bc net / 64) capped at 10; four per-(star, empire) counters of the AI data pass (s0..s3) and the
7-byte colony record (r1 = worth, r2 = flag, r3 + r4 = a count, r5 = priority); the personality byte as five 0/1 flags (1, 3, 4, 5); a
pressure flag Z (hypothesis: a wanted building's tech is known while the colony or its neighbours are weak; when Z holds and the
priority flag is 0 many weights are 0); the population, the colony's industry and food net, the planet's gravity class and kind.
The formulas are listed in the model (one branch per id; ids with equal formulas share it: 8 and 41; 23 and 24; 26, 27, 42, 47; 5, 13
and 32; 20 and 31; 29 and 39; 21 and 43; 37 and 46). Typical shapes: weighted sums of the four counters (x1..x16) plus 10 x priority,
plus 1 x the empire's "freighter shortfall" for the transport ids, plus n, plus personality bonuses (2 for flag 5 at kind-1 planets,
etc.), constants for a few (5, 10, 11, 16, 100 for the capital planet).

**Draw.** Best = largest weight (at least 1); trade goods (index 50) gets 1; every weight with (6 - difficulty) x weight < best is
set to 0 (difficulty 4 is used for the human player's colonies); housing (index 49) gets isqrt(3 x (worth - pops)) when
3 x pops <= worth; one weighted draw over the 51 entries (sum of u16, rnd(sum), an entry equal to the rest is taken). A building index
deletes that item from every queue slot and becomes the queue head; 49 gives 0xFFFD (housing), 50 gives 0xFFFE (trade goods).
Verified with the can-build test and the deletion as stand-ins on both sides: whole colony table, call list and generator state equal
in 404 random cases (4 saves x 100 variations + the base) for the draw and 404 x 6 colonies x 50 ids for the weights; negative
controls (changed weight of one id, a flipped queue head) fail.

**Open (#127 stays open):**
- The AI data pass (`ai_compute_data`, about 1000 lines of the decompiler plus planet worth and move helpers): fills the per-colony 7-byte
  records, the per-star-and-empire counters, the per-empire 0x3A-byte info and the planet worth tables. Not modelled, so the weights can
  only be checked with random tables and a turn pair cannot use the choice yet.
- `econ_can_build` (the can-build test, 400 instructions with its own jump tables): stand-in in the check, not ported.
- The empire building planner (`ai_empire_building_planner`) and its needs (`ai_compute_needs`, `ai_empire_needs`,
  `ai_mean_ship_strength`, colony ship and freighter need): read in the disassembly (queue forcing of ids 0x1A, 0x1B, 0x28, 8, 0x29, 0x1C,
  0x18, 0x17 in a fixed preference order, colony ship / freighter / spy / transport items drawn with a six-way weight draw, refits of ships
  at the star, the war-level and treasury scaling) but not ported: it creates ships (designs, the ship creation routine, refit costs), which needs the ship
  design routines first.
- The ship upgrade cheat and the design refresh of queued ships (section 1 steps 3 and 5).
- The address alignment of the colony table (section 7) is still a hypothesis.
- The generator draws of the planner cannot be placed between the saves of a turn pair (AI fleet moves and other steps draw too).

## 7. The library sort (verified (oracle))

The original's `qsort` orders equal items in an address-dependent way: below 16 items a shell sort with gaps 3 and 1 (the first pass
runs only over the chain of the first item); otherwise a three-way quicksort with the median of three (of three medians above 42
items) as pivot; an array of 4-byte records starting on a 4-byte boundary keeps the pivot as a copy, any other array (13-byte entries,
or pop lists at an odd address) swaps the pivot to the front. Because the colony table's address modulo 4 in the running game is not
known, the model assumes 0 (`COLONY_TABLE_ALIGN`; *hypothesis*: the turn pairs below reproduce the AI colonies with it, a pair
with ties between pops of different flags would show a difference).

## 8. Checks

`check_ai_colonies.py --only qsort|compare|queues|buy|jobs` and `check_ai_buildings.py --only score|choose` (`-n`, `--control`): library sort (record sizes 4 and 13, every address
modulo 4, 10,000 cases), the five pop comparators, new-tech queues + freighter top-up, buying (random treasuries, progress, flags) and the whole job
assignment of one empire (building choices stubbed in both), each on random variations of real saves (4 saves x 400 variations: 0
mismatches in every stage, 2026-12-15); the negative controls (a changed buy rate, a different pivot rule) fail. Segment register pushes of the library
routines and the memory-move routine are replaced in the emulator only (the flat model mishandles them).

**Turn pairs** (`economy_turn.py`, the planner now runs before the colony step, freighter top-up forced from the saves): the AI
colonies of the earlier unexplained cases are reproduced (jobs, progress, bought items). One AI colony remains: the building
it bought and completed changes its industry in the recalculation (the building's own effects are not modelled, see
[`economy.md`](economy.md)).
