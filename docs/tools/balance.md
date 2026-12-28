# balance.py: do our repairs change the difficulty?

Nobody shall suddenly meet another difficulty than in the original because of our repairs and rules (#2069). This tool
measures it: a program of ours plays many whole games by itself, each game several times under other sets of rules, and
the results are compared game by game. It needs the player's data, so it runs on the owner's PC only.

| Part | Where |
|---|---|
| plays the games | the hidden test `[.balance]`, `tests/app/balance_games_test.cpp` |
| makes the list of games, compares, keeps and guards the numbers | `original/tools/balance.py` |
| our own numbers, batch by batch | [`balance.json`](balance.json) |

## For a batch: one command, then the guard

```
py -3 -I local/tmp/heavy.py --light -- py -3 -I original/tools/balance.py run local/tmp/TASK/sum --program PATH/openmoo2_tests.exe --games 1600 --jobs 8
py -3 -I original/tools/balance.py guard local/tmp/TASK/sum
py -3 -I original/tools/balance.py keep local/tmp/TASK/sum --batch 156
```

- `run` goes on where it stopped when it is called again. Each game stands in a file of its own.
- `guard` ends with code 1 when a number of the sum is surely more than 2 percent away from the original. It names
  every number that is **outside** (the whole range beyond the limit) or **open** (too few games to tell); what is
  surely inside is not named. It also names the switches nobody has measured since the last batch that was kept.
- A difference the owner has accepted stands under `accepted` in `balance.json` (measure, turn, percent). The guard then
  measures from there.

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
