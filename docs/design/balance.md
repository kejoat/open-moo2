# What shifts the difficulty (#2405)

**Fixed rule (owner, 2026-12-29, S179):** every repair and change that affects the difficulty of the game is documented with its measured effect and has its row in
the section of the website for it. **Whoever adds or changes a switch that shifts the difficulty adds or renews its row in the same change.** Classic
is the original: no such switch is recommended there.

| Where | What |
|---|---|
| [`balance.json`](../../website/src/data/balance.json) | the rows, for players, in English and German |
| page `play/difficulty` of the website | built from it (`website/src/components/Balance.astro`), name and default of a switch from the register; around it, by hand, the sum of all rules |
| `difficulty` in [`fixes.json`](fix-register.md) | the mark of a switch: `shifts`, `same` or `unknown` |
| `docs/tools/balance.md` | the tool that plays the games, with the way to read its numbers |

This document holds the rule, the way of measuring and what was looked at without getting a row. The effects themselves stand only in `balance.json`.

## Add a row

1. **Measure** (next section): the switch alone, and with all other recommended ones, against the original's rules. More than 1 to 2 percent: the owner is told before it lands.
2. **Mark** the entry in the register: `"difficulty": "shifts"`. No effect found or possible: `same`. Not measured: `unknown`; the check then names it. Every switch built from 2026-12-29 on needs a mark. A rule change (`opt.*`) without an entry in the register
   needs a row, or a place in the list `looked_at` of `balance.json` when it shifts nothing or the player chooses it to get another game.
3. **Row** in `balance.json`; copy a similar one:

| Field | Meaning |
|---|---|
| `id` | the switch |
| `you` | for a person against computer players: `easier`, `harder`, `both` |
| `how` | where the numbers come from: `games` (pairs of whole games), `battles`, `test` (one made-up case), `model` (calculated), `reading` (only read in the rules) |
| `does` | what it does, one or two sentences |
| `effect` | how much, with the spread (±, 19 of 20 cases) where there is one; what is not measured says so |
| `from`, `levels` | from which turn on, and on which levels |
| `basis` | how many games or battles, and which |
| `issues` | the issues that hold the measurement |
| `coming`, `title` | only for a decided switch that is not in the program yet. The check is red as soon as the switch is there: take both out then and mark its entry |
| `title`, `recommended` | stay for a choice (`opt.*`) that stands in the register's `no_repair` list and has no entry: its name and default |

4. **Details of the switch** (`rule_options.cpp`, English and German): one sentence that says it, where the effect is felt by players. Six lines are the most; look at a picture.
5. `py -3 -I scripts/ci/check_balance.py` must end with `0 fault(s)`.
6. Does it change the sum of all recommended rules, renew "All of them together" on both pages from the newest batch.

**The check** (both server workflows, and the Python tests of `scripts/ci`) refuses a mark without a row, a row without a mark or switch, a text missing in one language, a new switch
without a mark, a new rule change that nobody has looked at, a coming switch that has come, and a switch with a row that Classic recommends. It cannot know whether a switch marked `same` really changes nothing: that is what the measurement of each batch is for.

## How it is measured

- **Pairs of whole games** (#2069): the same seed under two sets of rules, 300 turns, 2 to 13 empires, all levels, four sizes, simple and tactical battles, half of the games with a person
  whom a simple plan plays. The difference is the ratio of the sums over all games; the spread comes from the residuals (19 of 20 cases).
- **A switch is measured both ways:** alone on top of the original's rules, and added to the full recommended set. The two can differ much: the research choice costs 9 percent of the
  people alone and 6 beside the others.
- **How many games:** 1 to 2 percent of the people needs about 1000 pairs. A single level has a fifth of them, so its spread is about twice as wide: "no clear difference" there is no proof that there is none.
- **Out of reach:** 1 to 2 percent for fleet strength, wars, attacks and lost colonies; they swing too much from game to game. Battles by hand and good players are not measured.
- **A person who provokes:** the word `spies` of an arm lets eight spies sabotage every empire the person knows. Without it nobody has a reason for anger, and a switch about revenge changes nothing (1199 of 1200 games the same, #2583).
- **One event instead of the strength:** `[.secret-attacks]` compares several switches in the same games, checks that two games are the same until the first step in which a switch may act, and counts who lost which colony to whom
  (compared with the log on 2026-12-31: 346 of 346 losses). Not certain is only a planet that is freed in the last battle of a turn and settled again in the same step.
- **Rare things** (a kind of ship, a very late turn) do not show in whole games; they are measured in battles or worked out with a model, and the row says which.

**Where the numbers of the first three rows come from:** the 1200 games of the batches 154 to 156, compared step by step: original, then all recommended rules but the three (people at turn 300 +0.4 ±2.3 percent), then with
`fix.invaders.counts_less` (-1.6 ±0.6), `fix.turn.economy_step_first` (-4.7 ±1.8) and `fix.research.ai_quirks` (-5.6 ±2.1). The values by level were worked out from the same games on 2026-12-29.

**Where the other numbers come from:**

| Numbers | Source |
|---|---|
| by level (all rules together, the first three rows) and by turn (the first two) | worked out on 2026-12-29 from the kept games of 154 to 156 with the functions of `original/tools/balance.py`; its `report --only-games level=4` prints them again. Not in an issue before |
| the council, also without gifts (12 against 8 percent); the invaders that go on and when it begins | games for batch 161 (2026-12-29), comments of #2281 and #2116 |
| the strong ships | `[.keep-target-battles]`, #2299. That test prints one standard error; the row shows twice as much |
| warships ordered already | `[.rule-games]`, #1725. "Chance" in its table (`rule-options.md`) is one standard error; the row shows twice as much |
| the council as early as usual | `[.rule-games]`, #1430, table in `rule-options.md`; its levels 1 and 3 are the second and the fourth |

A ± on the page is always the range of 19 of 20 cases, about two standard errors. Look at the source before a number is taken over: older measurements often give one.

## Looked at, no row

| Switch | Why |
|---|---|
| the other seven repairs of the computer players' plans (`fix.ai.better_shield`, `design_rival`, `strong_ships` and others, #1725) | together no difference beyond chance in 144 pairs. `better_shield` alone was at its edge (5 ±4 percent fewer people) and that was gone beside the others. Table in [`rule-options.md`](rule-options.md) |
| `opt.colony.repeat_settlement_base` (#2282) | computer empires never repeat an order, so their strength does not change; read in the code, not measured |
| `fix.diplomacy.person_after_computer` (#2400) | marked `unknown`. It counts only in a game that goes on after somebody has left, whose empire the computer plays: that empire comes to like a person through treaties, which is easier for the person. Not measured |
| `fix.diplomacy.promised_war` (#2663), and `fix.diplomacy.only_own_goods` without a demand for a tribute that runs (#2661) | 200 pairs of games of 300 turns with a person played by a simple plan, all recommended rules before and after (2026-12-31): 199 the same to the last number, one goes another way from about turn 200 on; at turn 300 people, industry and research ±0.0 percent. The first only counts after two demands of a person in one turn, which that plan never makes; the result is what the first demand alone would have brought |
| `fix.events.new_owner` (#2125) | 400 pairs of games of 300 turns, all recommended rules with and without it (2026-12-30): every game the same to the last number. A colony is hardly ever conquered while a plague, a comet or a boom goes on there |
| `fix.colony.garrison_limit` (#773) | marked `unknown`. 3.1 fewer colonies in 24 pairs, one standard error 1.7: no clear difference, and nearly all of it from one of three starts |
| `opt.combat.computer_destroys_planets` | a choice, off at first; measured in `rule-options.md` ("Three rules of 2026-12-27") |
| `fix.ai.strong_ships`, also for the colonies at a star (#2586) | 400 games of 300 turns with all recommended rules, without and with this part (2026-12-30): every game the same to the last number. No colony is worth that much there |
| `fix.ai.plan_owner` (#2668) | marked `same`, on in new games since S203. 1000 pairs of games with a person who provokes everybody (2026-12-31): 973 the same to the end, colonies he lost -0.1 ±0.3 percent, beaten as often; 600 pairs for the strength: nothing beyond 0.5 percent. A planet rarely changes hands while a plan is under way |
| `opt.research.keep_surplus`, the choice of the computer empires (#2585) | the option is a choice, off at first. A computer empire prefers, among the fields within its reach, one that is nearly paid. Against the choice without the kept points, 3600 pairs of games, at turn 300: people +0.7 ±1.2 percent, production +1.5 ±3.2, research +4.4 ±2.8. The other ways, and why not: "Kept research points" below. The option itself gave them +31.8 ±9.5 percent production against a game without it (400 pairs, before this change) |
| the limit from which a large empire frightens the others (0x25C7C, #2584) | no switch. It counts colonies by the size of the galaxy, not by the stars. With three times the stars and a limit that grows with them (a trial, 240 pairs): wars and pacts of the computer empires as before, people +1.0 ±1.9 percent and production +7.8 ±4.6 at turn 300. Left as it is |
| `opt.diplomacy.small_technologies_less` (#2433) | off at first. 600 pairs of games for each kind of giver: elected in 24 to 31 percent of the councils with it, 24 to 27 without (each ±7 to 8), so no difference beyond chance; without gifts all 1200 games are the same |
| `opt.newgame.room_for_ships` | on at first, for games with many stars or empires; what it does to the difficulty was not measured |
| `opt.galaxy.*`, the picks for an own race and the other choices that are off at first | the player sets them to get another game |

## Why the research choice makes the computer empires weaker

Looked into on 2026-12-29 with a trial program (#2069, #2092). A computer empire leaves out what takes longer than 15 turns, and the dearest technology within that limit wins nearly always, because the weight of a level
grows faster (about 1.6 times) than its price (about 1.3). The original works out the turns with empire 0's research. Most late choices are made by empires that research more than empire 0, so the
fault keeps the big technologies from them, and they take several small ones that are worth more over a long game.

- **Which part:** the limit of 15 turns costs nearly all of it (people at turn 300 -7.3 ±2.0 percent of -7.9 ±1.9, without the money repair); the comparison of levels next to nothing (-0.6 ±0.5).
- **Proof:** 600 games each with the empire's own research counted as half: people +0.8 ±2.8; as double: -22.0 ±2.5.
- **It hangs on the person:** seems the person's research double to the others, the original's computer empires have 10.8 ±2.5 percent fewer people, four times 18.8 ±2.4; the repair costs 11.5 ±2.8 in the same games. So the loss holds
  for a person who researches about as much as a computer empire. Against a far better one the repair would make the game harder: a conclusion, not measured.
- **The money repair** takes exactly the pay for a list that has just run empty. A person played like a computer empire loses 7 to 10 percent of the booked money, the computer empires up to 23 at turn 300. A person with several
  items in the list loses nothing: read in the code, not measured.

**Open:** why a person's empire still had 13 ±10 percent more people on the two easiest levels without the three; a rule that brings the
difficulty back to the original's before 1.0 (#2404).

## Kept research points and the choice of the computer empires

With `opt.research.keep_surplus` a computer empire has points in hand when it chooses its next field: about 39 percent of the new price after a breakthrough, and about 72 percent when a technology from elsewhere makes it choose
again in the middle of a field (more than a third of all choices; worked out from the points in the games). Until 2026-12-31 it did not look at them (#2585). Its choice has two parts: a **limit** (only fields it can finish within
15 turns) and a **weight** (value of the technology divided by the turns). Every way to count the points was measured: computer empires at turn 300 against the choice without them, in percent, all recommended rules, option on.

| Way | Games | People | Production | Research | Taken |
|---|---|---|---|---|---|
| the same choice with other luck: what chance alone does | 1200 | +0.9 ±2.1 | +1.1 ±5.0 | +2.6 ±4.5 | |
| points off the price in both parts, the first idea | 1200 | -3.8 ±2.0 | -8.7 ±5.2 | -7.6 ±4.5 | no |
| A: points in the limit only | 1200 | -6.8 ±1.9 | -15.8 ±4.8 | -15.4 ±3.7 | no |
| B: in both parts the turns a person's window shows, so with the waiting for the chance | 1200 | +2.8 ±2.1 | +5.6 ±5.2 | +7.4 ±4.8 | no |
| C: points in the weight only | 3600 | +0.7 ±1.2 | +1.5 ±3.2 | +4.4 ±2.8 | **yes** |

- **Why the first idea and A fail: the limit.** With the kept points in it, dearer fields come within reach, and the dearest within reach wins nearly always. In the same position the mean price of the choice was 1396 instead of
  1025 with A. It is the effect of the section above: a few big technologies are worth less over a long game than several small ones. **So never put the kept points into the limit.**
- **B** makes the computer empires stronger by more than 1 to 2 percent. It is no repair of this fault but another difficulty.
- **C** does what was missing: what is nearly paid is preferred. A dear field that takes more than 15 turns at the whole price is still passed over, on purpose.
- **What C shifts:** research is higher, by 1.6 to 7.2 percent; people and production show no clear difference. By level (720 games each) only the second hardest stands out: research +8.7 ±5.2, production +7.7 ±4.3; the hardest
  has +3.2 ±4.6 and -1.4 ±5.3. One of five levels can stand out by chance.
- **The first trial** (batch 165) said -13.7 ±7.3 for research with the first idea. That was the first 400 of these games; the ones after them show less.
- **Not measured:** the option without the other recommended rules, and together with the two rules for every technology of a field.
