# Espionage and sabotage (1.31) - issue #102

Own names throughout; no game texts (techs as `tech #N`, races as `race K`, messages by number). Model:
[`original/tools/espionage.py`](../../original/tools/espionage.py) (tests `original/tools/tests/test_espionage.py`); routine check against the
original: [`original/tools/oracle/check_espionage.py`](../../original/tools/oracle/check_espionage.py). Field layout of the player record:
[`formats/save.md`](formats/save.md) part 3 (#67); the per-pair diplomacy arrays and `relation_event`: [`diplomacy.md`](diplomacy.md); the tech
availability test and the tech gain: [`research.md`](research.md); spy production and upkeep: [`economy.md`](economy.md).

**Status of the facts.** *verified (oracle)* = the model equals the original's routine in the Unicorn oracle (whole eight-record player table,
leader table, colony table, value globals, registers, effect lists and random state compared, 18 checks, 3,000+ random worlds each, 2026-12-15,
1.31 EN; changing rule values of the model makes the check fail). *verified (run)* = seen in the running original (headless, edited start save,
RNG calls recorded, 2026-12-15). *hypothesis* = static reading only.

## 1. Data

Every player record holds eight bytes at **+0xE57 + o** (`spies[o]`, `o` = 0..7):

| Slot | Meaning |
|---|---|
| `spies[o]`, o != self | the empire's spies **at** empire `o`: low 6 bits = count (0..63), top 2 bits = **mode** (0 espionage, 1 sabotage, 2 hide; 3 unused) |
| `spies[self]` | the **home pool**: spies not sent anywhere; they are also the counter-espionage guard of the empire. The mode bits of this slot are unused |

The defence against an attacker is the **home pool only** (section 5); spies sitting at an empire do not defend. Other
fields: `+0xE5F` (u8, no game effect, nothing to do with spies): state of the information screen, bits 0..3 = the four graphs, bits 4..6 = its page (new
game: all graphs, page 4; [`info-screen.md`](info-screen.md)); `+0xE60` = ignore mask (bit `o` = races screen "ignore" for empire `o`, [`formats/save.md`](formats/save.md)); new game: `spies[self] = 0`,
`+0xE5F = 0x4F`, `+0xE60 = 0` (0x12983). Globals: `0x1A4E78`: per empire two s16, **attack value** (+0) and **defence value** (+2), recomputed every
turn for live empires (section 3); the empire count 0x191998; the difficulty byte 0x191CB0 (0 Tutor .. 4 Impossible); the stardate x10 0x18AFD8;
a table behind the pointer 0x1A2204 with 0x3A bytes per empire, whose s16 at +10 the AI start-up test reads: the **number of empires it has met** (contact row
+0x584; *verified (oracle)* 2026-12-24: 0, 1, 1 and 4 contacts set in a save gave 0, 1, 1 and 4 after the data pass).

**Accessors** (verified (oracle)): `spies(p, o)` 0x1026CF, `mode(p, o)` 0x1026F1, `set_count` 0x10278D (keeps the mode), `set_mode` 0x1027B5 (keeps
the count), `add_spy(p, o)` 0x10294B (count + 1, **clears the mode bits**, refuses and returns 0 beyond 63), `return_spies(a, b)` 0x1019F0 (all
spies of `a` at `b` join `a`'s pool, pool capped at 63). The variants for the current human player (0x102711, 0x102739, 0x1027D9, 0x10280D,
0x10283D, 0x102872, 0x1028D5, 0x102912, 0x102982, 0x102994, a decrement 0x1028A2 that nothing calls) do the same on the player in global 0x19199C
(five of these eleven are called, all by the races screen when it opens and when it writes the spies back; the other six by nothing, *read* 2026-12-24).

**Where spies appear and disappear**
- **Production**: a spy item of a colony's queue adds one to the **owner's home pool** (`add_spy(owner, owner)`); if the pool holds 63 the add fails and
  the item's cost is refunded (economy.md). Upkeep: the low 6 bits of all eight slots are summed into the empire's `+0xBE` (economy.md).
- **Human assignment** (the races screen;
  rows built by 0x10BA3D, written back by 0x10C88D with `set_mode` / `set_count`): the player moves spies between the pool and the other races
  and picks the mode per race (*verified (run)* 2026-12-24 for spies from the pool to an empire, [`diplomacy-screen.md`](diplomacy-screen.md), and for the mode bits,
  [`formats/save.md`](formats/save.md)). The other side sees them: the report on an empire shows how many spies it has at the viewer ([`diplomacy-report.md`](diplomacy-report.md) Part 7).
- **Lost contact** (verified (oracle), tail of the contact recalculation 0xEB192, range 0xEB3FB..0xEB4BA, after the espionage step): for every ordered
  pair (p, o) whose `contact[p][o]` is 0 after the recalculation, `trade[p][o]` and `research[p][o]` are cleared and the spies of both empires at the
  other come home (`return_spies(p, o)` and `return_spies(o, p)`). **Verified (run)**: spies sent to an empire come home at the turn end when the
  contact is gone.
- **Elimination** (0xE45FF): the eliminated empire's spy bytes are cleared and every other empire's spies at it come home.

## 2. Turn order

The espionage step `spy_turn` (0x10192B) is called once per turn at 0x1373D, after the diplomacy turn steps (0x1FFED, 0x5090C, 0x252A7, 0x4DD6B), the
AI and fleet steps and before the research and colony passes; the contact recalculation comes later (0x137A1). Inside the step:
1. **Leader hunt pass** (section 9), 0x1018A3.
2. For every empire from the last to the first that is not eliminated: store its attack and defence value (section 3) and list it.
3. Shuffle the list (`shuffle`: for i = 0..n-1 swap item i with item `i + rnd(n - i) - 1`).
4. Walk the list from the back: every AI empire (`+0x28` != 100) runs the **AI spy plan** (section 8).
5. Shuffle again; walk from the back: every empire (human too) runs the **contest** (section 5) against all empires that have spies at it.

## 3. Attack and defence values (`spy_skills` 0x100A83, verified (oracle))

`base = tech_bonus + pick(+0x8A8, s8) + 10 x pick(+0x8B8, s8)`; **tech bonus** (0x100A3E): +10 for each of `tech #43`, `#114`, `#147`, `#173` that is known
(state 3) and +5 for `tech #182`. **Attack** = base + the best **attack leader** value; **defence** = base + the best **defence leader** value +
`government value` (table by government 0..7: 0, 0, +10, +15, -10, -10, +15, +15). Leaders count when employed by the empire (`+0x3A`), status < 3
and not on a mission at the star of the blackout event (0xE1F9E). Attack leader: skill bit 0x80 of the byte at +0x27 gives 3 x (level + 1), else bit
0x40 gives 2 x (level + 1); defence leader: bit 0x02 of +0x28 gives 3 x level, else bit 0x01 gives 2 x level. Level 0..5 from the experience
(+0x24: below 60 / 150 / 300 / 500 -> 0..3, 4 from 500, 5 from 1000 with the employer's pick +0x8BD; never 5 for leader 66, 0x94951). The values are stored
as s16. Government values above 7 read past the table (never happens).

## 4. Spy strength (`spy_power` 0x101483, verified (oracle))

`n` spies count as `2n` up to 5, `n + 5` up to 10, then `15 + (n - 10) / 2` (rounded down): 0, 2, 4, ..., 10, 11, ..., 15, 15, 16, 16, 17, ... (63 spies: 41).

## 5. The contest (`spy_contest` 0x1014A4, verified (oracle), verified (run))

Run once for every empire `me`; the defender's strength is `D = spy_power(spies[me][me])` (the home pool). For each other empire `o` from the last to
the first that has `k = spies[o][me]` > 0 (none: nothing, no random numbers), `A = spy_power(k)` and two rounds of two rolls each (`rnd(100)`):

- **Round 1** (the deed): `x = r1 + attack[o] + A - (r2 + defence[me] + D)`; **+ (difficulty - 2) when `o` is an AI and `me` the human**. A roll `r1` of
  100 acts as a success for every threshold below.
  - mode **espionage**: `x >= 80` -> `steal_tech(o, me)`; `x >= 90` additionally blames a third empire (section 6).
  - mode **sabotage**: `x >= 70` -> `sabotage(o, me)`; `x >= 90` additionally blames a third empire.
  - mode **hide**: nothing.
- **Round 2** (the exposure): `y = r3 + attack[o] + A - (r4 + defence[me] + D + 20)`, +20 when the mode is hide.
  - `y >= 80` or `r3 == 100`: one of `me`'s home spies will be lost (counted, applied after the loop).
  - `y <= -80` or `r4 == 100`: **one of o's spies at `me` is killed** (`spies[o][me]` minus one) and `o` gets message 0x0A about `me`.
- After the loop: with `h` hits the home pool becomes `max(pool - h, 0)`; if it lost any, `me` gets message 0x0B with the number lost.

Reading: raw strength advantage decides the deed; weak attackers lose their spies, strong ones kill home spies (a pool of 0 loses nothing and stops
protecting). The leader skills (section 3) and the government are the only modifiers besides the race picks.

## 6. Stealing technology (`spy_steal_tech` 0x10119C, verified (oracle), verified (run))

Candidates: every `tech #t` (0..203) that the victim knows (state 3), that the thief may still get (the same availability test as trade and gift,
[`research.md`](research.md) `may_get`), whose field is not 0 and **not the field the thief is researching** (`+0x321`) and whose field cost is > 0.
One is drawn with the **field research cost as weight** (running sum, one `rnd(sum)` per candidate, the last candidate that wins its roll is kept; so
expensive fields are more likely, and later candidates replace earlier ones). If there is none, nothing happens. Otherwise: the thief gains the tech
(`player_gain_tech` 0xE4204, reported as an effect in the model), with the "blame" flag a third empire is drawn (section 7), and the victim's attitude
changes: `relation_event(-(rnd(15) + rnd(5)), other = blamed empire (or the thief), subject = victim, kind = 1 (the thief) or 2 (a blamed empire),
x1 = 0, x2 = tech)` ([`diplomacy.md`](diplomacy.md); a human victim ignores it). Two 8-byte news records (kinds 1 and 2) go to the news/message code (0xFD846):
kind 1 names thief, victim, blamed empire (0xFF = none) and the tech; kind 2 the victim, the blamed empire and the tech.

## 7. Sabotage (`spy_sabotage` 0x10130A, verified (oracle), verified (run))

Candidates: every building of every colony owned by the victim (building ids 0..48 except **9**, which is never destroyed), drawn with the **building
cost** (`+8` of the 19-byte building record at 0x176B3D) as weight, same running-sum draw. The building is removed (0x145EA called with the colony
number and the building id), then `relation_event(-(rnd(15) + rnd(5)), other = blamed empire or the saboteur, subject = victim, kind = 3 or 4,
x1 = planet, x2 = building id)` and the two news records of kinds 1 and 2 (planet and building in the last two bytes). **Verified (run)**: one
building of the victim's colony was destroyed (candidates 60 and 400 BC, the draws matched).

## 8. The blamed empire (`spy_pick_framed` 0x100BC5, verified (oracle))

For a deed of `a` against `v` (with a tech filter for steals): the candidates are the empires that are neither `a` nor `v`, have contact with both and
(steal only) do not have the stolen tech. Each candidate is put into the class "treaty of `a` with it" (0..6) and chosen inside its class by a
reservoir draw (`rnd(count) == 1`). The **most hostile class wins**: 6 (total war), 5 (war), 4 (limited war), 0 (no treaty), 1 (pact), 3 (peace), 2 (alliance).
Without a candidate nobody is blamed (the news then names the actor). A treaty value above 6 would overflow the 7 counters of the original (never happens).

## 9. Leader hunt (`spy_leader_pass` 0x1018A3 and `spy_leader_event` 0x101768, verified (oracle))

Every leader with an employer (`+0x3A` not -1) and status 0 or 1 whose skill byte `+0x26` has bit 0x02 has per turn a chance of **3 x (level + 1) per cent**
(`rnd(100) <= chance`; the original's second skill test, 2 x (level + 1), repeats the same bit and can never fire) to uncover a spy: candidates scanned
from the last empire down (not the employer `e`, not eliminated): `s`'s spies at `e` (weight = count, running sum, one `rnd(sum)`); while no such candidate
was found yet and `e` has spies at `s`, also `s`'s home pool (weight = its count) is a candidate. The pick loses one spy; `e` and `s` get message 0x0F
(spy empire, source slot, leader, employer).

## 10. The AI spy plan (`spy_ai_plan` 0x100D19, verified (oracle), verified (run))

Not for the human, not for eliminated empires, **not at difficulty 0**. All of the AI's spies (every slot, pool included) are summed into `total` and
recalled to zero (modes stay), while the largest spy force **at** it is noted separately for human empires (`maxH`) and AI empires (`maxA`).
1. **Start** (only when it has no spy at all, it has met an empire (the number at +10 of 0x1A2204) and the stardate is after 3503.0): chance of one starting spy, by
   difficulty: 4 always (it still draws `rnd(8)` when `+0x28` is not 0 and `rnd(5)` when the pick `+0x8A8` is positive); 3: `rnd(7) == 1` (only when `+0x28`
   is 0), else `rnd(25) == 1`, else (pick > 0) `rnd(6) == 1`; 2: `rnd(13) == 1` (only when `+0x28` is 0), else (pick > 0) `rnd(13) == 1`; 1 never.
2. **Home guard**: all stay home when the AI's attack value is negative; else the guard is `min(total, M)` with `M = maxH` at difficulty > 2 and
   `max(maxH, maxA)` otherwise; at most 63.
3. **Sending the rest** (`rest`): every empire `c` != self with contact and a zero countdown (`+0x806[c]`: the turns left of a promise to stop
   spying, `rnd(50) + rnd(50) + 10` when the AI says yes to that demand, one less per turn; in 1.31 always written for the first player,
   [`original-bugs.md`](original-bugs.md), *verified (oracle)* 2026-12-24, #652) gets a weight (0 when `c` has nothing the AI
   may still get): `tot` = sum of the field costs of the techs `c` knows that the AI may get; if `c` has home spies (`q`): scaled up by
   `(S + rest) / rest` (`S` = all spies others have at `c`), by `(100 - def[c]) / 100`, by `(125 - def[c]) / 100` more when `def[c] >= 25`, divided by `q` (every product and quotient is cut to 32 bits without a sign, so `def[c]` above 100 gives a
   huge weight: original-bugs Q38, *verified (oracle)* 2026-12-29, #2215);
   times `(rest - q)` when `rest > q`; plus 1. Chunks of at most 63 spies go to the empire drawn by `weighted_pick(weights)` (**the chunk replaces the
   count there, it does not add**, so a second pick of the same target overwrites: with one target 64 spies become 1, original-bugs Q33). Personality 3 puts a chunk on sabotage with `rnd(8) == 1`,
   every other chunk on espionage. When no target has weight the rest goes back to the pool (cap 63).
Verified (run): at difficulty 0 the plan does not run (poked spies stay until the contact loss); at difficulty 3 the weight draw and the chunk draw match.

## 11. Effects the model reports

`gain_tech(player, tech)` (0xE4204), `destroy_building(colony, building)` (0x145EA), `message(player, 18-byte record)` (0xEF629: kinds 0x0A about the
caught spy's target, 0x0B number of lost home spies, 0x0F leader hunt), `news(8 bytes)` (0xFD846). The oracle replaces them by recorders and compares
the lists; the relation event and the availability test run for real.

## 12. Verification

Oracle (`check_espionage.py`, `-n 3000`, seeds 11 / 12 / 13 / 21 / 22 / 23): 18 checks per random world (power, accessors, tech bonus, skills,
framed pick, steal, sabotage, contest, leader event and pass, AI plan, lost contacts, whole turn step), the whole player table, leader table, colony
table, value globals, effect lists and random state equal; coverage counters show every branch family reached (steals, sabotage, both messages, leader
messages, AI changes). `--control` (a spy-power value and a tech bonus changed) fails.

Live (headless, instance 7, edited start save, hook `rng_record.py` recording every `rnd`; the model, started at the recorded generator state of the
espionage step, reproduces the exact `(n, result)` sequence of the original's calls and the spy bytes after the turn):
- Case A (espionage, difficulty 0): 10 spies of an AI at the human with a high attack value (race pick +0x8B8 = 40): steal of `tech #109`, 22 draws, tech
  state of the thief 3 afterwards; the screen showed a spy-steals message and a defending-spy-killed message; the 10 spies sat at home after the turn
  (contact lost). A first run with pick 10 had no steal (x = 63 < 80) and matched the 14-draw sequence as well.
- Case B (sabotage): the human colony lost building 40 (weights 60 / 400); the home pool lost one spy.
- Case C (difficulty 3, AI plan with four AIs at pool 25, contact between all): 23 draws match, including the plan's weight draw.

## 13. Open

- Messages and news record kinds are numbered, their texts not documented (game texts).

## 14. C++ port (issue #128)

`sim/espionage.hpp` / `src/espionage.cpp` port `espionage.py` (pure integer, no I/O) on the player records, the leader table
(67 x 59 bytes) and the colony table as bytes. `sim/espionage_rules.hpp` reads `data/rules/classic-1.31/espionage.rules` (the
five technology bonuses and the defence value by government; the building weights of the sabotage pick are the economy
table `economy.building_cost`). What the original does with screens and messages is reported as effects (`EspEffect`: a
technology gained, news records, a building destroyed, messages; numbers only). In a turn the gained technology and the
destroyed building reach the empire and the colony at once, with every recalculation of the original, before the next spy
acts (`gain_tech`, `destroy_building`, 2026-12-19, #172; *verified* with step 21 of changed saves in the routine oracle,
`turn_steps_ref.py --change spies`); the leader on a blacked-out star is an injected lookup. Tests: `tests/sim/espionage_test.cpp` replays `diplomacy_espionage_cases.inc` (written by
`original/tools/diplomacy_unit_cases.py --part espionage`: 24 random worlds with invented records, every function of this
page and the whole turn step, with a negative control) and the data-gated `diplomacy_save_parity_test.cpp` runs the turn step
on the player's saves.

