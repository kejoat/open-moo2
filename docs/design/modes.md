# The mode of the program and the mode of the game

Status 2026-12-27 (#1515). Classic can load a game of the Remake ([`save-games.md`](save-games.md)). The program is then Classic and the
game is one of the Remake. So `app::Session` has two questions, and every place has to ask the right one:

| Question | Functions | Decides |
|---|---|---|
| How does the program look and act? | `program_is_classic()`, `program_is_remake()` | what one sees, hears, presses and is told, when something is saved by itself, what may be written over without a question |
| What does this game calculate and store? | `game_is_classic()`, `game_is_remake()` | its rules, random draws, orders, the format of its file, what stands in the file, its recording |

In doubt it is the first one: Classic stays pure.

The fields `program_mode` and `game_mode` are set, not read. `scripts/ci/check_mode_questions.py` (ctest `mode_check`, also run by CI) refuses every
other reader, and every place that asks for the game's mode without standing in its list with a reason.

## Which cases there are

| Program | Save | The game is then |
|---|---|---|
| Classic | of the original, or of Classic | a Classic game |
| Classic | of the Remake | still a Remake game: its rules, its file (`.omsave`) and its recording go on; everything else is as in Classic |
| Remake | of the original, or of Classic | taken over: a Remake game from then on |
| Remake | of the Remake | a Remake game |

The program's mode is set once at the start and never changes while it runs. A new game always gets the program's mode. Classic refuses a game for
more than 8 empires and one of a campaign.

## A Remake game in Classic

- Its rule switches stay on, also those Classic does not offer: they are part of the game.
- The map has the original's zoom. Galaxies of the Remake lie between or beyond the original's four scales; the last step of ZOOM - is always the whole galaxy.
- The turn does not read the zoom of the map, which it does in a Classic game (#1233), because the Remake's rules do not know it.
- The key Z in a battle is taken only while a ship waits, as in the original. The battle is calculated by the rules of the Remake.
- Windows of a turn that nobody had read when the Remake saved open after loading, because they stand in the file. New ones that only the
  Remake has are not made.

## Tests

`tests/app/program_mode_test.cpp` (no game data) and `tests/app/classic_same_screens_data_test.cpp` (the player's data): the same game, once written by Classic and
once by the Remake, is loaded in two Classic programs. Every window gets the same keys, clicks, wheel turns and drags; screens, pictures, pointers, fades
and sounds have to be equal.
