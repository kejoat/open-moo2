# Colony and empire economy of 1.31 (issue #68)

The original recomputes the whole economy in one **colony pass** (own name; code 0xe2b31): at the end of every turn,
after a save is loaded and after changes on the screens. The pass writes the derived fields of every colony and
player record; nothing of it is random. This page gives every formula in own words with its constants, in the
original's integer arithmetic. `tdiv` is C division (truncates toward zero, the original's `idiv` and `cdq; sub; sar`
sequences); all intermediate values are 32-bit unless a 16-bit (`s16`) or byte step is named.

Model: [`original/tools/economy.py`](../../original/tools/economy.py) (own code, one function per step, same order).
Checks: [`original/tools/oracle/check_economy.py`](../../original/tools/oracle/check_economy.py) (the original's
routines in the [routine oracle](routine-oracle.md)) and `economy.py SAVE...` (model against saves).

## Status

| Part | Status (2026-12-14, 1.31 EN) |
|---|---|
| Per-colony step (food, industry, research, BC, pop upkeep, pollution, morale, replicators, tax, building upkeep) | **verified**: the original's step and the model are byte-identical on 15,003 cases (3 saves + random variations of every input the step reads) |
| Food shipping, starvation, growth per race, specialty | **verified**: 9,003 cases, original routines vs model |
| Empire sums and BC upkeep (whole pass) | **verified** except officer upkeep: 6,003 + 2,002 cases of the original's whole pass vs model; the officer upkeep of each employed leader is taken from the original (leader rules, not modelled here) |
| Saves | **verified**: the model reproduces every byte of the colony and player tables of **102 of 103** local saves (officer upkeep from the save's own +0xC2); the one other save holds stale values written before a recalculation (the original's own pass on it gives the model's result) |
| Turn income | **verified** on 21 before/after pairs (human empire): research added in a turn = the research total of the pass on the *after* state (21/21); treasury change = the net BC of that pass (20/21; the exception founded a colony at the end of the turn) |
| Applying growth and production in a turn (new pops, deaths, completed items) | **static, hypothesis**: uses the RNG (which pop dies or assimilates, player order); not modelled yet (next step) |

Negative control: a model with one constant changed (tribute divisor 21 instead of 20, or one AI tax bonus) fails
196 / 31 of 201 cases, so the comparison does see differences.

## Where the pass sits in a turn

1. The colony pass runs per colony (highest slot first, skipping free slots and colonies with +0x06 set): the
   **colony step** below. 2. Per empire (0..n-1): **food shipping**. 3. Per colony (highest first): **growth** and
   **specialty**. 4. Per empire: **empire sums** with **upkeep**. 5. Counters: player +0x5E8 = number of researched
   fields (player bytes +0xC4..+0x116 equal to 3), +0x60C = colonies with more than 4 pops, +0x5EA = sum of
   `1 << hull` over the empire's ships with mode < 5 and +0x11 = 0.

The turn applies growth and production, runs the pass again and then adds that pass's net BC (+0xB2) to the treasury
and its research (+0xAC) to the research store (verified with the pairs above). This is the 1.31 order;
**1.40b23 adds the income of the start of the turn** (the moved step of [`fixes-140b23.md`](fixes-140b23.md) item 12).

## Inputs and their encoding

- **Pop entries** (colony +0x0C + 4k, k < population at +0x0A; the field has room for 42): bits 0-3 race (0-7 = empire index, 8 and 9 =
  two special pop kinds), bit 7 + bit 8 = job (0 farmer, 1 worker, 2 scientist), bit 9 = working (only working pops
  produce), bit 10 = **flagged** (own name; a pop of another race that is not yet integrated: -25 % output, its own
  upkeep group, slower growth).
- **Buildings**: colony byte +0x136 + id (ids 0..48 of the building table), non-zero = present. Ids below are table
  ids; names are not given here (game texts).
- **Technologies**: player byte +0x117 + id == 3 = known (ids below). Research fields: player +0xC3 + id.
- **Race picks** (player bytes): +0x8A0 growth (s8, percent), +0x8A1 food, +0x8A2 industry, +0x8A3 research (s8
  per pop, food in half units), +0x8A4 tax level (s8), flags +0x8A9 low gravity, +0x8AA high gravity, +0x8AB aquatic,
  +0x8AC subterranean, +0x8B0 half food and half industry upkeep, +0x8B1 no food upkeep, +0x8B6 tolerant (counts as
  pollution-free, +25 % climate), +0x8B7 trade (trade goods and sold food 1:1), +0x8BD (leaders reach level 5;
  +2 command points per colony).
- Player +0x89F **government** 0..7 (class = government / 2), +0x31 tax rate in percent, +0x28 = 100 for a human
  empire (anything else = AI), +0x29 s16 capital planet (-1 none), +0x36 freighter capacity, +0x40 (s16, x5 taken
  from the capacity).
- Difficulty: settings byte at file offset 0x102 (the load routine copies it to the live settings).
- **Colony leader**: star byte +0x42 + owner (leader id, -1 none); ignored when leader +0x37 is set. Leader skill
  bits +0x27, +0x2A, +0x2B; level from experience (+0x24): < 60 → 0, < 150 → 1, < 300 → 2, < 500 → 3, else 4; 5 when
  experience ≥ 1000 and the employing empire (+0x3A) has pick +0x8BD (leader 66 never).
- **Events** (36 records of 9 bytes at file 0x31FDA: +1 state, +3 u16 target; active = state 2, 4 or 6): record 25 =
  production blackout at a star, 16 = plague at a colony, 17 = growth boom at a colony, 24 = research stop at a star.
- Blockade: star byte +0x2A bit `owner`.

## Colony step (per colony, in this order)

0. Clear +0xEF..+0xF2.
1. **Food per farmer x2** (+0xDD): planet base food (+0x0B) x 2; if that is 0 and tech 0x1D known: 2; if non-zero:
   +4 with building 46, +2 with building 4.
2. **Environment**: +0xE2 effective planet type = planet type, but radiated (1) counts as barren (2) with building 23,
   24 or 28; +0xE0 = 0xFF when food per farmer ≠ 0, else 0.
3. **Industry per worker** (+0xDE): mineral output (1, 2, 3, 5, 8 by mineral class) plus 1 (building 4), 1 (7),
   2 (36), 3 (12), 1 (tech 0x6C). **Research per scientist** (+0xDF): 3, or 4 with building 4, plus 2 (30), 3 (19),
   1 (35), 2 on a planet with special 10, 5 with special 11.
4. **Morale** (+0x07, s8, in 5 % steps): base by government -4, -4, -4, 0, 0, 0, 0, 0. For government class ≠ 3 add:
   leader (skill +0x2B bit 7: tdiv(level x 3 + 4, 2); else bit 6: level + 1), +4 building 20, +4 tech 0xC3, +6
   building 31, -4 when the colony has pops of two different empire races (none with building 1 or fewer than 2 pops),
   +2 for class ≤ 1 with tech 0x93, buildings 22 or 2: +4 for governments 0..3, and **no capital** (capital planet -1
   or its colony lacks building 9): -10 / -7 / -4 by class 0 / 1 / 2. All additions are byte arithmetic.
5. **Industry upkeep** (+0xF0) and later **food upkeep** (+0xEF) of the pops, in half units per pop, grouped (bytes:
   owner race, other races, flagged others, special kind) and per race (+0x10C + race, +0x104 + race):
   industry 1 for races with +0x8B0, 2 for each pop of kind 8; food 2 per pop, 1 with +0x8B0, 0 with +0x8B1, 2 per pop
   of kind 9. Result = tdiv(sum of the four groups + 1, 2). A blackout colony gets 0.
6. **Industry** (+0xE9), **pollution** (+0x08, u16), +0xFB: see "Job output" for the workers' part `jobs`.
   - total = jobs + 5 (building 7) + 10 (36) + 15 (12) + `deep` (building 34: 5, 8, 10, 15, 20 by mineral class) +
     population (building 33; also +0xFB = population). AI colonies: +0xFB += tdiv(difficulty x population + 4, 8).
   - Pollution (none with building 13): p = jobs + deep; building 32: p = tdiv(p + 1, 2); building 5:
     p = tdiv(p + 3, 4); leader skill +0x2A bit 1: p -= tdiv((level + 1) x 15 x p, 100), else bit 0: x 10;
     tolerance = 2, 4, 6, 8, 10 by planet size, doubled with tech 0x71; p = tdiv(p - tolerance + 1, 2); if p > 0 and
     some pops are tolerant (race with +0x8B6, or kind 8): p = tdiv(tdiv(pop, 2) + p x (pop - tolerant), pop).
     If p > 0 it is subtracted from total, else p = 0. Population 0 or blackout: industry 0.
7. **Food** (+0xE7): jobs (farmers; 0 when food per farmer is 0) + 2 (building 21) + 4 (building 43).
8. **Replicators** (building 16; +0x114 = food bought): surplus industry feeds the food groups in four steps (owner
   race; + other races; + flagged; + kind 9), each step limited by the industry left above the industry upkeep of the
   groups fed so far, in even amounts; 2 industry per food (industry -= moved, food += moved / 2). The step's own
   bookkeeping lowers its doubled industry by only moved / 2 per step (a quirk the model keeps). 16-bit arithmetic.
9. +0xF5 = min(industry upkeep, industry) (industry actually consumed).
10. **Research** (+0xEB): jobs (scientists) + 5 (building 35) + 10 (30) + 15 (19) + 30 (6).
11. **Tax from industry** (+0x127, u16): x = industry - industry upkeep; if x > 0: tax = tdiv(tax rate x x, 100),
    industry -= tax; else 0.
12. **BC** (+0xED): `tax` = tdiv(n x rate + 2, 4) with n = pops of empire races (kinds 8 and 9 pay nothing) and
    rate = tax level x 2 + 4 (+ 0, 0, 1, 2, 3 by difficulty for AI empires); morale term (class ≠ 3, n > 0):
    m = morale x tax, rounded half away from zero by 20 (tdiv(m + 10, 20), negative: -tdiv(10 - m, 20)); planet
    special 4: +5, special 5: +10 (= `s`); **trade goods** when the first queue slot (+0x115) is 0xFFFE, 0xFFFF
    (empty) or 0xFFDB: surplus = industry - industry upkeep, tdiv(surplus + 1, 2) (1:1 with pick +0x8B7); with
    b = tax + s: + tdiv(b, 2) (tech 0x4B), + b (building 29), + tdiv(b, 2) (building 39), government 4: + tdiv(b, 2),
    5: + tdiv(3b, 4); leader skill +0x2A bit 5: tdiv(b x (level + 1) x 3 + 10, 20), else bit 4:
    tdiv((level + 1) x b + 5, 10); plus the tax from industry. Population 0 or blackout: 0.
13. **Building upkeep** (+0xF2, byte): (sum of the upkeep column of the present buildings x 100 + replicated food x 100)
    x (100 + surcharge by effective planet type: 50 toxic, 25 radiated, 25 desert, else 0) + 5000, tdiv by 10000.
    +0xF9 (s16) = building upkeep - BC.

### Job output (farmers, workers, scientists)

Per pop of the job (bit 9 set), from the last pop to the first, in 1/20 units:

- `base` = the colony's per-farmer (x2) / per-worker / per-scientist value + the race bonus: pick +0x8A1/+0x8A2/
  +0x8A3 of the pop's race; kind 8: +6 food x2, +3 industry, +3 research; kind 9: +4 food x2; research +1 for the
  owner race with tech 0x54; aquatic races (food): tundra and swamp count as terran, ocean and terran as gaia
  (difference of the food table x 2). At least 1 (food: only when the colony's food per farmer is not 0). Food is
  not raised when the colony's value is below 1.
- sum = base x 20 - gravity x base x 5 + base x leader - base x 5 (flagged pop) + base x morale (not in government
  class 3; not for kind 8 on food or research) + government (food and industry: class 6 +10 x base, 7 +20 x base;
  research: 0 -10, 1 -5, 4 +10, 5 +15 x base) - 10 x base (food and industry, blockaded) + the AI bonus -10, 0, 10,
  20, 40 by difficulty (AI empires, **per pop**, not scaled by base).
- gravity = 4 - factor; factor 4 normally; low gravity planet: 3 unless the race has the low gravity pick; normal
  planet: 3 for low gravity races; high gravity planet: 2 unless the race has the high gravity pick; always 4 with
  building 25 and for kinds 8/9.
- leader = (level + 1) x 3 or x 2 for skill bits (food +0x2A bit 3 / 2, industry +0x2B bit 1 / 0, research +0x2B bit
  5 / 4).
- Only positive sums count. Result: food tdiv(total + 20, 40) (half units to food), others tdiv(total + 10, 20).

Rounding effect for players: a colony's output is rounded once (half up), not per pop.

## Food shipping (per empire)

capacity = freighters (+0x36) - 5 x (+0x40). For every colony of the empire (no blackout): d = food - food upkeep;
d < 0: +0xF3 = 0, and unless blockaded it is a needy colony (need += -d); d ≥ 0: +0xF3 = -d and unless blockaded
surplus += d. Player +0xB0 = surplus - need. If surplus ≥ need and capacity ≥ need: every needy colony gets exactly
its deficit (+0xF3 = upkeep - food), +0x3E = need, +0x38 = capacity - need. Otherwise four rounds, each walking the
needy colonies in a circle, one food per visit while capacity and surplus last, until a whole circle gives nothing:
a colony takes food while 2 x (food + received) is below its owner-race upkeep group, then below owner + other races,
then + flagged, then while food + received is below the whole upkeep. +0x3E = food shipped; +0x38 = capacity left,
or when the capacity ran out: shipped - min(need, surplus) (the shortfall, negative).

## Growth (per colony, thousands of a pop per turn)

- Population 0: growth (+0xC8..+0xDB) and accumulators (+0xB4..+0xC7) cleared. Blackout: growth cleared only.
- **Starvation**: food (food + received) x 2 feeds the groups owner race, other races, flagged, kind 9 in this order;
  industry x 2 covers the industry groups owner, kind 8 (two units at a time), others, flagged. Owner race entry
  (+0xC8 + 2 x owner) = -25 x (unfed owner food + unfed owner industry units); kind 8 entry (+0xD8) = -500 x unfed
  kind-8 units; other races share -25 x (unfed other + flagged, food and industry) in proportion to their upkeep
  units (tdiv by the four groups' original sizes); kind 9 entry (+0xDA) = -25 x unfed units.
- **Growth** of each empire race present (from the highest index), when its max population on the planet is above
  the colony's population: percent = 100 + growth pick of that race, +50 (tech 0xC1) or else +25 (tech 0x6B) of the
  owner, leader skill +0x2B bit 3: + (level + 1) x 15, else bit 2: x 10; +100 boom event, -200 plague event; first
  queue slot housing (0xFFFD): + tdiv((industry - industry upkeep) x 40, pop); for another race with flagged pops:
  percent x (pops - flagged) / pops (only when positive and +0x12F is 0), otherwise AI owners add the difficulty.
  growth = tdiv(pops x 100, pop) (building 10) + tdiv(root x percent, 100) with
  root = floor(sqrt(tdiv((max - pop) x pops of the race x 2000, max))) (the original's binary-search square root,
  capped at 0xFFFF).
- **Max population** of a race: tdiv(min(100, climate percent + 25 for tolerant races) x size base + 50, 100) with size
  base 5, 10, 15, 20, 25 and climate percent 25 (toxic .. ocean), 40, 60, 80, 100 (swamp, arid, terran, gaia); aquatic
  races see tundra/swamp as terran and ocean/terran as gaia; subterranean + (size + 1) x 2; +5 with tech 0x03 of the
  owner, +2 with building 15.
- **Specialty** (+0x0B): index (0 food, 1 industry, 2 research) of the largest of the three if it is more than half of
  their sum, else 0xFF.

## Empire sums and upkeep (per empire, after all colonies)

- +0xA6 population, +0xA8 food, +0xAA industry (all colonies with +0x06 clear), +0xAC research = colony research
  (not for colonies under event 16 states 2/6 or at a star of event 24 states 2/6) + `1 << hull` for each ship with
  special bit 0x1C and mode < 4, plus leaders (skill +0x27 bit 5: tdiv((level + 1) x 75, 10), else bit 4:
  (level + 1) x 5), plus positive research treaty values (+0x5C6 + 2r when +0x637 + r is set), capped at 0x7FFF.
- +0xAE gross BC = colony BC + leaders (+0x27 bit 1: +15, else bit 0: +10) + trade treaties (+0x5A4 + 2r when
  +0x62F + r) + negative research treaty values + tribute received (+0xE78, u32) + sold food: +0xB0 = food minus food
  upkeep of unblockaded colonies; if positive, half of it (all of it with pick +0x8B7); capped at 0x7FFF. Leaders count
  when employed (+0x3A), state +0x39 is 0 or 1 and they are not on a mission at a blackout star.
- **Tribute** from empire f to t: tdiv((f's gross BC - f's tribute income) x f's setting toward t (+0x63F + 2t), 20),
  at least 0. Empires are summed in index order, so an empire sees the new gross BC of lower indices and the previous
  turn's of higher ones.
- **Upkeep** parts (s16): +0xB8 buildings (sum of the colonies' +0xF2), +0xBA freighters = tdiv(+0x36 - positive
  +0x38, 2), +0xBC ships over the command points: (used - points) x 10 (human) or x (12 - difficulty) (AI), +0xBE spies
  (low 6 bits of +0xE57 + r over all empires), +0xC0 tribute paid, +0xC2 officers (leader rules; **not modelled**);
  +0xB4 (u32) = their sum; **+0xB2 net BC** = gross - upkeep.
- **Command points** (+0x3A) = 5 + colonies with building 40 + 2 per colony with building 8 + 3 per colony with
  building 41 (one per colony, in this precedence) + 3 / 2 / 1 per such colony with tech 0x5B / 0xB0 / 0xB4 + 2 per
  colony with pick +0x8BD + the best leader bonus (+0x27 bit 3: (level + 1) x 3, else bit 2: level x 2 + 2);
  government 3: + half. Used (+0x3C) = sum of hull + 1 over ships with mode ≤ 2 and +0x80 = 0.

## Quirks found

- The display path of food production (colony screen text) adds the replicated food (+0x114) to +0xE7 again; the
  turn pass does not. Likewise the research breakdown counts the special 10/11 bonus twice in its text. Only the text
  path is affected (static).
- Three per-race caches (food, industry, research base values) are keyed by colony and empire only; a recalculation of
  the same colony right after a change, without another colony in between, would reuse stale per-pop values (static;
  the whole pass never does this).
- The load routine moves a non-zero u16 at player +0x2E into the u32 research store +0x1EB and sets player bytes
  +0x897.. to 0xFF (both modelled in `Game.from_save`).
- A save can hold derived values older than its inputs (one of 103 local saves: written right after a diplomatic
  action); any consumer must recompute instead of trusting the stored sums.

## Version differences

- **1.40b23**: the colony module is byte-identical to 1.31 except one switch hook in the growth code (0xe1b98,
  `/nohousing`, only with that switch; `exediff.py`), and the building table values are equal. The difference is the
  turn order: 1.40b23 adds the income computed at the start of the turn ([`fixes-140b23.md`](fixes-140b23.md) item 12).
- 1.31 DE and FR: the same routines are in their debug symbols (addresses shifted); not compared byte by byte; the
  other language builds were not checked.
- The community 1.50 line changes economy rules; not checked here.

## Labels

Own names for the routines are in [`labels.csv`](labels.csv) (`econ_*`).
