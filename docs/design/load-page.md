# The page LOAD of the Remake

Status 2026-12-27 (#1800). Classic keeps the original's list ([`../re/game-menu.md`](../re/game-menu.md)) with its switch between several lists;
nothing here is in it. What the files are: [`save-games.md`](save-games.md), [`kept-games.md`](kept-games.md).

## What the player sees

LOAD in the main menu, in the menu of a running game and in the set-up for several people opens the same window. It is made of the parts of our
other windows ([`native-look.md`](native-look.md)): the frame one piece wider and one higher than the original's, ten saves in sight, a scroll bar when there are more,
three buttons.

| Page | Lines | Buttons |
|---|---|---|
| saves | name, star date, time, one or several players; at the right which file it is ("Slot 3", "Quick", "KEPT2", a file's name) | LOAD, FOLDER, CANCEL |
| places | where the saves come from, see below | CANCEL |
| folders | the folders and saves of a folder, nothing else | CHOOSE, UP, CANCEL |

- A click on a save loads it, as in the original's list. LOAD takes the bright one: the slot used last, else the save written last.
- Empty slots have no line; the slot's number stands at the right.
- CANCEL, Escape and the right button go one page back, and from the saves back to the menu.
- LOAD GAME of the main menu is never dark: the first game may lie on a stick.
- Keys as everywhere ([`play-without-mouse.md`](play-without-mouse.md)); the first letter of a button presses it, Backspace is UP.
- The second half of a double click that opened a page counts on no line of it.

## The places

| Place | Files, in this order |
|---|---|
| Current Saves | the slots 1 to 10 (of a slot with both formats the newer file), the older files of such slots, then quick, automatic and all other saves, the newest first |
| Backups | the kept games, then the `.backup` files that hold a game, the one played last first |
| Original Game | the slots of the original's folder; only when there is one |
| Last Folder | the folder chosen last (`game_load_folder` in `[remembered]`); only when there is one |
| Choose Folder | leads to the page with the folders |

A folder the player has chosen shows every save in it, kept ones and backups too, the newest first, each with its file name; of more than 1,000 the newest 1,000, and
the line below says so. The page opens with the current saves every time.

## The walk through the computer

- It begins in the folder chosen last, else in that of the saves; when that is gone, in the nearest folder above it.
- UP from a root leads to the places of the computer: on Windows the player's own folder and the drives with their kind, elsewhere the own folder, the root and where media are mounted.
- Folders by name, those with a point in front last; folders of Windows itself (`$...`, `System Volume Information`) are left out. A link that leads
  nowhere and a name that is no text have no line. At most 5,000 folders and as many saves are listed.
- A folder that cannot be opened or is gone says so and cannot be chosen; UP still works.

**It only reads.** No file is made, moved, changed or deleted there. A game loaded from elsewhere goes on in the player's own folder: `save_dir` stays, so
leaving it writes slot 10 there, and what stands there is kept as before every save ([`kept-games.md`](kept-games.md)). The slot used last stays the one it was.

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
