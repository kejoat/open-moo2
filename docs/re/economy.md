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
| Empire sums and BC upkeep (whole pass) | **verified**: 6,003 + 2,002 cases of the original's whole pass vs model, and (2026-12-15, #78) the whole pass again with the model's own officer upkeep, 903 + 8,000+ cases with random leader hire values, skills, experience and employers: no input is taken from the original any more |
| Officer hire cost and upkeep (section "Officer upkeep") | **verified**: the original's hire cost, upkeep and famous-hero bonus routines vs the model for every (player, leader) pair of 903 random leader tables (5 empires x 67 leaders each, cost and upkeep per pair plus the bonus per empire) with 0 mismatches; changing one constant of the model fails 98 of 101 cases (2026-12-15, #78) |
| Saves | **verified**: the model reproduces every byte of the colony and player tables of **108 of 116** distinct local saves, officer upkeep now computed (it needed the save's own +0xC2 before); the 8 others hold stale or hand-edited values or are of an older version (one 1.1 save); the one already known case is written right after a diplomatic action |
| Turn income | **verified** on 21 before/after pairs (human empire): research added in a turn = the research total of the pass on the *after* state (21/21); treasury change = the net BC of that pass (20/21; the exception founded a colony at the end of the turn) |
| Applying the turn: pop growth, deaths, integration, ground forces, empty colonies | **verified** (2026-12-15, #78): the original's per-colony routine vs the model with a fixed generator state: the whole colony and player tables and the generator state compared after every case (stage `apply`, 903 + 1,000+ cases on 3 saves with random variations; negative control fails 16 of 101) |
| Applying the turn: production | **verified** for the item kinds listed in "Production", including the treasury and the generator-free completion rules (stage `production`, 2,500+ cases on 3 saves; negative control fails 34 of 151); ships, queue editing and the effects of a completed building are **not modelled** (listed as effects) |
| Turn pairs | **verified** on 32 before/after pairs of the harness and of the experiment saves (264 colonies): 248 colonies reproduced exactly (pop list, accumulators, integration, ground forces, queue and progress), 10 skipped (automatic builder, ship items), 6 AI colonies unexplained (see "Turn pairs"); no colony of a human empire differs |

Negative control: a model with one constant changed (tribute divisor 21 instead of 20, or one AI tax bonus) fails
196 / 31 of 201 cases, so the comparison does see differences.

## C++ port (issue #96)

The whole page is implemented in `src/sim` (pure integer, no I/O) on the original's own record layout as bytes
(`sim/record_table.hpp`: typed little-endian accessors, a read or write outside a table is counted in `faults()` and
never undefined behaviour), so every field can be compared with the model byte for byte:

| File | Content |
|---|---|
| `sim/economy.hpp`, `src/economy.cpp` | `EconomyState`, `Economy`, lookups, the colony step (food, industry, research, BC, upkeep, pollution, morale) |
| `src/economy_growth.cpp` | food shipping, growth per race, maximum population, specialty |
| `src/economy_empire.cpp` | empire sums, upkeep, officer cost and upkeep, the whole pass (`all_colony_calculations`) |
| `src/economy_turn.cpp` | the turn step: pop growth, integration, ground forces, empty colonies (`apply_colony_changes`) |
| `src/economy_production.cpp` | the production step: cost, progress, completion of the first queue item |
| `sim/economy_rules.hpp` | the numeric rule values, read from `data/rules/classic-1.31/economy.rules` ([`../tools/rule-tables.md`](../tools/rule-tables.md)) |
| `save/economy_state.hpp` | `to_economy_state(SaveFile)`: the tables, counts, difficulty and generator state of a save; `apply_load_fixups(SaveFile&)`: the load fix-ups, once when an original save is opened; `apply_economy_state(SaveFile&, state)` writes a computed state back (#118) |

Not modelled (listed in `EconomyState::effects` / `notes`, as in the model): queue editing by the player, messages. Ship completion,
the effects of a completed building, repeated buildings and the automatic builder run in the turn (`Economy::set_queue_routines`).

**Tests.** `tests/sim/economy_colony_test.cpp` runs generated cases (`economy_cases.inc`, written by
`original/tools/economy_unit_cases.py` from the model: one hand-made case and 14 random ones with invented values, no game
data; stages colony step, shipping + growth, whole pass, turn step without and with production, and the turn) and
hand-checked cases for shipping, specialty, officer upkeep, ground forces, starvation and production. Data-gated
(`tests/sim/economy_save_parity_test.cpp`): `original/tools/economy_save_cases.py --save-dir DIR --out FILE` writes, for
every 1.31 save in DIR, the model's changed bytes of the colony and player tables after the whole pass and after one turn
(generator state of the save), the generator state and the effects; the test runs with `OPENMOO2_ECONOMY_CASES=FILE` and
`MOO2_SAVE_DIR=DIR` and compares every byte. Result 2026-12-15: 136 distinct local saves, 0 differences. The case file
holds values derived from the player's saves: keep it under `local/`.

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

- **Pop entries** (colony +0x0C + 4k, k < population at +0x0A; the field has room for 42, and in the remake nobody gets in beyond them, in no mode: #1183, [`original-bugs.md`](original-bugs.md) R135): bits 0-3 race (0-7 = empire index, 8 and 9 =
  two special pop kinds), bit 7 + bit 8 = job (0 farmer, 1 worker, 2 scientist), bit 9 = working (only working pops
  produce), bit 10 = **flagged** (own name; a pop of another race that is not yet integrated: -25 % output, its own
  upkeep group, slower growth).
- **Buildings**: colony byte +0x136 + id (ids 0..48 of the building table), non-zero = present. Ids below are table
  ids; names are not given here (game texts).
- **Technologies**: player byte +0x117 + id == 3 = known (ids below). Research fields: player +0xC3 + id.
- **Race picks** (player bytes): +0x8A0 growth (s8, percent), +0x8A1 food, +0x8A2 industry, +0x8A3 research (s8
  per pop, food in half units), +0x8A4 tax level (s8), flags +0x8A9 light gravity, +0x8AA heavy gravity, +0x8AB water-dweller,
  +0x8AC underground, +0x8B0 half food and half industry upkeep, +0x8B1 no food upkeep, +0x8B6 pollution-proof (counts as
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
     some pops are pollution-proof (race with +0x8B6, or kind 8): p = tdiv(tdiv(pop, 2) + p x (pop - pollution-proof), pop).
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
  owner race with tech 0x54; water-dweller races (food): tundra and swamp count as terran, ocean and terran as gaia
  (difference of the food table x 2). At least 1 (food: only when the colony's food per farmer is not 0). Food is
  not raised when the colony's value is below 1.
- sum = base x 20 - gravity x base x 5 + base x leader - base x 5 (flagged pop) + base x morale (not in government
  class 3; not for kind 8 on food or research) + government (food and industry: class 6 +10 x base, 7 +20 x base;
  research: 0 -10, 1 -5, 4 +10, 5 +15 x base) - 10 x base (food and industry, blockaded) + the AI bonus -10, 0, 10,
  20, 40 by difficulty (AI empires, **per pop**, not scaled by base).
- gravity = 4 - factor; factor 4 normally; light gravity planet: 3 unless the race has the light gravity pick; normal
  planet: 3 for light gravity races; heavy gravity planet: 2 unless the race has the heavy gravity pick; always 4 with
  building 25 and for kinds 8/9.
- leader = (level + 1) x 3 or x 2 for skill bits (food +0x2A bit 3 / 2, industry +0x2B bit 1 / 0, research +0x2B bit
  5 / 4).
- Only positive sums count. Result: food tdiv(total + 20, 40) (half units to food), others tdiv(total + 10, 20).

Rounding effect for players: a colony's output is rounded once (half up), not per pop.

### Job memory

*Seen by the player* (live 2026-12-24, #651): after a building is sold on the colony screen, food, production and research of the people stay at the
old value until another colony is calculated.

*Verified* (oracle, #192, 2026-12-18). `base` is not computed for every pop: per job the original remembers the values per race of the
**last colony it calculated** (colony pointer and empire at 0x17B568 / 0x17B56C food, 0x17B56D / 0x17B571 industry, 0x17B572 / 0x17B576
research; values 0x1A2358, 0x1A2362, 0x1A236C, 0x63 = not yet known) and forgets them only when another colony or empire comes. A colony that
is calculated twice in a row, with a change of its job values in between (a building sold by the deficit sale, minerals changed by an
event), therefore still produces with the **old** values, while its bytes +0xDD..+0xDF already show the new ones; the next full pass corrects
it. A colony without farming does not touch the food set. The C++ keeps this memory during a turn and between the orders of a game (`JobMemory`; `app::Session::remembered_jobs`, #718; a loaded
game begins with that of the lowest colony, as after the load's full pass); views calculate without it ([`original-bugs.md`](original-bugs.md) Q12, R114). The rule option `fix.economy.job_memory`
(`TurnSmallRules::fix_job_memory`) keeps it switched off everywhere: every calculation uses the current values (Classic "None" = the memory, as the original).

The worth pass of step 5 (0xD302E, for every empire and planet in its range) reads the same three routines and so the same memory, there with the
empire that asks as key. It ends with the lowest colony empire 0 has in range. The planner of a computer player (step 13) calculates other
colonies and the memory is gone; in a game of people only it lasts until AUTO BUILD calculates that colony in step 22, which then works with the values from before a
building finished in the same turn (*verified (oracle)*, #927, 2026-12-24: 9 of 15 recorded games without computer players, 0 of 15 with them). C++: `Economy::remembered_job_value` (#975), in Classic and in Remake games with the mark of the original's way (#1820, `JobMemory::in_rating`); a Remake game begun before rates without the memory, with or without the switch.

## Food shipping (per empire)

capacity = freighters (+0x36) - 5 x (+0x40). For every active colony of the empire (+0x06 clear, no blackout): d = food - food upkeep;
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
- **Max population** of a race: tdiv(min(100, climate percent + 25 for pollution-proof races) x size base + 50, 100) with size
  base 5, 10, 15, 20, 25 and climate percent 25 (toxic .. ocean), 40, 60, 80, 100 (swamp, arid, terran, gaia); water-dweller
  races see tundra/swamp as terran and ocean/terran as gaia; underground + (size + 1) x 2; +5 with tech 0x03 of the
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
  (low 6 bits of +0xE57 + r over all empires), +0xC0 tribute paid, +0xC2 officers (section "Officer upkeep");
  +0xB4 (u32) = their sum; **+0xB2 net BC** = gross - upkeep.
- **Command points** (+0x3A) = 5 + colonies with building 40 + 2 per colony with building 8 + 3 per colony with
  building 41 (one per colony, in this precedence) + 3 / 2 / 1 per such colony with tech 0x5B / 0xB0 / 0xB4 + 2 per
  colony with pick +0x8BD + the best leader bonus (+0x27 bit 3: (level + 1) x 3, else bit 2: level x 2 + 2);
  government 3: + half. Used (+0x3C) = sum of hull + 1 over ships with mode ≤ 2 and +0x80 = 0.

## Officer upkeep

Per employed leader (employer +0x3A = the empire, state +0x39 below 3, not on a mission at a blackout star) the empire pays
`officer_upkeep` BC per turn; the sum is player +0xC2.

- Level (0..5): from experience (+0x24) with the famous option off: < 60 → 0, < 150 → 1, < 300 → 2, < 500 → 3, else 4
  (the +0x8BD pick is not used here), at most 5.
- **Hire cost** = s16(hire value (+0x32, a number stored in the leader record) x (level + 1) x 10); doubled (s16) when the
  leader's skill word (u32 at +0x26) has the cost-double bit 0x100 or the no-upkeep bit 0x200; minus the **famous-hero
  bonus** of the empire; not below 0.
- **Famous-hero bonus** = the largest, over the empire's employed leaders (employer = the empire, state 0 or 1) that have
  skill bit 0x40 or (if not) 0x80, of (officer level + 1) x 60 (bit 0x40) or x 90 (bit 0x80); the level is the leader's
  own level with the employer's +0x8BD pick (level 5 at 1000 experience). 0 when none.
- **Upkeep** = tdiv(hire cost + 99, 100), at least 1; 0 for leader id 0x41, and for leaders with bit 0x100 or 0x200.

## Deficit sale (turn step 31, 0xEE0B0)

Turn step 31 runs, for every living empire (highest first), **before** the income is added: the deficit sale (0xEE0B0),
then treasury += net income, the empire sums again (0xE2710), the research check and the known-tech cost. Every empire
runs it, the human one too. *Verified (oracle)* 2026-12-24 (#920): 74 whole turns of empires with many ships and little money, every
difficulty and government; 1,141 ships scrapped (134 of the human) and 374 buildings sold (64 of the human), every table and draw equal in our program. Before: the
lockstep of the no-contact run (nine turns with a computer empire in deficit).

1. **Research fallback** (player +0x59D set, before the deficit test): every colony of the empire (owner only, any
   +0x06) loses the buildings 35, 19, 30 and 6 (in this order) for half their cost (+ the difficulty level for a
   computer empire, see below); a first queue item equal to one of these ids becomes 0xFFFE (trade goods), sold or not.
   After a sale the empire's colonies are recalculated (0xE2D72).
2. Nothing more happens when treasury (+0x32) + net income (+0xB2) is not negative (32-bit sum).
3. **Ship order:** each warship (kind 0, mode below 5) gets a value = sum over the chosen foes of its strength against
   that foe (0x5EF17, low 16 bits) divided by (number of foes x (hull class + 1)). Foes: the empires it is in contact
   with (+0x584 + k); none: the living human empires; none: every living empire. Other ships have value 0.
4. **Scrap pass** (0xEDDF7: paying, idle, kind): while in deficit, the ship of the empire with that kind (+0x11) and mode
   below 3 with the lowest value (low 16 bits signed, below 0x7FFF; on equal values the highest slot) is scrapped:
   with "paying" only ships whose scrap brings money (0xEDD73: mode 0 or 4 at the star +0x65, or mode 2 at the star at
   its x / y, where the empire's bit of the star's +0x38 colonised mask is set), with "idle" only ships whose byte +0x7F
   is 0, 3 or 7. The scrap brings tdiv(design cost +0x5E, 4) when it pays, else 0; the colonies' food shipping, growth,
   specialty and the sums are recalculated (0xE2D09); message kind 6 (star, BC, ship); mode 7; an officer goes back to
   idle without a post (0x944A3).
5. **Building sale** (0xEDB35 with a filter): while in deficit, over the empire's colonies (highest first) and building
   ids 48..0 the present building with the lowest worth is sold; on equal worth a draw `rnd(count of equal ones so far)
   == 1` takes the later one. Worth (0xED9EC) = cost, x 8 for 7 and 15, x 7 for 12, x 6 for 21, x 4 for 25, x 7 for 20
   and 31 unless government / 2 is 3, x 8 for 2 (22) when government / 2 is 0 or 1 and the colony lacks 22 (2). The
   sale brings half the cost, removes the building (0x145EA), recalculates the colony (0xE2A70); message kind 0.
   Removing it takes with it what hangs on the building: after 15, 23, 24 and 28 the colony's environment is worked out
   anew and the **people above the new limit leave**, in random order (0xEC97C, one draw per person); after 9 another
   colony becomes the capital. *Verified* 2026-12-23 (oracle: 12 turns of long games that were unequal before).
6. **A computer empire** gets the difficulty level (0..4) in BC on top of every scrap and every sale.
7. **Order:** when the command points used (+0x3C) exceed tdiv(4 x points (+0x3A), 3): scrap passes (paying, idle, kind)
   (1,1,4) (1,0,4) (1,1,2) (1,1,0) (0,1,4) (0,0,4) (0,1,2) (0,1,0). Then: sale of buildings with upkeep whose enabling
   technology is not of kind 1 or 3 (tech_flags +9) and not the capital (9); scrap (1,1,4) (1,0,4) (0,1,4) (0,0,4) (1,1,2)
   (1,1,0) (0,1,2) (0,1,0); sale of buildings with upkeep; scrap (1,0,2) (0,0,2) (1,1,1) (0,1,1) (1,0,1) (0,0,1); spies
   are dismissed (0xEDCBF: over the empires 0..n-1 that are alive, the empire's own pool included, the spy counts of
   +0xE57 + k are lowered by one for each BC that is missing; then 0xE2D09. They do not go to the pool at home, and no message
   tells it: *verified (oracle)* 2026-12-29, #2216; the Remake tells it in a box, `app::tell_left_spies`); scrap (1,0,0) (0,0,0); leaders with upkeep
   are dismissed (0xEDFE0: records 66..0 employed by the empire with officer upkeep above 0, one at a time, each back to
   the pool by 0x933F2, then 0xE2D72, message kind 0x16; dead and merely offered ones too, [`leaders.md`](leaders.md) 5); last a sale of every building but the capital.

The building removal routine (0x145EA) clears the presence byte; 3, 14 rebuild the star masks; 8, 40, 41 first release
queued ships of hull class 2 and above (0xB1E19) and rebuild the masks; 45 rebuilds them and recounts the other empires'
fleet travel times (0x10041C); 22 releases the queued transports (kind 2); 9 calls the capital routine (0xECB65, not
ported: a note); 23, 24, 28 on a planet whose byte +8 is below 2 drop item 0x2C from the queue, then like 15: environment
(0xE1CED), a pop limit check (0xEC97C, not ported: a note) and the colony recalculation. C++: `Ai::cover_deficit`
(`ai_deficit.cpp`), `Economy::remove_building`.

## Applying the turn (#78)

In the turn sequence the colony step (`apply_colony_changes`, one colony after the other, lowest slot first, skipping
free slots and colonies with +0x06 set) runs after the AI planning steps and the ship moves and before the second
colony pass; the generator is used only inside it (plus other steps that come before it). Order per colony; everything is
skipped for a colony under the production blackout event (event 25 at its star):

1. integration state +0x12F: 4 → 3; the age counter +0xDC (not 0xFF) += 1.
2. A colony with pops: **pop growth**, **integration**, **ground forces**, **production**. Without pops: **empty colony**.

### Pop growth

- **Unintegrated pop removal** (only when +0x12F = 0): pops of kind 9, or foreign flagged pops (race below 8, not the
  owner, flagged), scanned from the last pop to the first; reservoir pick (`k`-th candidate kept when rnd(k) = 1). None:
  +0x12F = 4. One: +0x12F = 4 and a message. The picked pop is removed (the last pop moves into its slot, the old last slot
  is left as it was). Zero pops left: stop.
- **Protected race**: if the owner has no pop, the empire (index below the player count) with the most pops, highest index
  winning ties; none: kind 8 when it has pops, else kind 9; else the owner. One pop of the protected race can never starve.
- **Starvation**: for each race 0..9 (below the player count, 8 and 9) with growth (+0xC8 + 2 r, s16) below 0: accumulator
  (+0xB4 + 2 r, s16) += growth; while below 0: if the race has more pops than the protected number, one pop of that race
  dies (random among its non-farmers, else among its farmers: reservoir picks over the pops in order, farmers and
  non-farmers counted separately) and the accumulator gains 1000; else the accumulator is set to 0.
- **Growth**: the race order is the owner first, the rest shuffled (shuffle of the first n - 1 entries: for i < n swap i
  with i + rnd(n - i) - 1, one draw per entry, also the last). For each race with growth above 0: accumulator += growth
  (s16); while at least 1000: if the pop count is below the colony's max pop of that race (s16): a new pop of that race
  appears (origin bits = owner, working, flagged off) and the accumulator loses 1000; else the accumulator is set to 999.
- **Job of a new pop**: a farmer when the colony makes food (+0xDD) and its food does not cover the food groups (sum of the
  four groups - 2 x food (+0xE7) not below 1, or exactly 0 / -1 and the race without the no-food / half-upkeep picks) or
  when it does cover them but the empire's net food (+0xB0) is below 0, or is 0, the owner has no no-food pick and a later
  colony of the owner exists; else a worker when industry (+0xE9, s16) is below the industry upkeep (+0xF0), or equal with
  the half-upkeep pick and an even sum of the four industry groups; else a scientist when research is stopped by an event;
  else a worker when the colony has no workers and scientists; else one weighted draw (rnd of the sum) between workers and
  scientists in proportion to their numbers.

### Integration

Only with +0x12F = 3. Pops whose origin bits (4..6) name an empire with government 0 get the owner as origin. Rate per
turn by the owner's government (0..7): 30, 60, 30, 60, 60, 120, 12, 16; 120 with building 1; doubled with pick +0x8B3,
else halved (integer) with pick +0x8B2. Progress (+0x12E) += rate; for every 240 one flagged pop of an empire race is
integrated (reservoir pick over the pops in order; its flag is cleared and its origin set to the owner); when exactly one
candidate existed, +0x12F = 4. The remainder is stored.

### Ground forces

Building 22 trains infantry, building 2 tanks. Infantry: limit = pops (halved without pick +0x8BD), at least 1; below it
a byte counter (+0x135) counts up and at 5 resets and adds one unit (+0x130, s16); at or above it, if the planet limit
(size table 5, 10, 15, 20, 25, 10, 20, 30, halved without the pick, at least 1) is below the units, one unit disbands. Tanks:
the same with +0x134 / +0x132, limits pops / 4 and size table / 4 (both / 2 with the pick).

### Empty colony

For each building from id 48 down to 0 present: rnd(10) = 1 removes it (effect only here), else it counts. When none is
left and no empire has an entry (u32 list at +0x42 of the player record, count at +0x40, byte 1 of each entry = planet)
for the colony's planet, the colony is destroyed (effect).

### Production

`apply_production` for the first queue item (u16 code at +0x115; 0xFFFF empty, 0xFFFE trade goods, 0xFFFD housing,
1..48 buildings, 0xFFF1 freighters, 0xFFF9 spy, 0xFFFA..0xFFFC special pops of kind 8 (scientist, worker, farmer), codes below
-99 ships, -50..-99 designs). Also +0x123 = -1 (last completed item) first.

- **Cost** (s16): buildings by id from a table of BC (60, 150, 1000, ... see `BUILDING_COST`), with discounts (id 8: -400 with
  building 40; 23: -200 with building 24, else -80 with building 28; 24: -80 with building 28; 41: -1000 with building 8, else
  -400 with building 40; 44: + 250 per terraform step; each amount taken off is the price of the replaced building, and the remake takes it
  from the price table, so a mod's or an own table's price counts, #2178); freighters / spies / pops 50 or 100; some items 100 / 500 with the
  government discount (government 0: (2c + 2) / 3, 1: (c + 2) / 3); a ship's cost from its record, a design's from the player
  record.
- Trade goods and the empty code (0xFFFE, 0xFFFF) do nothing (progress stays, no cost). **Housing** (0xFFFD) completes when
  the pop count equals the planet's max pop for the owner: +0x123 = 0xFFFD, queue cleared.
- Otherwise `progress` = +0x125 + carry (+0x12C, then cleared; the carry is set by other code, e.g. buying) + surplus
  industry (+0xE9 - +0xF0 when positive). Below the cost it is stored (at most 0x7FFF). At or above the cost the item
  completes and the cost is taken off the progress:
  - **building**: the building is added (effects of the building routine: not modelled), the empire's treasury (+0x32, s32)
    gains the building's upkeep value (the table at `BUILDING_UPKEEP`), the queue head becomes empty (0xFFFF);
  - **freighters**: +0x36 += 5 and treasury += 5; **spy**: if the spy routine fails treasury += 100 (cost refund) and the
    item is deleted from the queue, treasury += 1 in either case;
  - **special pop** (kind 8): when the colony's limit for kind 8 is above its kind-8 pops: with no room (see below) one pop
    is replaced: kind 9 first, else a flagged pop, else a foreign pop, else an own pop (the lowest index of each kind);
    the new pop has race 8, origin = owner, working, job by the item; without a candidate or above the limit the item is
    refunded (progress keeps the cost) and a message is added. **Room check**: for every population level from the
    race's limit up, count the pops whose own race limit is at or below the level; no room when that count reaches the
    level for any level at which some race has its limit;
  - queue heads -1 afterwards; a "repeat" marker in the second slot (+0x117 = -10) is cleared only by the special-pop
    path; **a completed building with the marker behind it** (0xE392B..0xE399C): the colony step and its owner's food shipping
    (not for an outpost), the owner's sums, then the colony is asked whether it can build the item (0xE11BC): only the answer 0
    empties slot 0, and the closing up drops the marker, too. A building that stands gets the answer 0, so "repeat" ends **after one**
    with every building that stays in the colony, **also with building 11, however many planets of the star are free**: its byte +0x141 is
    set right before the question and is cleared only when the base is used or paid back. "Repeat" goes on with 44 while the climate can
    get milder and with 48 while the star has asteroids or a gas giant; 17 and 37 end after one, too. *Verified (oracle)* 2026-12-29 (#2282): whole
    turns with the real "add building" (0x13FD9) and the real 0xE11BC, four saves with 0, 1 and 2 free planets, 48 cases
    ([`repeat_queue_ref.py`](../../original/tools/oracle/repeat_queue_ref.py)); counter-check: with the byte taken away before the question the answer is 1 and
    building 11 stays. *Verified* in the running game with one free planet (a recorded game of #235, read again 2026-12-29): the base was finished
    and given back, the planet was still free after the turn, and item and marker were gone. Two free planets: oracle only.
  - After building 44: when the colony cannot build it any more, every 44 leaves its queue. After 48: when no planet of the star
    has the kind 1 or 2, every 48 leaves the queues of all colonies of the star (0xE116F).
  - **A spy without room** (63 agents): 100 BC back, and every spy leaves the queue at once. The step then empties slot 0 as after
    any item, so **the item that has just moved up is lost** (a bug of the original).
  - **The automatic builder** (+0x129, 0xD2783): the colony is calculated and gets a building by the same draw as a colony of a computer
    empire (0xD2754, [`ai-colonies.md`](ai-colonies.md)). Asked at the start of the production step while slot 0 is housing, trade
    goods or empty, and after an item that left the queue empty (byte 9 of the message is 1). *Verified* 2026-12-23 (#235): the whole
    turn in the oracle, 40 saves with changed queues (76 colonies with the flag), every draw and byte of the step equal.
- The player's queue edits and BUY are
  the commands of [`build-queue.md`](build-queue.md) (#184). Found there (2026-12-16): after a turn the original's saves
  hold -1 in +0x123 although this step writes the completed item (cleared by the notice on entry of the colony screen,
  [`colony-screen.md`](colony-screen.md)); the spy routine (a finished spy joins the home pool, player byte +0xE57 + own number, refund of 100 BC only at 63) is ported in the turn loop since #141 part 5.

### Checks

`check_economy.py --stage apply` (stage `production` adds the production code): saves loaded into the emulated original,
random variations of growth and accumulator values, pops (races, flags, jobs, garbage in unused slots), integration state,
ground forces, queue codes, progress, carry, buildings, player picks and leaders; every colony is run through the
original's `apply_colony_changes` with a random generator state and the model; the whole colony and player tables and the
generator state must be equal. The effect routines (messages, building changes, queue editing, autobuilder, spy) are
replaced by bare returns in the emulator and listed as effects by the model; the spy result is a flag set per case.
(Unicorn's block cache does not see code written after its first run: switch results through data, not code.)

### Turn pairs

`original/tools/economy_turn.py BEFORE AFTER` tries every generator state between the states stored in the two saves (the
generator is a plain sequence; the colony step starts somewhere inside it), runs the model (recalculation, then the colony
step, then recalculation for several turns) on the "before" save and compares the colonies of the "after" save: pop list
(as a sorted list, the game reorders pops elsewhere), accumulators, age, integration, ground forces, queue head, built item,
progress. Colonies whose queue the AI planner or the player changed first are rerun from the changed queue (growth depends
on it, e.g. the housing bonus). Result on 32 pairs (5 earlier harness pairs: 1 turn and 6 turns, 3 harness-session series of
14 + 3 + 9 consecutive turns, one new harness run on a mid-game save, 2026-12-15): see Status. 6 pairs depend on the generator state,
15 colonies changed their pop count; **all colonies of the human empire match**; the 6 unexplained ones are AI colonies (the AI
planner also buys items, which sets the carry before the step, and changes jobs). #122 models that planner
([`ai-colonies.md`](ai-colonies.md)): with it the AI colonies of these pairs are reproduced, jobs included.

## Quirks found

- The research breakdown of the colony screen counts the special 10/11 bonus twice in its text; the turn pass does
  not (*verified (oracle)* 2026-12-24, #651: whole turns give no extra research). The Remake shows the right number
  (`fix.popup.colony_numbers`). The food breakdown is right: it works +0xE7 out again and then adds the
  replicated food (+0x114) once (read, corrected 2026-12-19).
- Three per-race caches (food, industry, research base values) are keyed by colony and empire only; a recalculation of
  the same colony right after a change, without another colony in between, reuses stale per-pop values
  (it happens in some turns: "Job memory" above).
- The load routine moves a non-zero u16 at player +0x2E into the u32 research store +0x1EB and sets player bytes
  +0x897.. to 0xFF (both modelled in `Game.from_save`; in the remake `save::apply_load_fixups`, run once when the program opens an
  original save). **Player view, verified 2026-12-19:** a war or peace agreed for the next turn is lost when the game is saved and loaded
  before that turn; without a load it happens (two saves with a pending war / peace, each turned with and without a load).
- A save can hold derived values older than its inputs (one of 103 local saves: written right after a diplomatic
  action); any consumer must recompute instead of trusting the stored sums.

## Version differences

- **1.40b23**: the colony module is byte-identical to 1.31 except one switch hook in the growth code (0xe1b98,
  `/nohousing`, only with that switch; `exediff.py`), and the building table values are equal. The difference is the
  turn order: 1.40b23 adds the income computed at the start of the turn ([`fixes-140b23.md`](fixes-140b23.md) item 12).
- **Other languages of 1.31** (compared 2026-12-24, #920): the French, Italian and Spanish programs are the English one but for 2 or 3 bytes. The
  German one was compiled again: all 5,542 routines are there under the same names, 5,395 of them have the same instructions once addresses are
  replaced by what they point to, **every routine of the colony, research, spy, event and turn modules among them**; the other 147 (mostly drawing, libraries,
  some of battles and designs) use other registers, no other rule was found in them.
- The community 1.50 line changes economy rules; not checked here.

## Labels

Own names for the routines are in [`labels.csv`](labels.csv) (`econ_*`).
