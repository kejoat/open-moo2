# The windows LOAD and SAVE of the Remake

Status 2027-01-02 (#1800, #1802; deleting, names and more slots: #2973 to #2976). Classic keeps the original's list ([`../re/game-menu.md`](../re/game-menu.md)) with its switch between several lists;
nothing here is in it. What the files are: [`save-games.md`](save-games.md), [`kept-games.md`](kept-games.md).

## What the player sees

LOAD in the main menu, in the menu of a running game and in the set-up for several people opens the same window. It is made of the parts of our
other windows ([`native-look.md`](native-look.md)): the frame larger by whole pieces than the original's, ten saves in sight, a scroll bar when there are more,
two rows of buttons (`MetalPanel::rows`): RENAME and DELETE above, the familiar ones below. The pages behind FOLDER have the lower row alone, with their list at the same place.

| Page | Lines | Buttons |
|---|---|---|
| playthroughs | three in sight: a small map, whose game it is, what is known of it | LOAD, RENAME, DELETE, FOLDER, CANCEL |
| saves | name, star date, time, one or several players; at the right which file it is ("Slot 3", "Quick", "KEPT2", "Backup", a file's name) | LOAD, DELETE, FOLDER, CANCEL |
| places | where the saves come from, see below | CANCEL |
| folders | the folders and saves of a folder, nothing else | OPEN, UP, CANCEL |

- A click on a save loads it, as in the original's list. LOAD takes the bright one: the slot used last, else the save written last.
- **The save written last stands first,** in every place and at every opening; files of the same time keep the order of the slots. The date is that of the file, also when it lies in the future (#1853). So a list that is still being read only grows at its end.
- Empty slots have no line; the slot's number stands at the right.
- A save without a name in a slot has the original's words with the slot's number; in no slot (a chosen folder) our own without one (#2241).
- Another language chosen with F10 over the page counts at once for every line (#2240).
- CANCEL, Escape and the right button go one page back; from the first page, playthroughs or saves, back to the menu.
- LOAD GAME of the main menu is never dark: the first game may lie on a stick.
- Keys as everywhere ([`play-without-mouse.md`](play-without-mouse.md)); the first letter of a button presses it (of its word the first one that no button before it has: LADEN is L, LÖSCHEN is S), Backspace is UP, Delete is DELETE, F2 is RENAME. While a name is typed all keys are the field's. A key that is held down asks nothing twice.
- The second half of a double click that opened a page counts on no line of it.

## The playthroughs (#1802)

A place with the saves of two or more games begins with them, the one played last first; with one game its saves come at once, together with files that are no game.

- **Which saves are one game** tells `game_identity` ([`kept-games.md`](kept-games.md) "Which saves are the same game"): nothing new stands in a save. The original's file and the
  Remake's of one game are one playthrough here. A campaign is one over all its maps and attempts.
- A click chooses, LOAD, a double click or Enter opens. The list of saves then shows this game alone, with the real numbers of its slots; CANCEL comes back.
- **Lines:** the name (by itself the ruler's, below), single game and number of stars, race and empires met, star date and level, time and kind of the newest save, colonies, systems and saves. A campaign has its
  title and the map instead, a game of several people how many they are and where they play.
- **Not told:** how many empires there are, for the player may have had the number drawn (#705): only those he has met. The size of the galaxy as a word: a save does not hold it, larger
  galaxies have none; so the number of stars. Of a game of several people no colony, no system, no ruler and no mark on the map (#572). The lines of its saves name nobody either: under Backups they
  say how many people, and so does a save that is called after one of them, as the original names it; a name somebody has typed stays.
- **The small map** is drawn from the star table: places and colours of the stars, which everybody sees on the big map from the first turn, and a green frame round the stars with an own
  colony. No picture of the game is loaded for it.
- **Other files** come last: damaged ones, those another program holds, those of another version. So no file is out of reach.
- While the saves are still read the playthroughs come in their final order, for the newest file is read first; those that are there can be opened. **The page never changes by itself** (one exception, a playthrough whose saves are gone, below):
  once the playthroughs were shown they stay, also when it turns out that there is only one, and CANCEL comes back to them. "Other files" appears at the end when all is read.

## Names (#2974)

- RENAME makes a text field of the first line of the chosen playthrough ([`text-fields.md`](text-fields.md)). Enter, the same button (DONE meanwhile) or a click beside the
  field keep the name; Escape, CANCEL and the right button do not. An empty name gives back the one it has by itself.
- **No save is written for it.** The names stand in `playthroughs.txt` in the player's own folder, one line for each: the start of a hash of the game (`game_mark`) and the name. So a game keeps
  its name over every further save, in the backups and in a folder on a stick, and `game_identity` knows nothing of it. A copy of the saves without that file has the names of the rulers again.
- The file is read and written by the rule for files of the player ([`held-files.md`](held-files.md)): held = the old names stay and the player is told; strange lines = a copy is kept; two programs take turns.
- By itself a game of several people says only how many they are (#572). A name somebody has typed is shown to everybody at the computer.
- With a name of its own a campaign has its title in the second line, a game of several people their number.

## Deleting (#2973, #2976)

**Nothing goes without a question that names it.** Only saves of the player's own folder (the place Current Saves) can go; everywhere else DELETE is dark.

| | DELETE on | goes |
|---|---|---|
| a playthrough | the chosen one | every save of this game in the own folder, and of the backups (`KEPT`, `.backup`) those that hold this very game; the question counts both |
| a save | the save clicked next (the button stays down, a line below the list says so) | this file with its companion. Its `.backup` stays, for that is mostly another game; of a slot with both formats the other file stays, whichever goes, and the question says so |

**Deleted saves are not gone:** they lie in the folder `Deleted` beside the saves, each deletion in a folder of its own named after its time, and CHOOSE FOLDER loads them from there. The program never
empties it; the player may. Why not the recycle bin of the system: a network drive, a stick and many Linux systems have none, and there the system deletes for good; its files come one by one, so a stop in the
middle leaves half a playthrough; and the game could not load from it. A new name on the same disk is one step that can be taken back.

**All or nothing** (`app/deleted_saves.*`): one deletion is one folder, one note and one step that makes it count.

1. The folder is locked against other programs of this login (`FolderLock`). Busy = nothing goes.
2. Every save must stand in this very folder, still be the one the player saw (size and time, also of the companion) and be readable. Else nothing goes, and the player reads which file it was.
3. `Deleted/unfinished.txt` names the files, then they move, each save before its companion. When all of them are there the note goes: that is the moment from which the deletion counts. What fails before brings back everything that has moved.
4. When the program ends before, the next look finds the note and puts the files back. It comes **before Continue, before the lists, and before every save that is written** (`undo_half_deletions`), so no new save takes the
   place of one that is to come back. When there is no note it costs one look for a file.
5. **No move and no note ever writes over a file** (`move_to_free_name`, `make_file`), whoever has made it and when. When another game has the place by then, the old save stays in `Deleted`.

Two computers with one folder on the network do not see each other's lock: one can take the deletion of the other for a broken one and put files back. The other notices it at the end and brings back the rest: nothing is lost,
and the player is told. Saves in a folder of their own for automatic saves (`--auto-save-dir`) are not deleted; the question says that they stay.

The game that is played goes on when its saves are deleted, and leaving it saves it again; the question says so. The way through a campaign (its run, [`campaign.md`](campaign.md) section 24) is no save and stays.

## Saving (#2975)

SAVE in the GAME menu opens the twin of this window (`ui/save_screen.*`): the slots in their order, the slot's number at the right, the name typed in the line as on the original's page; SAVE, DELETE, CANCEL.

- **Ten slots as long as one of them is free,** and no scroll bar. When all ten are in use (slot 10, the automatic save, counts), or one behind them is, ten more stand behind the last one in use, up to slot 99. Else an
  eleventh save could never begin.
- The files are `SAVE11` and on, in either format. LOAD calls them by their slot, too. Classic has the original's ten and shows the others among the further files.
- While a name is typed the list stands still. A name that is longer than its field shows the part with the cursor.
- A slot with a game of several people that is called after one of them says only how many they are (#572), and its field begins empty.
- It opens on the slot used last (`game_last_slot`, 1 to 99; Classic takes no notice of one behind the ten).

## The look of both windows

Designed first, chosen on 2027-01-02 from three ways. Places are in dots from the window's corner, which is at (141, 5) of 640x480.

| Part | Place |
|---|---|
| Window | 358 x 469; the strip below the list is shown twice, the side pipes go on with their own pieces |
| Upper row of buttons | 396 down: RENAME 21, DELETE 185, both 151 wide. In the lists of saves a dark field as large as RENAME names the save that is meant |
| Lower row | 429 down: LOAD 21, FOLDER 130, CANCEL 240, 96 or 97 wide; in SAVE 21 and 185, 151 wide. The recesses of the two rows meet |
| Typing | a dark field with a rim, 17 high, in the line itself; the small letters of that line go away meanwhile |
| Line that is meant | lit as under the mark, with a bright edge of 3 dots at its left |
| Scroll bar | 317 right, 34 down, 306 high; its look is the shared one (`draw_scroll_bar`) |
| Question (`ui/delete_box.*`) | 358 x 204 in the middle of the screen, a piece (58) higher when the note needs more than two lines; the small map with name, race and how many saves, or slot, name and date; CANCEL 21, DELETE 185 |

**What is lit is what is meant.** In the lists of playthroughs and of slots the arrows choose: the chosen one is always the one under the mark, and every key and click looks there first, also when two keys come within one tick. In the
list of saves LOAD, the key Delete and the dark field mean the save under the mark, after the pointer has moved the one under it, else the bright one. A moved pointer takes over, and the keys go on from its line.
**In the question** only a click on DELETE or Enter on it is a YES: CANCEL has the mark first, no letter is a YES, and Escape, the right button and a click beside the window are a NO.

## The places

| Place | Files |
|---|---|
| Current Saves | the slots 1 to 99 (of a slot with both formats the newer file), the older files of such slots (under their file name when nobody knows which is newer), quick, automatic and all other saves |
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

**The walk only reads.** No file is made, moved, changed or deleted in a folder of the computer, in the backups or in the original's folder; only the player's own folder changes, by DELETE and RENAME. A game loaded from elsewhere goes on in the player's own folder: `save_dir` stays, so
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
| `ui/load_screen.*`, `ui/save_screen.*` | the windows; they know no files and ask a `LoadHost`, a `SaveHost` |
| `src/ui/src/save_rows.hpp` | what both share: lines of saves, the row of buttons and their keys, the scroll bar's place |
| `ui/delete_box.*` | the question before a save or a playthrough goes |
| `app/save_page.*` | the host of SAVE, and the words of the questions |
| `app/deleted_saves.*`, `app/playthrough_names.*` | moving saves into `Deleted`; the file with the names |
| `app/load_page.*` | that host: places, words, the bright line |
| `app/save_shelf.*` | the files of a place, their heads, a folder's content |
| `load_chosen` in `app/src/game_menu.cpp` | loading, as from every list: the running game is saved first (#1605), what cannot be loaded is explained |

Tests: `tests/ui/load_screen_test.cpp`, `tests/ui/save_screen_test.cpp`, `tests/ui/delete_box_test.cpp`, `tests/app/deleted_saves_test.cpp`, `tests/app/load_page_test.cpp` (made-up files), `tests/app/menus_data_test.cpp` (with the player's data, Classic too).
