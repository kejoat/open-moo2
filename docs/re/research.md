# Research system (1.31) - issues #73 and #80

Own names throughout; no game texts (techs appear as ids only). Model: [`original/tools/research.py`](../../original/tools/research.py)
(tests `original/tools/tests/test_research.py`); routine check against the original:
[`original/tools/oracle/check_research.py`](../../original/tools/oracle/check_research.py). The empire's research output per turn
(`research_total`, player +0xAC) belongs to the economy notes (#68), not here.

**Status of the facts.** *verified (oracle)* = the model equals the original's routine in the Unicorn oracle for 30,000+ random
player records per run (whole 0xEA9-byte record and RNG state compared; 2026-12-15, 1.31 EN; changing one constant of the model
makes the check fail). *verified (run)* = seen in the running original (headless turn harness, edited start save, fixed RNG seed,
2026-12-15). *hypothesis* = static reading only.

## 1. Vocabulary and data

- **Field** (ids 0..82, table `tech_tier_cost`, 83 x 23 bytes): one research slot. +8 u16 = **next field** of its chain,
  +10..+16 u16[4] = its **apps** (0 = empty), +18 u32 = **cost** (RP), +22 u8 tier. 0..74 are the normal fields (0 = "nothing",
  0x4A a self-loop nothing reaches); **0x4B..0x52 (75..82) are the repeatable fields** that end every chain (tier 18, cost 15000).
  The app lists at +10 are zero in the EXE file and filled at start-up (section 2).
- **App** (ids 0..211, table `tech_flags`, 212 x 13 bytes): one concrete tech. +6 u16 = **its field** (0 = start tech, 0xFFFF =
  never researchable, 0x4A unused), +11 u8 = flag (section 5). Apps 0xCC..0xD3 (204..211) belong to the repeatable fields.
- **Player record** (0xEA9 bytes; own names): +0x30 `research_pending`; +0xAC s16 `research_total` (RP per turn);
  **+0xC4 u8[83] field state** (0 unavailable, 1 locked, **2 researchable now**, 3 done); **+0x117 u8[212] app state** (0 not
  available, **1 selectable**, 3 known); +0x1D1 u8[83] completion counter of the repeatable fields (indexed by field id, only
  0x4B..0x52 used); **+0x1EB s32 `research_accumulated`**; +0x224 s32 `known_tech_cost` (statistic); **+0x321 u8 target field**;
  **+0x322 u8 target app**; +0x323 u8 `tech_gained_flag`; +0x89F u8 government (set by some techs); +0x8B4 u8 Random-research pick
  (verified by its effect, section 2); +0x8B5 u8 Free-research pick (verified by its effect). A player researches **one
  field at a time with one target app inside it**.
- Globals read: `Tactical Combat off` option (0x191CB4, default 1), `Race 13 attacks` option (0x191CAF), `civilization level`
  (0x191CB5: 0 pre-warp, 1 average, 2 advanced).
- **Special fields: ids 22, 23, 28, 29, 55, 57** = exactly the six cost-50 start fields. They always give every app (3.2).

## 2. Start of a game (verified (oracle), 2026-12-24)

Points 1 to 3: the original's own start routines ran on 400 random empires (every government, with and without the picks for pollution, food,
Random-research and Free-research, Tactical Combat, the race 13 option, pre-warp and average); every state of the 83 fields and 212 apps was the one
the rules below give (#920). The advanced start and whole new games: [`new-game-state.md`](new-game-state.md).

1. Start-up builds the app list of every field: apps in ascending id order into the field's first free slot; skipped are apps with
   field 0, 0xFFFF and 0x4A (more than 4 per field is an error). The original's start routine gives exactly these lists (81 fields with 1 to 4 apps), and
   they stand in the memory of the running game (*verified* in DOSBox 2026-12-24: all 83 fields).
2. Per player: field-0 apps = 3 (known); other apps = 1 when legal (section 5), but for a **Random-research** player only apps of
   cost-50 fields and of field 23 start as 1, all others 0. The four apps of field 6 start as 0 but the next form of the own government
   (0x2A for government 0, 0x5C for 2, 0x41 for 4, 0x4D for 6). Every field gets state 1, the first field of each of the eight chains state 2;
   **a field without any non-zero app gets one app made selectable**: `rnd(k)` over its k apps, again until one is legal (13,459 fields: every
   place came up equally often).
3. The **start fields** come from a fixed table (29, 55, 22, 57, 28, 23); the number of start techs is 1 (pre-warp: field 29), 6 (average),
   25 (advanced). Of the first six each field is state 3, its next field state 2 and all legal apps known (3); entries 7.. are
   picked with the AI choice (4.2).
4. **First-turn choice:** the dialog opens when the player has no valid target (target field 0 or already done) and the stardate
   is above 3500.0 (*verified* 2026-12-17: it opens right after the first TURN of a game without a target, after that turn's
   research step; [`research-screen.md`](research-screen.md) 6a).

## 3. Turn processing (verified (oracle) and (run))

Per player, in the order **last player index down to 0**, inside the economy step after the empire totals were recomputed (the
`research_total` used is that fresh value):

```
if target field == 0: nothing happens (no points collected, no RNG draw)
cost   = cost(target field)
acc'   = acc + research_total                    (s32; a negative total subtracts)
chance = chance(acc', cost)
pending = 0; acc = acc'
r = rnd(100)                                     (one draw every turn that has a target, even at chance 0)
if r <= chance: pending = 1; acc = 0; give the field (3.2)
```

**3.1 Cost and chance.**
- `cost(f)` = table cost of f (0 for f <= 0), plus for **repeatable fields (f >= 0x4B) 10000 x completions so far**. There is
  **no other modifier in this routine**: no galaxy size, difficulty, race pick or leader factor (the leader skill that cheapens
  something is elsewhere). Cost ladder: 50, 80, 150, 250, 400, 650, 900, 1150, 1500, 2000, 2750, 3500, 4500, 6000, 7500, 10000,
  15000 (rule table).
  The Remake's rule option `opt.research.dearer_late_fields` asks 10000 more for every level of a repeatable field.
- `chance(acc', cost)` in percent: 0 when `acc' <= cost` (or cost <= 0), else `(acc' - cost) * 100 / cost` (32-bit multiply, C
  division truncating), **capped at 100, raised to at least 1**. A field is therefore **never completed in the turn the points
  merely reach the cost**; completion is random once the points exceed the cost, with the percent of excess as the chance.
  The Remake keeps the whole product, so very many points do not turn the chance negative (original-bugs R197).
- **Surplus is lost** (the Remake's rule option `opt.research.keep_surplus` keeps it): completion sets `acc` to 0 (verified (run): 1000 collected on a cost-80 field -> 0).
- A new target **does not reset** `acc`: the code never writes +0x1EB when a target is chosen (all accesses scanned), so points
  already collected carry over to the next target (verified for the AI re-selection; the human dialog also only sets the two target bytes, section 4.1).
- The "turns left" estimate (`turns_until`, verified (oracle)): 0 when the target field is done; -1 when `research_total` is 0
  and `acc <= cost`; otherwise the turns while `acc <= cost` (adding `research_total`) plus the turns until the **sum of the
  chances** of the following turns reaches 100. An expected time, not a guarantee. The turn that passes the cost is counted twice: 0 of 900
  points with 2700 per turn shows 100 % and 2 turns, but the field is done in the next turn (*verified* live 2026-12-24, #651).

**3.2 Giving a field (`complete_field`, verified (oracle) and (run)).**
- A **repeatable field** only raises its counter (+0x1D1 + f, u8). The target stays, so the player researches it again for 10000
  RP more (verified (run): counter 2 -> 3, target unchanged). The stored designs keep their price, although the parts
  a level shrinks are cheaper from now on (Remake: `fix.design.research_prices`, original-bugs R198).
- Any other field: (1) its state becomes 3, the **next field becomes 2**, and the chain keeps advancing while the new current
  field has **no selectable app (state 1)** and is below 0x4B (such fields are completed and skipped at once). (2) Apps given:
  **Free-research players and the six special fields get every app of the field that is state 1** (fields 22, 55, 57 also run one extra
  recalculation); **everybody else gets only the target app** (+0x322). The field's other apps stay 1 but, the field being done,
  can no longer be chosen; they only come from trade, theft, capture, leaders or events (verified (run)). (3) The **target is not
  cleared**: it keeps pointing at the finished field; `research_pending` = 1 and `tech_gained_flag` = 1. The human is asked at
  the start of the next turn; the AI re-selects at the start of the next turn (verified (run): new target one turn later, flag
  cleared).
- Remake options `opt.research.repeat_each_tech` and `opt.research.repeat_each_tech_half` (#1692, [`design/rule-options.md`](../design/rule-options.md)): the field stays
  open while it has other apps, a breakthrough gives only the chosen one and clears the target. 1.31 has no such rule.

**3.3 Gaining an app (`gain_app`, verified (oracle)).** The routine for research, trade, theft, capture, gifts, leaders, events:
1. App state 3, `tech_gained_flag` 1. App effects: apps 0x2A / 0x41 / 0x4D / 0x5C set the government byte to 1 / 5 / 7 / 3;
   app 0x18 also gives app 0x0E when obtainable; apps 0x63, 0xAA, 0xB0, 0xB4 update every colony; all others recompute design
   lists; then the player's colonies are recalculated (reported by the model as `Effects`, not simulated).
2. If the app **is the target app and the target field is still state 2** (obtained from outside while researching): for Free-research
   players and special fields the target app moves to another selectable app of that field (the last one found); when none is
   left, and for everybody else, the field is completed (kept when an app is left) and the **target is cleared and `acc` = 0**.
3. Otherwise: with the **Random-research** pick one hidden app of the app's field becomes selectable when the field has none (reservoir
   pick: the k-th hidden app is taken when `rnd(k) == 1`; hidden = state 0, not app 0x34 unless race 13 attacks is on, not field 6,
   with Tactical Combat off only apps with the flag); and if the app's field is state 2 it is advanced like above.

## 4. Choices

**4.1 Human (verified (run) 2026-12-15, 1.31 EN: two edited start saves, the dialog read from a screenshot, one pick checked in
the saved record).** The dialog has **eight columns** (one per research branch), shown in the order of columns 4, 2, 6, 8, 7, 1, 3,
5. Column *c* starts at a fixed field (table `tbl_research_chain_start`: column 1 to 8 = fields 18, 55, 57, 29, 7, 22, 28, 10). For each
column the dialog walks the chain (next field, +8) from that start and takes **the first field that is researchable (state 2) and is
not the current target field** (a repeatable target is cleared when the dialog opens, so it is listed: [`research-screen.md`](research-screen.md)); a column with no such field stays empty. It lists that field's **selectable apps** (state 1, at most
4, in slot order) with the remaining cost (`max(cost - acc, 0)`); a field with no selectable app shows one placeholder entry (app 0);
a repeatable field (>= 0x4B) shows its one app (field + 0x81). The list does **not** look at the Tactical Combat flag. A pick stores
the **field of the column** in +0x321 and the chosen app in +0x322 (the points collected so far are kept). So the human sees at most
one field per branch, not every researchable field; the model is `human_choices` (tests: `test_research.py`).
The dialog opens when `research_pending` (+0x30) is set (set by a breakthrough, cleared when shown) and, once the stardate is above
3500.0, when the target is 0.
The same routine also serves the **box opened from the galaxy map** (a click on the research readout; layout, texts and input:
[`research-screen.md`](research-screen.md)): it builds the list with the current target set to 0, so the target field *is* listed
in its column, and it adds one to the eight completion counters of the repeatable fields (+0x1D1 + 0x4B ..) while it is open
(restored on leaving), so a repeatable field shows the cost and the Roman numeral of the *next* completion (verified (run)
2026-12-15). The skip of the target field described above holds for the advisor dialog (`human_choices`).

**4.2 AI (verified (oracle): the whole routine, 6 seeds x 5000 cases, 0 mismatches).** Routine `ai_tech_select` runs at the start of
a turn when the target field is done or `tech_gained_flag` is set (the flag is cleared); `ai_choose_target_app` then picks the app.

*Candidates*: apps with state 1 in a field below 0x4B that is state 2 (and with Tactical Combat off only apps with the flag).

*Value* of a candidate (`ai_tech_value`, own names for the roles; u32; all products are 32-bit):
1. 0 when the app cannot be obtained (`may_get`), is known, or is app 0x34 for a player whose personality byte (+0x28) is not 100.
2. Base weight = `kind_weight[kind]` (table, section 4.3; kind = `tech_flags` +9, 0..41; tier = field `tier_cost` +22, capped at 22 for
   the tier weight `tier_factor[tier]`). The base is **replaced** by a fixed value (5, 10, 20, 50, 100 or 1) by these rules, applied
   in this order, later ones overriding earlier ones: first selector (+0x205, 0..3, a kind list each), second selector (+0x206, 0..6,
   a kind list each), the personality byte (+0x28, 0..5, a kind list each), the signed race-pick bytes +0x8A0..+0x8BB (kinds 0, 1, 2,
   3, 4, 6, 0x0C, 0x10, 0x12, 0x19, 0x1B, 0x1C, 0x25 and apps 5 and 0x83), the government byte (+0x89F divided by 2 equal to 2 or 3 for
   kinds 0x0C and 0x28). The exact lists are in `research.py` (`_kind_bonus`). With personality 100 the base is
   `difficulty^2 x 25 + 50` (x4 for kinds 0x15, 0x1A, 0x1B, 0x1D, 0x1E, 0x21).
3. Stacking kinds (flag 1): value = base x tier weight. Other kinds: let *prior* = the tier of the last known app of the same kind
   (apps 0..0xCB in id order, 0 if none): value = base x tier weight, then if *prior* + 3 <= tier (capped): x (tier - prior) / 3;
   else 0 for kinds 0x0E, 0x10, 0x12, 0x18, 0x19, 0x20, 0x27, or x 2 / (prior + 3 - tier).
4. Rivals: twelve u16 values (the best tier among the **other** players' known apps 0..0x4A of one kind) are computed before each
   choice (kinds 0x19, 0x12, 0x0A, 0x13, 0x0C, 0x10, 0x0F, 0x1C, 0x18, 0x1A, 0x15, 0x21). For kinds 0x19, 0x12, 0x13, 0x0A, 0x0C, 0x0F
   (against the value of kind 0x12, 0x19, 0x0A, 0x13, 0x0C, 0x0F), for kind 0x18 with first selector 2 (against 0x1C), and for kinds
   0x1A / 0x13 / 0x15 with first selector 0, 1 / 1 / 2 (against 0x21) the value is multiplied by (rival - tier weight) when
   the rival value is larger. **Quirk kept: the code compares the tier WEIGHT, not the tier, with the rival tier.** Kind 8: x2
   when the own best tiers of kinds 0x0F + 0x10 are below twice the rival value of kind 0x0F. Kind 0x12: x2 while the stardate is
   within 150 of 3500.0 (the stardate is read as a 32-bit value).
5. Field already done: x5/4 (logical shift). Value still 0 and the field is state 2 and no other app of the field is unknown:
   tier weight x 10.

*Per choice*: while **not all six special fields are done** the weight of a candidate is 0 unless its field is special (then value + 1);
afterwards value, x2 for field 4, x2 for field 0x49, x2 for app 0x72, x5 for app 0x33, at least 1. Then **speed scaling**: turns =
table cost of the field / research total (a minimum of 1; the divisor is the **first player's** `research_total`: the code reads the total of
player 0 for every AI, a quirk kept; 0 becomes 1); with a limit of 15 turns a candidate whose turns exceed the limit gets 0, others
`weight x limit / turns`; when none fits the limit becomes limit x 3 / 2 and the pass repeats (if no weight is above 0 at all
the original **never returns**: the model raises an error). With difficulty above 0 (not Tutor) entries are thresholded against the best
weight *m*: personality 0 or 5 keep 2w >= m, 1 and 2 keep 6w >= m, 3 and 4 keep 5w >= 4m, others keep all. **Pick** by roulette: one
`rnd(sum)`, entries taken in app order, an entry equal to the remaining number is taken. With no weight left (no candidate or every
weight 0 after the threshold) one repeatable field is picked by one `rnd(20)` (as before) and a byte (+0x59D) is set.

**4.3 Rule tables of the value routine** (data, the same in all 1.31 language builds; values are rule values, no texts):
`tbl_tech_kind_weight` (0x175196, 42 x (weight, stacking flag)) and `tbl_tech_tier_factor` (0x17B60C, 23 x u32: 0, 1, 3, 6, 12, 22, 36, 62,
102, 172, 292, 492, 812, 1372, 2372, 3972, 6372, 9972, 10400, 10800, 11200, 11600, 12000). The checker reads them from the EXE; the
model takes them as `AiTables`.

## 5. Availability rules

- `tech_legal` (0x5E481, race and option exclusions; verified (oracle) 2026-12-24: all 212 apps under 128 combinations, 27,136 answers): apps 0x56, 0xC3, 0x8D are removed when the government byte is 6;
  apps 0x8E, 0x13, 0x32, 0x71 when the +0x8B6 pick is set; apps 0x06, 0x1D, 0x44, 0x57, 0xA2, 0xB2 when the +0x8B1 pick is set;
  with Tactical Combat off apps whose flag is 0; app 0x34 unless race 13 attacks is on.
- `tech_flags` +11: **1 = also available when Tactical Combat is off** (0 = tactical-combat tech; 1.3 cleared it for five ids).
- `may_get` (trade/steal/gift check, verified (oracle)): not known yet; apps 0 and 0x20 never; 0x2A needs government 0; 0x41
  government 4; 0x4D government 6; 0x5C government 2; 0x34 needs race 13 attacks; apps >= 0xCC and apps with field 0xFFFF never; the
  flag rule.

## 6. Other effects on the points and the record

- **Known tech cost (+0x224, verified (oracle) and (run)):** after the research step, for fields 0..0x4A: `cost x n / d`, n = 1 for
  a done field + the known apps of it, d = 1 + the number of apps (integer division per field); plus for each repeatable field with c
  completions `cost + (c - 1) x 10000`. **Use:** the technology curve of the history graph (turn step 50, [`turn-sequence.md`](turn-sequence.md)) and
  the ranking list of the news (kind 31); nothing else reads it (every instruction searched 2026-12-24). The final score counts technologies on its
  own ([`council.md`](council.md)).
- **Events (verified (oracle), kinds 3 and 18 of [`events.md`](events.md)):** one event removes `min(rnd(50) + 50, acc)` from the accumulated points; another gives
  the player the **current target field free** (all apps, `acc` = 0) through the same field routine.
- **Who calls the gain routine** (so all of them follow 3.3): diplomacy gifts, exchanges and demands, surrender, special-leader
  hiring, the race 13 reward, scrapped enemy ships, colony capture, spying, discoveries at a star, events, the debug all-tech
  command. Whether research treaties change `research_total` belongs to #68.

## 7. Open

- The selectors +0x205 / +0x206 are the ship class mix and the special-system theme of a computer empire, +0x28 its objective
  ([`rule-tables.md`](rule-tables.md) 2.1g, 2.1j); the bytes +0x8A0..+0x8BB are the race picks ([`formats/save.md`](formats/save.md)). The stardate is a
  32-bit number (the load routine and the turn counter use it so, too).
- Mid-range chances are verified by the oracle and by the recorded games that our program replays from save to save
  ([`turn-reports.md`](turn-reports.md) "Draws of the windows", 3 finished fields); the outcomes
  of chance 0 and 100 and all state changes were verified in real runs (turn harness, 5 empires, one turn and a second turn for the
  AI choice).
- Chains through field 0x4A or field 0 would loop forever in the original (the model raises an error instead); no real chain does.

## 8. C++ port (issue #121)

The model is implemented in `src/sim` (pure integer, no I/O) on the player record as bytes (`sim/record_table.hpp`), so
every byte can be compared with the model:

| File | Content |
|---|---|
| `sim/research_rules.hpp`, `src/research_rules.cpp` | `ResearchRules`: the numeric tables read from `data/rules/classic-1.31/research.rules` (fields, apps, kinds, tier weights, dialog columns, repeatable step) and validated; the app lists of the fields are derived like the original's start-up code |
| `sim/research.hpp`, `src/research.cpp` | `Research`: cost, chance, turns estimate, known cost, availability (3.1, 5, 6), `advance_chain`, `reveal_app`, `gain_app`, `complete_field`, `check_breakthrough` (3.2, 3.3), `selectable_apps`, `rival_tiers`, `tech_value`, `ai_choose_target_app`, `ai_select_target`, `hyper_app`, `human_choices` (4) |
| `save/research_state.hpp` | `to_research_state(SaveFile)`: player records, player count, options of the header (tactical combat, race 13 option, civilization level, difficulty, stardate) and generator state |

Situations where the original would not terminate (a chain that never ends, an AI choice without any finishable tech) are
returned as `false` / `std::nullopt`, never as a hang. The rule file is written by `original/tools/research_rules.py write`
from the 1.31 build (numbers only: no texts; the tech tree is data) and read by the model too (`research_rules.load`), so
model and port run on the same numbers. Structure that stays in the code: the six special fields, the app ids with a
government or colony effect, the kind lists of the AI bonus rules, the quirks of section 4.2.

**Tests.** `tests/sim/research_test.cpp` replays generated cases (`research_cases.inc`, written by
`original/tools/research_unit_cases.py` from the model: 80 random worlds with invented records and about 2900 operations,
covering every function above, with the result, generator state, changed record bytes and effects) and has a negative
control (a changed rule value makes the cases fail). Data-gated (`tests/sim/research_save_parity_test.cpp`):
`original/tools/research_save_cases.py --save-dir DIR --out FILE` writes, for every 1.31 save, the model's result of one
research turn (all empires, last to first), of the AI target choice of every AI empire and of the human choice list;
`OPENMOO2_RESEARCH_CASES=FILE MOO2_SAVE_DIR=DIR` runs the C++ port on the same saves. Result 2026-12-15: 338 distinct local
saves, 0 differences; a perturbed case file fails.
