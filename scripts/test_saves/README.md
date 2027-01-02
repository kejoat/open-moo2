# Test saves that lead to every screen (#2977)

Saves that open each screen of the program which is not there at once in a new or running game, with a German page that says
which save shows what. The saves hold the player's game data: they are never committed, only the script that makes them.

    py -3 -I scripts/test_saves/make_test_saves.py --program EXE --data DIR --scenes DIR --page DIR [--install DIR]

The program plays the games itself, headless and silent, in folders of its own below `--work`. Then every view of the
catalogue is opened with recorded keys, the screen has to be named in the log, and a picture is taken. `--install` adds the
saves to a folder; nothing that is there is changed.

Look at the pictures after every change of a view: the log names a screen that opened even when the picture shows the next
one. A view with several screens takes one picture for each (`'snap'` among its steps, `'snap 8'` for eight ticks after the
step before it: for what is there only for a moment).

Rebuild them after a change of the save format: run the script again with the new program. A folder that exists is left
alone, so move the old ones away first.

| File | What it holds |
|---|---|
| `catalogue.py` | every view: its screens, the save, the steps, the German text. A new screen needs an entry here |
| `recipes.py` | how each save is made: a game the program plays, then a few numbers raised |
| `omsave.py` | reads and writes the numbers of a save of the Remake |
| `screens.py` | the names of all screens, read from `src/` |
| `page.py`, `install.py` | the owner's page and list; putting the saves beside what is there |
| `test_mod.py` | a small mod with scripts, for the screens a mod opens |

`scripts/ci/test_test_saves.py` holds the catalogue against the source. `--only WORD` proves a few views while a recipe is
being worked on.
