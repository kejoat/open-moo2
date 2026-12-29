# balance.py: do our repairs change the difficulty?

Nobody shall suddenly meet another difficulty than in the original because of our repairs and rules (#2069). This tool
measures it: a program of ours plays many whole games by itself, each game several times under other sets of rules, and
the results are compared game by game. It needs the player's data, so it runs on the owner's PC only.

| Part | Where |
|---|---|
| plays the games | the hidden test `[.balance]`, `tests/app/balance_games_test.cpp` |
| makes the list of games, compares, keeps and guards the numbers | `original/tools/balance.py` |
| our own numbers, batch by batch | [`balance.json`](balance.json) |

## For a batch: one command

```
py -3 -I local/tmp/heavy.py --light -- py -3 -I original/tools/balance.py batch local/balance/156 --program PATH/openmoo2_tests.exe --before local/balance/155
```

The program is the ordinary test program of the joined batch (`windows-checked`). The command

1. plays 1200 games under the original's rules and under the recommended ones (24 and 34 minutes with 8 programs at a time on 2026-12-28; called again it goes on where it stopped),
2. prints the sum: original against recommended,
3. with `--before`, prints the recommended rules of the batch before against those of now. The games are the same, so where nothing changed they are
   equal to the last number, and a change of half a percent shows. This is the table to look at for a single change,
4. runs the guard.

**Exit codes:** 0 = every game is there and no number is surely beyond 2 percent; 1 = at least one is; 2 = nothing can be said: a game is
missing or broken, there are fewer than 1000, a guarded measure has no number, the folder was played by another program or with another list of games, or
the kept numbers are about other switches. A sentence says which. The tool never says that all is well without the games it names. A folder belongs to one program:
`balance-run.json` in it keeps the program's SHA-256, the sets of rules, the turns and the list of games.

**What the guard says about each number:** *surely outside* (the whole range is beyond the limit), *surely inside*, *cannot be told* with so few games, or
*too rare* (less than 100 times in all games under both sets of rules). All four are counted, and all but the inside ones are named, so read them: "0 outside" does not mean "all inside".
It looks at some 50 numbers at once, so it takes a wider range than the tables show, 3.3 standard errors instead of 1.96. A single number just
outside is still worth a second look with other games: `run OTHERDIR --plan sum --first 1200 --games 1200 --turns 300`.

It also names the switches that changed since the batch kept last. `balance.py guard` alone looks at the kept numbers and ends with code 2 when the
source recommends other switches than those that were measured.

After the batch has landed, `balance.py keep local/balance/156 --batch 156` adds its numbers to `balance.json`, with the switches the program itself says
it played; commit that file. Keep the folder: the next batch is compared with it. A difference the owner has accepted stands under `accepted` in
`balance.json` (measure, turn, percent), and the guard measures from there.

## Find the switch

| Plan | Arms |
|---|---|
| `--plan sum` | `O` the original's rules, `R` the recommended ones of the Remake |
| `--plan chance` | `R`, and `D`: recommended with other luck; shows how far two games drift apart without any change |
| `--plan groups` | `O`, and for each group of switches the original's rules with that group alone |
| `--plan switches --group economy` | `O`, and each switch of the group alone |
| `--plan without` | `R`, and `R` without each group |

`--arm-list O=none X=none,+fix.ai.design_rival Y=rec,-fix.ai.design_rival` takes arms of your own. Two versions of the program:
play the same plan with both, then `report DIR154 --other DIR155 --base R --arm R`.

## The games

Game number N is always the same game: levels 0 to 4, four sizes, simple and tactical battles and "computer empires
only" or "one person" come equally often; 2 to 8 empires, and in a sixteenth of the games 9 to 13. They last 300 turns,
also when they would be over.

**The person** is seat 0. In every arm he plays the same simple plan: his colonies, research and fleets are ordered by
the planners of the original's computer players (without our repairs), with their bonus; he says yes to every offer, no
to every demand, and attacks whom he is at war with. The others treat him as a person. He plays like a computer empire,
not like a good player: the measure tells whether things get harder or easier, not how hard they are.

His orders are made by a turn inside the turn that runs only the planners' steps. The flag `idle` does the same without any step in a game without a
person: the game must stay the same to the last number (40 of 40 on 2026-12-28). Until then that inner turn left the money switch half on and lost the
job memory in every game with a person; numbers of that day from before the repair are not used here.

**The maps:** both sets of rules get the same seed, but the recommended ones hold repairs of the galaxy generator, so a game can begin on another map.
An early difference in a single game can come from that; over many maps it evens out, except for what the repairs themselves give. `--plan groups` shows their part.

## How to read the numbers

- A number is the difference of the sums over all games in percent, with the range in which it lies in 19 of 20 cases.
  Measures of the computer empires are averages over the empires the game began with; a beaten one counts as 0.
- The strength of fleets is always worked out by the original's rules, so that a switch that changes how computer
  players rate ships does not change the measure itself.
- With many numbers on a page, one in twenty has a star by chance alone. The arm `D` shows how that looks.

## What was found on 2026-12-28 (batch 154)

Differences per computer empire against the original's rules in percent, ± the range of 19 of 20 cases, 300 turns.

| Recommended rules | people T200 | T250 | T300 | production T250 | T300 | research T300 | the person's people T300 |
|---|---|---|---|---|---|---|---|
| as they were in 154 | -1.9 ±1.1 | -5.6 ±1.6 | -11.1 ±2.1 | -9 ±3 | -18 ±4 | -20 ±4 | +9 ±10 |
| without `fix.research.ai_quirks` | -1.4 ±1.2 | -3.3 ±1.7 | -5.8 ±2.2 | -8 ±3 | -9 ±4 | -12 ±4 | +10 ±9 |
| and without `fix.turn.economy_step_first` | +0.7 ±1.1 | 0.0 ±1.6 | -1.2 ±2.3 | 0 ±4 | +3 ±6 | -1 ±5 | +14 ±9 |
| and without `fix.invaders.counts_less` | +1.1 ±1.1 | +1.1 ±1.6 | +0.4 ±2.3 | +1 ±4 | +3 ±6 | -1 ±5 | +4 ±9 |

Every line is the same 1200 games (0 to 1199 of the list, 600 with a person), all whole. The first line was played by the program of 154, the other three by that of 155.

- **`fix.research.ai_quirks`** alone on the original's rules (919 games): people -9.4 ±2.4, production -16 ±4, research -20 ±5 at turn 300. It repairs two things: the
  comparison of levels costs nothing measurable, the estimate of time with each empire's own research does (a trial program, #2092). Why the right numbers make a slower game is not known.
- **`fix.turn.economy_step_first`** (1158 games of 154, with and without it, both without the research switch): people -4.8 ±1.9, production -11 ±4, money in the treasury -13 ±3 at turn 250.
  In 1.31 a colony whose list ran empty in this turn is on trade goods when the money is booked. For the computer empires such
  colonies hold industry worth 7 percent of all booked money at turn 50 and 62 percent at turn 300; with the switch 0.3 percent.
- **`fix.invaders.counts_less`** acts mostly on the two easiest levels, where a person's people count little: alone it gives him 31 ±8 percent more people at turn 300 and the computer
  empires 14 ±4 percent fewer (240 games). On the others it acts only through an empire with the pick for luck, whose weight is divided by three: +2 ±3 for the person (360 games).
- **Still open:** on the two easiest levels the person's people are +13 ±10 at turn 300 also without all three; the cause is not known.
- **155 against 154** with the recommended rules: 1030 of 1200 games the same to the last number; people 0.0 ±0.3, production +0.3 ±0.5, research 0.0 ±0.7 at turn 300.
  With the original's rules all 1200 are the same.
- **156 against 155** (played on 2026-12-29): 1198 of 1200 games the same to the last number with the recommended rules, and 1198 with the original's; people, production
  and research at turn 300 0.0 to -0.1 ±0.1. So the first line of the table holds for 156, too. What sends the four games another way was not looked for.
- **`fix.diplomacy.council_memory` and `fix.invaders.waves_go_on`** (played on 2026-12-29 with the branch of #2281, with and without both, otherwise the recommended rules): over 300 turns all 600
  games of computer empires and 583 of 600 with a person stay the same to the last number; people, production and research at turn 300 0.0 ±0.1. Over 1,000 turns (400 games) nothing changes up to
  turn 600, then the invaders that go on take their toll of everybody: people of the computer empires -0.8 ±0.5 at turn 750, -2.2 ±0.8 at 900, -3.5 ±0.9 at 1,000, production there -3.4 ±1.0.
  What the council's switch does for a person who gives gifts stands in [`rule-options.md`](../design/rule-options.md).
- A game of the Remake without any switch went exactly like one of Classic without fixes in all 24 games compared (2 to 8 empires, 300 turns).

**Not measured:** loading a game in the middle (so what `fix.invaders.tables_in_save` changes after a load), battles played by hand, a good player, talks a
person begins himself, 1 to 2 percent for fleet strength, wars, attacks and lost colonies: these swing so much from game to game that thousands of games would not be enough.
