# Scripts of campaigns: Lua in a closed room (issue #159)

Status: second stage, 2026-12-27: the game calls the room for campaigns; of scripts in mods the rule script (section 12, #2801, #2802) and of section 13 the report page (#2804), the questions (#2845) and the panels (#2846) are built. For authors: [`docs/modding/scripts.md`](../modding/scripts.md). Basis: [ADR 0009](../decisions/0009-mods-and-scripting.md),
[ADR 0014](../decisions/0014-campaigns.md) with the decision S61 (campaigns may carry Lua). The room and its port of Lua
are adapted from OpenA4 and its two security reviews.

**What works:** the list of functions, the check of every call, the host that starts and stops a script, the closed
room with Lua 5.5.1, and the campaign that calls it (sections 7 and 9). The build fetches Lua's source from www.lua.org with a fixed checksum (S84).

## 1. Idea

- A script is one text of a campaign, `script/main.lua`, which `campaign.json` names with `"script": "script/main.lua"`. It names functions for moments
  of the game; the game calls them. All maps share it, `game.map()` says which one is played.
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
| `turn_start` | before the orders of a turn; for turn 1 behind `at_start` | `turn` |
| `turn_end` | after the turn, when the campaign has checked its goals | `turn` |
| `battle_start` | before every battle of the turn, also between two computer players | `turn`, `place`, `attacker`, `defender` |
| `battle_round` | for each round, at most 30 of a battle, told one after the other when the battle is over | the same and `round` |
| `goal_reached` | a goal was reached, before `turn_end` | `turn`, `goal` |

`place`, `attacker` and `defender` are missing when the author has no name for them (monsters, the invaders, nameless empires, a star that is no place).

**Orders during a battle.** The tables of the game are lent to the battles then. So only `act.set_flag` and `act.add` take effect behind the function; every
other order is kept and carried out when the turn is over, before the campaign's own events and goals. No order can change a battle, a draw of the
turn or the check number of a turn that waits for its player (`TurnRecord`).

**Why the rounds are told afterwards.** A battle is fought on a screen, by AUTO or without tactical combat, and a loaded turn plays it again at once. The only thing that is
the same in all of these is the number of rounds at its end. Since an order cannot reach the battle anyway, a script loses nothing by it.

**Many battles.** The moments of battles are told until they have used half of the turn's instructions (`ScriptHost::half_used`). So a turn with a hundred
battles does not stop an honest script: `goal_reached`, `turn_end` and `turn_start` always have the other half.

An event that is caused by an order of the script itself is not reported back at once (it could go round in circles); it
is dropped with a line in the log.

## 3. Functions, version 1

`API_VERSION` holds the version. Names of empires, places, goals and variables are the ids that the author gave them in
the campaign; `who` and `whom` are empires. A question about something that does not exist is an error of the script. An
order gives `true`, or `false` and the reason when the game would refuse it now (also for a name the campaign does not have) or the turn has had too many of them.
The script gets fixed words for that; what the game itself says about it stands in the log, once per event.
`act.end_map` is the last order of an event: every order after it gives `false`. It gives `false` itself when no link of the map leads on for this
outcome, or only links that hang on a flag or a counter.
Orders take effect after the function has ended, so a question after an order still gives the old value.
Before the end of turn 1 no order ends the map, neither by itself nor through a goal, as with the campaign's own events (#1215). After the orders of an event the campaign
looks whether the last required goal is reached or one has failed; then the map ends with this turn.
`game.fleet_strength` counts what the history graph of the fleets counts. The strengths the computer players work with exist only in the middle of a turn
and in no save, so a loaded game would give another answer.
`game.treaty` gives the first of alliance, non_aggression, trade and research that the two have.

| Question | Arguments | Answer |
|---|---|---|
| `game.turn()` |  | number of the turn, from 1: a whole number from 0 to 1000000000 |
| `game.map()` |  | the station of the map that is played: an id (a-z, 0-9, _, at most 40 characters) |
| `game.difficulty()` |  | difficulty of the run: one of easy, normal, hard |
| `game.flag(variable)` |  | a flag of the campaign or mod: true or false |
| `game.counter(variable)` |  | a counter of the campaign or mod: a whole number from -1000000000 to 1000000000 |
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
| `act.change_relation(who, whom, amount)` | amount: a whole number from -100 to 100 | changes what the two think of each other |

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
| Rounds of one battle that are told | 30 |
| Work of a turn after which no more battles are told | half of it |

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

With the game behind it, measured on 2026-12-27 (checked build, small galaxy, one turn): 128 orders of one kind (treaties, technologies, buildings, wars) took
less than 0.1 s, 16,000 questions about the stars and people of an empire 0.35 s.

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

| Part | Where |
|---|---|
| what a script may say, the host, the room | `src/scripting` (below `campaign` in the order of the layers, knows no game) |
| answers, orders, the five moments, the lines in a save, the trial for authors | `src/campaign`: `script.hpp`, `script.cpp`, `script_names.cpp`, `script_trial.cpp` |
| the orders themselves | `src/sim`: `mission.hpp`, `apply_campaign_order()`; the battles call `TurnHooks::battle_begins` and `battle_fought` |
| the question to the player, one turn, the words when a script has ended | `src/app/src/campaign_script.cpp` |

`CampaignAccess` has three functions: `ask`, `refusal` and `apply`. `MapScript` fills them. It is made for one turn from plain values (`ScriptRun`,
`MissionState`), starts the text, and is thrown away behind the turn. `ScriptRun` stands in `CampaignGame` beside the state of the map, and both change only when a
turn is stored. So a turn that is dropped, run again or loaded needs nothing of its own.

**One order is whole or nothing.** `carry_out_order()` keeps the game as it was before the order; a refusal in the middle of one of the game's routines, or an exception,
puts it back. No order draws from the random stream of the game.

**Its own stack.** The engine runs every event on a thread with 2 MB (`core/run_on_stack.hpp`) and waits for it, whatever thread the game is on.

A host is neither copied nor moved: the game keeps, copies and saves its state only. What the campaign throws while it
answers a question, checks an order or carries one out goes past the script, which can neither catch nor read it. A
`std::exception` stops the script; any other one, as the program uses it to leave a turn, comes out of `notify()`.

**Lines in the save** (section `MISN`): `script <SHA-256 of the text> <number of the rules> runs|ended <turn> <instructions> <messages> <orders>`,
`script_stop <fault> <event> <turn>`, and `script_text <key>` for what it showed before turn 1, which a save from there shows again with the briefing. The text itself is in `CDEF`
with the other files of the campaign. A program that does not know these lines refuses the save instead of playing on without the script.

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
- **Battles that are not told.** Every event compiles the text anew. A script of 2 KB hears of about 140 moments of battles in a turn, one of 19 KB of about 40;
  what comes behind that is left out (section 2). The game writes that into the log, the script is not told.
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

## 9. What had to be done before the campaign called the host

| | How it is solved |
|---|---|
| 1. The state goes with the game | `ScriptRun` in the save; a turn from a save, a dropped turn and a failed one begin with the values from before the turn |
| 2. The save knows script and rules | SHA-256 of the text and `kScriptRules`. **Whoever changes a price, a limit, a moment or what a function answers counts that number up.** With another number or text the game goes on without the script and says so once |
| 3. An exception of the game | one that leaves the turn takes the script's state with it; a `std::exception` stops the script for the rest of the map, also at an order of a battle that is carried out behind the turn; no half order (section 7) |
| 4. A stop that the PC caused | `Fault::machine`, also want of memory while an order is carried out: the turn does not count, the player is told and can end it again, here or on another PC. The second time in a row the game goes on without the script and says so |
| 5. The same answers everywhere | they read `TurnState` and `MissionState` only; numbers are cut to the limits of section 3 |
| 6. Moments from the rules | the hooks stand in the battle search of the turn; a forecast fights elsewhere and never comes there |
| 7. No moment twice | all moments of a turn run inside its end, `turn_start` of the next one, too. So no save lies between two of them |
| 8. The recording | a turn in which a script changed the game is recorded as it was, like every turn a campaign changed |
| 9. `apply()` trusts nothing | every name is looked up, every number checked against its table, then the order's own check |
| 10. The stack | section 7 |
| 11. The next script | a `MapScript` belongs to one map; the next map is entered by the screens after the turn |
| 12. The player decides | below |
| 13. Classic | starts, lists and loads no campaign; the host refuses besides. Tests hold it |

**Nobody is stuck because of a script.** Whatever a script or its lines in a save do, the player can end the turn, save, load and finish the map, and is told once:

- A text that does not run in the middle of a map ends the script like any other fault. Only at the very start of a campaign it is a reason not to begin; a later map, or a second try, begins without it.
- Lines of a save that cannot be read end the script and never refuse the save.
- `Fault::machine` holds a turn back once, not for ever.
- **When the script has ended, the map can also be won by the game's own victories** (`Mission::usual_victory_too`), for its goals may hang on what only the script did. Nobody loses it by
  them. The goals window says so.
- The next map begins with the script again. If the player has not said yes to it, the question comes there; a no writes the finished map into the slot of the automatic save. When that cannot be written, the player is asked whether to leave anyway; a no there comes back to the script.

**The player's yes.** Nothing of a script runs before the player has said yes to it, not even its text: the list and the reader only look at its characters. The question comes when a
campaign is started, when a save is loaded whose script is not known here, and before a next map with such a script (a save whose script has ended does not ask before that). At a desk of
the campaign editor it comes at the first test. A yes is remembered by the first 32 digits of the SHA-256 of the text (`campaign_scripts_allowed`, 40 at
most, together with those of mods), so a changed script asks again. It is for the script alone: the start values, words and events of a campaign decide what its script does, too, but all of that a campaign
does without a script and without a question, and no order of a script reaches further than they do. Whoever names the folder on the command line (`--campaign`) has decided; mostly that is its author. `prepare_campaign_map()` and
`end_turn()` look once more, so a door that forgets to ask leads to a sentence and not to a script.

**Words of the campaign.** Before every text of `act.message` the program writes "Campaign" and the title, and again on every further page of a long one (`spoken_box_pages()`). A stop is told in the program's own words.

**Several people.** A map of a campaign has exactly one human, and there is no campaign in a network game. When that changes, points 4 and the knowledge of section 8 have to be decided anew.

**Security review** of this step by somebody who did not write it: 2026-12-27. No way out of the room was found; what it found about the question, about games that could not go on and
about the tool is repaired, and the two lists above say how it is now.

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

1. The campaign editor carries a script along, letter by letter, and tells its mistakes; it has no page for it yet.
2. macOS: the reference script has not been compared there (no build for it yet).

Reviews so far: two independent ones (#636, #934), a third look at their repairs (#1023), two readers of the whole room
(2026-12-25), on 2026-12-26 one reading while everything was put together and three of the result, and on 2026-12-27
one of the scripts in campaigns (end of section 9). What the first ones found is repaired: #657 to #660, #708 to #712, #836 to #840, #945 to #984, #1041 to #1043, #1058, #1119, #1137 to #1139.

## 12. Scripts of mods (#2801 to #2806, #2951; the plan of 2026-12-31, pieces 1, 2 and 4 to 7 are built)

Decided: scripts in mods belong to 1.0 (S193); rule scripts see the whole state, a page for a player only what he may see (S17, B3); the bar of B4. Not decided yet is only what
the end of this section asks. The file, the window and the save stand in [`mods.md`](mods.md) 5, 7 and 9.

**What a script can that numbers cannot.** A number is the same for everybody and for the whole game. A script looks at how the game stands, remembers something and acts once. Three examples:

- *The loan:* whoever has been in debt for five turns gets 200 BC once, and pays 25 a turn back later.
- *The one who fell behind:* every 25 turns the empire with the fewest colonies gets a technology that three others know.
- *The long peace:* two empires that have not been at war for 50 turns think better of each other, a little every ten turns, and each person reads why.

**What it may never do:** files, network, other programs, the clock, the random numbers of the game; change a battle, an order of a person or a decision of a computer player; end the game, declare a war or
make a treaty; touch the program's settings, windows or words; run in Classic. It can spoil the game that is played, and only that one (section 8).

**The moments, in this order.** Everything happens behind the finished turn and its check for the end of the game; when that has ended the game, no script is asked.

1. The turn with the game's own events, as always.
2. A campaign: its events, goals and its own script. There only mods count that the campaign names (S57), so until #2801 to #2806 and the campaigns that need mods are built: none.
3. `answered` of every mod whose question has waited (section 13), one after the other in the order of the mods that the game was begun with.
4. What has happened (below): each moment goes to every mod in the same order, then comes the next moment. It is found before the first `answered`, so what a mod gives for an answer is not among it.
5. `turn_end` of every mod, one after the other in the same order. Then `turn_start` of the next turn. For turn 1 only that one comes, when the galaxy is made.

A mod sees what those before it have done. **Opposite wishes** need no judge: presents add up, a flag belongs to one mod alone, and every order is checked again at the moment it is carried out. When two
set the same thing the later one has it, as with numbers. No mod can read or change the memory of another one.

**What happens in a turn** (#2802):

| Moment | Fields besides `turn` | Found by |
|---|---|---|
| `colony_founded`, `colony_lost` | `who`, `star`, `planet` (its place at the star, 1 to 5), `outpost` | comparing whose every planet is. One that changes hands is founded for the one and lost for the other; an outpost that becomes a colony of the same empire is founded |
| `technology_known` | `who`, `technology` | comparing what every empire knows |
| `battle_fought` | `star` (0 = the home of the invaders), `attacker`, `defender`, `winner`; 0 = no empire, for the winner also nobody | the reports of the turn (`map_counts.hpp`); a battle in which no empire fights is not told, nor a place taken without a fight |

- **Order:** by kind as in the table, then by the numbers, never in the order in which a container holds them.
- **Compared with what the scripts saw last,** not with the start of the turn: so what an order does between two turns is told, too. That look (`mods::SeenGame`: owner and outpost of each planet, the technologies of each empire as bits) is taken when all scripts have run. So nothing that a
  script does is a moment, not even for another mod. It stands in the save once, and only when a script listens to colonies or technologies. Missing, damaged or of another galaxy: nothing is told, and the scripts look anew.
- **Their own part of the work.** A mod that listens to one of them has 500,000 instructions and 64 orders a turn for them, and 750,000 and 64 for `turn_start`, `turn_end` and `answered`, whether much happens or nothing. So how full a turn is never decides whether the end of the turn still
  runs, and an author meets his limit in the first quiet turn. One of them has 400,000 at most, and no more than 16 are told to one mod in a turn. What finds no room any more is left out, also when the script had begun with it: nothing of it counts, and it is no fault.
  `turn_end` says in `left_out` how many that were. Only the two messages of a turn are shared: who tells of two battles has none left at the end of the turn.

**Dice.** `game.random(from, to)` gives a whole number, both ends included, each as likely as the others. Every script has a row of its own (64 bits, SplitMix64), which begins with a SHA-256 over `script_mark()` and the seed of the galaxy and stands in the save. So loading and ending the
turn again gives the same throw, two mods do not disturb each other, and the random numbers of the game are not used. A script cannot count back to the seed.
A person could, from a few throws and with much calculating, for the seed has only 32 bits. In a game for one that is no secret, it stands in the save; before scripts run in a network game (#2803) the dice have to begin with a secret of the computer that decides.

| Limit | One mod | All together |
|---|---|---|
| mods with a script in a game | | 8; one more does not count, and the player is told before the game begins |
| instructions | 500,000 per event (400,000 for something that happens), 1,250,000 per turn | 10,000,000 per turn, as the script of a campaign: measured 1 second with the worst attack known, 1 ms with honest ones |
| orders | 64 per event, 128 per turn | follows |
| messages to one person | 1 per event, 2 per turn | 8 per turn together with the questions; one more gives `false` |
| questions | 1 per turn | as above |
| flags and counters | 64 | follows |
| lines in the journal of the game | | 32 at the end of a turn; an order that changes nothing gets none |

The share of a mod is fixed and does not hang on how many others there are: a script that runs alone runs beside others, too.

**Names.** A mod knows no map, so `who` is the number of an empire, from 1 to `game.empires()`; `game.person(who)` says whether a person plays it. Buildings and technologies have the numbers of section 3.
Flags and counters are named in `mod.json` with their limits, as in a campaign.

**Single things** (#2951; `src/mods/src/script_sights.cpp`). Questions about every star, planet, colony, fleet, ship, design and leader, about spies, treaties and people on their way. There is no order among them.

- **The words** are those of the windows' lists (section 13), so an author learns them once. Two differ: `colonies` and `armed` of a star are those of all empires here, without outposts and with monsters, and those of the player in a window, outposts included. What differs besides is how a thing is named: a window numbers the lists of its player, a rule script sees the whole game. Stars have their number from 1 and planets their place from 1 to 5, as in the moments and
  orders above; fleets, ships, leaders and travellers are named by the empire and a place in a list of its own.
- **In the lists** are the ships on the map: in orbit, about to leave, on their way. A ship that is being built or refitted is not, as on the screen of the fleets, and comes back when it is done.
- **What a ship is:** with Tactical Combat what stands in its record. Without it the game gives every ship of an empire the newest equipment when it fights or is looked at, so the script is told that, as the ship window shows it, and its design is that of its size. The largest size has none that lasts: the sixth place in an empire's record is a scratch place, into which the game writes colony ships and transports, so nobody is told of it. A ship stays of its design when it has lost weapons in a battle or got a better drive.
- **The order of a list** hangs on the game alone: fleets in orbit by star, those that stay before those that are about to leave, then those on their way by where to and when; ships in the order of their fleets; leaders of ships before those of colonies. What is equal stands in the order of the records, which a
  save keeps. No number of a record gets out, and no name: that is in the language of the player's data, and the script would do something else on another PC.
- **What is not there** is nil (a place without a planet, no colony, behind the end of a list), `false` or 0, never a fault; only an empire that the game does not have is one.
- **The price** stands in the list of functions (`FunctionInfo::price`): 200 for a question that counts, 40 for a look at one thing, as a part of a window has. Everything older keeps its 200. The lists are made at the first question about them, once for all scripts, and thrown away when an order has changed the
  game. In the largest game there can be (254 stars, 1,270 colonies, 2,000 ships, 13 empires) one walk through all stars, all planets, all colonies or all ships with two or three questions each fits into one moment; a test holds that.
  How many people find room (`most_population`) is worked out by the rules on a copy of the game, for all colonies at once. The worst case is eight mods that change the game and ask again at each of the 144 moments a turn can have: 0.26 to 0.42 s a turn in the largest game
  (measured on 2027-01-02, checked build, the PC had other work; `openmoo2_tests "[.sights-perf]"`).
- **Older games** keep the list they began with (version 3 and below).
- **Windows** got nothing: a test changes each of these fields for an empire the player has never met. The rule script is told the new value, and a window that calls everything says the same as before.

The functions (from the program, `functions_markdown(Owner::mod)`; a test compares them):

| Question | Arguments | Answer |
|---|---|---|
| `game.turn()` |  | number of the turn, from 1: a whole number from 0 to 1000000000 |
| `game.flag(variable)` |  | a flag of the campaign or mod: true or false |
| `game.counter(variable)` |  | a counter of the campaign or mod: a whole number from -1000000000 to 1000000000 |
| `game.eliminated(who)` |  | the empire is out of the game: true or false |
| `game.treasury(who)` |  | BC in store: a whole number from -1000000000 to 1000000000 |
| `game.income(who)` |  | BC per turn: a whole number from -1000000000 to 1000000000 |
| `game.colonies(who)` |  | number of colonies: a whole number from 0 to 1000000000 |
| `game.population(who)` |  | population of all colonies: a whole number from 0 to 1000000000 |
| `game.systems(who)` |  | systems under control: a whole number from 0 to 1000000000 |
| `game.fleet_strength(who)` |  | sum of the ship strengths: a whole number from 0 to 1000000000 |
| `game.buildings(who, number)` | number: a whole number from 0 to 999 | colonies with this building: a whole number from 0 to 1000000000 |
| `game.has_technology(who, number)` | number: a whole number from 0 to 999 | the technology is known: true or false |
| `game.in_contact(who, whom)` |  | the two empires know each other: true or false |
| `game.at_war(who, whom)` |  | the two empires are at war: true or false |
| `game.treaty(who, whom)` |  | treaty between the two empires: one of none, non_aggression, alliance, trade, research |
| `game.empires()` |  | how many empires the game began with: a whole number from 0 to 1000000000 |
| `game.person(who)` |  | a person plays the empire, not the computer: true or false |
| `game.random(from, to)` | from: a whole number from -1000000000 to 1000000000; to: a whole number from -1000000000 to 1000000000 | throws the dice of this mod: from `from` to `to`, both included: a whole number from -1000000000 to 1000000000 |
| `game.stars()` |  | how many stars the game has: a whole number from 0 to 1000000000 |
| `game.star(star, what)` | star: a whole number from 0 to 999; what: one of colonies, armed, owner, colour, size, x, y, wormhole, nebula, guarded | of a star; colonies: of all empires, without outposts; armed: the armed ships of everybody there, monsters too; owner: who has more colonies and outposts there than others, 0 = nobody; wormhole: the star at its other end, 0 = none; nebula, guarded: 1 = yes: a whole number from -1000000000 to 1000000000, or nil |
| `game.explored(who, star)` | star: a whole number from 0 to 999 | the empire has seen the star: true or false |
| `game.ships_at(who, star)` | who: a whole number from 0 to 99; star: a whole number from 0 to 999 | ships in orbit of the star; who 0 = those of no empire: a whole number from 0 to 1000000000 |
| `game.planet(star, planet, what)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; what: one of kind, climate, minerals, size, gravity, owner, outpost | of a planet; kind: 1 = asteroids, 2 = gas giant, 3 = a planet to live on; owner: 0 = nobody; outpost: 1 = yes: a whole number from -1000000000 to 1000000000, or nil |
| `game.special(star, planet)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5 | what a planet has: one of none, gold, gems, artifacts, natives, lost_colony, guardian, other, or nil |
| `game.colony(star, planet, what)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; what: one of population, most_population, production, food, research, income, morale | of a colony; an outpost is none: a whole number from -1000000000 to 1000000000, or nil |
| `game.people(star, planet, job)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; job: one of farmers, workers, scientists | how many colonists do this work: a whole number from -1000000000 to 1000000000, or nil |
| `game.people_of(star, planet, race, job)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; race: a whole number from 0 to 99; job: one of farmers, workers, scientists | the same, only of the people of an empire's race; race 0 = natives and androids: a whole number from -1000000000 to 1000000000, or nil |
| `game.has_building(star, planet, building)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; building: a whole number from 1 to 999 | the building stands there: true or false |
| `game.item(star, planet, place)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; place: a whole number from 1 to 7 | what stands in the building list of a colony: a whole number from -1000000000 to 1000000000, or nil |
| `game.fleets(who)` | who: a whole number from 0 to 99 | how many fleets an empire has on the map; 0 = those of no empire: a whole number from 0 to 1000000000 |
| `game.fleet(who, number, what)` | who: a whole number from 0 to 99; number: a whole number from 1 to 1000000000; what: one of star, ships, armed, settlers, transports, to, turns | of one of them; star: 0 = between two stars; to: where it flies, 0 = it stays; turns: until it is there: a whole number from -1000000000 to 1000000000, or nil |
| `game.ships(who)` | who: a whole number from 0 to 99 | how many ships an empire has on the map, without those being built or refitted; 0 = those of no empire: a whole number from 0 to 1000000000 |
| `game.ship(who, number, what)` | who: a whole number from 0 to 99; number: a whole number from 1 to 1000000000; what: one of star, to, turns, fleet, kind, design, size, armed, armour, shield, computer, cost | of one of them; fleet: its place in game.fleet; kind: 0 = warship, 1 = colony ship, 2 = transport, 4 = outpost ship; design: which of the empire's designs it is, 0 = none: a whole number from -1000000000 to 1000000000, or nil |
| `game.design(who, number, what)` | number: a whole number from 1 to 5; what: one of size, armed, armour, shield, computer, cost | of a design of the empire: a whole number from -1000000000 to 1000000000, or nil |
| `game.leaders(who)` |  | how many leaders serve the empire: a whole number from 0 to 1000000000 |
| `game.leader(who, number, what)` | number: a whole number from 1 to 1000000000; what: one of level, governs, star, ship, turns | of one of them; governs: 1 = colonies, 0 = ships; star: where he is, 0 = nowhere, or on a ship that is under way or being refitted; ship: his place in game.ship, 0 = none there; turns: until he is there: a whole number from -1000000000 to 1000000000, or nil |
| `game.has_leader(who, number)` | number: a whole number from 0 to 999 | the leader serves the empire: true or false |
| `game.dealings(who, whom, what)` | what: one of trade, research, spies | BC or RP a turn of a treaty, or the spies of who at whom; the spies of an empire at itself are at home: a whole number from -1000000000 to 1000000000 |
| `game.travellers(who)` |  | how many groups of colonists are on their way: a whole number from 0 to 1000000000 |
| `game.traveller(who, number, what)` | number: a whole number from 1 to 1000000000; what: one of star, planet, people, turns | of one of them: where to, how many, and the turns until then: a whole number from -1000000000 to 1000000000, or nil |

| Command | Arguments | What it does |
|---|---|---|
| `act.set_flag(variable, value)` | value: true or false | sets a flag |
| `act.add(variable, amount)` | amount: a whole number from -1000000 to 1000000 | adds to a counter |
| `act.give_money(who, amount)` | amount: a whole number from -1000000 to 1000000 | gives BC, or takes them |
| `act.give_technology(who, number)` | number: a whole number from 0 to 999 | gives a technology |
| `act.change_relation(who, whom, amount)` | amount: a whole number from -100 to 100 | changes what the two think of each other |
| `act.tell(who, text)` | text: a key of a text (at most 120 characters) | shows a text of the mod to the person who plays the empire |
| `act.show(who, name, number)` | number: a whole number from -1000000000 to 1000000000 | notes a number that window.lua may show to that person |
| `act.give_research(who, points)` | points: a whole number from 1 to 1000000 | gives RP for the field the empire works on |
| `act.add_people(who, star, planet, people)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; people: a whole number from -42 to 42 | lets people settle in a colony of the empire, or takes them, but never the last one |
| `act.set_special(star, planet, special)` | star: a whole number from 0 to 999; planet: a whole number from 1 to 5; special: one of none, gold, gems, artifacts | changes what a planet has |
| `act.ask(who, text, answers)` | text: a key of a text (at most 120 characters); answers: a table of 1 to 4 keys of texts, each another one, and `closed` = the one of them that counts when he closes the box | asks the person who plays the empire; what he answers comes at the end of the next turn as `answered` |

**What the three orders of #2802 refuse** (`sim/src/script_orders.cpp`; each works out the sums of the empire again and draws no random number of the game):

- *Research:* an empire that works on no field. The points are added to those of the field; the next turn decides about it as always.
- *People:* an outpost, a colony of somebody else, one without people or without room. They are of the owner's race; as many come as find room.
- *Specials:* only what is nothing but a value of the planet. Refused are natives, a colony that waits to be found, the home of the guardian, a star with a find that somebody still gets or is told of, and a guarded star. The star follows its planet, for the lists of the
  game look at both; of two planets with different ones the star names only the last one that was set. In artifacts of a script nobody finds technologies.

Not for a mod: technology 0 and the four technologies that change the government of an empire, which nobody can take back.

**Words of a mod.** Before every message the program writes the title of the mod in quotation marks; quotation marks inside a title are shown as `'`, never two in a row (`quoted_title()`), and a message is one line of at most 600 letters.

**What a message gives away.** A script sees everything, so `act.tell` can tell a person something that person may not know, for example where a strange fleet stands. No check of the program can see that in a text.
It is the author's duty: the page for authors says so in plain words, and the sample tells each person only of his own empire (#2805).

**The player's yes** comes when a mod with a script is switched on, in the words of the campaigns' question with the title of the mod. It counts for all that a save carries of the mod: `mod.json` with the start values, the words and the script (`script_mark()`). So a corrected translation asks again. It stands in the same list as
those of campaigns, and neither counts for the other. A new version of a
mod does not count until it is switched on again (as today), and asks then only if one of these is another one. A game that was begun elsewhere asks when it is loaded, and no turn ends before the answer, whatever way it was loaded; after a no **this game goes on without the script**,
because nothing in an ordinary game hangs on it. `--mod` on the command line counts as a yes, as `--campaign` does.

**The first fault** ends this one script for this game; what the event had ordered is dropped. The others run on. The player reads: "The script of the mod X was stopped at the end of turn 12: there is a mistake in it.
The game goes on without it." A PC that cannot run a script holds one turn back, then the game goes on without (section 9, point 4).

**Saves.** The text, the words and the state of every script are in the save, so a mod that is taken out, changed or added touches only the next new game. **Recordings** take a turn in which a script changed the game
as it was. The kept games are saves and need nothing. **Several people at one computer:** `act.tell(who, text)` reaches one person, when he sits down. **Network game:** all have the same mods (S51); the
scripts run only at the computer that decides. The others get messages to themselves, as the number of the mod and the key of the text, and never the state of a script.

**Where it is:** `src/mods/script.hpp` (the scripts of a game, a turn, the lines of a save), `script_moments.cpp` (what has happened, the last look, the beginning of the dice), `script_names.cpp` (names and numbers), `script_sights.cpp` (single things), `script_trial.cpp` and `trial_sights.cpp` (the trial of the tool), `src/app/src/mod_scripts.cpp` (new game, end of
a turn, question, sentences). `kScriptRules` there counts up as `kScriptRules` of the campaigns does.

**One way for both.** Used as they are: the room, its prices, the check of the text, the engine, the host with its limits, and in the rules `condition_value()` and `carry_out_order()`. More general becomes: the
seam (`GameAccess`, today `CampaignAccess`); the list of functions, which says for each whether campaigns, mods or both have it; the lines of a state in a save; the question and the sentence about a stop, which take
a title. What a campaign's script gets, costs and may do does not change by one instruction, and a test holds that.

**Pieces,** each with its own tests:

| | What | Needs |
|---|---|---|
| 1, #2801, **built** | `script/main.lua` in a mod, `turn_start` and `turn_end`, questions about empires; orders for money, technology, relation, message, flag, counter; the yes, the save, the stop, `mod check`. Only in a game with one person: in others the mod does not count, and that is said | |
| 2, #2802, **built** | a colony founded or lost, a technology known, a battle fought, found by comparing with the last look; own dice from a row of their own in the save; research points, people, specials | 1 |
| 3, #2803 | several people at one computer, network | 1, and the network steps |
| 4, #2804, **built** | the report page, `act.show`, the list of a game's scripts with the end of one by hand (section 13) | 1 |
| 5, #2845, **built** | dialogs: `act.ask` and the moment `answered` (section 13) | 4 |
| 6, #2846, **built** | panels beside the map and three other screens (section 13) | 4 |
| 7, #2847, **built** | orders (section 13) | 4, 6 |
| 8, #2805 | the sample mod, pages for authors, the page of functions | 1, 2 |
| 9, #2806 | security reading by somebody else, long fuzzing | all |

**Decided on 2026-12-31:** scripts may have windows in 1.0, all kinds of them (S208, section 13). Nothing of a script stands inside the calculation of a turn in 1.0 (S209): every forecast, tooltip and plan of a computer player
works out the same numbers thousands of times, so each would have to ask the script, too, or show something else than what happens. Mods with numbers change all of these already.

**Several files** (#2953). `use("NAME")` gives what `script/lib/NAME.lua` returns, in `main.lua` and in `window.lua` (for authors: [`scripts.md`](../modding/scripts.md) "In a mod: several files"). Campaigns go on with one file and have no `use`.

- **The engine gets the files as texts** (`scripting::ScriptText`): a name is looked up in that list and never becomes a path. Names are ids, at most 16 files, and each script with all of them has at most 64 KiB. The reader of the mod looks at the signs of every one, as at `main.lua`, and the host does so again.
- **Once in an event.** The text runs at the first `use`, the value is kept in the room, so it goes away with it. Everybody gets the same value. An event that does not ask for a file does not pay for it; who asks pays for compiling as in `Room::run` (`Room::compile`), and the calls inside each other count for the room's depth.
- **No way around the limits:** a `pcall` around `use` catches an error of the file, but neither the end of the work nor that of the memory. A file that has failed is not run again in this event. One that is asked for while it still runs is a circle and an error.
- **What a file can do** is what the script can do that runs it: the room is that of `main.lua` or of `window.lua`. `on` works in it while the script is loading.
- **Places:** the chunk is called `lib/NAME.lua`; `place_of()` gives file and line to the log, the check and the trial. `EngineResult::wrong_use` notes the first `use` that can never work, also when it was caught, so that `mod check` can tell it.
- **The save** carries the files beside `main.lua`, so they are part of `script_mark()` and of the player's yes. A mod without them has the same mark as before. An older program does not know the folder: it cannot use that script and goes on without it.

## 13. Windows of scripts (S208; the report page #2804, the dialogs #2845, the panels #2846 and the orders #2847 are built)

Decided (S208): in 1.0 a script may show report pages, ask with dialogs of its own, show panels on the screens of the game and give orders for the player. Not decided and not built: anything inside the calculation of a turn (S209).

**Two scripts, two views.** `script/main.lua` is a rule: it sees everything and runs at the computer that decides (section 12). A window is filled by a second text, `script/window.lua`, in a room of the same kind. It is not a rule and lives
at the player's own computer.

| Rule for every window | How |
|---|---|
| It sees only what this player may see | It never gets the game, only the player's copy (`save::copy_for`), also in a game for one: what the copy does not hold cannot be asked. At another computer there is nothing else anyway |
| The rule script passes on only what it says aloud | `act.show(who, name, number)` notes a number for one person. Its names stand in `mod.json` (`"shown": ["debt"]`, at most 32). It stays until it is overwritten, stands in the save (a line `shown <empire> <name> <number>` in `MSCR`), is no change of the game and no line of the journal, and is refused for an empire no person plays. In a network game only that person gets it. Flags and counters of `main.lua` stay hidden from `window.lua` |
| It changes nothing by looking | Nothing of it is in a save or a recording; the same game with and without its windows is equal byte for byte |
| It draws nothing itself | It names parts: heading, text, table, bar, button. The program places and draws them in its own look. No coordinates, no colours, no pictures of the script, so 640 x 480 to 21:9, larger letters and the keyboard are solved once |
| Its words are texts of the mod | Keys of `text/<language>.json` with places for numbers and names; the player's language as everywhere |
| Nobody mistakes it for the program | The program writes the frame and the title "Mod X". The words of the script stand inside of it only |
| It covers no question of the program | Windows of scripts lie below every box of the program. While a question, a box, a turn, a battle or saving and loading is open, none opens and no button of one can be pressed |
| Work is counted | 500,000 instructions to fill one window. A page is filled when it is opened and kept until the game, its scripts or the language are others, so a mod works at most once between two changes of the game; never for each picture. A panel has 150,000 and is filled only while it is seen; the eight that can stand beside one screen do together no more than one script of a mod in a turn |
| The first fault switches the windows of this mod off | until the game is loaded again; one sentence. The rule script runs on. When the rule script has ended, its windows are gone, too |
| The yes | One question for both texts; it says in its own words when the mod can also show pages and give orders. Giving orders needs a switch of its own besides |

**The pieces,** each with its own tests and in this order, because each stands on the one before it:

| | What | What makes it safe |
|---|---|---|
| 4, #2804, **built** | **Report page,** see below | The room for `window.lua`, the facts, the parts and their limits are made here, once for all |
| 5, #2845, **built** | **Dialogs,** see below. The rule script asks one person: `act.ask(who, text, answers)`, at most 4 answers, one question of a mod in a turn. It waits among the reports of the turn; the answer is a moment, `answered`, at the next end of a turn | An answer is an order of the player like any other: journal, recording, host. Who closes the box or lets a network turn run out gives the answer that the author named as the one for that, so nobody waits for anybody |
| 6, #2846, **built** | **Panels** beside the map, the colony, the list of colonies and the fleets, see below. The same parts, at most 12 lines | Each is off until the player switches it on. The program chooses the place: a strip of its own at the side of a wide window; at 4:3 a tab at the edge that opens over the picture and closes with the same key. Never over a button of the game. While a box is open its words and the tab are gone; the strip stays, empty, so that the screen beside it does not move |
| 7, #2847, **built** | **Orders.** A button in a page or panel may give orders for the player, at most 64 with one press; with a second switch a script may do so by itself at the start of his turn | Below |

**The report page, as it is built.**

- **For the player:** X on the galaxy map (a key of the player's own list) opens the page; over the box of a star or a fleet it does nothing, as in a game without scripts; with several pages the list of this game's scripts comes first. MODS in the game menu of a running game opens the same list: how each script stands, its page, the
  button that ends its script in this game after a question, and the way to the window Mods. A script that was ended so stands in the save as `declined`; an older save of the game still has it, and the question says so. Nothing opens over a box, a turn or a battle: the key belongs to the map alone, and MODS in the game menu that F10 opens over anything else is the window Mods. In the main menu MODS is the window Mods, also when a game was left.
- **For the script:** `on("page", function(event) ... end)` names the parts from top to bottom. `page.heading`, `page.text` and `page.bar` begin a part with a text of the mod, whose places `{1}` to `{9}` the next values fill. `page.table` begins a table,
  `page.column` names its columns, `page.row` begins a row, whose cells the next values fill. A value is `page.number` (nil = a dash), `page.word` (a text of the mod), `page.empire_name` or `page.colony_name`, which name somebody by his place in a list. `{money}` and `{research}` in any text of a mod, messages included, are the units of the player's data (`mods::with_units`). Bars behind each other share their beginning and, with a number below 0 among them, a zero line.
- **Limits of a page:** 200 parts, 8 columns, 500 rows of all tables together, 9 places in a text, 1,000 letters in a text, 60 in a cell, 20,000 on the page. A part costs 40 instructions, a question 200.

**The panels, as they are built** (`ui/mod_panels.hpp` the place and the clicks, `app/src/mod_panels.*` which are on and what stands in them).

- **For the player:** the list "Mods in this game" has a switch for each panel of the chosen mod, 1 to 4 or a click. All are off at first; the setting `mod_panels_on` keeps them, for every game. Shift + X opens the panels of the open screen, goes on to what had no room
  and closes them; where none is switched on it opens the list. The small arrow in a panel folds it away to the tab, a click on the tab brings it back.
- **The place:** the widened screens use every column, so there is no free room beside them, and whatever lies on one covers stars, lines, ships or a painting. So the program makes the room: the panels get the first 214 columns of the window, and the screen is laid out for the rest, as in a narrower
  window. Nothing of it is covered. That is done where the rest keeps 640 columns and 4:3 (from 854 x 480 and 960 x 540 on). On a window wider than the widest picture the strip comes out of the stars beside it.
  Everywhere else there is the tab, 8 columns wide, on the left frame of the screen in rows where none of the four has anything; the panel opens beside it, over the picture, and a click beside the panel closes it. The strip stands at the left because TURN and RETURN stay in the right corner then.
- **One width everywhere:** a panel has the same lines in every window. Twelve of them, and `...` in the last one when there would be more; the line that says whose panel it is does not count. Several panels stand below each other in the order of the mods.
- **While a box is open or a turn runs** the words are gone, nothing is filled and no click or key is taken. The strip itself stays, empty: otherwise the map would jump aside at every click on a star. The map behind the questions of a turn (`turn-battles`) counts as the same map (#2927).
- **For the script:** `"panels": ["map", "colony", "colonies", "fleets"]` in `mod.json` says beside which screens it has one. `on("panel", function(event) ... end)` names its parts as for a page; `event.screen` is one of those names, `event.colony` beside a colony its number in the list of his own, nil when it is none of them.
- **Work:** 150,000 instructions for each panel, whatever others there are. It is filled again when the game, its scripts, the language, the switches or the colony on the screen are others. The facts are made once for all panels of a screen.
- **A fault** in a panel puts out every window of this mod until the game is loaded again, and so does one in its page. The panel says it in a sentence of the program.

**What a page can learn** is the plain structure `mods::WindowFacts` and nothing else. One function fills it, `app::window_facts()`, from `save::copy_for` and the record of the player's own turns; nothing behind it has the game.

| Question | From | When it is not known |
|---|---|---|
| `turn`, `own`, `own_at` | his own record in the copy; the record of his turns (`empire-record.md`) | nil: a turn the record does not have |
| `colony` | the colonies list of the copy: his own only | nil: behind the last one |
| `met_empires`, `empire_name` | the list of races of the copy, as the screen of the races shows it: whom he has met, and who is gone, whom everybody knows by name also without having met him | an empire he has lost the contact with is not in it |
| `relation`, `dealings` | the same list | nil while he has not met the empire: the copy has zeros there, and those are no answer. Gone: `gone`, no dealings |
| `shown` | what `act.show` noted for him; the numbers of other persons are not looked at | nil |

Lists are counted 1, 2, 3; no number of a record gets out. How an empire feels about him is not offered: the copy does not have it.

**An older game** goes on with the list of functions its scripts began with. Every row of the list says since which version it is there (`FunctionInfo::since`), the save holds the number of its rules (`kScriptRules`, 2 since `act.show`, 3 since `act.ask`, `game.random` and the moments of what happens, 4 since the questions about single things, 5 since `use()`), and `API_VERSION` of a
script is that number. A moment has its version, too (`has_event`). So a game begun with number 1 runs on as it did, without `act.show` and all that came later; a test compares it with what the older program needed, instruction by instruction. A number below `kOldestRules` or one this program does not know yet ends the scripts, and the player reads one sentence.

**Each kind of script is named for what it may call.** Every row of the list of functions names the kinds that have it (`For`), and so does every moment. A new kind of script begins with nothing. A test lists by name what each kind has.

**What the next pieces stand on:** `scripting/page.hpp` (the parts, their limits, one filling), `mods/window.hpp` (facts, finished texts), `app/src/mod_windows.*` (the seam, when windows open, the pages that are kept), `ui/mod_page_screen.hpp` (`mod_page_rows()`
lays parts out for any width; the panels use it). A button of #2847 is a new kind of part, a dialog of #2845 needs only the texts.

The functions of `window.lua` (`functions_markdown(Owner::window)`; the same test):

| Question | Arguments | Answer |
|---|---|---|
| `game.turn()` |  | number of the turn, from 1: a whole number from 0 to 1000000000 |
| `game.shown(name)` |  | the number that main.lua has shown last with act.show: a whole number from -1000000000 to 1000000000, or nil |
| `game.own(what)` | what: one of income, production, research, food, population, command_used, command_points, treasury, colonies | of the player's own empire now: a whole number from -1000000000 to 1000000000, or nil |
| `game.own_at(what, turn)` | what: one of income, production, research, food, population, command_used, command_points; turn: a whole number from 1 to 1000000000 | the same at the start of an earlier turn: a whole number from -1000000000 to 1000000000, or nil |
| `game.colony(number, what)` | number: a whole number from 1 to 999; what: one of population, most_population, production, food, research, income | of a colony in the list of his own: a whole number from -1000000000 to 1000000000, or nil |
| `game.met_empires()` |  | how many empires are in the list of those he knows: a whole number from 0 to 1000000000 |
| `game.relation(number)` | number: a whole number from 1 to 999 | how an empire of that list stands to him: one of none, non_aggression, alliance, peace, limited_war, war, total_war, gone, or nil |
| `game.dealings(number, what)` | number: a whole number from 1 to 999; what: one of trade, research, spies | BC or RP a turn of a treaty, or his spies there: a whole number from -1000000000 to 1000000000, or nil |
| `game.tax()` |  | his tax rate in percent: a whole number from 0 to 1000000000 |
| `game.choices()` |  | how many lines his list of research targets has: a whole number from 0 to 1000000000 |
| `game.choice(number, what)` | number: a whole number from 1 to 999; what: one of technology, cost, chosen | of a line of that list; chosen: 1 = the target now: a whole number from -1000000000 to 1000000000, or nil |
| `game.item(colony, place)` | colony: a whole number from 1 to 999; place: a whole number from 1 to 7 | what stands in the building list of a colony: a whole number from -1000000000 to 1000000000, or nil |
| `game.can_build(colony, item)` | colony: a whole number from 1 to 999; item: a whole number from 1 to 999 | the colony can build it now: true or false |
| `game.has_building(colony, building)` | colony: a whole number from 1 to 999; building: a whole number from 1 to 999 | the building stands there: true or false |
| `game.price(colony)` | colony: a whole number from 1 to 999 | BC to buy the first item; nil = it cannot be bought now: a whole number from -1000000000 to 1000000000, or nil |
| `game.people(colony, job)` | colony: a whole number from 1 to 999; job: one of farmers, workers, scientists | how many colonists do this work: a whole number from -1000000000 to 1000000000, or nil |
| `game.fleets()` |  | how many fleets of his are in orbit of a star: a whole number from 0 to 1000000000 |
| `game.fleet(number, what)` | number: a whole number from 1 to 999; what: one of star, ships, armed, settlers, transports | of one of them: a whole number from -1000000000 to 1000000000, or nil |
| `game.stars()` |  | how many stars he knows by name: a whole number from 0 to 1000000000 |
| `game.star(number, what)` | number: a whole number from 1 to 999; what: one of colonies, armed, explored, open | his colonies and armed ships there; explored, and open for act.send: 1 = yes: a whole number from -1000000000 to 1000000000, or nil |
| `game.leaders()` |  | how many leaders serve him: a whole number from 0 to 1000000000 |
| `game.leader(number, what)` | number: a whole number from 1 to 999; what: one of level, governs, colony | of one of them; governs: 1 = colonies, 0 = ships; colony: where he governs, 0 = in the pool: a whole number from -1000000000 to 1000000000, or nil |

| Command | Arguments | What it does |
|---|---|---|
| `act.tax(percent)` | percent: a whole number from 0 to 50 | sets the tax rate, in tens |
| `act.research(number)` | number: a whole number from 1 to 999 | the next research target, a line of game.choices |
| `act.build(colony, item)` | colony: a whole number from 1 to 999; item: a whole number from 1 to 999 | puts an item at the end of a building list |
| `act.unbuild(colony, place)` | colony: a whole number from 1 to 999; place: a whole number from 1 to 7 | takes an item out of a building list |
| `act.buy(colony)` | colony: a whole number from 1 to 999 | buys the first item of a building list |
| `act.people(colony, from, to, count)` | colony: a whole number from 1 to 999; from: one of farmers, workers, scientists; to: one of farmers, workers, scientists; count: a whole number from 1 to 42 | gives colonists another work in their colony |
| `act.send(fleet, star)` | fleet: a whole number from 1 to 999; star: a whole number from 1 to 999 | sends a fleet to a star that is open for it |
| `act.post(leader, colony)` | leader: a whole number from 1 to 999; colony: a whole number from 0 to 999 | gives a colony leader a colony, 0 = the pool |
| `act.declare_war(number)` | number: a whole number from 1 to 999 | declares war on an empire he knows |
| `act.scrap(number)` | number: a whole number from 1 to 999 | scraps all ships of a fleet |
| `act.sell(colony, building)` | colony: a whole number from 1 to 999; building: a whole number from 1 to 999 | sells a building |
| `act.dismiss(number)` | number: a whole number from 1 to 999 | dismisses a leader |

| Part | Arguments | What it does |
|---|---|---|
| `page.heading(text)` | text: a key of a text (at most 120 characters) | begins a part: a heading |
| `page.text(text)` | text: a key of a text (at most 120 characters) | begins a part: some sentences |
| `page.table()` |  | begins a part: a table |
| `page.column(text)` | text: a key of a text (at most 120 characters) | names the next column of the table |
| `page.row()` |  | begins a row of the table |
| `page.bar(text, value, most)` | text: a key of a text (at most 120 characters); value: a whole number from -1000000000 to 1000000000, or nil; most: a whole number from 1 to 1000000000 | begins a part: a bar with its text, full at `most` |
| `page.number(number)` | number: a whole number from -1000000000 to 1000000000, or nil | a number for the next place of the text or cell of the row; nil is a dash |
| `page.word(text)` | text: a key of a text (at most 120 characters) | a text of the mod there |
| `page.empire_name(number)` | number: a whole number from 0 to 999 | the name of an empire there, 0 = his own |
| `page.colony_name(number)` | number: a whole number from 1 to 999 | the name of one of his colonies there |
| `page.button(text, name, number)` | text: a key of a text (at most 120 characters); number: a whole number from -1000000000 to 1000000000 | begins a part: a button; a press of it is the moment press |
| `page.choice_name(number)` | number: a whole number from 1 to 999 | the name of a line of game.choices there |
| `page.item_name(item)` | item: a whole number from 1 to 999 | the name of an item of a building list there |
| `page.star_name(number)` | number: a whole number from 1 to 999 | the name of a star there |
| `page.leader_name(number)` | number: a whole number from 1 to 999 | the name of a leader there |

**The dialogs, as they are built.**

```lua
act.ask(who, "loan.ask", { "loan.take", "loan.leave", closed = "loan.leave" })

on("answered", function(event)   -- event.turn, event.who, event.question, event.answer: the keys
  if event.answer == "loan.take" then act.give_money(event.who, 200) end
end)
```

- **For the player:** a box behind the messages of the turn, in the metal frame, its title `Mod "X"` from the program. Up to four answers with numbers; a click or the number answers, CLOSE and Escape are an answer, too, and the box says which one: below the answers, or on the first page when there are several. That sentence and the one about ending the script (X on the map, his own key) are the program's and have light grey letters of their own, which no text of a mod can have. Answers, CLOSE and Escape rest for half a second after the box or a page has come, so nobody answers who only taps the messages away. Words of the mod: the question one
  line of at most 300 letters, an answer 60, so that the box has one page with ordinary letters, with `{money}` and `{research}`. A run of turns stops at a question, and the log of messages has it.
- **Every question is answered exactly once, at the next end of a turn.** Without an answer the one counts that the author named as `closed`: the turn has run out, he is beaten, somebody else plays the empire. So no turn and no script ever waits. The game does not ask again about an answer that nobody listens to.
- **Where it waits:** in the script's own lines of the save (`question <empire> <turn> <closed> <given or 0> <text> <answers>`, places from 1). Loaded while it waits it is asked again, in the language of now; loaded behind the answer it is not. It goes with its script: ended by a fault or by hand, nothing waits any more.
- **The answer is an order,** `sim::AnswerMod`, text form `mod-answer <empire> <script> <turn of the question> <answer>` ([`commands.md`](commands.md)). The rules check it against the questions that wait (`TurnState::mod_questions`): of this person, this script, this turn, not answered yet. It stands in the journal and in the
  recording, leaves the game as it is, cannot be taken back and ends the list of what can. Who plays a recording passes over it: what came of it stands in the turn behind it.
- **The table** is read at five places and `closed`, without a function of the script; a hole, a fifth answer, one twice or a missing `closed` is a mistake of the script.
- **Who is no person** is not asked: `false`, and the log says why.

**Orders of a script for the player** (#2847, built; `mods/window.hpp` the named orders, `app/src/mod_order_facts.*` what they can name, `app/src/mod_orders.*` the switches and the giving, `app/src/mod_order_windows.*` the questions and the note).

- **Asked for in the file:** `"orders": ["press", "my_turn"]` in `mod.json`. Without it there is no switch, no order, and nothing of what stands in the table of the orders can be known.
- **Two switches in the list "Mods in this game", both off at first:** "May give orders when I press its button" and "May give orders by itself at the start of my turn". The second one asks once more in plain words. They belong to exactly this text of the
  mod (`script_mark()`), so a new version begins with both off, and they stand in the player's settings (`mod_orders_on`), never in a save: no save of a stranger switches anything on.
- **How a script names an order:** `page.button(text, name, number)` puts a button on a page or panel. A press of it runs `window.lua` afresh with the moment `press` (`event.button`, `event.number`); the start of a turn is the moment `my_turn`. Only there
  is `act` of any use. A thing is named by its place in a list of what the player knows, never by a number of a record. All of them are named against the same facts, so an order before it does not move a place to another thing. What is named is only
  collected: a fault gives none of them.
- **The same way as a click:** one function turns each named order into an order of the game, `issue_command()` checks it, and it stands in the journal and the recording like any other. An order that changes nothing is not given and not counted. The script
  never hears what the game refused. A recording plays without the mod.
- **It leaves a trace:** each order that was given has a line in the message log, `Mod "X": ...`; the same thing ordered several times in one press has one, the last. The note lists all of them, also those that were not given, with the reason. Behind the orders the journal of the game gets the line `<date> mod-orders <mod> <number> press|my_turn|agreed`, so a score can be read rightly. After a press or a start of a
  turn a note says how many there were and what they cost, with SHOW, TAKE BACK and STOP. In its first quarter of a second it takes no key and no click.
- **It can be stopped:** U or TAKE BACK takes back all orders of one press in one step, the game byte for byte as before; TAKE BACK works with the comfort `undo_orders` off, too. STOP switches the switch off at once. The map shows a small green sign on its left
  frame as long as a mod may act by itself; a click on it opens the list.
- **By itself once in a turn:** when the map opens in a new turn, all reports are read and no box is open. Each mod acts after the other, sees what the one before did, and has its own note. When it takes longer than half a second, the sign of a long turn stands over the map. The save keeps for each script the last turn that is settled (a line
  `settled <turn>` in `MSCR`, only of a mod that asks for `my_turn`). It is set at that moment whether the mod may act or not. So a save from before the orders gives them once, and the same ones, for `window.lua` has neither dice nor a clock; a save from
  after them, TAKE BACK and switching on in the middle of a turn give nothing until the next one. Turns that run by themselves: only the last one, when the turn is his.
- **By itself with more care than behind a button:** his own orders go first: what he ordered in this turn or the one before (tax, research, this colony, this fleet, this leader; also by a button of a mod), it leaves as it is. That is read from the journal, so a
  loaded game decides the same. Of a fleet at a colony one armed ship stays, unless another one is there.
- **By itself never into debts or famine:** in debts the rules sell buildings, scrap ships and dismiss leaders, and without food people die, so an order that leads there would do what a mod may never do by itself. After each order the program looks ahead on a
  copy of the game (`sim::empire_ahead()`): the people grow by a turn, the rules themselves finish everything in his building lists at once and work out his empire again. Of now and then the lower earnings, the higher upkeep and the lower food count, and who would starve. A test over
  real turns proves that a turn is never worse than what was seen ahead, for each kind of item. When the income or the food is below 0 and worse than before, or more people starve, the order goes back at once, and the note says why. After eight such orders the rest of this turn is not tried, and the note says that first. It
  buys nothing while that income is below 0 or when the store would be. Behind a button he may do all of that: then the first line of the note says that it leads to debts, in how many turns, or to famine, with TAKE BACK below it.
- **One press is one press:** the button that was chosen with the keys is let go by it, so the Enter that closes the note gives nothing again.
- **Counted are the orders of the game,** 64 in all: colonists of several peoples are several orders. What is beyond stands in the note as not given. The number of colonists in the note is that of those who have really changed their work.
- **Not while a window of the turn is about to open:** then no page opens, no button counts and no mod acts.

| Order | What may be named | By itself |
|---|---|---|
| `tax`, `research` | 0 to 50 % in tens; a line of his list of research targets | yes, without debts and famine, as everything below |
| `build`, `unbuild` | what the build screen offers him without a question; an item of the list, never a ship that is being refitted (it would be lost), nor what was bought while the game holds that fast (`fix.colony.bought_item_locked`) | yes |
| `buy` | the first item of a list | yes, without debts |
| `people` | colonists to another work in the same colony | yes |
| `send` | a fleet in orbit, to a star that he has explored, with no danger he knows of and no colony of anybody else; never with an order to settle | yes, a guard stays |
| `post` | a colony leader of his to a colony or to the pool | yes |
| `declare_war`, `scrap`, `sell`, `dismiss` | an empire he knows (the war begins at the end of the turn); all ships of a fleet; a building; a leader | never |

- **What binds** (the last row) needs a press with this one order and nothing beside it, and then the program's own question, in its own words with the names of the game. Enter alone is no yes, and when the game is another one at the answer nothing is given.
- **Later, when somebody asks for it:** treaties, gifts and demands, because the answer of another empire is a scene of its own with an offer in return; founding and giving up a colony, because a colony ship has the game's own question already.
- **Never at all:** ending the turn, saving and loading, settings, mods, answering a question of the program or of another mod. `act` has no name for them, and a test lists by name what it has.
- **Difficulty:** a mod that plays for the player is his choice.
- **Work:** the lists of what can be named are fetched one by one, each at the first question about it (`OrderFacts::need()`), what a colony can build for that colony alone. Only a mod with `orders` in its file has them, also when it shares its facts with others beside one screen.

Tests that hold for all four: a script that asks for everything there is learns nothing that the copy does not hold (each field once, with another empire's secrets in the game); every window in both languages at 640 x 480, 16:9 and 21:9, with larger letters,
by keyboard alone; each box of the program over an open window; the same game byte for byte with windows open and closed. After piece 7 the reading by somebody else (#2806) goes over all of it.
