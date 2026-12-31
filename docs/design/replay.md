# Watching a game again (#300)

Status 2026-12-22. A comfort of the Remake ([`comfort-features.md`](comfort-features.md)): switch `replays` (on), key
**V** on the galaxy map or "Watch the game again..." in the settings (also from the main menu after a game), off in
Classic.

## What the player gets

The galaxy map plays the game from the first recorded turn, only to watch: nothing on it can be clicked, and nothing
is written into a save. A bar at the bottom has Play / Pause, -10, -1, +1, +10 turns, three speeds, the view and Leave
(keys: Space, Left / Right, Page Up / Page Down, +, V, Escape). + is the button of the speeds and goes round; - goes one speed
down and stops at the slowest (#2566).

**V in the replay (#2428):** while the game runs, the key that opened the replay leaves it, as Escape does. After the end of a game it changes whose view is
shown, and only Escape leaves. The player's own key (`key_replay`) does the same; V itself works there, too. A key that is held counts once, so it never opens and
closes the replay in turns. The tooltips of the view and of Leave name the key.

**The bar's look (#1894, `ui/replay_bar.hpp`):** it stands exactly in the place of the map's own bar of buttons, and its metal is that bar's: the ends and
ribs of the player's frame picture, put together at run time as for a wide map. The status line has a recessed field, made from the one around the date at the top
of the right panel; the buttons stand in sockets below it, in the middle where ZOOM is. Leave stands in the recess of TURN. So nothing else of the map is
covered: the rails, the right panel and the border go on around the bar at every size. On a map less than 700 columns wide the buttons are a little narrower.

While the game runs the map shows what the player who watches could see then. When the recording saw the end of the
game, the view button goes through the empires and the whole map. No windows of a turn open here, so the panel counts new
ships at once, while the game itself waits until the windows are read (#1450). The pictures of the fleets are loaded for the view that is shown, not for whoever
ended the turn (#1949). A recording can begin inside a turn; what that turn's orders still hide from the others (#1617) stands in it (below, #1993).

With the switch off, always in Classic, and at a computer that has only a copy of the game ([`one-door.md`](one-door.md)), no recording begins. One that a save brought goes on unseen and stays in the save (#989): with a gap nobody
could watch it again. It also gets the starting points of the next section, so it can be watched when the switch is on again.

The recording starts with a new game or with the first load of a save that has none. A recording in another language of the data is
refused with a sentence. When a turn gives another game than it did, the replay stops, and a box says at which turn.

Whose view is shown changes nothing in the turns: each is calculated for the player who sat at the computer (#1120).

## Another version of the program (#943, #1102)

A replay calculates the turns again. So the recording says which program made it: "0.1.0 build 3f2a91c04d turns 1". The version, the number of
the build ([`../building.md`](../building.md)), and **the number of the way turns are calculated** (`sim::kTurnCalculation`,
`src/sim/include/openmoo2/sim/turn_calculation.hpp`). Recordings from before 2026-12-25 have no such number, which counts as 0.

**When another program goes on with a game,** the recorder notes it when the save is loaded (an entry `program`, `ReplayPart`). One that
calculates turns differently, has other rule tables, or game data in another language, writes the whole game down once more there (about 100 KB in the
save). Another build that calculates alike only leaves its name. So a recording consists of parts, and nothing recorded is ever thrown away. A
program from before 2026-12-25 takes a recording with such an entry for damaged and starts a new one.
With data of another language the names are turned over at that place ([`data-language.md`](data-language.md) "Names in a game", #2149): the replay does the same before it compares.

**When the rules of a running game change** (#1094, [`rule-options.md`](rule-options.md)), the recorder writes the same kind of entry with the new rules in it (`ReplayPart::options`) and the whole
game. A replay goes on over it and jumps back over it: every part is played with its own rules. A program from before #1094 takes such a recording for damaged.

**When a loaded game gets longer tables** (more than 256 planets, #1789, [`large-galaxies.md`](large-galaxies.md)), the recorder writes the same kind of entry with the new sizes in it
(`ReplayPart::tables`) and the whole game in them. Every part is read and played in its own tables, and at the border the replay makes the game longer itself and compares. A game saved right after such a load has the entry, too.
A program from before 2026-12-28 takes such a recording for damaged, says so in its log and starts a new one; the game itself loads there.

| A part of | What happens |
|---|---|
| another build, the same number, the same tables | played as always. Should a turn differ, that is a fault, and the sentence names both builds |
| another number, the same tables | played, but a box says first that some turns may have been calculated differently and that the replay then stops there |
| other rule tables or another language of the data; no number and another version | cannot be calculated. At the beginning it is left out, and a box says from which stardate on the replay begins. In the middle it is a stop |

**At a stop** a box says why, in plain words, and that the game itself is not harmed. +1 goes on at the next starting point, if there is something to see
behind it, also when it lies in the very turn of the stop. Nothing is jumped over unseen: the starting points are used only after a stop. When the
running game has only just been loaded, there may be a single picture to see, with the sentence before it.

**Raise the number** when the same orders on the same save can give another game than before and no rule option says so. Not for something behind
an option (the recording holds its options) and not for a value in `data/rules` (it holds the number of the tables). The test
`turns: whoever changes how they are calculated raises the number` plays three made-up games of 50 turns, with battles, news, orders and two people, and compares
them with `tests/app/turn_calculation.txt`. It fails when they come out differently and says what to do: find the fault, make a switch, or raise the number and write the
file anew. When only the beginning of its games changed (a new game, the map, a helper of the tests), it says so, and the number stays. What these games never do, it cannot
see; so the rule counts, not only the test.

Each recorded turn also says whether its news were drawn as since #939; one from before is played as it ran then.

## How it works

`app/replay_record.hpp` keeps the game it started from and one entry per step: an order (its command text and the
random state after it), a turn end (the switches of the original's settings, ship initiative as the game had it, the council's winner and the checksum of
the game after it), a turn in which the player decided something (battles, bombing, a choice; the game after it is
taken as it was, since a tactical battle cannot be computed from the orders), or a change the program made by itself
(marks of the screens), the place where another program went on (above), or what the orders of the turn hide (below). Taking an order back (#302) also removes its entry.
While a campaign holds ships or treaties (its marks, [`campaign.md`](campaign.md)), an order is kept as such a change too: the marks
count in it, and the image of the game has none.

A guest battle calculated with Tactical Combat on also keeps the result as `taken`. A replay never asks where people sit now. A [turn saved in progress](battle-save.md) records the choice for each such battle.

**The remembered job values (#1028).** Without `fix.economy.job_memory` an order and a turn also depend on the job values of the
colony calculated last (#718), and no save holds them. The build screen changes them without a step of the recording, and whoever
plays it has those of a load after every change of the program and after a jump. So the recorder knows what the player would
have, and writes an entry with the values before an order or a turn that begins with others; the player keeps them with the game
of every 25 turns. With the switch on, as in "Recommended", there is no such entry. A program from before 2026-12-25 takes a
recording with one for damaged and starts a new one. A turn that waits in a save ([`battle-save.md`](battle-save.md)) keeps the
values it began with in the same way.

**The invaders' tables (#1121).** Without `fix.invaders.tables_in_save` they last as long as the program runs, also over a load, and no save
holds them. So the first turn after a load is kept as it was, with the tables after it (`taken`, about 3 KB). That holds also where the recording begins anew
with a save from the middle of a turn, because the tables of that turn come later than the recording. A program from before this change plays
such a recording as any other. A recording that an older program made has no such turn, and may still stop at a later wave.

**What the orders of a turn hide (#1993).** With several people at one computer an order can change at once what the others must not see before the turn runs (#1617).
The replay gives such an order itself and hides it. The image of a game does not hold it, though. So an entry `hidden` with the lines of the save's section `gone` ([`remake-save.md`](remake-save.md))
stands behind the beginning and behind a part that come inside a turn, and behind a change that hides something else than before (an order that is kept as a change). It is written only where
something is hidden; no lines = nothing is hidden any more. Any other change leaves hidden what was. A program from before 2026-12-29 takes a recording with such an entry for damaged, says so in its log
and starts a new one; the game itself loads there. A recording that such a program began inside a turn does not say it: while that turn still runs, the replay takes it from the running game (#1950), and later its
first picture shows those orders as done.

The record goes into the Remake's own save, section `rply` ([`remake-save.md`](remake-save.md)); never into a save in
the original's format. A save has a name and a slot of its own, which the running game does not have: the record in it
ends with a change entry for them, so it always ends with the game the file holds. When a loaded save and its record do
not end with the same game, a new record starts.

`app/replay_player.hpp` plays it in a session of its own, without a save folder and without comforts, and compares
after every step. It keeps the game every 25 turns for going back, at most 200 of these states.

## Long games (#1954)

A turn kept as it was costs little in a small game and about 30 KB in the largest ones. So with many battles by hand the recording is most of the save.

- **Old turns are packed once.** As soon as there is 1 MiB of entries that are not packed, the recorder packs them (`ReplayPack`, `core/pack.hpp`: bytes that stood
  there before are replaced by the way back to them, laid out much like an LZ4 block; our own code). Every save then only copies the packed parts and adds the rest.
  Taking an order back, or a save while a window of the turn is unread, goes back in front of a packed part; those entries are then written plain again.
- **The form:** such a recording begins with `RPL4`. Then come its parts, each with its size, its packed size (0 = it is not packed) and its bytes; unpacked and put
  together they are a recording that begins with one of the three other marks. At most 1000 parts are packed, and none is empty. A shorter one is written as before, byte for byte. A program from before 2026-12-28
  takes `RPL4` for damaged, says so in its log and starts a new recording; the game itself loads there.
- **Too large for a save:** a recording above the limits below is left out of the save, because no load would take it. The log says so at every save, and the
  player reads it once in the message list, after the turn or the load that made it too large (with one person at the computer, and with the list and
  "Record the game" switched on). It can be watched until the program is left. Before, such
  a recording was written and then given up at the next load without a word.
- **In memory** the session keeps of its own files only size and SHA-256 (`ContentMark`), not the content.

Measured on 2026-12-28 (Ryzen PC with 32 threads and an SSD, `windows-checked` build, other programs ran beside it): 13 empires, 254 stars, 600 turns, 366 colonies and 2000
ships at the end, four of five turns kept as after a battle by hand. The middle one of three rounds.

| | Before | Now |
|---|---|---|
| the recording in the save (9.8 MB of entries) | 9.8 MB | 4.7 MB |
| the save after 12 more turns | 11.0 MB | 6.0 MB |
| one save into a file of its own | 106 ms | 46 ms |
| one automatic save into slot 10, with the look at what stands there | 120 ms | 83 ms |
| memory the program needs more after 12 saves into 12 files | 147 MB | 5 to 9 MB |
| loading the recording (part of loading the save) | 9 ms | 30 ms |

Most of what is left is the SHA-256 of the file. Between turn 500 and 600 the recording grew by 23 KB a turn before it is packed. If that goes on, a game of 1000 turns has a
save of about 10 MB (reckoned, not played).

## Limits

A recording is, before it is packed, at most 128 MiB, 1 000 000 entries, 1024 options and a game of 4 MiB with 1275 planet, 255 star, 1275 colony and 2000 ship slots. It
begins with `RPL1`, for 13 empires with `RPL2`, and with more colony or ship records than the original's with `RPL3`: then these two numbers and whether
it has 13 empires follow the star slots (#1382). An order has at most 16384 characters (a move of 2000 ships has up to 10 000); between two ends of a turn there are at most 20 000 entries. Size and shape of the recorded game
at its end are those of the game it belongs to. A recorded game is looked at like a save that is loaded: when its records name others that do not exist (#689), or
it is refused for another reason, it is not played. A long way is played in slices, so that the window answers (`aim`, `play_on`).
Anything damaged, cut off, from another program or past a limit is left aside with a line in the log: the save loads,
and a new recording starts. In the Remake save the section is plain bytes, so reading the save never depends on it.

Measured (release build, 143 stars, 150 turns without battles): the recording is 40 KB (the game itself is 222 KB),
writing it takes 0.7 ms and reading it 0.9 ms; playing all 150 turns again takes 0.6 s. A turn kept as it was (battles)
costs 1.4 KB on average there and 3 KB at most. The largest games need twenty times as much ("Long games").

## Tests

`tests/app/replay_test.cpp`: the patches and the file form, the limits, damaged and changed input; with `MOO2_SAVE_DIR` and `MOO2_LBX_DIR`
games played for some turns and played again byte for byte, a difference reported, other versions and rules refused.
`same_game_test.cpp`: the same without data, with other views, other programs and other tables of the invaders. The hidden case `[.replay-games]`
(`replay_games_test.cpp`, `MOO2_LBX_DIR`) plays whole games through the windows, by lot, with battles by hand, several people, campaigns, saves
and loads, and watches them with every view and speed. `replay_hidden_test.cpp`: what the orders of a turn hide. `replay_pack_test.cpp`: long recordings, packed, taken back, damaged and too large. The hidden case `[.replay-perf]` (`replay_perf_test.cpp`) measures size, time and memory. Fuzzing: `fuzz_replay` (`tests/fuzz/replay_fuzz.cpp`, seeds
from `tests/fuzz/make_replay_seeds.py`).
