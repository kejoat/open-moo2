# Research system (1.31) - issue #73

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
  **+0x322 u8 target app**; +0x323 u8 `tech_gained_flag`; +0x89F u8 government (set by some techs); +0x8B4 u8 Uncreative pick
  (*hypothesis*: byte order of the race picks); +0x8B5 u8 Creative pick (verified by its effect). A player researches **one
  field at a time with one target app inside it**.
- Globals read: `Tactical Combat off` option (0x191CB4, default 1), `Antaran attacks` option (0x191CAF), `civilization level`
  (0x191CB5: 0 pre-warp, 1 average, 2 advanced).
- **Special fields: ids 22, 23, 28, 29, 55, 57** = exactly the six cost-50 start fields. They always give every app (3.2).

## 2. Start of a game (average level verified (run); the rest hypothesis)

1. Start-up builds the app list of every field: apps in ascending id order into the field's first free slot; skipped are apps with
   field 0, 0xFFFF and 0x4A (more than 4 per field is an error). The model builds the same lists; the routines that read them agree
   with it (oracle) and a real start save is consistent (the apps of the start fields are known). Not compared with live memory.
2. Per player: field-0 apps = 3 (known); other apps = 1 when legal (section 5), but for an **Uncreative** player only apps of
   cost-50 fields and of field 23 start as 1, all others 0. Every field gets state 1; **a field without any non-zero app gets one
   random hidden app made selectable** (`rnd(k)` over the k empty slots).
3. The **start fields** come from a fixed table (29, 55, 22, 57, 28, 23); the number of start techs is 1 (pre-warp), 6 (average),
   25 (advanced). Of the first six each field is state 3, its next field state 2 and all legal apps known (3); entries 7.. are
   picked with the AI choice (4.2). A real start save (average) has exactly those six fields done (verified (run)).
4. **First-turn choice:** the dialog opens when the player has no valid target (target field 0 or already done) and the stardate
   is above 3500.0 (*hypothesis*).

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
- `chance(acc', cost)` in percent: 0 when `acc' <= cost` (or cost <= 0), else `(acc' - cost) * 100 / cost` (32-bit multiply, C
  division truncating), **capped at 100, raised to at least 1**. A field is therefore **never completed in the turn the points
  merely reach the cost**; completion is random once the points exceed the cost, with the percent of excess as the chance.
- **Surplus is lost**: completion sets `acc` to 0 (verified (run): 1000 collected on a cost-80 field -> 0).
- A new target **does not reset** `acc`: the code never writes +0x1EB when a target is chosen (all accesses scanned), so points
  already collected carry over to the next target (hypothesis for the human dialog; verified for the AI re-selection).
- The "turns left" estimate (`turns_until`, verified (oracle)): 0 when the target field is done; -1 when `research_total` is 0
  and `acc <= cost`; otherwise the turns while `acc <= cost` (adding `research_total`) plus the turns until the **sum of the
  chances** of the following turns reaches 100. An expected time, not a guarantee.

**3.2 Giving a field (`complete_field`, verified (oracle) and (run)).**
- A **repeatable field** only raises its counter (+0x1D1 + f, u8). The target stays, so the player researches it again for 10000
  RP more (verified (run): counter 2 -> 3, target unchanged).
- Any other field: (1) its state becomes 3, the **next field becomes 2**, and the chain keeps advancing while the new current
  field has **no selectable app (state 1)** and is below 0x4B (such fields are completed and skipped at once). (2) Apps given:
  **Creative players and the six special fields get every app of the field that is state 1** (fields 22, 55, 57 also run one extra
  recalculation); **everybody else gets only the target app** (+0x322). The field's other apps stay 1 but, the field being done,
  can no longer be chosen; they only come from trade, theft, capture, leaders or events (verified (run)). (3) The **target is not
  cleared**: it keeps pointing at the finished field; `research_pending` = 1 and `tech_gained_flag` = 1. The human is asked at
  the start of the next turn; the AI re-selects at the start of the next turn (verified (run): new target one turn later, flag
  cleared).

**3.3 Gaining an app (`gain_app`, verified (oracle)).** The routine for research, trade, theft, capture, gifts, leaders, events:
1. App state 3, `tech_gained_flag` 1. App effects: apps 0x2A / 0x41 / 0x4D / 0x5C set the government byte to 1 / 5 / 7 / 3;
   app 0x18 also gives app 0x0E when obtainable; apps 0x63, 0xAA, 0xB0, 0xB4 update every colony; all others recompute design
   lists; then the player's colonies are recalculated (reported by the model as `Effects`, not simulated).
2. If the app **is the target app and the target field is still state 2** (obtained from outside while researching): for Creative
   players and special fields the target app moves to another selectable app of that field (the last one found); when none is
   left, and for everybody else, the field is completed (kept when an app is left) and the **target is cleared and `acc` = 0**.
3. Otherwise: with the **Uncreative** pick one hidden app of the app's field becomes selectable when the field has none (reservoir
   pick: the k-th hidden app is taken when `rnd(k) == 1`; hidden = state 0, not app 0x34 unless Antaran attacks is on, not field 6,
   with Tactical Combat off only apps with the flag); and if the app's field is state 2 it is advanced like above.

## 4. Choices

4.1 **Human:** the dialog sets +0x322 = the chosen app and +0x321 = that app's field (the dialog code was not read; the list is
*hypothesis*: the same selectable apps as the AI). **Every selectable app of every researchable field (state 2) is on offer at
once** (eight fields at the start), not one per tier; Uncreative players see only the apps made selectable so far.

4.2 **AI (hypothesis from the routines; candidate lists verified (run), weights not):**
- Runs at the start of the next turn when the target field is done or `tech_gained_flag` is set; then clears the flag (verified (run)).
- Candidates = selectable apps (state 1, field state 2 and below 0x4B, flag rule); **until all six special fields are done only
  their apps are candidates**.
- Weight = type-specific value of the tech (own routine, not decoded) scaled by speed: turns = cost / `research_total` (at least
  1); only techs finishable within a limit (15 turns, raised x1.5 until some qualify) stay, weight = value x limit / turns. Fields
  4 and 0x49 and apps 0x72 and 0x33 are weighted x2, x2, x2, x5. With the New Game AI option (0x191CB0) weights are thresholded
  against the best, factor by the personality byte (0 x2, 1..2 x6, 3..4 x5/x4 rule, 5 x2).
- Pick by **roulette** (`rnd(sum)`, subtract weights in app order). No candidate: a **repeatable field** by one `rnd(20)`: 1 ->
  app 0xCC, 2..6 -> 0xCD, 7..11 -> 0xCE, 12..13 -> 0xCF, 14..17 -> 0xD0, 18 -> 0xD1, 19 -> 0xD2, 20 -> 0xD3 (`hyper_app`, read only);
  a byte (+0x59D) is set to 1.

## 5. Availability rules

- `tech_legal` (race and option exclusions, *hypothesis*): apps 0x56, 0xC3, 0x8D are removed when the government byte is 6;
  apps 0x8E, 0x13, 0x32, 0x71 when the +0x8B6 pick is set; apps 0x06, 0x1D, 0x44, 0x57, 0xA2, 0xB2 when the +0x8B1 pick is set;
  with Tactical Combat off apps whose flag is 0; app 0x34 unless Antaran attacks is on.
- `tech_flags` +11: **1 = also available when Tactical Combat is off** (0 = tactical-combat tech; 1.3 cleared it for five ids).
- `may_get` (trade/steal/gift check, verified (oracle)): not known yet; apps 0 and 0x20 never; 0x2A needs government 0; 0x41
  government 4; 0x4D government 6; 0x5C government 2; 0x34 needs Antaran attacks; apps >= 0xCC and apps with field 0xFFFF never; the
  flag rule.

## 6. Other effects on the points and the record

- **Known tech cost (+0x224, verified (oracle) and (run)):** after the research step, for fields 0..0x4A: `cost x n / d`, n = 1 for
  a done field + the known apps of it, d = 1 + the number of apps (integer division per field); plus for each repeatable field with c
  completions `cost + (c - 1) x 10000`. Purpose: tech score (hypothesis).
- **Events (hypothesis, from the routine):** one event removes `min(rnd(50) + 50, acc)` from the accumulated points; another gives
  the player the **current target field free** (all apps, `acc` = 0) through the same field routine.
- **Who calls the gain routine** (so all of them follow 3.3): diplomacy gifts, exchanges and demands, surrender, special-leader
  hiring, the Antaran reward, scrapped enemy ships, colony capture, spying, discoveries at a star, events, the debug all-tech
  command. Whether research treaties change `research_total` belongs to #68.

## 7. Open

- The AI value routine and the personality factors (4.2) are not ported; the human dialog list is not read.
- Mid-range chances are verified by the oracle only (the RNG state at the research step cannot be pinned in a run); the outcomes
  of chance 0 and 100 and all state changes were verified in real runs (turn harness, 5 empires, one turn and a second turn for the
  AI choice).
- Chains through field 0x4A or field 0 would loop forever in the original (the model raises an error instead); no real chain does.
