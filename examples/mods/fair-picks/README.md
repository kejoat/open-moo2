# Fairer Picks: an example mod for the race picks

A mod with seventeen numbers in three tables: other prices on the sheet where you put your own race together. The idea is a try at a better
balance, not a copy of another mod. Ready-made races keep their traits, but the final score and the picks chosen again count the new prices for them too. Try it: `openmoo2-tool mod check examples/mods/fair-picks`,
then `openmoo2-tool mod pack examples/mods/fair-picks fair-picks.ommod`, copy the file into the folder `mods` and switch it on in the window Mods.
It counts from the next new game on.

A price is in picks; a negative price gives picks back.

| Number | Before | Now | What it is |
|---|---|---|---|
| `race.stat_cost.2.1`, `.2.2` | 3, 6 | 4, 7 | the two bonuses to the production |
| `race.stat_cost.7.0` | -2 | -1 | weaker ground troops give less back |
| `race.stat_cost.8.0` | -3 | -2 | weaker spies give less back |
| `race.government_cost.2` | 7 | 6 | the third government |
| `race.government_cost.3` | 6 | 7 | the fourth government |
| `race.ability_cost.3` | 6 | 7 | living under the ground |
| `race.ability_cost.12` | -4 | -3 | research by luck gives less back |
| `race.ability_cost.13` | 8 | 10 | every technology of a field |
| `race.ability_cost.14` | 10 | 11 | colonies that need not mind pollution |
| `race.ability_cost.15` | 4 | 3 | the talent for trade |
| `race.ability_cost.16` | 6 | 5 | reading minds |
| `race.ability_cost.17` | 3 | 2 | luck with events |
| `race.ability_cost.18` | 3 | 2 | seeing the whole galaxy |
| `race.ability_cost.19` | 4 | 3 | ships that start out hidden |
| `race.ability_cost.20` | 5 | 4 | the ships' way through other space |
| `race.ability_cost.21` | 4 | 3 | the born war leaders |

The numbers of a table are counted from 0 (`race.ability_cost.13` is the fourteenth ability). The order of the rows and columns is in
[`race.rules`](../../../data/rules/classic-1.31/race.rules).

Licence: that of the project, AGPL-3.0-only ([`LICENSE`](../../../LICENSE)). A mod of your own may have any licence you like.
