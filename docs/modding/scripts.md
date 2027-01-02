# Scripts for campaigns

[Deutsch](scripts.de.md)

A campaign says what happens with goals and events in `campaign.json`. That is enough for most stories. A **script** is for the rest: when something has to be
calculated, or hangs on more things than a condition can say. It is one text file in the language [Lua](https://www.lua.org/manual/5.5/) (version 5.5).
This page is about the scripts of campaigns, which are only in the Remake.
A mod can have a script, too: [`package.md`](package.md) "Script" says what is different there, and how to cut it into several files stands [below](#in-a-mod-several-files).

You need a campaign that runs ([start here](../campaign-first.md)), a text editor and `openmoo2-tool`.

## A first script

**1. The file.** Make the folder `script` in the folder of your campaign and in it the file `main.lua`:

```lua
on("turn_end", function(event)
  if event.turn == 5 and game.treasury("you") < 100 then
    act.give_money("you", 250)
    act.message("story.help")
  end
end)
```

**2. Its name in `campaign.json`,** beside `variables`:

```json
"script": "script/main.lua",
```

The name is always this one. The text `story.help` stands in `text/en.json`, like every text of your campaign. `"you"` is the `id` that the human has in
`empires` of your map, as in [the first campaign](../campaign-first.md); write the one your map has.

**3. Check it.**

```
openmoo2-tool campaign check my-campaign
```

It says what is wrong, with file and line. It also tries your script without a game: every function, on every map, with made-up answers, in a few turns (at most
16: 1, 20, 100 and the numbers of your script, those on a line with `turn` first; the check says when it left numbers out), and a battle also without a place or a side. So most misspelt names come out at once. Code behind
certain answers may stay untried: play it, too.

**4. Play it.**

```
openmoo2 --campaign my-campaign
```

A finished example: [`the-ledger`](../design/campaign-format/the-ledger), a bank that lends money and wants a tenth of the treasury back every ten turns.

## How it works

- `on(name, function)` says at which moment a function of yours is called. Once for each moment, outside of all functions.
- `game.…` **asks** something. `act.…` **orders** something.
- **Orders come after your function.** They are collected and carried out when it has ended well. So a question behind an order still gives the old value: after
  `act.add("debt", 10)`, `game.counter("debt")` is what it was before.
- **Nothing is remembered.** Every call starts anew, a `local` of your script does not last until the next one. What has to last is a flag or a counter
  of `campaign.json` (`variables`). They are in the save, so a loaded game goes on in the same way.
- **One mistake ends the script** for this map. What the function had ordered up to then does not happen. The player is told in one sentence, and the game goes
  on without the script. So that nobody is stuck on a map whose goals only the script could reach, the map can then also be won like a normal game. The next map begins with
  the script again.
- **One file for the whole campaign.** `game.map()` says which map is played.

## The moments

Your function gets a table, here called `event`. A field that has no value is missing (`nil`).

| Name | When | Fields |
|---|---|---|
| `turn_start` | before the player's orders of a turn; the first one before turn 1 | `turn` |
| `battle_start` | before a battle, also one between two others | `turn`, `place`, `attacker`, `defender` |
| `battle_round` | for each round of a battle, 30 at most. They are told one after the other when the battle is over | the same and `round` |
| `goal_reached` | a goal of the campaign was reached | `turn`, `goal` |
| `turn_end` | after the turn, when the goals have been looked at | `turn` |

- `place` is missing when the star is none of your `places`; `attacker` and `defender` are missing for monsters, the invaders and empires you did not name.
- **During a battle** only flags and counters change at once. Every other order waits for the end of the turn and is carried out before the goals are
  looked at. A script cannot change how a battle goes.
- What your own order causes is not told to you: a goal that you end with `act.end_goal` brings no `goal_reached`.
- Two more are not told: a goal that an answer in a talk has ended brings no `goal_reached`, and the first turn after the player
  chose to play on after the victory brings no `turn_start`.
- When the battles of a turn have used half of what a script may do in a turn, no more of them are told. So enough is left for the end of the turn.

## What a script can ask

`who` and `whom` are the ids of empires on this map, `place` one of its places, the others as they stand in `campaign.json`. Numbers of buildings, technologies
and leaders are the same as in the conditions and effects. A wrong name is a mistake and ends the script.

| Question | Answer |
|---|---|
| `game.turn()` | the number of the turn, from 1 |
| `game.map()` | the id of the map that is played |
| `game.difficulty()` | `"easy"`, `"normal"` or `"hard"` |
| `game.flag(variable)` | a flag: `true` or `false` |
| `game.counter(variable)` | a counter: a whole number |
| `game.goal_state(goal)` | `"open"`, `"reached"` or `"failed"`; `"failed"` as well when the player's choices at the start have taken the goal away |
| `game.eliminated(who)` | whether the empire is out of the game |
| `game.treasury(who)` | BC in store, below 0 for debts |
| `game.income(who)` | BC per turn |
| `game.colonies(who)` | how many colonies; outposts do not count |
| `game.population(who)` | the people of all colonies, in units |
| `game.systems(who)` | how many stars are under its control |
| `game.fleet_strength(who)` | the size of its fleet as the history graph counts it: 20 for the smallest hull, twice as much for each larger one |
| `game.owns_star(who, place)` | whether the star is under its control |
| `game.explored(who, place)` | whether it has seen the star |
| `game.ships_at(who, place)` | how many of its ships are in orbit there |
| `game.buildings(who, number)` | how many of its colonies have this building |
| `game.has_technology(who, number)` | whether it knows the technology |
| `game.has_leader(who, number)` | whether the leader serves it |
| `game.in_contact(who, whom)` | whether the two know each other |
| `game.at_war(who, whom)` | whether they are at war |
| `game.treaty(who, whom)` | `"alliance"`, `"non_aggression"`, `"trade"`, `"research"` or `"none"`: the first of these that they have |

## What a script can order

An order gives `true`, or `false` and a reason when the game refuses it now, for example a present to an empire that is gone. `false` is no mistake, your
script goes on.

| Order | What it does |
|---|---|
| `act.message(text)` | shows a text of the campaign, by its key; "Campaign" and your title stand before it |
| `act.show_goal(goal)` | shows a hidden goal |
| `act.end_goal(goal, state)` | ends a goal as `"reached"` or `"failed"`; what the goal has in `then` happens only when it is reached |
| `act.set_flag(variable, value)` | sets a flag to `true` or `false` |
| `act.add(variable, amount)` | adds to a counter, or takes away; it stays inside its limits |
| `act.end_map(outcome)` | ends the map: `"won"`, `"lost"` or a result for which the map has a link that asks for no flag and no counter. The last order of a function, and not before the first turn is over |
| `act.give_money(who, amount)` | gives BC, or takes them; never below 0 |
| `act.give_technology(who, number)` | gives a technology |
| `act.give_leader(who, number)` | a leader whom nobody has enters its service, for free. There must be a place for a leader of this kind. Success releases the map's reservation for this leader |
| `act.give_building(who, place, number)` | gives its largest colony at the place a building |
| `act.reveal_star(who, place)` | it has seen the star from now on |
| `act.set_treaty(who, whom, treaty)` | sets the treaty of the two: the five words of `game.treaty`. `"none"` ends trade and research, too |
| `act.lock_treaty(who, whom, turns)` | nobody can end their treaty or war for 1 to 1000 turns. Neither empire sends a fleet on a secret attack against the other or gives up a star for peace during that time |
| `act.declare_war(who, whom)` | they are at war |
| `act.change_relation(who, whom, amount)` | changes what the two think of each other, from -100 to 100 |

Ships, colonies and groups of ships are not among the orders. Let a script set a flag, and an event in `campaign.json` do the rest.

## From Lua itself

`assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen getmetatable setmetatable print`, and most of
`string`, `table`, `utf8` and `math`. `print` writes into the detailed log ([below](#when-something-goes-wrong)).

- There is **no** `require`, `load`, `io`, `os`, `debug`, no coroutines and no random numbers. A script reaches no file, no network and no other program.
- **Whole numbers only** go to the game. Divide with `//`: `7 // 2` is 3. `7 / 2` is 3.5 and is refused, and so is `6 / 2`, which is 3.0.
- Of the powers only whole ones work, and `sin`, `exp` and `log` are missing: they are not the same on every computer.

## Limits

They are far away from what a story needs. A script of 19 KB with 65 steps uses a twentieth of what one call may do.

| What | Limit |
|---|---|
| the file | 64 KiB, UTF-8. Comments in every language |
| work of one call; of a turn | 2 million steps of Lua; 10 million |
| memory of one call | 16 MiB |
| orders of one call; of a turn | 64; 256 |
| messages of one call; of a turn | 4; 8. More in one call is a mistake, more in a turn gives `false` |

## In a mod: several files

This is for the script of a **mod** ([`package.md`](package.md) "Script"), from OpenMOO2 0.176 on. The script of a campaign is one file.

A long script is easier to read in several files. Put them into the folder `script/lib`. `use("debts")` runs `script/lib/debts.lua` and gives you what that file returns. `script/main.lua` and
`script/window.lua` can share a file. This whole mod, five files, works as it stands here: whoever is in debt gets a loan once, and its page says when.

`mod.json`:

```json
{
  "format": "openmoo2-mod",
  "format_version": "1.0",
  "package": {
    "id": "your-name.bank", "version": "1.0.0", "title": "title",
    "authors": [{ "name": "Your Name" }], "licence": "CC0-1.0",
    "languages": ["en"], "default_language": "en",
    "needs_game": "0.176.0"
  },
  "variables": [{ "id": "debt", "type": "counter", "min": 0, "max": 50, "each_empire": true }]
}
```

`text/en.json`:

```json
{
  "title": "The bank",
  "loan": "The bank lends you 200 {money}.",
  "debt.text": "After {1} turns in debt the bank lends you money."
}
```

And the script:

```lua
-- script/lib/debts.lua
local debts = { most = 3 }           -- turns in debt before the bank helps
function debts.name(who)
  return "debt_" .. who
end
return debts                         -- without this line use() gives nil
```

```lua
-- script/main.lua
local debts = use("debts")
on("turn_end", function(event)
  for who = 1, game.empires() do
    local name = debts.name(who)
    if game.treasury(who) < 0 then
      act.add(name, 1)
      if game.counter(name) + 1 == debts.most then
        act.give_money(who, 200)
        act.tell(who, "loan")
      end
    end
  end
end)
```

```lua
-- script/window.lua
local debts = use("debts")
on("page", function(event)
  page.text("debt.text")
  page.number(debts.most)
end)
```

- **Each file runs once** at one moment, at the first `use` of it. Everybody who asks for it then gets the same table: what one of them changes in it, the others see. At the next moment all files begin anew, like the script itself.
- **`use` works everywhere,** at the top of a file, inside a function, and in a file of `lib`. A file that is read only inside a function cannot call `on` any more.
- **Only names, no path:** small letters, digits and `_`, a letter first, at most 40 characters, without `script/lib/` and `.lua`. A file outside your mod cannot be read.
- **Write `local`:** a name without it belongs to all files together.
- **A shared file has what the script has that asks for it.** In `window.lua` it knows what the player knows and can write on the page, in `main.lua` it sees the whole game and can give orders.
- **Limits:** 16 files. `main.lua` with all files of `lib` has at most 64 KiB, and so has `window.lua` with them. Reading a file costs four steps for each byte, as with `main.lua`: a file that nobody asks for costs nothing.
- **Mistakes:** a file that is not there, and two files that need each other while they are read, are a mistake that ends the script. `openmoo2-tool mod check` names file and line (`script/lib/debts.lua, line 3`) and tells you which files its
  trial never came to.
- **The player's yes** is for all files together: when one of them has changed, he is asked again. The save holds them all.
- **They need OpenMOO2 0.176.0.** Write `"needs_game": "0.176.0"` into `mod.json`. An older version refuses an `.ommod` with such files before it reads that line, and only says that `script/lib/debts.lua` does not belong into the package.
  So name the version where you offer your mod, too. With a save that holds such a script an older version goes on without the script.

## When something goes wrong

- `openmoo2-tool campaign check` first.
- The log of the program (`openmoo2.log`) has the mistake with its line (`main.lua:12:`). The reason of every order that was refused, and what `print` writes, stand only in the detailed one: start with `--log-file campaign.log`.
- **You change the script while somebody is in the middle of your campaign:** the save goes on with the script it began with. The new one counts from the next
  start on.
- **A save of another version of the program:** when that version counts the work of a script in another way, the game goes on without the script and says so.

## What the player sees

Before a script runs for the first time, the player is asked. The question comes again when the text of the script has changed. The yes is for exactly this
text, in whatever campaign it stands. When you start your own folder with `--campaign`, there is no question: that is your yes. **A campaign of somebody else belongs into the
folder `campaigns`,** where the game asks.

What stands behind all this: [`docs/design/scripting.md`](../design/scripting.md).
