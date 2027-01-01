# Diplomacy (1.31) - issues #90 and #101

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
| +0x60F | u8 | `contacted_flag` | set to 1 on the human side once the pair interacted; the first turn end also sets the human's own byte, since an empire counts as its own contact (*verified* in saves of the original of the first turns without any contact, #445) |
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
| +0x6D7 | **i8** | `reputation` | what `a` holds against `b` (or for him): raised by `break_treaty`, lowered by the ends of trade, research and tribute, by nothing else; enters every answer of `a` (section 4 "Whose opinion") |
| +0x6E7 | u8 | | kind of the last gift from that empire: the gift routine (0x53723) writes it into the record of the empire that **gets** the gift, at the index of the giver (*verified* with the arguments of its four calls, 2026-12-24, #831); tested by the answer routine (6.9) |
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
(100 = human), population +0xA6, food balance +0xB0, upkeep stat +0xB4 (s32), **technology #200** +0x1DF (3 = known; the technology states begin at +0x117. Called
"government" here until 2026-12-24, #927; the government is +0x89F and plays no part in these sums), and of the race +0x8B2 / +0x8B3 / +0x8B8 (the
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
   negative / 2. (The value before the race pick, with the personality in it, is kept for the fourth component.)
4. In a war (`treaty` 4 or 5) with kind 1..9 and a negative result: only the fourth component of the pair moves (by `change / 4`, opposite signs
   on the two sides) when `other` is a human, otherwise the change is dropped. Treaty 6: nothing.
5. Without war: between two AIs after turn 100 (stardate - 35000 > 100, one a turn) a positive change is doubled and a negative one divided by
   `difficulty / 2 + 1`. The attitude gets the change (clamped to -100..100), components 0..2 get the same change on both sides, component 3
   gets the value kept in step 3 (a negative one is divided by 4 and moves the other side oppositely). The strongest event of the turn is kept
   (`event_*`: replaced when `|change|` is larger). **Without an alliance the attitude is capped at 65.** The other side's attitude is set equal.

Event kinds seen at the call sites: 0 general (treaty upkeep, random), 5 a human colony near the AI, 10 a pact partner attacked, 12 trade, 13
research, 14 tribute, 15 ally notification (kinds 1..9 are the "bad deed" group of step 4).

**2.2 The four components.** `relation[0..2]` move together with the attitude; `relation[3]` is the threat / fear side. A *refused or
evaluated proposal* costs all four 10 (`refusal_penalty`, 0x524C3) and one component more (section 5.1). A war sets `relation[0..2]` to -200
and `relation[3]` to -130 (a pact break sets all four to -200). `relation[0]` is kept within -200..120 at the start of the AI message
step (0x50AD1).

## 3. Per-turn steps (turn-end routine 0x136B3 order: pending actions, turn begin, the AI planners, attitude drift ... messages, turn end)

| Order | Routine (0x...) | What it does | Status |
|---|---|---|---|
| 1 | `pending_actions` 1FFED | for every ordered pair of non-eliminated empires: pending 0 -> `declare_war`, 1 -> `make_peace`, 2 -> `break_treaty`; the byte becomes 0xFF | verified (oracle), (run) |
| 2 | `turn_begin` 5090C | `relax_relations`; moves `event_amount` to `last_event` and clears the event and message arrays; ticks `bond` (> 0 -> -1, both sides); a **peace treaty whose bond reached 0 ends** (treaty 0); ticks the war length counter (limited war and war, stops at 250) | verified (oracle) |
| 2a | `relax_relations` 50DAC | per pair (not in total war) and per component: `if < 0: += rnd(5)`, then `if < 50: += rnd(5)`; component 3 clamped to -200..200 | verified (oracle) |
| 3 | AI planners 252A7 | AI asks the human (53EDB, section 6.9), scare events, event reaction, AI-AI treaties (2552D), the war planner (25DF1), peace ending (2670A), the tech swap (252C5); sections 6 and 6.8 | verified (oracle), 53EDB too (part 3b) |
| 4 | `attitude_drift` 4DD6B | section 3.1 | verified (oracle) |
| 5 | AI messages to the human 4EB06 | chooses `message` per AI; sections 6.6 and 6.7 | verified (oracle), also with the war talk, wishes and offer assembly real (stand-ins only for galaxy lookups) |
| 6 | `turn_end` 4DAB2 | clears unmet pairs, `pressure_on_humans`, change notices, saves `treaty_prev`, food-deficit counter (+1 per turn with negative food, else 0), **all four components +10 (capped at 0)**, countdowns, the turns-in-contact counters | verified (oracle) |

**Total war and peace** (#2817, *read* in our port 2027-01-01, not played in the original; not while a refused ruling, mode 3, sets the views anew in every turn): step 2a leaves a pair in total war out, but step 6 still adds 10 to all four components in every turn. So
after 5 to 11 turns the computer empire talks again and the person can propose peace; only the empire's own offers stay away (the message chooser 0x4EB06 asks for a treaty other than 6).

**3.1 Attitude drift (`attitude_drift`).** (a) For every pair `i < j` with at least one AI: with 50% and `att[i][j] < -50` and `bond[i][j] > 0` a
+1 event of kind 0; a non-aggression pact: with chance `100 - att` percent a `rnd(3)` event (kind 0); trade / research treaty (flag 1): chance
`100 - att` percent, `rnd(3)` events of kind 12 / 13; an alliance: always a `rnd(5)` event; tribute 1: chance, `rnd(3)` of kind 14; tribute 2: chance,
`rnd(8)` of kind 14; attitudes above 100 are cut. (b) For every human `i` and AI `j` without an alliance whose near-colony routine finds a colony
of the human's with population above 4 and value above 100: an event of `-(population - 4 + value / 50)` of kind 5. (c) Per ordered pair: draw
`rnd(105)`; if `|att| < draw` and `rnd(4) == 1` the step is `rnd(2) - 1` (0 or 1), else 0. **Only when `last_event == 0`**: move `att`
by the step towards `attitude_target` without passing it, clamp. In a war (`treaty > 3`) an attitude above -90 becomes **-90** (both sides).
(d) `att[i][j] = att[j][i]` (the higher index's view wins), diagonal 0; two countdowns tick; mode 3 sets every pair to total war and -100.

**3.2 Pressure on humans (`pressure_on_humans`, 277CF, difficulty 3 and 4 only).** For every human a sum over its contacts: 100 per
non-aggression pact, 200 per alliance, 50 per trade treaty, 50 per research treaty (x 2/3 when the human knows technology #200; halved at difficulty 3).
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
- **`break_treaty(a, b)` 5138E**, only when `treaty[a][b] != 0` and the other side is not at war: `provoked` and the refusal counter of `b` about `a` go up, `bond` 0;
  `a`'s reputation about `b` **+20 / +40 / +40** for a non-aggression pact / alliance / peace (x 3 when `a` has personality 4); every third empire with contact to either side
  and the other empire itself lose 10 `opinion` of `a` (20 for personality 4); the end of an alliance also **raises** `attitude_target` of both by the same amount (+40, +120 for
  personality 4), because the original subtracts a negative number. Only -100 is a limit and the value is a signed byte: from 88 on (from 8 on with personality 4) it runs over
  into the negative and is cut to -100 when it lands below that. (Until 2026-12-27 this said "lowers", #1558; the model and our program had it right.) That only the lower limit is there says
  that a penalty was meant. That it was meant for the other record is a *hypothesis*: the factor 3 for character 4, who cannot stand broken treaties, fits only the one who was left. Repair: `fix.diplomacy.treaty_end_penalty` (#1568), on in the Remake.
  treaty and pact links cleared; all four components of both sides -200.
- **Whose opinion (*verified (oracle)*: writers and readers are ported and equal with other values in both directions).** Every reader of +0x6D7 takes it from the record of the one who **judges**, about the one who is judged:
  the answers to proposals (0x53146, 0x5272D), the treaties of computer pairs (0x2552D), the reaction to a deed, the war talk, the wishes (0x501CA), the vote in the council (0x16021), and the estimate of what somebody would give (0x26BBD).
  `break_treaty(a, b)` writes it into the record of `a`, who breaks, about `b`. So 1.31 makes the breaker like the one he left better, and the one who was left holds nothing against him there. A person's record is read only where a computer
  empire guesses what he would give, so for a person who breaks a treaty this value does nothing; what he feels is `attitude_target`, which is copied to both sides, as the attitude itself is one value for a pair (section 3.1 d).
- **Who counts as the breaker:** the first argument. The original also puts the **person** there when a computer empire ends the treaty or declares war because of something he did: the reaction to a deed (0x4F0DC, kinds 1 to 9; 0x4F59B), the answer to a demand (0x539D9), the
  reaction to an ended agreement (0x533F4), the statements 0x30 to 0x33, 0x39 and 0x3A when they are heard, a refused request (0x1AA0E). With kinds 10 and 11 (he has attacked) he really is the one.
- **The other agreements ask the wrong side, too** (*verified (oracle)*, the same comparison): `end_trade`, `end_research` and `end_tribute` lower +0x6D7 in the record of the first argument, about the partner and (trade, research) about every other empire, so nobody's lasting opinion of whoever ended an agreement falls. The person is the first argument here as well when a computer empire ends them, so both cases give the same bytes: the penalty lands in the person's record, which hardly anything reads, and the mood of both falls. The second argument also remembers the end as a deed of the first one: `provoked` (+0x727, for the rest of the game: with character 4 every later proposal is 90 points harder and every demand means war), the refusal counter, and +0x6DF, the treaty an empire names in the statements 0x30 to 0x38 and the reason behind the refusal 0x8B. A tribute that the second argument pays ends without any penalty. `break_treaty` lowers `opinion` (+0x7EE) in the right records, but always about the first argument. Repaired with the same switch (#1759).
- **Nothing makes +0x6D7 good again:** no gift (0x53723 changes the attitude and its target only), no new treaty, no turn step; it is 0 at the start of a game. In 1.31 only a broken treaty raises it.
- **`end_trade` 519AC, `end_research` 5175B** (flag set and the other side not at war): code 7 / 8 recorded; reputation -5 (-15 for personality 4) and, for
  each other empire, -5; attitude -(rnd(20) + rnd(20)) and `attitude_target` -rnd(20) on both sides. **`end_tribute` 51C02**: reputation -10
  (-20), attitude -(rnd(50) + rnd(50)).
- **`set_treaty(a, b, kind)` 5232E** (kind 1 or 2): both sides' `bond` grows by 1.5 x (kind 1) or 2 x (kind 2) the personality's unit from
  `temper_peace_turns` (personality value from section 5.2); `set_tribute` 52049: 2 x the unit. A peace treaty gets 30 turns.
- Pacts end by **turn count only for peace** (3): a peace treaty ends by itself when its `bond` runs out; non-aggression pacts and alliances
  stay until broken. `bond` is a byte with a sign and nothing stops it at 127: peace and a tribute with personality 4 (30 + 100) read as -126. `turn_begin` counts only values
  above 0 down and ends the peace only at 0, so it stays for ever; the war planner takes the pair for unprotected. `opinion` runs over the same way after 13 broken treaties (-120,
  then +126). Both *verified (oracle)* 2026-12-27 (400 turns; 16 broken pacts). Repair: `fix.diplomacy.counter_overflow` (#1718), on in the Remake.

## 5. Answers to proposals

**5.1 Score (`answer_class` 53146, verified (oracle); verified (run), see 5.3).** For AI `a` answering human `b`:

```
s = reputation[a][b] + attitude[a][b] + opinion[a][b]  (+ opinion again for personality 4)
bias = temper_relation[personality value]   # table in docs/re/rule-tables.md; -70 for the "provoked" value 6
score = rnd(100) + s - (hardness - bias) + relation[comp][a][b]
score += +50 if b has the race pick +0x8B3, else -50 if it has +0x8B2;  +25 for pick +0x8B8;  +30 when b knows technology #200;  + the diplomacy bonus of b's best officer
class: score < -75 -> 0 (flat refusal), < -50 -> 2 (refusal), < 0 -> 1 (reluctant), else 3 (accepts)
```

Every evaluation (accepted or not) lowers all four components of the AI's view of the asker by 10 and component `comp` by a further random value
(`comp` 0 or 1: rnd(30) + 20; 2: rnd(50) + 20; 3: rnd(50) + 50). The officer value is the largest of `10 x (level + 1)` (skill bit 0x10 of the record's word +0x26) or
`15 x (level + 1)` (bit 0x20, which goes first) over the empire's leaders of both kinds with status 0 or 1, also one who is still on his way; no other of the 64 skill bits counts
(callee 0xE5E09, *verified* oracle 2026-12-24: every bit at three levels, five states; injected in the model and in the older check).

**5.2 Personality value.** `temper(a, b)` (53E96) = 6 instead of 4 while `provoked[a][b] == 1`, else the personality byte. Tables by value: see
[`rule-tables.md`](rule-tables.md) section 2.1j (`temper_*`): relation bias, treaty protection turns; `reward_pct` (0x178DA4: 0 5 5 10 15 20 0)
is read by the pact-ally notification branch that is dead code in 1.31.

**5.3 Hardness per proposal (the audience answer routine 5272D, *verified (oracle)*, 6.9; whole audiences with it 2026-12-25, [`diplomacy-actions.md`](diplomacy-actions.md)) and a live check.** Proposal numbers: 1 non-aggression pact (hardness 75),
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

## 6. AI initiative (#101)

Model: [`original/tools/diplomacy_ai.py`](../../original/tools/diplomacy_ai.py); check: [`original/tools/oracle/check_diplomacy_ai.py`](../../original/tools/oracle/check_diplomacy_ai.py)
(*verified (oracle)* 2026-12-15: whole eight-record table, random state and, in the second pass, the argument of every draw equal for
3,000 random tables per routine and pass; negative control fails). The per-turn AI planner pass (0x252A7, between `turn_begin` and
`attitude_drift`) runs, in this order: ask of the human (0x53EDB, ported in part 3b, 6.9), scare events (0x25C7C), reaction to events (0x252D5), AI-AI
treaties (0x2552D, which ends with the alliance clean-up 0x25BC6), war planner (0x25DF1), peace ending (0x2670A); after them the tech
swap between AIs (the loop at the end of 0x252A7, entry 0x252C5; ported in part 3, 6.8). Part 3 (#110, sections 6.5 to 6.8) adds
[`original/tools/diplomacy_talk.py`](../../original/tools/diplomacy_talk.py) and its check
[`original/tools/oracle/check_diplomacy_talk.py`](../../original/tools/oracle/check_diplomacy_talk.py).

**6.1 Reaction to events (`ai_react_events`, 0x252D5, verified (oracle)).** Per ordered pair of AIs (neither human) whose strongest event
of the turn exists (`event_amount` not 0 and not 10000, `event_kind` not 0): `step` = 2 when a treaty 1..3, a trade or research treaty or a
tribute owed exists, else 1. *Bad news* (amount < 0): chance `threat_bias[personality value] - 2 x amount` percent (the table is
data 0x178CDC, see [`rule-tables.md`](rule-tables.md)); on success, or always when `step` is 2, the refusal counter `+0x71F` of the pair
grows by `step` (both sides equal); otherwise the event is forgotten (`event_kind` = 0). *Good news*: chance `2 x amount` percent to lower
the counter by 1 (at least 0, both sides), else the event is forgotten. The counter feeds the audience answers and the AI's own
messages (6.6).

**6.2 Scare events (`scare_events`, 0x25C7C, verified (oracle)).** Only on turns where `stardate - 35000` is even. For two AIs `i`, `j`
without peace or alliance, with `+0x60C` of `j` above 0 and `+0x60C` of `i` above `3 x (galaxy size + 1)`: on 1 draw in 4 an event of kind 8 about `i` on `j` with amount
`(rnd(4) x ((limit - count) / (galaxy size + 6 - difficulty)) / 3) x 4 / 2` (negative; integer division toward zero). `+0x60C` is the number of the empire's **colonies with 5 or more
people** (*verified* oracle 2026-12-24, 0xE2B31: all colonies of an empire at 4 people give 0, at 5 people their number; without its ships it stays the same). So the others mind an
empire that settles much; its fleet has no part in it. (An earlier guess here said fleet size; that is +0x5EA, the sum of `1 << hull class`.)

**6.3 AI-AI treaties (`ai_treaties`, 0x2552D, verified (oracle)).** Per ordered pair of AIs without race pick `+0x8B2`: a 1-in-
`250 - 40 x difficulty` draw, with contact, starts the check (otherwise nothing, not even the penalties below). When the pair is not
at war and `relation[0]` is at least -30, `S = reputation + attitude` plus 20 for a non-aggression pact, 40 for an alliance, 10 + 10
for a trade treaty (the original tests the trade flag twice, the research flag was probably meant) and, for each third empire `k`: 10 if
`i` is at war with `k`, 20 if `j` is, 5 if `j`'s refusal counter for `k` is above 0. Wars with humans count 50 each (`H`), wars with AIs are
counted (`W`). Three scores follow, each with a fresh `rnd(100)` and the relation bias of the personalities (data 0x178CCC):
`T1 = relation[0] + rnd + S + 50 H + bias(i) + bias(j)`: at least 200 with a non-aggression pact and `W = 0` makes an alliance, else at
least 100 without pact or alliance (a peace treaty too) makes a non-aggression pact; `T2 = relation[1] + rnd + S + bias(j)`: above 110
sets the research treaty on both sides, else above 80 the trade treaty; `T3 = relation[0] + rnd + S + bias(j) + bias(i)`: above 150, no
tribute owed, strength ratio of `i` over `j` below 100, `i`'s gross income below `j`'s and `rnd(20) <= difficulty + 1`: `i` pays tribute
kind 2 to `j` (one unused draw `rnd(4)` first) and a positive event `3 + rnd(3)` of kind 14 follows. Whether or not any of that
happened, every chosen pair then runs the alliance cascade (`ally_attacked`, 0x25AD2: allies of `i`'s ally `b` that are at war with a third
empire `k` which `i` knows and is not at war with: `i` declares war on `k`, a human `k` first gets a message record (event kind 19),
`+0x787[b]` records `k`, not `+0x787[k]`, so the statement 0x46 to a person names whatever stands there: *verified* 2026-12-29 in the running original, R250, `fix.diplomacy.right_names`) and **three** `refusal_penalty` (-30 on every component), a likely oversight of the original. At the end
`ally_conflict` (0x25BC6) cancels both alliances of an AI that is allied with `j` and with `i + 1` while `j` is at war with `i + 1` (the
original's loop never advances the second partner, which stays `i + 1`). That third empire may be a person when a computer empire has a lower number (*static*, R252, `fix.diplomacy.person_after_computer`). **verified (run)** (2026-12-15, start save, forced contact and
treaties): an AI allied with two AIs that were at war with each other lost both alliances in the next turn end (treaty 0 on both sides,
components -190 after the +10 recovery, refusal counter +1 on the partners' side).

**6.4 War planner (`war_planner`, 0x25DF1, verified (oracle)).** Per AI (while the hyperspace flux event, event slot 9, is running (state 2, 4
or 6, byte 0x192BF6), only when `+0x8BC` of the AI is 1). Per other empire `k` a plan `kind` (0 none, 1 candidate, 2 certain, 3 already at war) and a reason code; targets are
never humans (the human-target branches of the original are dead code in 1.31). In order, only for `k` without a bond (`bond < 1`) and with
`kind = 0` (unless stated):

- **A** personality 3: strength ratio at least 100 and an AI, `rnd((difficulty^2 + 1) x 30) = 1`: candidate.
- **B** `stardate mod empires = k`, ratio at least 100, contact and `+0x595`: `rnd(100) <= (-attitude - 5) / (2 x difficulty + 1)`: candidate.
- **C** `+0x60E` of the AI is 1, **D** `rnd(100) < food deficit counter (+0x7EC)`: every known AI of ratio at least 100: candidate.
- **E** `taken_value[k] > 0` (`+0x6FF`): *certain* target.
- **F** an AI `k` that a human is at war with (the human's own treaty value >= 4) is dropped (kind 0).
- **G** `stardate mod empires = k`: score `3 x bias(i) + rnd(200) + 125 + 25 x difficulty`, +50 for a non-aggression pact, +100 for an
  alliance, +200 for a peace treaty, +50 trade, +50 research, +50 / +100 for tribute 1 / 2, minus the strength ratio of every human over
  the AI when that is above 100; candidate when the AI's ratio over `k` reaches the score (16-bit arithmetic). The personality value is
  `temper(i, k)` of section 5.2 (the second argument is the remainder of the division just made, which is `k`), so an AI of personality 4
  that `k` provoked starts 270 lower and attacks far more readily. *Verified* 2026-12-19 (oracle, 1,200 random tables and whole turns; until
  then the port used the plain personality, #172).
- **H** difficulty 3 and 4: every AI that another AI is at war with is dropped.

Then every certain target gets war at once (`declare_war`; a human would first get a message record); and only when the AI is at war with
nobody (counting `+0x7C7` as a war) one random candidate (`rnd(count)`, the n-th in index order) gets war. Reason codes: 0x14 (A),
0x44 (B), 0x71 (C, D), 0x16 (E), 0x17 (G). **verified (run)** (2026-12-15, start save, pinned random state): a positive taken value
(`+0x6FF`) with contact, `+0x595` and no bond made AI 2 declare war on AI 4 in the next turn end (treaty 4 on both sides, attitude -90,
components -190 / -120 after the +10 recovery).

**6.5 Peace ending (`ai_peace`, 0x2670A, verified (oracle)).** For two AIs at (limited) war that have met: with `c` = the number of
humans the first AI is at war with (besides the other), the war ends when `90 - 15 x difficulty - 20 c` is below the war length (`+0x717`).
First comes the test whether the AI **gives up** (`peace_partner`, 0x27A3D, 6.8; the name is from the time when it was taken for the choice of a broker): -1 (human, earlier than
turn 150, or a failed roll) means a plain `make_peace(j, i)`; any other answer is the empire it surrenders to (0xE4D06, then event slot 34), and its
colonies, ships and technologies go over in the same turn (step order: [`turn-sequence.md`](turn-sequence.md)). **verified (run)** (2026-12-15): two AIs at war with war length 200
made peace in the next turn end (treaty 3 on both sides, bond 30, war length 201 from the turn-begin tick).

**6.6 AI messages to the human (`ai_messages`, 0x4EB06, verified (oracle)).** The model ports the chooser 0x4EB06
and the routines 0x4F0DC (`react_to_event`), 0x4F59B (`war_counter_message`), 0x4FE25 (`pact_event_message`), 0x2689D and 0x4FD30
(`ally_war_message`, `ally_peace_message`); whole table, random state, the order and arguments of the stand-in calls and the draw
arguments are equal in the oracle check of part 2 (`check_diplomacy_ai.py`, with the offer assembly 0x4F93B, the offer queue 0x54CC0, the war-time talk
0x4F694 and the AI's own wishes 0x501CA as stand-ins). Part 3 ported those (6.7) and checks the chooser again with all of them real
(`check_diplomacy_talk.py`, case `messages`: only the offer queue and three galaxy lookups are replaced).
Per AI `i` and human `j` that have met, with no message queued yet (`message` = 0) and not both at total war after total war:

- **Total-war mode** (0x1920E2 = 3): event kinds 1..11 give message 0x7B with chance `|amount / 10|` percent.
- **Otherwise** by the strongest event kind: 1..9 go to `react_to_event`; 10 and 11 start a war on the human (message 0x50 / 0x51, or
  0x42 for the unprovoked personality 4 that has a pact, alliance, trade or research treaty: it also sets the provoked flag on both
  sides); 12..16 go to `pact_event_message` (chance 3 percent, 10 for 15, 20 for 16: messages 0x59, 0x5A, 0x5B, 0x5D / 0x5E / 0x5C and
  0x60 / 0x5F); 17 gives message `personality + 1`; 18 gives `personality + 7` (the AI dislikes the human and is not at war) or
  `personality + 13`; 19 gives 0x46; 20 -> 0x6C, 21 -> 0x52, 22 -> 0x50, 23 -> 0x6F. With nothing chosen and the pair at war: war talk
  (0x4F694); then `ally_peace_message` and `ally_war_message` (an ally's war, chance 1 in 10 each; 0x56 and 0x46, the second declares
  war) and the AI's own wishes (0x501CA: messages 0x61..0x64 and 0x7D).
- Message numbers 0x13..0x38, 0x56..0x6B and 0x7C, 0x7D are dropped (both sides) when either empire has race pick `+0x8B2`.
- `react_to_event`: `x = |2 x amount| - relation bias - reputation - opinion` (plus |attitude| when negative; 100 for the "planned war"
  event kind 9); three chances `x`, `x / 2`, `x / 4` percent each raise the refusal counter. Counter 3 (or 2 without a treaty): a stored
  war target is remembered or, with a power ratio above 66 percent, war is declared (message `kind + 0x38`); counter 1: message `kind +
  0x12` (`+ 0x26` with a treaty); counter 2 with a treaty: a chance by personality (`offer_chance`, data 0x178D54) to make an offer
  (message `kind + 0x1B`), else all treaties are broken (`kind + 0x2F`). The provoked personality declares war on the human at counter >= 1
  with a treaty (message 0x42).
- The messages themselves are texts of the diplomacy archive (numbers only here); what the AI offers is decided by the offer assembly
  (6.7).

**6.7 Offers, war talk and wishes (part 3, #110; all verified (oracle) 2026-12-15: whole table, random state and draw arguments).**

- **Offer assembly `build_offer` (0x4F93B)**: `(taker, giver, level, treaty ok; stack: tech ok, BC ok, system ok)`, level 1..10 (clamped, 0 = nothing).
  Four kinds can be offered: *treaty* (only level <= 6; the treaty byte 0x193584 = 2 from level 3, else 1), *BC* (upkeep of the taker x 10 x level, at
  most the giver's treasury, rounded down to tens below 100 and hundreds above, at most 32000; the level must not exceed treasury / upkeep / 10, at most 10),
  *system* (level >= 6; one injected lookup for the system, one for its fitness) and *tech*: the techs the giver knows, valued by the AI value routine of
  the taker ([`research.md`](research.md) 4.2), sorted by value (the C library sort, ties in its order), usable when the level does not exceed the
  ratio of the best research tiers (10 when the giver's best tier is at least the taker's, else 10 x giver / taker, at least 1). The choice among the
  allowed kinds draws rnd(3) for the system, rnd(3) for the tech, rnd(2) for the treaty (a draw of 1, or no other kind left, picks it), else BC. The tech is
  position `count - 1 - (count x level / ratio + rnd(3) - 2)` of the sorted list, clamped. Results go to four globals (0x193580 BC word, 0x193582 system word,
  0x193584 treaty byte, 0x193587 tech byte) that the callers copy into the record.
- **War talk `war_talk` (0x4F694)**, called while an AI is at war with a human: needs the war length counter (+0x717) >= 10. Score `e` = 5 x (the AI's war partners -
  the human's) + strength ratio / 10 - 10 + 40 x (systems with an AI fleet that the human sees) - 20 x (systems with a human fleet that the AI sees) + byte +0x7EE +
  reputation / 2 + trade volume ratio / 10 - personality bias / 5 + 20 x (for every third empire: its systems that the human sees). The chance to talk is
  (counter - 9) / sqrt(e + 3) percent for e >= 0 and -e x (counter - 9) percent (16 bit) below; if rnd(100) is above it nothing happens and the counter stays.
  Then e < -10: an offer is built from the human's side at level (-e - 10) / 5 + 2 (message 0x55 and the offer queued when it works, else 0x53);
  e > 10: an offer from the AI at level (e - 10) / 5 + 2 (0x54 and queued, else 0x53); otherwise 0x53. The counter is reset in all three cases.
- **Wishes `ai_wish` (0x501CA)**, from the message chooser when nothing else was chosen, not at war: first the **gate** (0x2736E): score
  10 - relation0 / 20 - reputation / 20 + attitude / 20 - officer / 15 + 3 x (+0x827) + 4 x difficulty - personality bias / 5, minus 4 / 8 when the other side
  has a pact / an alliance with the AI, minus 5 when the other knows technology #200, clamped to 0..40; the wish is voiced when rnd(100) <= (+0x817 wish pressure) /
  (score^2 / 50 + 1). Then three draws of rnd(20), each can set the wish, the last one stays: 1..5 tech swap offer, 6..9 request for a non-aggression pact (only without any treaty),
  10..12 trade (attitude >= 0, none yet), 13..15 research treaty (attitude >= 0, none yet), 16..18 the pact becomes an alliance, 19..20 (not allied, 1 in 3,
  attitude >= 0) a wish that has no handler. Outcomes: the request for a pact (message 0x61) and for an alliance (0x62) come when rnd(500 - 50 x difficulty + 2 x
  bias) (350 for the alliance) is at least the strength ratio; trade (0x63) and research treaty (0x64) when ratio + 1 + 50 x difficulty - 2 x bias (16 bit, minus 25 with a
  pact, 50 with an alliance) is at most rnd(300) (ratio = upkeep of the AI x 100 / (the other's upkeep + 1), resp. the same with the empire scores); the tech swap
  offer (`gift_tech`, 0x2720F, message 0x65): the AI picks one of the better half of the techs the other knows (value x 2, one draw), asks value x willingness / 100
  (0x26FBA: a draw 1..150 + reputation - 25 x difficulty + 50 (pick +0x8B3) + 50 (technology #200) + bias; positive: +100, negative: 10000 / (100 - v)) and only
  offers when it has a tech that the other values at most at that price (price in +0x78F, tech in +0x7AF). A trade wish that fails tries an offer about a third
  empire (message 0x7D, BC word / tech byte / third empire in +0x7CC / +0x7DC / +0x7E4): candidates are met by both, not at war with the other, disliked
  (attitude <= -50), with the AI's war counter against them >= 20 and a positive +0x6EF value larger than theirs; the original then divides the +0x6EF values of the record
  **after the last empire** (a stray register holds the loop end instead of the chosen empire), so the level is `+0x6EF[n] / (+0x6EF[n] + 1)` of that empty slot, at most 6.
  With eight empires the slot is not empty: its word is +0x6FF of empire 0 (R138, `original-bugs.md`).
  Every wish path ends by clearing the wish pressure (+0x817) of both sides (0x27507).

**6.8 Tech swap and peace partner (part 3, #110; verified (oracle) 2026-12-15).**

- **Tech swap (0x252C5)**: for each AI i (not human, no race pick +0x8B2) on the turn where `stardate mod empires = i`, and every other AI j (without that pick too) that i has met: with
  rnd(100) < attitude + 50 and then rnd(4) <= difficulty both give the other the **most valuable** tech that they have and the other lacks and may get; the
  value is the cost of the tech's research field (x 1000 for techs of kind 0x27), higher wins, equal values keep the first; both sides need one. The gain routine is the
  research model's. **verified (run)** (2026-12-15, start save, difficulty poked to 4, attitude 0x7F, contact and one tech per AI poked): AIs 1 and 2 (stardate 35001 mod 5 = 1)
  swapped their techs in the next turn end; the pair 3/4 did not (not their index).
- **To whom an AI surrenders, `peace_partner` (0x27A3D)**: -1 for humans and before turn 150 (stardate - 35000 < 150). Two ratios: the AI's population in percent of the largest other
  population, and its mean power value about the empires it knows in percent of it; when either is below 26 the score starts at 5 and is scaled by (26 - ratio) / 12
  per ratio; the other score is s^2 x 100 / (pop + s)^2 with s = the sum of +0x6FF of the AI (16 bit); the larger counts. The AI gives up only when rnd(100) is not
  above the score: to the largest-population AI it has met, not at war with it, no human, and allowed by 0xE4CD2: the AI itself has not surrendered yet (its own +0xE72 is
  -1) and the other one has not surrendered to it. An empire that has given up to a third one can still be chosen. (*Verified* oracle 2026-12-24: 16 pairs of values; the vote at
  the council, +0xE71, plays no part); then fall-backs that look for a *smaller* population starting from 0 (so only a negative one could win; kept) and, on difficulty below 3, the largest of all it has met.

**6.9 The AI asks the human; the audience answer (part 3b, #110; verified (oracle) 2026-12-15).** Model: `ai_ask_human` (0x53EDB) with its helper
`ask_choice` (0x544A1), and `audience_answer` (0x5272D), all in `diplomacy_talk.py`. Check: `check_diplomacy_talk.py`, cases `ask`, `askall`, `audience`
(2,500 random tables per routine in the real and the biased-generator pass, 0 mismatches: whole table, random state, stand-in calls, draw arguments; negative
control fails). Stand-ins: the colony value sum of an empire (0xE5B17), the star overlap count (0xDCB47), plus those of 6.7. The helper 0x524FB is
`make_peace`, 0x54CC0 the offer queue.

- `ask_choice(a, h)` (0x544A1): the score of AI `a` about human `h` starts with attitude / 5 (attitude >= 50) or / 10, and adds: refusal pressure (refusals x -10 /
  `threat_cap` of the personality, only with a reason byte +0x6CF set), a "no" mood that sets -150 (flag +0x60E with control byte 2, or more population than half the
  human's colony sum; personality 3 with rnd(200) <= difficulty + 1; rnd(100) below the food-deficit counter +0x7EC; personality 0 with rnd(400) <= star overlap),
  personality 1 with a stored war memory (+0x857 >= 200, target +0x837 set, strength ratio >= 100): -memory / 20, byte +0x7EE x 3 / 5, -ratio / 40 when the **AI** is far
  stronger than the human (its strength ratio over the human >= 300) or has no population itself (not personality 5; until 2026-12-27 this named the human as the stronger one, #1558), -10 when the AI is the largest of at most two AIs (or the only one), a turn-statistics comparison from turn 100
  (the human's growth over the last 40 turns above the AI's: -(difference) / 2; the turn is the place in a list of 350 that starts anew when full, so from place 350 on the routine reads the building list behind it, later the spies, against place 309: *verified (oracle)* 2026-12-27, repair `fix.diplomacy.growth_after_350`, #1717), +10 / +20 for a non-aggression pact / alliance, a personality column (data 0x179080: -10 -5
  -3 0 20 20 -10), +5 / +10 for the human's technology #200 / race pick +0x8B3, the human's best officer, +15, minus difficulty. The chance to speak is `counter / sqrt(s^3 + 5)`
  (s >= 0; counter +0x88F = turns since the last exchange) or `counter x -s` (16 bit), 0 with a treaty and personality value 4; a level is drawn (rnd(3) + ratio / 40 - 1, at least 1)
  and checked with the offer assembly (all four parts allowed, treaty flag 1; level 0 when it builds nothing). Returns 0 when `rnd(100)` exceeds the chance or the counter is below 10; with
  `rnd(16)` + difficulty < 16, level > 0 and the score not at the -150 floor: kind 4 (the AI has the largest population, mode word 1, level > 3, rnd(4) <= 3), else (0 when either side has
  race pick +0x8B2) kind 1 when `rnd(4)` <= sqrt(level + 4), else 3; otherwise kind 2. It also gives a limit (200, 100 for the personality-3 mood, 150) and a reason code.
- **Several humans:** `ai_ask_human` calls `ask_choice` for all of them first, and each call builds an offer in the same four globals; the messages and offers are written afterwards, so every
  human gets the offer built for the last one (*verified (oracle)* 2026-12-27: of 2,295 technologies demanded of two humans 1,147 were unknown to the one asked; repair `fix.diplomacy.only_own_goods`, #1714).
- `ai_ask_human` (0x53EDB): for each living AI without a plan (+0x7C7 = -1) and at war with no human: clears the empty war memories, then asks `ask_choice` about every human it has met,
  is not at war with, and with no treaty state 1..3 in the previous turn. Per human: with a bond (+0x72F) the AI only goes on with the chance of table 0x179070 (7 10 1 1 0 0 5),
  else it waits 20 + rnd(20) turns (+0x816). Kind 2 (not personality value 4): clears both exchange counters; with no memory or memory value <= limit the AI waits and, when at war with other AIs,
  makes peace with all of them if rnd(4) < difficulty; else with memory counter > 0 the stored target becomes the plan (+0x7C7, reason +0x7C9), it waits 20 + rnd(20) and makes peace with
  all AIs it fights. Kinds 1, 3, 4: message 0x6A (reason stored in +0x887, wait 21..40) / 0x69 (wait 11..30) / 0x7C (+0x7CB = the human, wait 21..40), event amount 10000, event kind 0,
  the offer queued. An AI that has a plan or fights a human only counts down: with timer 0 the plan is dropped.
  So a plan made in step 44 (`war_counter_message`, which starts no wait) is gone in the next step 9 unless an earlier wait still runs: *verified (oracle)* 2026-12-30,
  [`check_secret_plan.py`](../../original/tools/oracle/check_secret_plan.py), original-bugs Q42, `fix.ai.revenge_plan` (#2583).
  `fix.ai.plan_owner` lets the [fleet planner](ai-fleet-planner.md) drop a plan in step 14 when
  the target empire loses the colony (Q43). The wait stays as it is. Step 9 next turn sees no plan unless a new one was made.
- `audience_answer(a, h, proposal)` (0x5272D): proposals 1 pact (hardness 75, comp 0), 2 alliance (reputation + 125; class 0 while attitude < 50), 3 peace (hardness = 25 x partners of the human
  - 25 x partners of the AI + 100 + (strength ratio - 100) / 2 + 100 x systems the AI has seen of the human - 50 x the reverse - byte +0x7EE - reputation - trade ratio - war length + 9 + attitude, 16 bit;
  class 0 while the war is shorter than 10), 7 trade (60), 8 research (40); other numbers give nothing (class 0, out kind 0). Class 0: up to four chances of 1 in 4 for the messages 0x8B
  (+0x6DF set), 0x8C (personality 4 with +0x727), 0x8D (+0x7EE set), 0x8D + (+0x6CF), else 0x8A. Class 3: with rnd(3) = 1 and an alliance 0x88 (not for proposals 2 and 3), with rnd(4) = 1 and the human's
  byte +0x6E7 about the AI 0x89 (thanks for a gift; a gift of the human does not set it, it marks the AI's record: 0 of 400 accepted proposals, #831), else 0x83 / 0x84 / 0x87 / 0x85 / 0x86 for 1 / 2 / 3 / 7 / 8. Classes 1 and 2: trade gives class 0 without a message, research class 0 with 0x8A; the others try a counter-offer (level 4, 8 for class 2; pact with
  rnd(2) = 1, alliance with rnd(4) = 1, peace always; offer assembly without systems for 1 / 2, all four parts for 3) and give reply 0xAA with the offer (out kind 3 treaty, 1 BC, 2 system, 4 tech: every
  part present is queued, the last one stays in the out kind), or class 0 with 0x8A when nothing could be built.
- When 0x4EB06 runs: the end-of-turn routine 0x136B3 (the 40-odd steps of a turn) calls the planners 0x252A7 early and the chooser 0x4EB06 after the economy and event steps, followed by the diplomacy turn end 0x4DAB2:
  once per turn for every AI that has met a human and has no message queued. 0x53EDB is the first step of 0x252A7; 0x5272D is called by the audience screen routine (0x19997) when the human proposes.
  *Contact is recomputed first* (#125, **verified (run)** 2026-12-15): the contact bytes (+0x584) are cleared and set again from colony range by a routine (0xEB192) that runs two steps before the chooser
  (after the planners and the economy steps), and the chooser skips every pair without contact. Contact poked before the turn is therefore wiped (a live run with poked contact and pressure 32767 / 1000 / 5000 / 300 never reached the wish path,
  the pressure stayed unchanged), and the start save has no colonies in range. The model, gate included, was right. With the contact bytes of the human pairs set by a stub at the chooser entry (after the recomputation) the wish path runs.
  **Live cases** (headless, start save, human 0, treaty none, attitude 32, difficulty 0, random state pinned at the turn start; whole player table and random state at the chooser exit equal to the model run on the entry snapshot: 0 differing bytes,
  `original/tools/turncmp/wish_live.py`): (a) pressure 32767 for all four AIs: the gate passed four times, all four pressures reset, AI 4 voiced a research treaty wish (message 0x64), the others no wish;
  (b) pressures 1000 / 5000 / 5000 / 300: AIs 1..3 passed the gate (pressure reset, no message), AI 4 (300) failed it (pressure unchanged).
  **Scripted audience case** (**verified (run)** 2026-12-15, start save, contact and `+0x595` poked on the human pairs before opening the races screen, pointer script: RACES, AUDIENCE, the portrait of AI `race 2`, Propose Treaty, Trade Treaty; random state 0x38C07AB4):
  the model's `audience_answer(a = 2, h = 0, proposal 7)` gives class 3 (accepted) and changes in the AI's record exactly the bytes the live game changed there (the component pair of `answer_class`, equal values); the caller then set the trade flags of both sides (+0x62F / +0x631). The model's answer used 4 generator steps, the live
  game 6 (the two more go to the reply text). The same audience opens only with a first AUDIENCE click and then the portrait (a second AUDIENCE click toggles it off).

- The screen of the RACES button and the audience flow (menu, scene, answers) are described in [`diplomacy-screen.md`](diplomacy-screen.md) (#186).

## 7. Open points

- Ported in part 3b: 0x53EDB, 0x544A1 and 0x5272D (6.9). The galaxy lookups the offers use are injected stand-ins in that check; the C++ turn has the real ones (`diplomacy_galaxy.cpp`, *verified* 2026-12-19 inside whole turns of changed saves, `turn_steps_ref.py --change talks`, #172): 0xDBDB8 = systems where the one has a warship in orbit or on the way and the other a colony; 0xE5BE3 = a star the giver may hand over (0xE4A09, the ranges of allies count), sorted by the giver's population there, drawn among the upper or the lower half; 0xE5B17 = the sum of the population maxima of the colonies; 0xDCB47 = +5 per star where both have a colony, +1 per other star of the one in the supply range of the other.
  The original's C library sort runs segment-register moves that the emulator does not execute, so the check replaces it by the ported library sort (`galaxygen.watcom_qsort`, verified there against
  recorded games) on both sides.
- Live wishes: reached once the contact bytes are set after the contact recomputation (6.9, #125); the offer assembly and the wish outcomes besides the research treaty wish are still checked in the emulator only.
- Per-turn recovery in a war: the human-side components after one war turn read -185 (model of the routines checked here: -190 + the rnd(5) pair of
  `relax_relations`, **verified (run)** to within that random pair).
- What +0x6CF, +0x757..+0x777, +0x7DC..+0x7CC (AI plan fields) and +0x60C / +0x60E mean beyond the way the planners use them.

## 8. C++ port (issue #128)

The three models are implemented in `src/sim` (pure integer, no I/O) on the eight player records as bytes
(`sim/record_table.hpp`), so every byte can be compared with the models:

| File | Content |
|---|---|
| `sim/diplomacy_rules.hpp`, `src/diplomacy_rules.cpp` | `DiplomacyRules`: the personality tables (relation bias, threat bias, tracked threats, offer chance, break-peace chance, ask bias, treaty protection unit), the race-pair start attitudes and the wish start values, read from `data/rules/classic-1.31/diplomacy.rules` and validated |
| `sim/diplomacy.hpp`, `src/diplomacy.cpp` | `Diplomacy`: the helpers (5.4), `relation_event` (2), the treaty changes (4), the turn steps `pending_actions`, `turn_begin`, `turn_start`, `attitude_drift`, `pressure_on_humans`, the answer class (5.1) and the new-game set-up |
| `src/diplomacy_ai.cpp` | the AI initiative of section 6: event reactions, scare events, AI-AI treaties, alliance cascade, peace ending, war planner, the messages to the human, `ai_planners` |
| `src/diplomacy_talk.cpp` | sections 6.7 to 6.9: tech swap, peace partner, offer assembly, war talk, wishes, the ask of the human, the audience answer |

What needs the galaxy tables (a colony near an AI, systems seen, a system to offer, the colony value sum, the star overlap,
the officer value) is injected through `DiplomacyHooks`; an unset hook answers 0 or nothing. The messages are numbers only.
The C library sort of the offer lists is `src/watcom_sort.hpp` (the same algorithm as the galaxy generator's). Quirks of the
original that the model keeps are kept (the trade flag tested twice, the stray register of the third-empire offer, the
unadvanced second partner of the alliance clean-up). A research call that the original would not leave (a gain that never
ends) sets `Diplomacy::failed()`.

**Tests.** `tests/sim/diplomacy_test.cpp` (core), `diplomacy_ai_test.cpp`, `diplomacy_talk_test.cpp` replay generated cases
(`diplomacy_core_cases.inc`, `diplomacy_ai_cases.inc`, `diplomacy_talk_cases.inc`, written by
`original/tools/diplomacy_unit_cases.py` from the models: random worlds of 2 to 6 empires with invented records and the
answers of the galaxy lookups as a table of numbers, plus worlds built for the rare branches; each operation carries the
result, the generator state, the changed record bytes and the queued offers) and have negative controls (a changed rule
value makes the cases fail). Data-gated (`tests/sim/diplomacy_save_parity_test.cpp`): `original/tools/diplomacy_save_cases.py
--save-dir DIR --out FILE` writes, for every 1.31 save, the model's result of the diplomacy turn (pending actions, turn begin,
AI planners, attitude drift, AI messages, turn start) and of the espionage step; `OPENMOO2_DIPLOMACY_CASES=FILE
MOO2_SAVE_DIR=DIR` runs the C++ port on the same saves.

