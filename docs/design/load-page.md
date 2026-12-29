# The page LOAD of the Remake

Status 2026-12-27 (#1800, #1802). Classic keeps the original's list ([`../re/game-menu.md`](../re/game-menu.md)) with its switch between several lists;
nothing here is in it. What the files are: [`save-games.md`](save-games.md), [`kept-games.md`](kept-games.md).

## What the player sees

LOAD in the main menu, in the menu of a running game and in the set-up for several people opens the same window. It is made of the parts of our
other windows ([`native-look.md`](native-look.md)): the frame one piece wider and one higher than the original's, ten saves in sight, a scroll bar when there are more,
three buttons.

| Page | Lines | Buttons |
|---|---|---|
| playthroughs | three in sight: a small map, whose game it is, what is known of it | LOAD, FOLDER, CANCEL |
| saves | name, star date, time, one or several players; at the right which file it is ("Slot 3", "Quick", "KEPT2", "Backup", a file's name) | LOAD, FOLDER, CANCEL |
| places | where the saves come from, see below | CANCEL |
| folders | the folders and saves of a folder, nothing else | OPEN, UP, CANCEL |

- A click on a save loads it, as in the original's list. LOAD takes the bright one: the slot used last, else the save written last.
- **The save written last stands first,** in every place and at every opening; files of the same time keep the order of the slots. The date is that of the file, also when it lies in the future (#1853). So a list that is still being read only grows at its end.
- Empty slots have no line; the slot's number stands at the right.
- A save without a name in a slot has the original's words with the slot's number; in no slot (a chosen folder) our own without one (#2241).
- Another language chosen with F10 over the page counts at once for every line (#2240).
- CANCEL, Escape and the right button go one page back; from the first page, playthroughs or saves, back to the menu.
- LOAD GAME of the main menu is never dark: the first game may lie on a stick.
- Keys as everywhere ([`play-without-mouse.md`](play-without-mouse.md)); the first letter of a button presses it, Backspace is UP.
- The second half of a double click that opened a page counts on no line of it.

## The playthroughs (#1802)

A place with the saves of two or more games begins with them, the one played last first; with one game its saves come at once, together with files that are no game.

- **Which saves are one game** tells `game_identity` ([`kept-games.md`](kept-games.md) "Which saves are the same game"): nothing new stands in a save. The original's file and the
  Remake's of one game are one playthrough here. A campaign is one over all its maps and attempts.
- A click chooses, LOAD, a double click or Enter opens. The list of saves then shows this game alone, with the real numbers of its slots; CANCEL comes back.
- **Lines:** ruler and race, single game and number of stars, empires met, star date and level, time and kind of the newest save, colonies, systems and saves. A campaign has its
  title and the map instead, a game of several people how many they are and where they play.
- **Not told:** how many empires there are, for the player may have had the number drawn (#705): only those he has met. The size of the galaxy as a word: a save does not hold it, larger
  galaxies have none; so the number of stars. Of a game of several people no colony, no system, no ruler and no mark on the map (#572). The lines of its saves name nobody either: under Backups they
  say how many people, and so does a save that is called after one of them, as the original names it; a name somebody has typed stays.
- **The small map** is drawn from the star table: places and colours of the stars, which everybody sees on the big map from the first turn, and a green frame round the stars with an own
  colony. No picture of the game is loaded for it.
- **Other files** come last: damaged ones, those another program holds, those of another version. So no file is out of reach.
- While the saves are still read the playthroughs come in their final order, for the newest file is read first; those that are there can be opened. **The page never changes by itself** (one exception, a playthrough whose saves are gone, below):
  once the playthroughs were shown they stay, also when it turns out that there is only one, and CANCEL comes back to them. "Other files" appears at the end when all is read.

## The places

| Place | Files |
|---|---|
| Current Saves | the slots 1 to 10 (of a slot with both formats the newer file), the older files of such slots (under their file name when nobody knows which is newer), quick, automatic and all other saves |
| Backups | the kept games and the `.backup` files that hold a game |
| Original Game | the slots of the original's folder; only when there is one |
| Last Folder | the folder chosen last (`game_load_folder` in `[remembered]`); only when there is one |
| Choose Folder | leads to the page with the folders |

A folder the player has chosen shows every save in it, kept ones and backups too, each with its file name; of more than 1,000 the newest 1,000, and
the line below says so. The page opens with the current saves every time.

**A place that could not be read to its end is never called empty** (#2238, rule 7 of [`held-files.md`](held-files.md)): the page says that the folder cannot be opened, or that it is not there.
When another folder of the place could be read, its saves stand in the list and the line below says that not all are shown. The player's own folder may be missing until the first save, but
not when it could not be made either: on a drive that is gone, behind a link that leads nowhere, or with a file in its place. A folder that goes while its saves are read, and one whose list
breaks off, count the same; on the page with the folders, what was found until then can be opened.

**One name in two letter cases** (`SAVE1.GAM` and `save1.gam`, on Linux; #2237): the one written last stands in the slot, when nobody knows the one with the program's own spelling, and the
other has a line under its file name. The same holds for the lists of Classic, `CLOSED` and the original's folder. The program writes its own spelling and leaves the other file alone. When Classic so
writes over a file the slot does not show, that one gets a `.backup` first.

## The walk through the computer

- It begins in the folder chosen last, else in that of the saves; when that is gone, in the nearest folder above it.
- UP leads one folder up however the folder was written: a slash at its end, `.` and `..` are worked out first (#2243).
- UP from a root leads to the places of the computer: on Windows the player's own folder and the drives with their kind, elsewhere the own folder, the root and where media are mounted.
- Folders by name, those with a point in front last; folders of Windows itself (`$...`, `System Volume Information`) are left out. A link that leads
  nowhere and a name that is no text have no line. At most 5,000 folders and as many saves are listed.
- A folder that cannot be opened or is gone says so and cannot be chosen; UP still works.
- The sentence stands whole: two lines below the list (one when the path stands there too), else in the empty list itself (`ui::load_note`, #2093).

**It only reads.** No file is made, moved, changed or deleted there. A game loaded from elsewhere goes on in the player's own folder: `save_dir` stays, so
leaving it writes slot 10 there, and what stands there is kept as before every save ([`kept-games.md`](kept-games.md)). The slot used last stays the one it was.

## Long paths (#2094)

- Every file of the player is opened, listed, written and copied through the standard library, so one place decides for all of them: the manifest of the programs
  (`packaging/windows/utf8.manifest`, `longPathAware`). With long paths switched on in Windows, saves, folders, settings, campaigns and mods work past 260 letters.
- Windows has that switch **off** unless somebody sets it (registry `LongPathsEnabled`). Then, on LOAD (`openmoo2/core/long_path.hpp`):
  - a folder of about 248 letters or more: the page says that its path is too long (every place), not that it is empty or gone;
  - a single save of 260 letters or more in a folder that opens has no line, and the line below says how many there are;
  - an original save whose companion file has such a path is refused with that reason, as for a companion another program holds.
- The same is said elsewhere (#2150): an original's slot with a path that long is counted like any other save; saving names the folder or the file (Classic
  keeps its sentences, after a failed save and on the import screen); a mod with such a path stays on the player's list; quick load, `--load` and the question at Continue name the companion file instead of calling the save damaged; the start says it for the save folder, whether the player has named it or not; so do the mods window for the folder of the mods, and the import screen for the data folder.
- Linux takes 4,096 letters and 255 bytes for one name; past that the same is said.

## When a save has gone since the list was opened (#2095)

- The list of a playthrough that has no save left (deleted, damaged) gives way to the playthroughs; a damaged file stands there under "Other files".
- This happens by itself when the folder has been read again, after the box of the failed load: on a slow drive the list stands empty for a moment first, and CANCEL in that moment closes the page.
- A save another program holds keeps its line in its playthrough, so it can be tried again.

## Nothing waits for a drive

Folders and saves are read in a thread of their own (`Errand`, `app/errand.hpp`), for a network drive that is gone can take half a minute to say so.

- The page waits up to 120 ms before it opens, so a small folder is there at once. After that it opens with what there is, grows at its end and
  counts in the line below the list.
- Whoever goes to another folder or closes the page gives the errand up. Its thread sees that at its next step and changes nothing any more; nobody waits for it. When the program
  ends, it gets one second.
- What was read of a save is remembered until the program ends (`SaveHeads`, `app/save_shelf.hpp`): it is read again only when size or time of the file or its companion file are
  others. A file that another program holds, or that is younger than three seconds, is never remembered.
- A run by a machine waits for every errand, so it comes out the same every time.
- Drives without a medium open no box of Windows (`content::NoDriveBoxes`).

## In the code

| Where | What |
|---|---|
| `ui/load_screen.*` | the window; it knows no files and asks a `LoadHost` |
| `app/load_page.*` | that host: places, words, the bright line |
| `app/save_shelf.*` | the files of a place, their heads, a folder's content |
| `load_chosen` in `app/src/game_menu.cpp` | loading, as from every list: the running game is saved first (#1605), what cannot be loaded is explained |

Tests: `tests/ui/load_screen_test.cpp`, `tests/app/load_page_test.cpp` (made-up files), `tests/app/menus_data_test.cpp` (with the player's data, Classic too).
