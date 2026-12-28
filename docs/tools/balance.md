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

1. plays 1200 games under the original's rules and under the recommended ones (27 minutes with 8 programs at a time on 2026-12-28; called again it goes on where it stopped),
2. prints the sum: original against recommended,
3. with `--before`, prints the recommended rules of the batch before against those of now. The games are the same, so where nothing changed they are
   equal to the last number, and a change of half a percent shows. This is the table to look at for a single change,
4. runs the guard and ends with code 1 when a number of the sum is surely more than 2 percent away from the original.

The guard leaves out what happened less than 100 times in all games together. It names what is **outside** (the whole range beyond the limit) and what **cannot be told** with so few games; the rest is inside. It also names the
switches nobody has measured since the last batch that was kept. `balance.py guard` alone looks at the kept numbers.

After the batch has landed, `balance.py keep local/balance/156 --batch 156` adds its numbers to `balance.json`; commit that file. Keep the folder: the next batch
is compared with it. A difference the owner has accepted stands under `accepted` in `balance.json` (measure, turn, percent), and the guard measures from there.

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

## How to read the numbers

- A number is the difference of the sums over all games in percent, with the range in which it lies in 19 of 20 cases.
  Measures of the computer empires are averages over the empires the game began with; a beaten one counts as 0.
- The strength of fleets is always worked out by the original's rules, so that a switch that changes how computer
  players rate ships does not change the measure itself.
- With many numbers on a page, one in twenty has a star by chance alone. The arm `D` shows how that looks.

## What was found on 2026-12-28 (batch 154)

Differences per computer empire against the original's rules in percent, ± the range of 19 of 20 cases; 1104 games under each set of rules, 553 of them with a person.

| Recommended rules | people T200 | T250 | T300 | production T250 | T300 | research T300 | the person's people T300 |
|---|---|---|---|---|---|---|---|
| as they were in 154 | -1.6 ±1.2 | -5.6 ±1.7 | -11.1 ±2.3 | -10 ±4 | -18 ±4 | -23 ±4 | +10 ±9 |
| without `fix.research.ai_quirks` | 0.0 ±1.3 | -2.0 ±1.9 | -4.9 ±2.5 | -5 ±3 | -9 ±4 | -7 ±5 | +23 ±11 |
| and without `fix.turn.economy_step_first` | +0.8 ±1.2 | +0.1 ±1.7 | -1.3 ±2.4 | 0 ±4 | +3 ±6 | -2 ±5 | +15 ±10 |
| and without `fix.invaders.counts_less` | +1.1 ±1.2 | +1.1 ±1.7 | +0.3 ±2.4 | +1 ±4 | +4 ±6 | -2 ±5 | +5 ±9 |

- **`fix.research.ai_quirks`** repairs two things. The comparison of levels costs nothing measurable; that each empire estimates the time with its own research costs
  7 ±3 percent of the people and 17 ±6 of the production at turn 300 (a trial program, #2092). Why the right numbers make a slower game is not known.
- **`fix.turn.economy_step_first`**: in 1.31 a colony whose list ran empty in this turn is on trade goods when the money is booked. For the computer empires such
  colonies hold industry worth 7 percent of all booked money at turn 50 and 62 percent at turn 300; with the switch 0.3 percent.
- **`fix.invaders.counts_less`** acts on the two easiest levels only: alone it gives the person 27 ±12 percent more people at turn 300 and the computer empires 11 ±5 percent fewer.
- 155 against 154 with the recommended rules: people +0.1 ±0.3, production -0.1 ±0.5, research +0.3 ±0.6 at turn 300 (1104 games).
- A game of the Remake without any switch went exactly like one of Classic without fixes in all 24 games compared (2 to 8 empires, 300 turns).

**Not measured:** loading a game in the middle (so what `fix.invaders.tables_in_save` changes after a load), battles played by hand, a good player, talks a
person begins himself, 1 to 2 percent for fleet strength, wars, attacks and lost colonies: these swing so much from game to game that thousands of games would not be enough.
