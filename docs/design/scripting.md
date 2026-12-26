# Scripts of campaigns: Lua in a closed room (issue #159)

Status: first stage, 2026-12-26. Basis: [ADR 0009](../decisions/0009-mods-and-scripting.md),
[ADR 0014](../decisions/0014-campaigns.md) with the decision S61 (campaigns may carry Lua). The room and its port of Lua
are adapted from OpenA4 and its two security reviews.

**What works:** the list of functions, the check of every call, the host that starts and stops a script, and the closed
room with Lua 5.5.1. The build fetches Lua's source from www.lua.org with a fixed checksum (S84).

**Nothing in the game calls the host yet**, so no script can run in the game. The campaign (#287) will do that, but only
after everything in section 9 is done.

## 1. Idea

- A script is one text of a campaign. It names functions for moments of the game; the game calls them.
- It can only **ask** questions and give **orders** from one short list. Every order becomes a command of the campaign
  and goes through the same checks as the campaign's own effects.
- **Every event starts from nothing:** a new room is made, the text runs, the function runs, the room goes away. No
  value lives on, so a loaded game goes on exactly like one that was never saved. What has to last is a flag or a
  counter of the campaign, and those are in the save.
- Orders are collected and reach the game only after the script has ended well. A fault of the script changes nothing.
  Only when the game itself fails at one of the orders, the ones before it have been carried out.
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
| `act.message(text)` | text: a key of a text (at most 120 characters) | shows a text of the campaign |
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
`string.format` takes no `%p`, no `#` for `%g`, and no NaN or infinity for `%a`, `%e`, `%f` and `%g`.

## 4. Limits

| Limit | Value |
|---|---|
| Length of the script | 64 KiB of UTF-8 text |
| Characters of the script | letters of every language, but nothing that makes a line look different from what it does, see below |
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

**Characters of the script.** Comments may be written in every language and with emoji. The host refuses, with the line and what helps:

- control characters (U+0000 to U+001F, U+007F to U+009F, U+2028, U+2029) except tab and the line ends 0x0A and
  0x0D 0x0A, which Lua and every other program read alike;
- characters that turn the writing. Hebrew and Arabic do not need them in a comment, they can be left out;
- letters from right to left (Hebrew, Arabic and others) where they could turn code around: editors show the numbers and
  signs between two of them in reverse order. They are allowed in comments and texts with nothing but the end of that
  comment or text behind them in the same line, and not when numbers, texts or the end of a comment stand before them in the line without a letter from A to Z. Two
  brackets `[[` or `]]` in such a comment are refused as well, because they are shown the other way round. A comment in a
  line of its own is always right;
- characters that nobody sees. Joiners, spaces between words without a width and choices of a form, which Persian,
  Sinhala, Khmer, Mongolian, Japanese names and emoji need, are allowed behind a character that is no ASCII and no blank,
  at most 2 in a row. All signs of Lua are ASCII, so
  nothing of Lua can be hidden with them. An emoji made of a digit and a frame is refused;
- the signs `--`, `[` and `[`, or `]` and `]`, with nothing between them but characters that are no ASCII (and `=`
  between the brackets): with a very thin blank there, a line looks like the start or the end of a long comment and is
  none. A space between them helps;
- the single signs U+27E6, U+27E7, U+301A and U+301B, which look like two brackets, directly behind `--` or as the first
  sign of a line;
- more than 6 accents, points or tones stacked on one letter, whatever writing they are from;
- something behind gaps of more than 120 columns in a line. All gaps of 8 columns or more count together, also the
  indent; a tab counts as 8.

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
- Fractions are allowed inside a script. `+ - * /` and `math.sqrt` are rounded as IEEE 754 demands;
  whole powers are repeated multiplications, so they round at every step and give the same on every PC. Any other power
  is an error, and `sin`, `exp`, `log` are missing. **Only whole numbers** pass to the game: `3.0` is refused, `7 // 2`
  is right.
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
- **A reader who does not look closely.** The rules for characters (section 4) stop what cannot be seen. They do not stop
  what can be seen: letters or signs that look alike (such as the wide brackets of Japanese), a very long line, or a comment that says something wrong.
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
  itself is built without them there, but in debug builds with its own checks of the calls into it. The same run plays
  changed scripts for a few seconds (`fuzz-smoke.fuzz_script`). The large fuzzer (`tests/scripting/review`) watches Lua,
  too, but only when somebody starts it. Random scripts prove nothing about the ones that no fuzzer wrote.
- **Unknown hidden work.** The count is only as good as the list of places above, found by reading the source, by the
  attacks of two reviews and by a program that tried every function and operator with hard values (about 140,000 scripts,
  MSVC, gcc and clang: none above 0.5 microseconds per instruction). That is no proof. A place that was missed makes a
  slow script, not an open door: the player would have to end the program.
- **A changed program or changed files** on the player's PC.
- **The limit of memory** counts bytes of Lua's objects. If they differ between two builds, a script that reaches this
  limit can stop on one PC and not on the other. Honest scripts are far away from it.

## 9. Before the campaign (#287) may call the host

Everything in this list, and then a security review of that step by somebody who did not write it. Until then the host
stays without a caller. Without points 1 to 8 the same game can go on differently on another PC or after loading.

1. **The state of the script goes with the game.** `ScriptHost::state()` is in the save, `restore()` is called when a game
   is loaded, when a turn is taken back, and when a turn is **run again**: a game saved in the middle of a battle
   computes its turn anew from the start when it is loaded (`TurnWorker` in `src/app/src/turn_run.cpp`), and a player can
   drop a turn there. Else orders, messages and limits count twice.
2. **The save knows the script and the rules it ran with:** a mark of its text, and a number for the prices and limits of
   section 4. With another text or another number the script does not go on; in a game of several players nobody joins.
3. **An exception of the game ends the event.** After one that leaves the turn, `restore()` puts back the state from
   before the turn. After a `std::exception` the script is stopped for the rest of the map, also when the fault was the
   game's: in a game of several players that has to be told to the others. When `apply()` throws, the orders before that
   one stay carried out; so it checks first and changes the game only when nothing can fail any more.
4. **A stop that the PC caused** (no memory, another C library) has a mark of its own. In a game of several players that
   PC would go on without the script and the others with it, so the common game ends there.
5. **Answers are the same on every PC.** `ask()` and `refusal()` read only the state of the game: nothing of the language,
   the settings, the clock or the screen. They never wait for a window and answer within about 10 microseconds, because
   10,000 of them fit into an event. **A number above the limit of section 3 is cut to it** (BC in store can be more than
   1,000,000,000): the room takes a larger one for a mistake of the game, and an honest script would be stopped.
6. **Moments come from the rules, not from the screen.** A battle is fought on the screen, by the rules alone, or without
   tactical combat (`hooks.tactical_play` in `src/sim/src/turn.cpp`), and a forecast fights on a copy of the game
   (`src/sim/src/battle_forecast.cpp`). `battle_start` and `battle_round` come equally often on every PC, whichever way
   its player sees the battle, and never out of a forecast.
7. **No moment is told twice.** A game that is saved after `turn_start` does not tell it again when it is loaded.
   `ScriptState` does not know which moments of a turn were told; the campaign keeps that in the save.
8. **The recording.** Its player does not know the campaign (campaign.md, "Replay"), so it runs no script either. A turn
   in which a script gave orders is recorded as it was, like every turn that the campaign changed.
9. **`apply()` trusts nothing.** The room checks the kind and the range of each value, not the sum of a turn: the campaign
   keeps to the largest numbers of the game and asks its own check for numbers of technologies, leaders and buildings,
   which go to 999 here and less far in the game. Every id can be one that the script made up.
10. **The thread that runs scripts gets a stated size of its stack:** 228 KB for the script (656 KB in debug builds, both
    measured on Windows) and on top what the turn uses, which nobody has measured yet; 2 MB leaves it more than 1 MB. On
    macOS a new thread has only 512 KB when nobody states a size, and a debug build does not fit into that.
11. **The next script starts after `notify()`.** Two maps that end each other in their first event would else call each
    other for ever.
12. **The player decides.** A question before the first start of a campaign with a script. Texts of `act.message` are
    marked as words of the campaign, `state().stop` is shown in the game's own words, `detail()` never. It is shown once:
    the save has a mark for that, or the box comes again after every loading.
13. **Classic:** a test that a campaign with a script starts none there, and that a game without a script draws the same
    numbers and writes the same save as before.

## 10. Known faults of Lua 5.5.1

The newest release has 12 faults on its own list (www.lua.org/bugs.html, read on 2026-12-26). **No script in the room can
reach one that concerns memory.** All of those but number 9, which is repaired, need a part of Lua that the room does not
have; number 10 is repaired all the same:

| Number | What it is about | In the room |
|---|---|---|
| 5 | tables that let go of their entries, while memory is short | not reachable: the room has no such tables, also not when a script asks for one later |
| 9 | the text of an error, while memory is short | was reachable; repaired in the port (#709) |
| 10 | the arguments of a function that got no stack | not reachable: only the library `debug` can ask for them. Repaired in the port as well, so that a later function cannot open the way |
| 12 | a file that is closed while it is read | not reachable: no files, and nothing of a script runs when garbage is collected |
| 8 | the name of a type in the text of an error | not reachable: needs a function that runs when garbage is collected |
| 4, 6 | closing coroutines | not reachable: no coroutines |
| 1 | settings of the garbage collector | not reachable: a script cannot change them |
| 2, 3 | a loop whose end is not a number; the sign of zero | reachable, no harm to memory, the same result on every PC |
| 7 | what `debug` says about a call | not reachable: no `debug` |
| 11 | very large exponents in numbers with base 16 | not in the program: numbers are read by the C library |

The tests are in `tests/scripting/room/known_faults_test.cpp`. The list is read again before scripts of strangers are
offered, with every new version of Lua, and whenever the room gets a new function.

## 11. Open besides

1. Pages for authors in English and German.
2. macOS: the reference script has not been compared there (no build for it yet).

Reviews so far: two independent ones (#636, #934), a third look at their repairs (#1023), two readers of the whole room
(2026-12-25), and on 2026-12-26 one reading while everything was put together and three of the result. What they
found is repaired: #657 to #660, #708 to #712, #836 to #840, #945 to #984, #1041 to #1043, #1058, #1119, #1137 to #1139.
