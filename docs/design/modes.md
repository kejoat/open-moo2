# The mode of the program and the mode of the game

Status 2026-12-27 (#1515). Classic can load a game of the Remake ([`save-games.md`](save-games.md)). The program is then Classic and the
game is one of the Remake. So `app::Session` has two questions, and every place has to ask the right one:

| Question | Functions | Decides |
|---|---|---|
| How does the program look and act? | `program_is_classic()`, `program_is_remake()` | what one sees, hears, presses and is told, when something is saved by itself |
| What does this game calculate and store? | `game_is_classic()`, `game_is_remake()` | its rules, random draws, orders, the format of its file, what stands in the file, its recording, which of its states are kept |

In doubt it is the first one: Classic stays pure.

The fields `program_mode` and `game_mode` are set, not read. `scripts/ci/check_mode_questions.py` (ctest `mode_check`, also run by CI) refuses every
other reader, and every place that asks for the game's mode without standing in its list with a reason. The list counts the places of each
function, so one more question in a large function is seen. The start parameter `presentation` is a third way to the mode and is listed the same way.

## Which cases there are

| Program | Save | The game is then |
|---|---|---|
| Classic | of the original, or of Classic | a Classic game |
| Classic | of the Remake | still a Remake game: its rules, its file (`.omsave`) and its recording go on; everything else is as in Classic |
| Remake | of the original, or of Classic | taken over: a Remake game from then on |
| Remake | of the Remake | a Remake game |

The program's mode is set once at the start and never changes while it runs. A new game always gets the program's mode. Classic refuses a game for
more than 8 empires, one of a campaign, one whose map is not one of the original's four (more stars, a wide shape; not when the player's own rule
tables are in use), one with room for more than 500 ships, and one with the numbers of mods.

## A Remake game in Classic

- Its rule switches stay on, also those Classic does not offer: they are part of the game.
- The map has the original's zoom. Galaxies of the Remake lie between or beyond the original's four scales; the last step of ZOOM - is always the whole galaxy.
- The turn does not read the zoom of the map, which it does in a Classic game (#1233), because the Remake's rules do not know it.
- The key Z in a battle is taken only while a ship waits, as in the original. The battle is calculated by the rules of the Remake.
- **It loses nothing.** A further state or another way in a slot is kept (`KEPT1` and so on), a mere look writes nothing, and a slot whose game cannot be copied
  is written over only after a question ([`kept-games.md`](kept-games.md)); that question is the one box of the Remake Classic can show. What the Remake keeps in the
  file and Classic does not know (notes, message log, exploring ships, waiting build lists, recording) goes back into it. At loading the same things are put right as in the Remake.
- When NEW GAME cannot show the main menu, the running game stays what it is.
- Somebody whose empire fell is not told in Classic, as in the original. His name stays in the save, and the Remake tells him.
- Windows of a turn that nobody had read when the Remake saved open after loading, because they stand in the file. New ones that only the
  Remake has are not made.

## Tests

- `tests/app/program_mode_test.cpp` and "a game of the Remake loses no state in Classic either" in `kept_games_test.cpp`: no game data.
- `tests/app/classic_same_screens_data_test.cpp`, with the player's data: the same game, once written by Classic and once by the Remake, is loaded in two Classic
  programs. Every window gets the same keys, clicks, wheel turns and drags. Screens, pictures, pointers, fades, sounds, the sounds of clicks and music have
  to be equal. Behind a turn only every seventh step is tried, with A and Z always. A battle the player fights himself
  does not come up there; its key Z is in `tactical_hand_play_test.cpp`. A second test sends typed text, the number pad and the keys < and > through the whole program and compares the pictures.
