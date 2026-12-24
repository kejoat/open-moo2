# Scripts of campaigns: Lua in a closed room (issue #159)

Status: first stage, 2026-12-24. Basis: [ADR 0009](../decisions/0009-mods-and-scripting.md),
[ADR 0014](../decisions/0014-campaigns.md) with the decision S61 (campaigns may carry Lua). The room and its port of Lua
are adapted from OpenA4 and its two security reviews.

**What works:** the list of functions, the check of every call, the host that starts and stops a script, and the closed
room with Lua 5.5.1. The build fetches Lua's source from www.lua.org with a fixed checksum (S84). Nothing in the game
calls the host yet; the campaign (#287) does that.

## 1. Idea

- A script is one text of a campaign. It names functions for moments of the game; the game calls them.
- It can only **ask** questions and give **orders** from one short list. Every order becomes a command of the campaign
  and goes through the same checks as the campaign's own effects.
- **Every event starts from nothing:** a new room is made, the text runs, the function runs, the room goes away. No
  value lives on, so a loaded game goes on exactly like one that was never saved. What has to last is a flag or a
  counter of the campaign, and those are in the save.
- Orders are collected and reach the game only after the script has ended well. A fault changes nothing.
- The first fault stops the script for the rest of the map, with a clear message. The game goes on.
- Remake only. In Classic the host refuses before it looks at the text.

```lua
on("turn_end", function(event)
  if event.turn >= 20 and not game.flag("help_sent") and game.treasury("player") < 100 then
    act.give_money("player", 250)
    act.message("story.help")
    act.set_flag("help_sent", true)
  end
end)
```

## 2. Events

`on(name, function)` stands outside of functions, once per event. The function gets a table; a field without a value is
missing.

| Event | When | Fields |
|---|---|---|
| `turn_start` | before the orders of a turn | `turn` |
| `turn_end` | after the turn, when the campaign has checked its goals | `turn` |
| `battle_start` | before a battle | `turn`, `place`, `attacker`, `defender` |
| `battle_round` | at the start of every round | the same and `round` |
| `goal_reached` | a goal was reached | `turn`, `goal` |

An event that is caused by an order of the script itself is not reported back at once (it could go round in circles); it
is dropped with a line in the log.

## 3. Functions, version 1

`API_VERSION` holds the version. Names of empires, places, goals and variables are the ids that the author gave them in
the campaign; `who` and `whom` are empires. A question about something that does not exist is an error of the script. An
order gives `true`, or `false` and the reason when the game would refuse it now. Orders take effect after the function
has ended, so a question after an order still gives the old value.

| Question | Arguments | Answer |
|---|---|---|
| `game.turn()` |  | number of the turn, from 1: a whole number from 0 to 1000000000 |
| `game.difficulty()` |  | difficulty of the run: one of easy, normal, hard |
| `game.flag(variable)` |  | a flag of the campaign: true or false |
| `game.counter(variable)` |  | a counter of the campaign: a whole number from -1000000000 to 1000000000 |
| `game.goal_state(goal)` |  | state of a goal: one of open, reached, failed |
| `game.eliminated(who)` |  | the empire is out of the game: true or false |
| `game.treasury(who)` |  | BC in store: a whole number from -1000000000 to 1000000000 |
| `game.income(who)` |  | BC per turn: a whole number from -1000000000 to 1000000000 |
| `game.colonies(who)` |  | number of colonies: a whole number from 0 to 1000000000 |
| `game.population(who)` |  | population of all colonies: a whole number from 0 to 1000000000 |
| `game.systems(who)` |  | systems under control: a whole number from 0 to 1000000000 |
| `game.fleet_strength(who)` |  | sum of the ship strengths: a whole number from 0 to 1000000000 |
| `game.owns_star(who, place)` |  | the place is under the empire's control: true or false |
| `game.explored(who, place)` |  | the empire has seen the place: true or false |
| `game.ships_at(who, place)` |  | ships in orbit of the place: a whole number from 0 to 1000000000 |
| `game.buildings(who, number)` | number: a whole number from 0 to 999 | colonies with this building: a whole number from 0 to 1000000000 |
| `game.has_technology(who, number)` | number: a whole number from 0 to 999 | the technology is known: true or false |
| `game.has_leader(who, number)` | number: a whole number from 0 to 999 | the leader serves the empire: true or false |
| `game.in_contact(who, whom)` |  | the two empires know each other: true or false |
| `game.at_war(who, whom)` |  | the two empires are at war: true or false |
| `game.treaty(who, whom)` |  | treaty between the two empires: one of none, non_aggression, alliance, trade, research |

| Command | Arguments | What it does |
|---|---|---|
| `act.message(text)` | text: a key of a text (at most 80 characters) | shows a text of the campaign |
| `act.show_goal(goal)` |  | reveals a hidden goal |
| `act.end_goal(goal, state)` | state: one of reached, failed | ends a goal |
| `act.set_flag(variable, value)` | value: true or false | sets a flag |
| `act.add(variable, amount)` | amount: a whole number from -1000000 to 1000000 | adds to a counter |
| `act.end_map(outcome)` |  | ends the map |
| `act.give_money(who, amount)` | amount: a whole number from -1000000 to 1000000 | gives BC, or takes them |
| `act.give_technology(who, number)` | number: a whole number from 0 to 999 | gives a technology |
| `act.give_leader(who, number)` | number: a whole number from 0 to 999 | gives a leader |
| `act.give_building(who, place, number)` | number: a whole number from 0 to 999 | gives a building |
| `act.reveal_star(who, place)` |  | marks a place as explored |
| `act.set_treaty(who, whom, treaty)` | treaty: one of none, non_aggression, alliance, trade, research | sets the treaty of two empires |
| `act.lock_treaty(who, whom, turns)` | turns: a whole number from 1 to 1000 | nobody can end treaty or war for some turns |
| `act.declare_war(who, whom)` |  | starts a war |
| `act.change_relation(who, whom, amount)` | amount: a whole number from -100 to 100 | changes what `who` thinks of `whom` |

This table comes from the program (`functions_markdown()`); a test compares the two.

Not in version 1: random numbers (they need the campaign's own random stream), ships and ship groups, orders for
computer players, monsters and the game's events, allowed and forbidden things.

From Lua itself: `assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen
getmetatable setmetatable print`, and parts of `string`, `table`, `utf8`, `math`. `print` writes into the log.

## 4. Limits

| Limit | Value |
|---|---|
| Length of the script | 64 KiB, UTF-8 text without zero bytes |
| Instructions per event | 2,000,000, compiling included (4 per byte) |
| Instructions per turn, all events together | 10,000,000; each event costs 20,000 on top |
| Memory per event | 16 MiB |
| Longest text a script can build | 64 KiB |
| Values on the stack of Lua | 20,000 |
| C calls inside each other | 100 |
| Orders per event | 64, of these at most 4 messages |
| A question or an order | costs 200 instructions |
| Lines of `print` per event | 32 of 200 bytes |
| Faults until the script is stopped | 1 |

The limits count work, not time, so a script ends at the same place on every PC. Work that one instruction or one
function of Lua hides is counted too: every step of a pattern, bytes copied or compared, tables that are built anew,
comparisons of a sort, long chains of keys that were made to have the same hash, garbage collected at the edge of the
memory. Lua's own source is changed for this by twelve small patches (`cmake/vcpkg-ports/openmoo2-lua`, the reason of
each is in `portfile.cmake`).

Measured on 2026-12-24 with `openmoo2_tests "[measure]"` (optimised Windows build, the owner's PC):

| What | Time |
|---|---|
| Slowest of all attacks | 0.28 s (a full table that is built anew for every key) |
| Slowest text to compile | 0.12 s for 315,000 instructions |
| One event of a small script | 0.06 ms, 22,000 instructions |
| One event without a script | below 1 ns |
| Deepest stack of the test program after all attacks | 270 KB of 1 MB; 570 KB in a debug build |

In a debug build the slowest attack takes about half a second. Before the last three patches, three attacks were not held:
two took over 150 s, one 10 s (debug build).

## 5. Same result everywhere

- Order of `pairs`: fixed seed of the hashes. Tables and functions cannot be keys, because they would be ordered by
  their address. `tostring` shows no address.
- `table.sort` takes no random pivot. No finalizers, no weak tables, no coroutines, no `math.random`.
- Fractions are allowed inside a script (`+ - * /`, whole powers and `math.sqrt` are exact by IEEE 754; `sin`, `exp`,
  `log` are missing). **Only whole numbers** pass to the game: `3.0` is refused, `7 // 2` is right.
- Letters are ASCII and texts are ordered by bytes, whatever language the system has. If a library has switched the
  decimal point to a comma, no room is made.

## 6. Cost without a script

`ScriptHost::notify` is one bit test. Without a script nothing is allocated, asked, logged or kept, so no draw and no
byte of a save can change.

## 7. The seam to the campaign

`CampaignAccess` (`src/scripting/include/openmoo2/scripting/campaign_api.hpp`) has three functions: `ask`, `refusal` and
`apply`. The campaign fills them with its conditions and effects, calls `ScriptHost::notify` at the five moments, puts
`ScriptHost::state()` into the save (turn, instructions used, why it was stopped) and shows `state().stop` once.

## 8. What the room does not protect against

- **A bad story.** A script can use every order of the list: take the player's money, start wars, end the map. It can
  spoil the game that is played, and only that one.
- **Knowledge.** Scripts of campaigns see the whole map, like the campaign's own conditions, not only what the player
  sees. They cannot pass it on except through the campaign's texts and orders. In network play this has to be decided
  again (S17).
- **Slow turns.** Each turn may use up to 10 million instructions. With the slowest attacks above that is up to about
  4 seconds per turn, every turn. The script is not stopped for being slow as long as it stays below the limit.
- **Too many events for an honest script.** Every event compiles the text anew. A script of 2 KB can answer about 300
  events in a turn, one of 20 KB about 90. A turn with many long battles can pass that when the script listens to
  `battle_round`; the script is then stopped like a bad one. The campaign step should look at this with real scripts.
- **Faults in Lua itself** (a C library) or in the C++ compiler. There is no second wall, such as an own process: who
  finds a fault in the memory handling of Lua could leave the room. Compiled code, the usual way in, is refused twice.
- **Faults in the game's commands.** The list checks the kind and the range of a value; whether an order is sensible now
  is the job of the command. A command that trusts its caller is a hole.
- **The rest of the package:** pictures, texts, the archive. Their readers have their own limits (campaign.md, 13).
- **What the tests cannot see:** the run with sanitizers (clang, Linux) watches our own code around Lua; Lua itself is
  built without them. The same script gave the same result and the same number of instructions with MSVC, gcc and clang.
- **Unknown hidden work.** The count is only as good as the list of places above, found by reading the source and by
  trying. A place that was missed makes a slow script, not an open door: the player would have to end the program.
- **A changed program or changed files** on the player's PC.
- **The limit of memory** counts bytes of Lua's objects. If they differ between two builds, a script that reaches this
  limit can stop on one PC and not on the other. Honest scripts are far away from it.

## 9. Open

1. An independent security review by another agent, before any player can start a foreign script.
2. Second stage: question to the player before the first start of a campaign with a script, pages for authors in English
   and German, a fuzz test of the room.
3. A build of Lua with sanitizers, together with the fuzz test.
4. macOS: the reference script has not been compared there (no build for it yet).
