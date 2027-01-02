# Files of the player that cannot be read or used

Status 2026-12-27 (#1113, #1114, #1724; saves: #992, #1057, #1061, #1111). A virus scanner, a backup or a cloud folder can hold a file for
a moment so that nobody else may read it. The file is there and whole. A power failure or an editor can damage one for good. This page is
the one rule for every file of the player and the list of all of them.

## The rule

1. **There but not readable is never "missing" and never "damaged".** `ReadError::Why::unreadable` (`core/read_file.hpp`) says it.
2. **The program waits a moment:** it tries again every 50 ms, at most for one second (`kPatience`). Only a file that is held costs this
   time; one that can be read or is missing costs none. While it writes the settings during a game it does not wait for a file it cannot read; at the end it does.
   A finished file that cannot take the old one's place is tried again in the same way (`take_place`, #1060): Windows refuses that while a virus scanner or another program only reads one of the two. A save and the settings wait
   for it during a game, too: a moment is better than no save. Nobody waits for a write-protected file.
3. **Nothing is written over a file that cannot be read.**
4. **Nothing is written over a content the writer does not know without a copy beside it:** a damaged file, or one that somebody else has
   changed since it was read. The copy is `<name>-old<ending>`, then `-old-2` and so on (`keep_old_copy`, `replace_known_file`,
   `core/safe_file.hpp`).
5. **Every file is written beside the old one and takes its place in one step** (`replace_file`), so a full disk, a crash or a power
   failure leaves the file of before.
6. **The player reads one plain sentence**, in his language and once a run, when it changes what he sees or keeps (`app/file_notices.*`). Remake
   only: Classic opens no box the original does not have, its log says it. Runs by a machine show none.
7. **A folder that cannot be listed is not empty.** "There is none" is only said when the folder was read to its end (#1731).
8. **What the player has switched on or chosen stays so** until the player switches it off or takes it away; that it cannot be used now is told
   each time it would count (mods, #1728).

A new file the program keeps for the player gets a line in the table and a test that really holds it (`tests/held_file.hpp`) and fills
the disk (`DiskFullAfter`, `core/safe_file.hpp`).

## What happens to each file

`tests/app/held_files_test.cpp` compares the first column with its own list and walks through the rows; the rest of a row has the test it
names. "Told" = one box in the Remake; Classic only logs it. "Log" = the player loses nothing by it.

| File | Missing | Held by another program | Damaged or empty | Too large | From a newer version | Its folder cannot be read |
|---|---|---|---|---|---|---|
| **settings (`openmoo2.ini`), with keys, build lists, chosen rules and mods** | written with the defaults, or from an older place | defaults for this run, told (also on the import screen); nothing is written until it can be read | defaults, told at every start until a setting is changed (also on the import screen, #1727); then kept as `openmoo2-old.ini` and a new one is written. A single wrong line: its default, told once | over 16 MB: defaults, told; renamed to `openmoo2-old.ini` when a new one is written | lines this version does not know stay | as held |
| **settings of an older place** | nothing to take over | told; taken over as soon as it can be read | told, and left alone; the next start looks again until a new `openmoo2.ini` is written (#1727) | as damaged | as `openmoo2.ini` | as held |
| **hall of fame** | empty; the Remake's begins as a copy of Classic's | empty, told at every look; the score of a finished game is not entered, told | empty, told once (#1729); kept as `HOF-REMAKE-old.M2` when the next score is written | over 1 MB: as damaged | has no version | as held |
| **custom race used last (`last-race.txt`)** | no button, as before the first own race | no button, told (#1734); tried again at the next new game | no button, told (#1734); the next own race replaces it | as damaged | as damaged | as held |
| **place of the window (`window.ini`)** | the window opens as the first time | the same, log | the same, log; written anew when the window changes | the same, log | the same, log | the same, log |
| **saves and their companion files, with notes, recording and campaign progress** | the place is empty | named as held in the list and at Continue | named as damaged; before it is written over it gets a `.backup` | as damaged | named as written by another version; stays | told at the start: no saves can be seen, and why (#1731). A folder that is not there and cannot be made: the same. While the program runs the page LOAD says it, for every place (#2238) |
| **kept games** | not in the list | named as held; never written over or taken away | named as damaged; the first to make room | as damaged | named as such; takes no place of a game | as the saves |
| **runs through campaigns (`RUN-....omrun`, #2103)** | the save goes on, or the campaign begins anew | waited for, one second for all of them together; then named in the list of campaigns, and by Continue when it was written last; not changed | named in the list; Continue asks before it goes on with an older save; before it is written over it is kept as `RUN-...-old.omrun` | as damaged | named as such in the list and by Continue; stays | as the saves |
| **mods** | switched on and gone from the folder: told once, then forgotten | told before every new game and in the window; stays switched on in its place, also when another version lies beside it (#1728) | the mistake with file and line, before every new game until it is repaired; stays switched on. A file that does not say which mod it is: "was not found, FILE may be its file" | as damaged | which version it needs, before every new game; stays switched on. A file with another content: told before every new game, with its mistake when it cannot be used, until the player decides in the window; the box says how | told; every choice stays. The same for a named folder that is not there: the window makes no empty one in its place (#1728) |
| **campaigns** | not in the list | in the list with the file that cannot be read | in the list with file and line | in the list with the size | in the list with the reason | a line of the list says so (#1731) |
| **own pictures** | the usual painting | another picture, log; asked again at the next scene | another picture, told once with the reason (#1177); a council picture without its text file, or with a wrong one: told once (#1733) | as damaged, with the limits | as damaged | the usual painting, log |
| **own music and sounds** | the game's own sound ([`own-sounds.md`](own-sounds.md)) | waited for, one second for all of them together; then the game's own, log, and looked for again every ten seconds for five minutes, without waiting | the game's own; the first one of a run is told with the reason. In a mod: as every mistake of a mod | as damaged, with the limits | as damaged | the game's own, log; looked for again |
| **rule tables** | the program does not start; a box names the folder | waited for (#1732); then the program does not start, and a box names the file | the program does not start; a box names file and line | the same | the same | the same |
| **imported game data** | the import screen; a named folder that is not there is named, with what helps (#1731) | tried twice; a turn, an order, a window or a click says which file it was (#541, #1730); one that is back works at the next try | the same | the same | does not happen | the import screen says that it cannot be read and that no import is needed (#1731) |
| **what the program remembers for itself** | made anew | told or checked once more, log | the same | the same | the same | the same |

The last row: `settings-notice.txt`, `classic-texts-warning.shown`, `edition-check.cache`. A click that fails for any other reason than a file of the
data only stands in the log (`cannot_open`, `game_inputs.hpp`): such a reason would be a fault of the program.

## Held files in detail

| File | Held while it is read | Held, or the disk is full, while it is written |
|---|---|---|
| `openmoo2.ini` | the defaults count for this run, the player is told; the file stays | nothing is written; the player is told; tried again with the next change and at the end |
| the settings of an older place (`settings.ini`, `openmoo2.ini` of the user's folder) | not taken over yet, the player is told; no new `openmoo2.ini` is written until it can be read | never written. Has the disk no room for the new `openmoo2.ini`, this run uses the older settings and takes them over later (#1528) |
| `openmoo2-old.ini`, `-old-2` | such a copy is left alone, the next name is taken | no copy: the file itself is not changed |
| `HOF.M2` and `HOF-REMAKE.M2`, the halls of fame of Classic and the Remake (a damaged one is kept as `HOF-old.M2`, `HOF-REMAKE-old.M2`) | the page is empty and the player is told; held while the Remake's is made as a copy of the other: the same, and tried again the next time ([`../re/hall-of-fame.md`](../re/hall-of-fame.md) section 4) | the table stays; the score of the game is not entered and the player is told after the pages of the end |
| `window.ini`, how the window was left | the window starts as the first time; the file is written only when the player changes the window | the place of before stays; tried again after the next change and at the end |
| `last-race.txt`, the custom race used last | not offered this time, asked again the next time | the race of before stays. Every new custom race replaces the whole file, so nothing of it is needed |
| `settings-notice.txt`, wrong lines he was told of; `classic-texts-warning.shown` | he may be told once more | he is told once more |
| `edition-check.cache` | the check of the game data runs again | the same at the next start |
| `import-manifest.json` in the data folder | the folder still counts as imported; what needs the list says that it cannot be read | only an import writes it, which puts back what was there when it fails ([`../tools/import.md`](../tools/import.md)) |
| saves, their companion files, `CLOSED`, `AUTOSAVE`, `QUICKSAVE` | named as held, not as damaged; never loaded without the companion file | the old game stays; an automatic save goes to `CLOSED` ([`save-games.md`](save-games.md), [`save-sidecar.md`](save-sidecar.md)) |
| `KEPT1` and so on, `.backup` of older versions | named as held in the load list | never written over; a kept game that has to go goes the next time ([`kept-games.md`](kept-games.md)) |
| `playthroughs.txt`, the names of playthroughs (#2974) | they have the names of their rulers this time | waited for, one second; then the old names stay, and the player is told |
| saves the player deletes (#2973, #2976) | waited for, one second; then none of them goes, and the player is told which file it was | the same, when no folder for them can be made ([`load-page.md`](load-page.md) "Deleting") |
| `RUN-....omrun`, the runs through campaigns | waited for; named in the list of campaigns and by Continue | waited for, too; then the state of before stays, and it is written again at the next turn or station. The save of the map has the way as well ([`campaign.md`](campaign.md) section 24) |
| own pictures, own music and sounds, mods | left out, asked again the next time; the table above says what the player reads ([`own-pictures.md`](own-pictures.md)) | never written |
| campaigns | as in the list above | a drop (#2526) makes a new copy after confirmation. REPLACE removes only the checked old file, after the new one has been written and read back |
| rule tables | waited for as every file; then the program does not start, for no game can be played without them | never written |
| logs and reports of a crash | never read by the game | the game goes on without them |

**No file of their own** have the message log, the notes on the map, ship designs and names, the build items that wait, exploring ships, the
recording, the goals of a campaign's map and the rules of a game: they are in its save. Build lists, keys, the rules chosen last
and the last save slot are in `openmoo2.ini`.

## The settings: only what has changed

A run of the program knows what it has read of `openmoo2.ini` (`SettingsFile`, `app/settings_store.hpp`) and changes only what is different
since; the rest of the player's lines it takes from the file as it is now ([`settings-file.md`](settings-file.md)). So

- a file that could not be read at the start keeps every setting but the ones the player has changed in this run;
- what an editor or a second running program has written meanwhile stays, unless this run has changed the same setting;
- a file that was emptied or deleted meanwhile gets everything back the program knows, also mode, folders and window;
- a file of an older version, in an old encoding or with old line ends, and one that is no text at all, is kept as `openmoo2-old.ini` first (#669, #1045, #1060).

While the file is held at the start, or nothing in it can be used, the program also does not know which mode, data folder and save folder it names: it starts the
Remake with the usual folders, and says so. No file is changed by that, and the next start is right again; a game played in this run is in the usual
folder of the saves.

## Continue

*Continue* of the Remake takes slot 10 or the save of a closed window (`CLOSED`), whichever is newer (`continue_slot`, #603, #1114):

| The newer one | What happens |
|---|---|
| can be loaded | it is loaded; when something was written later, or a further state of the same game lies beside it, the player is asked first ([`save-games.md`](save-games.md) "What Continue opens", [`kept-games.md`](kept-games.md)) |
| is held, or its companion file is | the button works, and the click waits for it for up to a second (below); then it says that the file cannot be read now; the older game is not opened |
| is damaged, or this program cannot load it | the player is asked whether the older one is to be loaded; the question names both files and the older one's date |

**One Continue reads some files several times** (#2904): slot 10 as a slot, as a state to compare with the others, and for the run of its campaign. Another program can take it between two of them, and then the comparison
knows nothing of it: a save of the same turn looked like another game and was asked about, or a question that belongs there did not come. So whenever any file a step reads is held (`look_patiently`, `save_look.hpp`),
the whole step is taken again, and nothing is decided from half of the files. Each click, on the button or on an answer, has one second for all its looks together (`ClickWait`); loading the save itself has its own, as
every load. One that was held for a whole second and is passed over costs the next clicks nothing until it was free once; one the player was told of is waited for again. When the second is over and only a later reading of the save to be opened found it
held, the click says that it cannot be read now. Any other save that is still held then is passed over as before. The main menu, which only asks what
its buttons can do, waits for nothing. `tests/app/continue_reads_test.cpp` holds the file at each single reading (`HeldAtReading`, `core/read_file.hpp`).

In Classic the button knows slot 10 alone and is dark while that cannot be loaded, as in the original. It waits for nothing.
