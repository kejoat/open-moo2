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
| 7 | job assignment (section 2), with the building choices between its steps | jobs verified (oracle); building choices not modelled (section 6) |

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
5. **Building choices** (not modelled, section 6).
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

## 6. Not modelled (open)

- **Colony building choice**: weights of every buildable building from a jump table over the 47 building ids (`ai_building_score`,
  needs the per-colony records of the AI data pass), scaled by difficulty (a weight whose value times (6 - difficulty) is below the best is dropped), plus housing and trade goods options, one weighted draw; applied to colonies with an empty, housing, trade or 0xFFDA item.
- **Empire building planner** and the **needs** it uses (ship strength, colony ship, freighter, transport and spy needs), the **AI
  data pass** (planet worth, ranges, refit desirability) and the **ship upgrade cheat**.
- The generator draws of the planner cannot be placed between the saves of a turn pair (AI fleet moves and other steps draw too).

## 7. The library sort (verified (oracle))

The original's `qsort` orders equal items in an address-dependent way: below 16 items a shell sort with gaps 3 and 1 (the first pass
runs only over the chain of the first item); otherwise a three-way quicksort with the median of three (of three medians above 42
items) as pivot; an array of 4-byte records starting on a 4-byte boundary keeps the pivot as a copy, any other array (13-byte entries,
or pop lists at an odd address) swaps the pivot to the front. Because the colony table's address modulo 4 in the running game is not
known, the model assumes 0 (`COLONY_TABLE_ALIGN`; *hypothesis*: the turn pairs below reproduce the AI colonies with it, a pair
with ties between pops of different flags would show a difference).

## 8. Checks

`check_ai_colonies.py --only qsort|compare|queues|buy|jobs` (`-n`, `--control`): library sort (record sizes 4 and 13, every address
modulo 4, 10,000 cases), the five pop comparators, new-tech queues + freighter top-up, buying (random treasuries, progress, flags) and the whole job
assignment of one empire (building choices stubbed in both), each on random variations of real saves (4 saves x 400 variations: 0
mismatches in every stage, 2026-12-15); the negative controls (a changed buy rate, a different pivot rule) fail. Segment register pushes of the library
routines and the memory-move routine are replaced in the emulator only (the flat model mishandles them).

**Turn pairs** (`economy_turn.py`, the planner now runs before the colony step, freighter top-up forced from the saves): the AI
colonies of the earlier unexplained cases are reproduced (jobs, progress, bought items). One AI colony remains: the building
it bought and completed changes its industry in the recalculation (the building's own effects are not modelled, see
[`economy.md`](economy.md)).
