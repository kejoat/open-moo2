# Files of the player that another program holds

Status 2026-12-25 (#1113, #1114; saves: #992, #1057, #1061, #1111). A virus scanner, a backup or a cloud folder can hold a file for
a moment so that nobody else may read it. The file is there and whole. This page is the one rule for every file of the player and the
list of all of them.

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

A new file the program keeps for the player gets a line in the table and a test that really holds it (`tests/held_file.hpp`) and fills
the disk (`DiskFullAfter`, `core/safe_file.hpp`).

## All files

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
| own pictures, campaigns, rule sets, mods | left out with a line that names the file, asked again the next time. A picture whose content cannot be used is no held file: the player is told ([`own-pictures.md`](own-pictures.md)) | never written |
| logs and reports of a crash | never read by the game | the game goes on without them |

**No file of their own** have the message log, the notes on the map, ship designs and names, the build items that wait, exploring ships, the
recording, the progress of a campaign and the rules of a game: they are in its save. Build lists, keys, the rules chosen last, the step
of the tutorial and the last save slot are in `openmoo2.ini`.

## The settings: only what has changed

A run of the program knows what it has read of `openmoo2.ini` (`SettingsFile`, `app/settings_store.hpp`) and changes only what is different
since; the rest of the player's lines it takes from the file as it is now ([`settings-file.md`](settings-file.md)). So

- a file that could not be read at the start keeps every setting but the ones the player has changed in this run;
- what an editor or a second running program has written meanwhile stays, unless this run has changed the same setting;
- a file that was emptied or deleted meanwhile gets everything back the program knows, also mode, folders and window;
- a file of an older version, in an old encoding or with old line ends, and one that is no text at all, is kept as `openmoo2-old.ini` first (#669, #1045, #1060).

While the file is held at the start, the program also does not know which mode, data folder and save folder it names: it starts the
Remake with the usual folders, and says so. No file is changed by that, and the next start is right again; a game played in this run is in the usual
folder of the saves.

## Continue

*Continue* of the Remake takes slot 10 or the save of a closed window (`CLOSED`), whichever is newer (`continue_slot`, #603, #1114):

| The newer one | What happens |
|---|---|
| can be loaded | it is loaded; when something was written later, or a further state of the same game lies beside it, the player is asked first ([`save-games.md`](save-games.md) "What Continue opens", [`kept-games.md`](kept-games.md)) |
| is held, or its companion file is | the button works, and the click says that the file cannot be read now; the older game is not opened |
| is damaged, or this program cannot load it | the player is asked whether the older one is to be loaded; the question names both files and the older one's date |

In Classic the button knows slot 10 alone and is dark while that cannot be loaded, as in the original.
