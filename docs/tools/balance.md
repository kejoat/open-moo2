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

1. plays 1200 games under the original's rules and under the recommended ones (about half an hour with 8 programs at a time; called again it goes on where it stopped),
2. prints the sum: original against recommended,
3. with `--before`, prints the recommended rules of the batch before against those of now. The games are the same, so where nothing changed they are
   equal to the last number, and a change of half a percent shows. This is the table to look at for a single change,
4. runs the guard and ends with code 1 when a number of the sum is surely more than 2 percent away from the original.

The guard names what is **outside** (the whole range beyond the limit) and what **cannot be told** with so few games; the rest is inside. It also names the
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
