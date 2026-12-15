# Diplomacy (1.31) - issue #90

Own names throughout; no game texts (diplomacy messages are named by number only, races as `race K`). Model:
[`original/tools/diplomacy.py`](../../original/tools/diplomacy.py) (tests `original/tools/tests/test_diplomacy.py`); routine check against
the original: [`original/tools/oracle/check_diplomacy.py`](../../original/tools/oracle/check_diplomacy.py). Field layout of the per-pair
arrays: [`formats/save.md`](formats/save.md) part 3 (#67); this page adds the rules and the names of the arrays that part left open.

**Status of the facts.** *verified (oracle)* = the model equals the original's routine in the Unicorn oracle (whole eight-record player
table, registers and random state compared, 3,000 random cases per check, 31 checks, 2026-12-15, 1.31 EN; changing one rule value of the
model makes the check fail). *verified (run)* = seen in the running original (headless, edited start save, pinned random state, 2026-12-15).
*hypothesis* = static reading only.

## 1. Data: per-pair arrays

Every player record (0xEA9 bytes) holds its own view of every other empire `o` (0..7). `a` is the holder of the record, `b` the other
empire. Names are ours; offsets are record offsets and the arrays are indexed by `b` (x1 byte, x2 little-endian s16, x4 s32).

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0x584 | u8 | `contact` | 1 = met (cleared each turn end from range; the `+0x595` array is a second "known and mutual" marker the AI planners test) |
| +0x5E8 | s16 (per record) | `score` | a strength statistic compared by the AI (ratio helper below) |
| +0x5EC | s32 x8 | `power[b]` | a's measured strength against b (two empires compare `power[a][b]` with `power[b][a]`) |
| +0x60F | u8 | `contacted_flag` | set to 1 on the human side once the pair interacted |
| +0x617 | **i8** | **`attitude`** | -100..100 (clamped; -100 is stored as 0x9C); drifts to `attitude_target` |
| +0x61F | i8 | `attitude_target` | value the attitude drifts to; every war lowers it by 10 |
| +0x627 | u8 | `treaty` | 0 none, 1 non-aggression pact, 2 alliance, 3 peace, 4 limited war (AI against AI), 5 war (a human is involved), 6 total war (also: whole game at war, see 4.6) |
| +0x62F / +0x637 | u8 | `trade` / `research` | treaty flags (**+0x62F is the trade treaty, +0x637 the research treaty**) |
| +0x63F | s16 | `tribute` | 0 none, 1 or 2 = a tribute arrangement (2 is the larger one); < 0 = this empire pays (the AI planners test it) |
| +0x64F | u8 | `event_kind` | kind of the strongest recent relation event (section 2) |
| +0x657 | u8 | `message` | which message the AI wants to show to the human (0 none; numbers 1..0x7D; see 6) |
| +0x65F / +0x66F / +0x67F | s16 | `event_amount`, `event_x2`, `event_x1` | the strongest event of the turn (amount = signed change; 10000 = a message-only record); the two extras are arguments of the message |
| +0x68F, +0x69F, +0x6AF, +0x6BF | s16 each | `relation[0..3]` | four feeling components (see 2.2); +0x6BF is the "fear/threat" side |
| +0x6CF, +0x6DF | u8 | | last refused-proposal kind, last reason code (7 = trade treaty ended, 8 = research treaty ended, or the old treaty number) |
| +0x6D7 | **i8** | `reputation` | grows by treaty-breaking rules below; enters every answer score |
| +0x6E7 | u8 | | "has asked for help" flag the answer routine tests |
| +0x6EF / +0x6FF | s16 | `given_value` / `taken_value` | value exchanged in gifts and trades; reset by war and peace |
| +0x70F, +0x717 | u8 | | `+0x717` = turns of the current war (stops at 250); +0x70F cleared by war and peace |
| +0x71F | u8 | `refusals` | refusal / break counter; reset by new treaties |
| +0x727 | u8 | `provoked` | 1 = the pair broke a pact; for personality 4 it switches the personality value to 6 (section 5.2) |
| +0x72F | **i8** | `bond` | turns a new treaty is protected (see 4); > 0 blocks new proposals and the AI's war plans |
| +0x737 | s16 | `last_event` | `event_amount` of the previous turn; **the attitude only drifts on turns where this is 0** |
| +0x747 | u8 | | treaty state (or 7/8) at the last pact loss |
| +0x74F | u8 | `treaty_prev` | `treaty` of the previous turn (change notices compare it) |
| +0x7CB..+0x7C7, +0x7E4 | | | AI plan targets: `+0x7E4[b]` = partner that holds a pact link with b (0xFF none) |
| +0x7EE | **i8** | `opinion` | third-party opinion of b (broken pacts and wars lower it by 10, 20 for personality 4); enters the answer score |
| +0x7F6, +0x7FE | u8 | | who and which treaty caused the last `opinion` change |
| +0x806, +0x80E | u8 | | two countdowns, one tick per turn |
| +0x816 | u8 (per record) | | countdown, one tick per turn |
| +0x817 | s16 | `turns_in_contact` | AI against human only; +1 per turn with contact, stops at 250 |
| +0x88F | u8 | | same counter as a byte (stops at 250) |
| +0x897 | u8 | `pending` | 0xFF none; **0 = declare war, 1 = make peace, 2 = cancel the pact** at the next turn end |

Other fields of the record that the diplomacy code reads: `eliminated` +0x24, `race` +0x25, **`personality` +0x27 (0..5)**, `control` +0x28
(100 = human), population +0xA6, food balance +0xB0, upkeep stat +0xB4 (s32), government +0x1DF, race picks +0x8B2 / +0x8B3 / +0x8B8 (the
picks that make an empire easier to deal with: +0x8B3 doubles good and halves bad events, see 2.1 and 5.1).
Globals: stardate x10 (0x18AFD8), difficulty (0x191CB0: 0 Tutor .. 4 Impossible), a mode word 0x1920E2 (3 = every pair at total war),
the player count (0x191998).

## 2. Relation events (`relation_event`, 0x4E3B5, verified (oracle))

`relation_event(amount, other, subject, kind, x1, x2)`: the attitude of AI `subject` about `other` changes. Used by about 30 call sites
(treaty upkeep, trade, tribute, colonies near an AI, broken pacts, wars).

**2.1 Steps** (all 16-bit arithmetic; the result is stored on both sides):
0. Ignored when: an index is >= 8 or above the player count, `other == subject`, `amount == 0`, `subject` is a human, either is eliminated,
   the pair has no contact (checked on both sides), or the pair is in total war. Kind 10 first notifies every third AI that holds a pact link
   to `other` through `subject` (it gets an amount-200 event of kind 15).
1. `amount == -10000`: only stores a message record in `subject`'s arrays (`event_*`, amount 10000) when `other` is a human and `kind > 0`.
2. **Scaling by the current attitude `att`**: positive amount and `att < 0`: doubled, but cut so that `att + change <= 10`; positive and
   `att >= 0`: divided by `att / 25 + 1`; negative amount and `att > 0`: **doubled**; negative and `att <= 0`: divided by `|att| / 25 + 1`.
   (Good news counts most when the AI dislikes you, bad news most when it likes you; the attitude is pulled toward neutral.)
3. **Personality**: personality 0: negative x 3/2, positive x 3/4; personality 4: negative x 2. If `other` has race pick +0x8B3: positive x 2,
   negative / 2. (The unscaled value of step 2 is kept for the fourth component.)
4. In a war (`treaty` 4 or 5) with kind 1..9 and a negative result: only the fourth component of the pair moves (by `change / 4`, opposite signs
   on the two sides) when `other` is a human, otherwise the change is dropped. Treaty 6: nothing.
5. Without war: between two AIs after turn 10 (stardate - 35000 > 100) a positive change is doubled and a negative one divided by
   `difficulty / 2 + 1`. The attitude gets the change (clamped to -100..100), components 0..2 get the same change on both sides, component 3
   gets the unscaled value of step 2 (a negative one is divided by 4 and moves the other side oppositely). The strongest event of the turn is kept
   (`event_*`: replaced when `|change|` is larger). **Without an alliance the attitude is capped at 65.** The other side's attitude is set equal.

Event kinds seen at the call sites: 0 general (treaty upkeep, random), 5 a human colony near the AI, 10 a pact partner attacked, 12 trade, 13
research, 14 tribute, 15 ally notification (kinds 1..9 are the "bad deed" group of step 4).

**2.2 The four components.** `relation[0..2]` move together with the attitude; `relation[3]` is the threat / fear side. A *refused or
evaluated proposal* costs all four 10 (`refusal_penalty`, 0x524C3) and one component more (section 5.3). A war sets `relation[0..2]` to -200
and `relation[3]` to -130 (a pact break sets all four to -200). `relation[0]` is kept within -200..120 at the start of the AI message
step (0x50AD1).

## 3. Per-turn steps (turn-end routine 0x136B3 order: pending actions, turn begin, the AI planners, attitude drift ... messages, turn end)

| Order | Routine (0x...) | What it does | Status |
|---|---|---|---|
| 1 | `pending_actions` 1FFED | for every ordered pair of non-eliminated empires: pending 0 -> `declare_war`, 1 -> `make_peace`, 2 -> `break_treaty`; the byte becomes 0xFF | verified (oracle), (run) |
| 2 | `turn_begin` 5090C | `relax_relations`; moves `event_amount` to `last_event` and clears the event and message arrays; ticks `bond` (> 0 -> -1, both sides); a **peace treaty whose bond reached 0 ends** (treaty 0); ticks the war length counter (limited war and war, stops at 250) | verified (oracle) |
| 2a | `relax_relations` 50DAC | per pair (not in total war) and per component: `if < 0: += rnd(5)`, then `if < 50: += rnd(5)`; component 3 clamped to -200..200 | verified (oracle) |
| 3 | AI planners 252A7 | AI asks the human (53EDB), AI-AI treaties (2552D), the war planner (25DF1), peace ending (2670A), and more; section 6 | hypothesis (static) |
| 4 | `attitude_drift` 4DD6B | section 3.1 | verified (oracle) |
| 5 | AI messages to the human 4EB06 | chooses `message` per AI; section 6 | hypothesis |
| 6 | `turn_end` 4DAB2 | clears unmet pairs, `pressure_on_humans`, change notices, saves `treaty_prev`, food-deficit counter (+1 per turn with negative food, else 0), **all four components +10 (capped at 0)**, countdowns, the turns-in-contact counters | verified (oracle) |

**3.1 Attitude drift (`attitude_drift`).** (a) For every pair `i < j` with at least one AI: with 50% and `att[i][j] < -50` and `bond[i][j] > 0` a
+1 event of kind 0; a non-aggression pact: with chance `100 - att` percent a `rnd(3)` event (kind 0); trade / research treaty (flag 1): chance
`100 - att` percent, `rnd(3)` events of kind 12 / 13; an alliance: always a `rnd(5)` event; tribute 1: chance, `rnd(3)` of kind 14; tribute 2: chance,
`rnd(8)` of kind 14; attitudes above 100 are cut. (b) For every human `i` and AI `j` without an alliance whose near-colony routine finds a colony
of the human's with population above 4 and value above 100: an event of `-(population - 4 + value / 50)` of kind 5. (c) Per ordered pair: draw
`rnd(105)`; if `|att| < draw` and `rnd(4) == 1` the step is `rnd(2) - 1` (0 or 1), else 0. **Only when `last_event == 0`**: move `att`
by the step towards `attitude_target` without passing it, clamp. In a war (`treaty > 3`) an attitude above -90 becomes **-90** (both sides).
(d) `att[i][j] = att[j][i]` (the higher index's view wins), diagonal 0; two countdowns tick; mode 3 sets every pair to total war and -100.

**3.2 Pressure on humans (`pressure_on_humans`, 277CF, difficulty 3 and 4 only).** For every human a sum over its contacts: 100 per
non-aggression pact, 200 per alliance, 50 per trade treaty, 50 per research treaty (x 2/3 with the government value 3; halved at difficulty 3).
Every AI that has contact but **no** treaty of any kind with that human, and is not personality 5, likes it `sum / 100` less per turn (plus 1 with
chance `sum % 100` percent). Meaning: at the high levels a human who signs many treaties is disliked by all uninvolved AIs.

## 4. Treaty changes (all verified (oracle))

- **`declare_war(a, b)` 51078.** Marks the human sides' `contacted_flag`; only when `treaty[a][b] < 4`: clears refusal counters, `given_value`,
  `taken_value`, +0x70F; ends trade, research and tribute treaties, then the pact (`break_treaty`); `attitude_target` -10 on both sides;
  `attitude = -75 - rnd(25)` (both sides); `treaty = 4` (two AIs), else 5 (difficulty 0..2) or **6 (difficulty 3, 4)** against a human;
  `relation[0..2] = -200`, `relation[3] = -130`; pact links (0x7E4), +0x717, `bond` cleared. **verified (run)**: a pending war of the human on the
  Races screen became treaty 5 on both sides, `attitude_target` -10, `pending` 0xFF, the declarer's `contacted_flag` 1 and the victim's refusal
  counter +1 after the next turn end; the drift then showed attitude -90 (section 3.1).
- **`make_peace(a, b)` 524FB.** treaty 3 both sides, attitude +50 capped at 0 (mirrored), `bond` 30, refusals / values cleared.
- **`break_treaty(a, b)` 5138E**, only when `treaty[a][b] != 0` and the other side is not at war: marks the pair `provoked`, refusal counter up, `bond` 0;
  reputation +20 / +40 / +40 for a non-aggression pact / alliance / peace (x 3 for personality 4); every third AI with contact to either side
  and the other empire itself lose 10 `opinion` (20 for personality 4); an alliance also lowers `attitude_target` by the same amount (floor -100);
  treaty and pact links cleared; all four components of both sides -200.
- **`end_trade` 519AC, `end_research` 5175B** (flag set and the other side not at war): code 7 / 8 recorded; reputation -5 (-15 for personality 4) and, for
  each other empire, -5; attitude -(rnd(20) + rnd(20)) and `attitude_target` -rnd(20) on both sides. **`end_tribute` 51C02**: reputation -10
  (-20), attitude -(rnd(50) + rnd(50)).
- **`set_treaty(a, b, kind)` 5232E** (kind 1 or 2): both sides' `bond` grows by 1.5 x (kind 1) or 2 x (kind 2) the personality's unit from
  `temper_peace_turns` (personality value from section 5.2); `set_tribute` 52049: 2 x the unit. A peace treaty gets 30 turns.
- Pacts end by **turn count only for peace** (3): a peace treaty ends by itself when its `bond` runs out; non-aggression pacts and alliances
  stay until broken.

## 5. Answers to proposals

**5.1 Score (`answer_class` 53146, verified (oracle); verified (run), see 5.3).** For AI `a` answering human `b`:

```
s = reputation[a][b] + attitude[a][b] + opinion[a][b]  (+ opinion again for personality 4)
bias = temper_relation[personality value]   # table in docs/re/rule-tables.md; -70 for the "provoked" value 6
score = rnd(100) + s - (hardness - bias) + relation[comp][a][b]
score += +50 if b has the race pick +0x8B3, else -50 if it has +0x8B2;  +25 for pick +0x8B8;  +30 for government 3;  + b's best officer diplomacy value
class: score < -75 -> 0 (flat refusal), < -50 -> 2 (refusal), < 0 -> 1 (reluctant), else 3 (accepts)
```

Every evaluation (accepted or not) lowers all four components of the AI's view of the asker by 10 and component `comp` by a further random value
(`comp` 0 or 1: rnd(30) + 20; 2: rnd(50) + 20; 3: rnd(50) + 50). The officer value is the largest of `10 x (level + 1)` or `15 x (level + 1)` (by two officer flag bits, *hypothesis*) over the empire's
officers (callee 0xE5E09, injected in the model and in the oracle check).

**5.2 Personality value.** `temper(a, b)` (53E96) = 6 instead of 4 while `provoked[a][b] == 1`, else the personality byte. Tables by value: see
[`rule-tables.md`](rule-tables.md) section 2.1j (`temper_*`): relation bias, treaty protection turns; `reward_pct` (0x178DA4: 0 5 5 10 15 20 0)
is read by the pact-ally notification branch that is dead code in 1.31.

**5.3 Hardness per proposal (the audience answer routine 5272D, static) and a live check.** Proposal numbers: 1 non-aggression pact (hardness 75),
2 alliance (hardness computed from the war partners), 3 peace (formula over war partners, strength ratio and shared threats), 7 trade treaty
(60), 8 research treaty (40); component 0 for these. **verified (run)** (2026-12-15, start save with forced contact, pinned random state
0x38C07AB4): proposing a non-aggression pact to AI `race 2` (personality 2): the answer drew `rnd(100) = 42` and `rnd(30) = 29` (two more draws
went to the answer text), and the AI's components afterwards were `[-59, -10, -10, -10]` = -10 each plus `-(29 + 20)` on component 0, exactly as the
formula says. This corrects the earlier note that a refusal only subtracts 10 from each component (that is the fixed part).

**5.4 Helper values** (all verified (oracle), used by the planners): `strength_ratio(a, b)` (500CF) = `(power[a][b] + 1) * 100 / (power[b][a] + 1)`, at
most 800, halved for each other war a fights; `score_ratio` (50164), `upkeep_ratio` (5019E) likewise from the score and upkeep stats;
`power_trend` (51DCE), `pop_gap` (51E98, a random value of the population difference in percent, +-300), `trade_volume_ratio` (51F0F),
`trade_gap` (51FE5), `war_partners` (50028: other empires a is at war with, a human counts 2), `contacts_plus_one` (5008B),
`worst_relation` (50FDF: smallest component), `can_change_treaty` (5265E: which of proposals 0..8 are available in the current state).

## 6. AI initiative (hypothesis, static; not ported)

- **AI proposals and messages to the human** (4EB06 and 4F0DC, 4F59B, 4F694, 4FD30, 4FE25, 501CA, 2689D): per AI and human with contact the
  routine picks `message` (0x657) from the strongest event kind (`event_kind`), the AI's personality (message number base +1, +7 or +13 per
  personality), treaty state and counters. Offers (gifts of tech, BC or a treaty) are assembled by 4F93B from the relative tech level
  (`kind weight` of known techs), treasury and the personality; chances `rnd(100) <= table` use `temper_*`.
  Messages numbered 0x13..0x38 and 0x56..0x6B are dropped when either side has race pick +0x8B2 (the human never hears them).
- **AI against AI** (2552D): every `rnd(250 - 40 x difficulty) == 1` pair with `relation[0] > -31` and no war gets, from sums of attitude, personality
  and war partners, a non-aggression pact / alliance (5232E), a trade treaty (flag set when `rnd(100) + ... > 80`), a research treaty (> 110) or
  a tribute (a random `rnd(20)` gate with the strength ratio below 100). 25AD2 ends alliances whose partner is at war with an ally.
- **War planner** (25DF1, per AI, hypothesis): per other empire it builds a candidate list with kinds 0 (none), 1 (candidate) and 2 (certain):
  weights are `strength_ratio`, the personality, the chance numbers 20, 68, 113 and 22, and kind 2 comes from `relation` penalties (a
  positive `taken_value`) or an earlier plan; the plan is executed with `declare_war` (some candidates first lose pact standing via
  an `rnd` pick over the candidates, one war per turn unless nothing else is planned). Difficulty 3+ removes candidates the AI's allies already
  fight.
- **Peace** (2670A): an AI at war with b and a contact ends it with peace when `90 - 15 x difficulty - 20 x others_at_war < war length`
  (counter +0x717) and nobody else offers.
- **AI asks the human** (53EDB): per AI with no war: demands and offers (message 0x69 / 0x6A / 0x7C), with a 20-turn wait (`+0x816`).

## 7. Open points

- The planners above are described, not ported or checked; they are the next step for the remake (M8) together with the exact message
  numbers of the diplomacy archive (the entries are named by number only).
- Per-turn recovery in a war: the human-side components after one war turn read -185 (model of the routines checked here: -190 + the rnd(5) pair of
  `relax_relations`, **verified (run)** to within that random pair).
- What +0x6CF, +0x6E7, +0x757..+0x777 and +0x7DC..+0x7CC (AI plan fields) mean is left to the planner port.
