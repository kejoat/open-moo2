# Watching a game again (#300)

Status 2026-12-22. A comfort of the Remake ([`comfort-features.md`](comfort-features.md)): switch `replays` (on), key
**V** on the galaxy map or "Watch the game again..." in the settings (also from the main menu after a game), off in
Classic.

## What the player gets

The galaxy map plays the game from the first recorded turn, only to watch: nothing on it can be clicked, and nothing
is written into a save. A bar at the bottom has Play / Pause, -10, -1, +1, +10 turns, three speeds, the view and Leave
(keys: Space, Left / Right, Page Up / Page Down, + or -, V, Escape).

While the game runs the map shows what the player who watches could see then. When the recording saw the end of the
game, the view button goes through the empires and the whole map.

With the switch off, and always in Classic, no recording begins. One that a save brought goes on unseen and stays in the save (#989): with a gap nobody could watch it again.

The recording starts with a new game or with the first load of a save that has none. A recording of another program
version, of other rules or of data in another language is refused with a sentence; when a turn gives another game than it did, the bar says at
which stardate and with which value of the random state. A recording also holds the number of the build (#943, [`../building.md`](../building.md)
"The number of the build"). Another build of the same version is not refused, because it mostly plays the same: only when a turn differs, the
bar names both builds. Each recorded turn says whether its news were drawn as
since #939; one from before is played as it ran then.

## How it works

`app/replay_record.hpp` keeps the game it started from and one entry per step: an order (its command text and the
random state after it), a turn end (the switches of the original's settings, ship initiative as the game had it, the council's winner and the checksum of
the game after it), a turn in which the player decided something (battles, bombing, a choice; the game after it is
taken as it was, since a tactical battle cannot be computed from the orders), or a change the program made by itself
(marks of the screens). Taking an order back (#302) also removes its entry.

**The remembered job values (#1028).** Without `fix.economy.job_memory` an order and a turn also depend on the job values of the
colony calculated last (#718), and no save holds them. The build screen changes them without a step of the recording, and whoever
plays it has those of a load after every change of the program and after a jump. So the recorder knows what the player would
have, and writes an entry with the values before an order or a turn that begins with others; the player keeps them with the game
of every 25 turns. With the switch on, as in "Recommended", there is no such entry. A program from before 2026-12-25 takes a
recording with one for damaged and starts a new one. A turn that waits in a save ([`battle-save.md`](battle-save.md)) keeps the
values it began with in the same way.

The record goes into the Remake's own save, section `rply` ([`remake-save.md`](remake-save.md)); never into a save in
the original's format. A save has a name and a slot of its own, which the running game does not have: the record in it
ends with a change entry for them, so it always ends with the game the file holds. When a loaded save and its record do
not end with the same game, a new record starts.

`app/replay_player.hpp` plays it in a session of its own, without a save folder and without comforts, and compares
after every step. It keeps the game every 25 turns for going back.

## Limits

A recording is at most 128 MiB, 1 000 000 entries, 1024 options and a game of 4 MiB with 1275 planet and 255 star slots; an order has at
most 4096 characters, as in the save's list of orders. A recorded game is looked at like a save that is loaded: when its records name others
that do not exist (#689), it is not played.
Anything damaged, cut off, from another program or past a limit is left aside with a line in the log: the save loads,
and a new recording starts. In the Remake save the section is plain bytes, so reading the save never depends on it.

Measured (release build, 143 stars, 150 turns without battles): the recording is 40 KB (the game itself is 222 KB),
writing it takes 0.7 ms and reading it 0.9 ms; playing all 150 turns again takes 0.6 s. A turn kept as it was (battles)
costs 1.4 KB on average and 3 KB at most, so 150 such turns stay near 0.25 MB: no further limit is needed.

## Tests

`tests/app/replay_test.cpp`: the patches and the file form, the limits, damaged and changed input; with `MOO2_SAVE_DIR` and `MOO2_LBX_DIR`
games played for some turns and played again byte for byte, a difference reported, other versions and rules refused.
The hidden case `[.replay-perf]` measures size and time. Fuzzing: `fuzz_replay` (`tests/fuzz/replay_fuzz.cpp`, seeds
from `tests/fuzz/make_replay_seeds.py`).
