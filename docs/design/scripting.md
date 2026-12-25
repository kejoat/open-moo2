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
- The first fault stops the script for the rest of the map. The player gets a box with fixed words of the game: turn,
  event and kind of the fault. The words of the script (`error("...")`) go only into the log and to the author's tools,
  cleaned: valid UTF-8, one line, no invisible characters. They are not in the save. The game goes on.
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
order gives `true`, or `false` and the reason when the game would refuse it now or the turn has had too many of them.
The script gets fixed words for that; what the game itself says about it stands in the log, once per event.
`act.end_map` is the last order of an event: every order after it gives `false`.
Orders take effect after the function has ended, so a question after an order still gives the old value.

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
`string.format` takes no `%p`, and no `#` for `%g`.

## 4. Limits

| Limit | Value |
|---|---|
| Length of the script | 64 KiB of UTF-8 text |
| Characters of the script | none that turn the writing and none that nobody sees; at most 2 accents on a letter, and nothing behind more than 200 blanks in a line; of the control characters (U+0000 to U+001F, U+007F to U+009F, U+2028, U+2029) only tab and the line ends 0x0A and 0x0D 0x0A, which Lua and every other program read alike |
| Instructions per event | 2,000,000, compiling included (4 per byte) |
| Instructions per turn, all events together | 10,000,000; each event costs 20,000 on top; with fewer than 5,000 left the turn is used up |
| Memory per event | 16 MiB |
| Longest text a script can build | 64 KiB |
| Longest text that is read as a number | 500 letters |
| Values on the stack of Lua | 20,000 |
| C calls inside each other | 100 |
| Orders per event | 64, of these at most 4 messages; one more is an error |
| Orders per turn, all events together | 256, of these at most 8 messages; one more gives `false` |
| A question or an order | costs 200 instructions |
| Lines of `print` | 32 of 200 bytes per event, 128 per turn |
| Faults until the script is stopped | 1 |

The limits count work, not time, so a script ends at the same place on every PC. Work that one instruction or one
function of Lua hides has a price, without a lower limit below which it is free:

| Work | Price in instructions |
|---|---|
| New memory, copied values, compared texts | 1 per 16 bytes; what is left over is kept for the next piece |
| Steps of a pattern, elements that `table.insert`, `remove`, `move`, `concat`, `unpack` and `next` touch, comparisons of a sort, steps from one metatable to the next | 1 each |
| Chains of keys with the same place in a table | 8 for every 8 steps |
| A fraction written as text, also by `string.format` | 100 |
| A whole number written as text, a text read as number | 4, and 1 per letter when it is read |
| An error, caught or not | 200, 20 for every open call of C, 5 for every level of a pattern, and the search for names and lines for its message |
| `%` of fractions, powers | 16, 4 |
| Compiling | 4 per byte, 1 per word, and the search for names, labels and jumps |

**When a script is over** because of a limit, nothing of it runs any more, whatever it catches: no handler of `xpcall`, no
function of a variable marked with `<close>`, no collection of garbage. The same happens at once when the PC itself has no
memory, even for a moment: a script must not notice that, and the count of instructions must not depend on it. After an ordinary error `<close>` works as Lua describes it.

Lua's own source is changed for this by small patches (`cmake/vcpkg-ports/openmoo2-lua`, the reason of each is in
`portfile.cmake`). The tests compare the prices (`tests/scripting/room/hidden_work.hpp`), not times.

Measured on 2026-12-24 with `openmoo2_tests "[measure]"` (optimised builds, the owner's PC while it had other work, the
best of three runs; Linux inside of WSL). The goal was at most 0.5 s for an event and 2.5 s for a turn:

| What | Windows (MSVC) | Linux (gcc) |
|---|---|---|
| Slowest event | 0.16 s (fractions written as text) | 0.22 s (`string.format` with 99 digits) |
| Slowest text to compile | 0.14 s (thousands of declared names) | 0.07 s |
| Slowest turn (five events just below the limit) | 1.0 s | 0.6 s |
| A script that fills the memory and closes 17,000 variables after its end | 0.1 s | not measured |
| One event of a small script | 0.1 ms, 22,700 instructions with the price of an event | |
| One event without a script | about 1 ns | |
| Deepest stack of the test program after all attacks | 180 KB of 1 MB | not measured |
| Deepest stack of a script on a thread of its own (2026-12-25) | 228 KB; 656 KB in a debug build | not measured |

Before the repairs of #657 to #660, eight attacks did not end within 10 seconds (some of them never), and about twenty
more took 1 to 17 seconds per event.

What ordinary scripts need, with compiling, for an event in which they do something:

| Script | Instructions | Part of the limit of an event |
|---|---|---|
| The example of section 1 | 2,900 | 1/680 |
| 2 KB, 6 steps of a story in a list | 15,500 | 1/130 |
| 19 KB, 65 steps | 103,000 | 1/19 |
| 59 KB, 200 steps | 306,000 | 1/6 |

## 5. Same result everywhere

- Order of `pairs`: fixed seed of the hashes. Tables and functions cannot be keys, because they would be ordered by
  their address. `tostring` shows no address.
- **The count of instructions** is the same in every run, which matters because it is in the save and decides where a
  script ends. Lua's compiler and its cache of texts used addresses as keys; they use fixed values now (#708). Checked on
  2026-12-24: 50 scripts, each in 200 new processes, with MSVC, gcc and clang (30,000 runs): one number for each script;
  20,000 random scripts: the same text, orders and number with all three.
- `table.sort` takes no random pivot. No finalizers, no weak tables, no coroutines, no `math.random`.
- `next` with a key that was removed gives the same answer always; Lua finds such a text by its address (#948).
- Every room checks first how the C library and the processor write, read and round fractions (`number_fault()` in
  room.cpp). If one of them does it in another way, for example an old C library of Windows, no room is made and the
  campaign says that its script cannot be used. An own way of writing numbers was not taken: `std::to_chars` does not know
  the signs and widths of `string.format`, and the libraries of some compilers cannot read fractions with
  `std::from_chars`. A longer text than 500 letters is no number, because some libraries read only the first 768 digits.
- Fractions are allowed inside a script (`+ - * /`, whole powers and `math.sqrt` are exact by IEEE 754; `sin`, `exp`,
  `log` are missing). **Only whole numbers** pass to the game: `3.0` is refused, `7 // 2` is right.
- Letters and spaces are ASCII and texts are ordered by bytes, whatever language the system has. If a library has switched the
  decimal point to a comma, no room is made.

## 6. Cost without a script

`ScriptHost::notify` is one bit test. Without a script nothing is allocated, asked, logged or kept, so no draw and no
byte of a save can change.

## 7. The seam to the campaign

`CampaignAccess` (`src/scripting/include/openmoo2/scripting/campaign_api.hpp`) has three functions: `ask`, `refusal` and
`apply`. The campaign fills them with its conditions and effects, calls `ScriptHost::notify` at the five moments, puts
`ScriptHost::state()` into the save (turn, what the turn has used of the limits, why the script was stopped) and shows
`state().stop` once, in its own words and never with `ScriptHost::detail()`. `restore()` brings values of a changed save
into the limits. `start()` and `restore()` do nothing while `notify()` runs: a campaign that goes to the next map because
of `end_map` starts the next script afterwards.

A host is neither copied nor moved: the game keeps, copies and saves its state only. What the campaign throws while it
answers a question, checks an order or carries one out goes past the script, which can neither catch nor read it. A
`std::exception` stops the script; any other one, as the program uses it to leave a turn, comes out of `notify()`.

## 8. What the room does not protect against

- **A bad story.** A script can use every order of the list: take the player's money, start wars, end the map. It can
  spoil the game that is played, and only that one.
- **Knowledge.** Scripts of campaigns see the whole map, like the campaign's own conditions, not only what the player
  sees. They cannot pass it on except through the campaign's texts and orders. In network play this has to be decided
  again (S17).
- **Slow turns.** Each turn may use up to 10 million instructions. With the slowest attacks above that is about
  one second per turn, every turn, and more on a slower PC. The script is not stopped for being slow as long as it
  stays below the limit.
- **Too many events for an honest script.** Every event compiles the text anew. A script of 2 KB can answer about 280
  events in a turn, one of 19 KB about 80. A turn with many long battles can pass that when the script listens to
  `battle_round`; the script is then stopped like a bad one. The campaign step should look at this with real scripts.
- **Faults in Lua itself** (a C library) or in the C++ compiler. There is no second wall, such as an own process: who
  finds a fault in the memory handling of Lua could leave the room. Compiled code, the usual way in, is refused twice.
- **Faults in the game's commands.** The list checks the kind and the range of a value; whether an order is sensible now
  is the job of the command. A command that trusts its caller is a hole.
- **The rest of the package:** pictures, texts, the archive. Their readers have their own limits (campaign.md, 13).
- **What the tests cannot see:** the server's run with sanitizers (clang, Linux) watches our own code around Lua; Lua
  itself is built without them there, but in debug builds with its own checks of the calls into it. The fuzzer (`tests/scripting/review`) watches both, but only when somebody starts it,
  and random scripts prove nothing about the ones that it did not write.
- **Unknown hidden work.** The count is only as good as the list of places above, found by reading the source, by the
  attacks of two reviews and by a program that tried every function and operator with hard values (about 140,000 scripts,
  MSVC, gcc and clang: none above 0.5 microseconds per instruction). That is no proof. A place that was missed makes a
  slow script, not an open door: the player would have to end the program.
- **A changed program or changed files** on the player's PC.
- **The limit of memory** counts bytes of Lua's objects. If they differ between two builds, a script that reaches this
  limit can stop on one PC and not on the other. Honest scripts are far away from it.

## 9. Open

1. Two independent security reviews are done and their finds are repaired (#945 to #984). A third look at these repairs by
   somebody else (#1023, `tests/scripting/room/third_look_test.cpp`) confirms them except for rests of #984 and #981 (#1041 to
   #1043). In the test build with Lua's own checks one check failed when a limit was reached while variables were being
   closed (#1058). All four are repaired. Two readers looked at the whole room and at these repairs on 2026-12-25; what they
   found is repaired as well (#1137 to #1139 and a rest of #1043). Somebody else reads these last repairs before the room is
   used.
2. Second stage: question to the player before the first start of a campaign with a script, pages for authors in English
   and German.
3. The fuzzer in the regular runs of the server.
4. The step that joins campaign and host (#287) needs a review of its own. It has to keep a mark of the script in the save
   and refuse another text, answer a question within about 10 microseconds, show messages as words of the campaign, and call
   `restore()` when a turn is taken back. The same holds for a turn that is **run again**: a game saved in the middle of a
   battle computes its turn anew from the start when it is loaded (`TurnWorker` in `app/src/turn_run.cpp`), and a player
   can drop a turn there. The script's state goes back with the game each time, or orders and limits count twice. A turn
   runs on a thread of its own: the depth of the stack above has to be measured there, on top of what the turn uses.
   A question never waits for a window.
   What the step has to keep to besides:
   - **An exception of the game ends the event.** After one that leaves the turn, `restore()` puts back the state from
     before the turn. After a `std::exception` the script is stopped for the rest of the map, also when the fault was the
     game's: in a game of several players that has to be told to the others.
   - **The thread that runs scripts gets a stated size of its stack:** 228 KB for the script (656 KB in debug builds, both
     measured on Windows) and on top what the turn uses, which nobody has measured yet; 2 MB leaves it more than 1 MB. On
     macOS a new thread has only 512 KB when nobody states a size, and a debug build does not fit into that.
   - A stop that the PC caused (no memory, another C library) needs a mark of its own: in a game of several players one PC
     would go on without the script. The same holds for another version of the prices and limits of section 4.
   - The room checks every amount, not the sum of a turn: `apply()` keeps to the largest numbers of the game.
5. macOS: the reference script has not been compared there (no build for it yet).
