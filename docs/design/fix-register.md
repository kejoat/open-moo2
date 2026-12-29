# Register of all bug fixes (#661)

Every repair of a fault of the original has one entry in **`website/src/data/fixes.json`**, so that each decision can be followed later, also when
switches are grouped, renamed or removed. Faults we keep, former switches and reports that turned out wrong have an entry too. The website shows
the file as the page "Bug fixes" (Remake), in English and German; nothing on that page is written by hand.

| Where | What |
|---|---|
| `website/src/data/fixes.json` | the decision: what the player sees, what is right and why, what the repair does, defaults, history |
| [`../re/original-bugs.md`](../re/original-bugs.md) and the pages it names | the research: evidence, addresses, how it was found |
| [`rule-options.md`](rule-options.md) | how a switch works in the code |

The file lies with the website's other data, because a better text then needs no server run. The program does not read it.

## Add an entry

1. Build the switch (`src/sim/src/rule_options.cpp`, [`rule-options.md`](rule-options.md)) and its row in `original-bugs.md`.
2. Copy the entry of a similar switch in `fixes.json`, change every field, and write the texts for players in both languages, without names from the game.
3. Say in `difficulty` what the switch does to the difficulty; `shifts` needs its row, see [`balance.md`](balance.md).
4. What you do not know is `null` and its name stands in `gaps`. Never guess.
5. `py -3 -I scripts/ci/check_fix_register.py --base origin/main` and `py -3 -I scripts/ci/check_balance.py` must end with `0 fault(s)`.
6. The commit names the switch's id and the issue. `"commit": null` is right at first; after the merge `--fill-commits` finds the commit by the id,
   or by the issue when its diff adds the switch; what it cannot tell for sure it names and leaves empty.

No switch? The id is `none.<area>.<name>`, the state `kept`, `open` or `refuted`.

## Change or remove a switch

Never delete an entry or an old line of its `history`: add a line with the day, what changed, why (`note`), the issue and, if there is one, the decision (`S..`).
A renamed id goes into `former`. A switch that is taken out of the program gets the state `removed` and a `reason`.

## Fields

| Field | Meaning |
|---|---|
| `id` | the switch's id (`fix.` or `opt.`), or `none.<area>.<name>`; `former`: earlier ids |
| `state` | `switch` in the program; `removed` a former switch; `kept` a known fault without a switch, on purpose or without effect; `open` a known fault, nothing decided; `refuted` no fault in a game |
| `group` | the group of the rules window (`groups` in the file, the same as `kGroups` in `rules_screen.cpp`) |
| `title` | for a switch exactly its name in the menu |
| `sees`, `when`, `right` | what the player sees, when it happens, what is right and why |
| `basis` | where "right" comes from: `help`, `manual`, `program` (the original's own code shows what was meant), `patch140` (version 1.40 does it), `judgement` (ours) |
| `repair` / `reason` | what the repair does / without a switch: why there is none |
| `play` | changes results of play: `no`, `only_then` (only where the fault would strike), `yes` (every game) |
| `difficulty` | what the switch does to the difficulty: `shifts` (needs its row in `balance.json`, [`balance.md`](balance.md)), `same` (measured or shown: no change), `unknown` (nobody has measured it). Asked of every switch built from 2026-12-29 on; older ones have it only where it is known |
| `default` | `remake` and `classic` ("Recommended"): `on`, `off`, `none` (not offered) |
| `evidence` | `mark` `verified` (running original or its own routines), `static` (only read) or `unknown`; `how` `played`, `routine`, `reading`, `patch`; `date`; `doc`; `ref` = row in `original-bugs.md`; `note` |
| `issue`, `commit`, `built` | the issue, the commit and the day of the repair: `built` is the day the commit itself carries (author date, in its own time zone), not the day the work began; an old line of the `history` keeps its day |
| `history` | lines with `date`, `event`, `issue`, and if needed `decision`, `commit`, `note` |
| `gaps` | what is not known: `basis`, `reason`, `evidence`, `evidence.date`, `history` |

`no_repair` at the top names the `opt.*` switches that repair nothing (choices for a new galaxy, a wish such as ships on AUTO that retreat); every other `opt.*` needs an entry.

## The check

`scripts/ci/check_fix_register.py` runs in both server workflows (`ci.yml`, `pages.yml`) and with the Python tests of `scripts/ci`. It refuses a switch
without an entry and an entry whose switch is gone, another name, group or default than in the program, missing texts, gaps that are not named, issues,
decisions, commits and documents that do not exist, a fix recommended in Classic that changes every game, links of `comparison.json` into nothing, and
(with `--base`) lost entries or changed lines of a history. It also refuses a repair text that says "only before a new game" for a switch that can be changed in a running
game. An issue newer than the copy in `issues.json` is only named. Commits are checked only where the whole git history is there: on the server in
`pages.yml` (by the clock or by hand), not in `ci.yml`.
