# Save games of the player

Status 2026-12-19 (#236). Where the saves are, what the GAME menu and the main menu offer, and the functions other features build on.
How the original does it: [`../re/game-menu.md`](../re/game-menu.md). File formats: ADR 0007, [`remake-save.md`](remake-save.md),
[`save-sidecar.md`](save-sidecar.md).

## The save folder

| Order | Source |
|---|---|
| 1 | `--save-dir DIR` |
| 2 | `save_dir` in `openmoo2.ini` ([`settings.md`](settings.md)) |
| 3 | the folder `saves` next to the program's data folder: Windows `%APPDATA%\OpenMOO2\saves`, Linux `~/.local/share/OpenMOO2/saves` |

It is created when the first game is saved. **A test run has no default folder** (#556): with `--headless`, `--frames`, `--input-script`,
`--snap`, `--snap-at` or `--window-shot`, or with a video driver of SDL that shows nothing (`SDL_VIDEO_DRIVER=dummy` or `offscreen`), the program neither
lists nor writes saves without `--save-dir`, also not when its window is closed. A headless run saves on closing only by the script command `close`
([`../tools/input-script.md`](../tools/input-script.md)), which needs a `--save-dir` outside the player's own folder. One function decides it for all of the player's folders
(`run_by_machine`, `app/options.hpp`; [`../configuration.md`](../configuration.md) "Test runs").

**The original's folder is never written to.** A folder that holds the original's archives or its program is refused as a save folder with a
message. Its saves are offered for loading on a page of their own: from the data folder when that is an installed game, else from the folder
the data was imported from.

## Files

| File | Written by |
|---|---|
| `SAVE1` .. `SAVE9`; in the Remake also `SAVE11` .. `SAVE99` (#2975) | the player, in the GAME menu |
| `SAVE10` | the original's automatic save (every 4th turn, switch "auto save" in the GAME menu, on by default), and leaving the program from inside a game; in the Remake also NEW GAME and LOAD in the GAME menu (#1522, #1605); in Classic also at once when a new game is made, without a name, as the original does (#990) |
| `QUICKSAVE` | F5 ([`comfort-features.md`](comfort-features.md)) |
| `AUTOSAVE`, `AUTOSAVE2` .. | the comfort setting `auto_save_every_turn`; the new one is written to `AUTOSAVE0`, then the older ones move on, then it takes its place (#1110) |
| `KEPT1`, `KEPT2` .. | the program itself, before it writes over another game or a further state of the running one ([`kept-games.md`](kept-games.md)) |
| `CLOSED` | closing the window, and in the Remake every automatic save for slot 10, only when `SAVE10` cannot be written, or when slot 10 is itself being loaded ("Closing the window" below) |
| `Deleted` (a folder) | the saves the player has deleted ([`load-page.md`](load-page.md) "Deleting") |
| `playthroughs.txt` | the names he has given to playthroughs (there, "Names") |
| `RESCUED` | the program itself when an error ends it during a game ("An error ends the program" below) |

Classic writes `.GAM` (an original save plus its sidecar), the Remake `.omsave`; both load in both modes, except the games that
Classic refuses, and says so ([`modes.md`](modes.md), "Which cases there are"). What a Remake game keeps in Classic and what
is Classic's: [`modes.md`](modes.md). A file of a later program is named as such, not as damaged. Every file is written completely under
a temporary name and then replaces the old one, so a full disk or a crash never costs the old save; the program waits until the disk has the new file before it takes the old one's place, so a power failure does not either (#992). Classic replaces its
two files together or not at all ([`save-sidecar.md`](save-sidecar.md) "Writing"). `--auto-save-dir` moves slot 10, the quick
save and the turn's auto-saves elsewhere (for scripted runs).

### What stands in the way (#556, #1122)

Before the program writes over a file of the table above that holds **another game** than the running one, with a game of the Remake (whichever program plays it) also a **further state of the same
game**, it keeps that file as `KEPT1`, `KEPT2` and so on: of each game the end of every way that was played, for up to ten games. The whole rule, what happens when it is not
possible, where the player finds the files and what becomes of the `.backup` files of older versions: [`kept-games.md`](kept-games.md).

In Classic slot 10 is written as soon as a new game is made, as in the original (#990). Such a first save (no name, first date) has not been played, so it
is not kept itself. A save without a name at the first date that somebody copies into slot 10 counts as such a first save, too.

Classic keeps another game, too, although the original would simply write over the file: it is the player's, there would be no way back, and no rule of the game
depends on it. It shows no box of its own.

A file whose bytes (with the sidecar) are exactly what the program wrote or loaded for the running game is compared, not taken apart (#580): the session knows their size and SHA-256 (#1954). Anything else gets
the whole check. No other OpenMOO2 can write there between that look and the write ([`kept-games.md`](kept-games.md) "Several programs").

### Damaged files (#574)

A file that is no save any more (zeros after a power failure, rubbish, cut, empty) is written over like any other, with its backup; a place never
stays blocked. **A save of the original in a place where the Remake writes its own format is not written over**: the original could not load
it afterwards. The player is told so in the game's language and moves the file or takes another place. Such a save is known by its beginning
(`save::is_original_save`): the format number `0xE0`, without which the original loads nothing. Whatever
else a file holds is unknown and counts as damaged. In Classic the place holds the original's format anyway, so nothing is refused there.

### Saves of another size (#993)

Every save of the original 1.31 and 1.40 has 208,000 bytes. A file that is only shorter in the last 1,000 bytes (the original reads them and throws them away) lacks nothing: it loads, and the next save has the whole size. Every other size is refused when it is loaded, in both
modes, with both numbers and the community 1.50 patch as a possible cause: its newer saves have another layout, and a game that can never be saved again is no game to play for hours.

### Impossible numbers (#689, #714, #991)

Before a loaded game takes the place of the running one, `save::broken_link` looks at the numbers in it that **name a record** or **count the entries of a list inside a record**, in Classic and in the Remake. The first impossible one refuses
the file with the record, the number and the limit ("colony 3 has 99 colonists, the most possible is 42"); the running game goes on and the file stays as it is. Only records in use count: free ones hold rests of older games.

| Record | Looked at | Possible |
|---|---|---|
| star | its planets; the other end of its wormhole; for each empire in the game the governor and the star where new ships gather | a planet, star or leader of the game, or none |
| planet | its star, its colony | a star of the game; a slot of the colony table, or none |
| colony | owner, planet | an empire and a planet of the game |
| colony | number of its colonists, the kind of each | 0 to 42; 10 kinds (15 in a game for 13 empires) |
| colony | the seven entries of the build list | a building 0 to 48, a ship slot (-100 - n, down to -2099 in a game with 2000 ship records), the original's own codes between them |
| leader in service, on the way or offered | empire; the ship or the star of the post | an empire of the game, or none for an idle one; a ship slot or star, or none |
| empire in the game | home planet, the star its computer player gathers at, the leader offered to it | a planet, star or leader, or none |
| empire in the game | number of colonists on their way, the planet of each | 0 to 25; a planet of the game |
| empire in the game | form of government (#2880) | 0 to 7: the turn stops at any other, as the table of the defence against spies has no row for it |
| ship in use | star or journey; officer; owner | a star of the game; a leader, or none; an empire's number, the invaders, the guardian or a monster |

The counts of the tables, the nebulae and the size of the galaxy are checked where they are read (`save.cpp`, `game_state.cpp`). Numbers of messages and spy reports that lead too far are cut to their lists, a wrong place in the history graph writes
nothing, and a wrong number for the player at the computer becomes the first human.

**Not looked at:** the targets of events and messages, because their meaning changes with the kind; and numbers that choose a row of the rule tables (kind of planet, race, hull, weapon). The tables read 0 outside. Of a race that is its number, its colour, the character of
its computer player and the 30 picks behind the government: a test gives each of them impossible values, and the turn runs (#2880). In 9,600 different saves of the original (2027-01-01) the government is always 0 to 7. Tried on
2026-12-24 with 2,162 files with one changed number each, of every kind: 246 were refused, all others played four turns, and the program never ended.

**Measured** on 2026-12-24: none of 6,953 different recorded saves of the original has an impossible number, and none of 326 Remake saves of our tests (10 with more than 8 empires, 7 with more than 72 stars). The original itself checks only the format number when it loads (*static*); what it does
with such a file was not tried.

**What gets through does no harm (#1561):** the tables of the game (`sim::RecordTable`) and, since 2026-12-27, the working tables of the computer players
(`sim::CheckedTable`) read 0 for a place outside and drop what is written there. `tests/save/damaged_turns_test.cpp` changes the bytes of the header, of a star,
planet, colony, ship, leader and empire in use and of what follows the tables, one, two or three at a time, loads the game as the program does and plays on:
31,000 to 125,000 changes in each of seven games (three made-up ones, one of them with 13 empires, and four saves of the original) ended the program in no case.

### Games that a fault of ours has damaged (#1183, #1184)

Three of the impossible numbers above could come from play until 2026-12-25, and every save of such a game was refused from then on. They are put right as the
first thing after reading, before anything else looks at the game, in all three formats and in both modes:

- **More than 42 colonists** (`save::take_surplus_away`): the first 42 stay, whatever number the file says; what stands behind their places is never read as
  people. The words of the others lie on the growth numbers behind the list: growth starts again at 0 where they lay, and where it is a number no colony can have
  (122,198 colonies in use of 8,048 recorded saves have 0 to 999, and 40 colonists at most). The Remake names the colonies in one sentence, to each human
  only his own; Classic writes them to the log.
- **A colony that belongs to "8 + n"** (16 + n in a game for 13 empires; `save::take_up_offers`): the number only means that the star was offered to empire n
  ([`council.md`](../re/council.md)). It gets the colony when it is still in the game, else the computer empire with the most colonies; without one the
  save stays refused. Only the log tells of it.
- **A colonist of a kind that does not exist** (`save::mend_kinds`), also in a colony of 42 or fewer: when somebody leaves, the last word of the list takes
  his place, and that of a 43rd was no colonist any more after a turn of growth. He becomes one of the colony's owner. Only the log tells of it.

What the empires of these three make is then calculated anew, as after an order. The recording inside such a save is given up, and a new one begins with the game as it goes on:
the old one would come out differently from the turn of the fault on. A save from the middle of a turn goes back to the beginning of that turn when it comes out differently.

### Numbers that may name nobody (#1386)

Some of the numbers above may just as well say "none", and the game goes on without any loss. `save::mend_links` writes "none" there right before the check, in all formats and in
both modes, with one line in the log for each, and the save loads:

| Number | Becomes |
|---|---|
| the employer of a leader in service or offered is no empire | he is among the free leaders again, and no ship and no star names him |
| the post of a leader | none; who was on the way there waits for a new one |
| ships of the invaders counted in one of the size classes 5 to 8, which have no design (#2045) | none of that size |
| more than 999 ships of the invaders of one size (the rule tables allow at most 255) | 999 |
| the officer of a ship, the governor of a star, the leader offered to an empire, the star a computer player gathers at | none |

**One of these states is no damage:** idle with employer 255. The original's own rules make it ([`leaders.md`](../re/leaders.md) 5, `fix.leaders.gone_stays_gone`), and until 2026-12-26 ours refused every
save of such a game. Classic leaves that leader alone, as the original does; the Remake puts him back among the free ones. The recording of the game stays whole: it ends
with the game as the file has it, and what was put right follows as a change.

Everything else stays refused: a planet, star, colony or empire that does not exist has no "none" that would leave the game whole, and a wrong number there means that the file itself is
damaged.

### Closing the window (#603)

The X of the window saves the game to slot 10, as leaving through the menu does; in the Remake neither writes anything when the game was only looked at
(`nothing_played`, [`kept-games.md`](kept-games.md)). When the saving fails (write-protected or held file, a folder of that name, a save
of the original in the place, a game there that cannot be kept):

1. The game goes to the file `CLOSED` in the same folder. The load lists show it among the other files. *Continue* of the Remake takes it while it is newer
   than slot 10, and never opens an older game without a word ([`held-files.md`](held-files.md) "Continue", #1114); Classic continues with slot 10
   alone, as the original. In the Remake the automatic save of a turn and leaving through the menu go there, too; the message list has a line about it.
2. When that fails too (full disk, folder gone), the window stays open and the game asks whether to leave anyway, with the reason, like the menu.

**Nobody is asked** when the system ends the program: when Windows signs out or shuts down (`platform/session_end.hpp`), and after a signal on Linux.
Then only step 1 is left, and the log says when it failed. The same for test runs (`run_by_machine`), which never wait for an answer.

**A game that is over is not saved** (#1130). From the first film of its end on it counts as left (`Session::in_game`), in both modes, as after the way back
to the main menu: slot 10 and `CLOSED` stay as they are, nobody is asked, and *Continue* offers the last automatic save: up to four turns before the end,
one turn with the save of every turn. The original changes
no save at the end either; the score goes into the hall of fame of the program's mode ([`../re/hall-of-fame.md`](../re/hall-of-fame.md) section 4). A game of several people goes on, and is saved, as long as one of them is left. When
the pictures of the end cannot be read, the player is back on the map and his game is saved as before.

### An error ends the program (#1179)

An error nobody catches in the main loop (a fault of the program, a graphics driver that does not come back) ends the program. Before that the game goes to a
file of its own, `RESCUED` (`app/last_save.hpp`), in both modes. **No other save is touched**: such an error usually comes from the game itself and comes
again, and a game that cannot be shown must not take the place of the last good one. What stands in `RESCUED` already is kept as everywhere
([`kept-games.md`](kept-games.md)).

**Which state:** the game as it was when the last picture was begun.

| The error comes | Saved is |
|---|---|
| while drawing, with the sound, in the graphics driver | the game with the last order |
| after an order in the same round | the game before that order |
| in a battle, at a question or anywhere else in a turn, also in the round in which it ends | the game before TURN, without the turn: it works on a copy, and its record may hold half a move. With several people at one computer one of them has to end his turn again, else loading would run it at once |
| nothing was played since the game was loaded (Remake) | nothing: its file has it. A file from the middle of a battle has not: then the game before that turn is saved, for the battle may bring the error again |
| in the main menu, at the end of a game, in the round in which another game was loaded or begun, in a campaign that forbids saving, in a test run | nothing |

**It cannot hang:** the thread of a turn only waits at that moment, and a file or a folder that another program holds is waited for a few seconds at most.
An error while saving is only logged; the first one goes on to `main_entry`, which writes it to the log. A crash (`std::terminate`, a wrong memory access)
saves nothing, for the memory cannot be trusted then.

**The box after the error** names the file. When the game could not be saved it promises nothing: older saves are unchanged, and in a campaign that forbids
saving the map is lost.

### What Continue opens

**One rule (Remake): of all states the one written last is offered, and nothing newer is passed over without a word** (#1179). Continue has slot 10 or `CLOSED` by itself, whichever
is newer (`continue_slot`). Which of two saves is newer, also after a wrong clock: [`kept-games.md`](kept-games.md) "Which one is newer" (#1853). Before it opens that one it looks for anything that is not surely older (`newer_states`) and asks, one question after the other (`ContinueStep` in `app/game_menu.hpp`). After a YES it goes on comparing with the save he took.

| Written later than that slot | Continue |
|---|---|
| `RESCUED`, of any game | asks, and says that the error may come again |
| any save of the same game, also `AUTOSAVE`, `QUICKSAVE` and the slots 1 to 9 | asks with the dates of both; also when the later one is not as far, because the player had gone back |
| `AUTOSAVE` or a `CLOSED` of Classic, of another game | asks, and names the rulers of both |
| a save that lies on the way to that slot ([`kept-games.md`](kept-games.md)), or holds the same as the one of the same TURN | nothing: nothing is lost |
| a kept state (`KEPT1` ...) that had to make room for just that slot, and has the later time only because the clock was put back in between ([`kept-games.md`](kept-games.md) "Which one is newer", #2904) | nothing: it is older |
| slots and quick saves of another game | nothing: the player put them there himself |
| an automatic save that is held or damaged | says so, as for slot 10 ([`held-files.md`](held-files.md)) and offers the newest one that can be loaded |
| no slot 10 and no `CLOSED`, or a damaged one alone | the newest of `RESCUED` and `AUTOSAVE` is offered |

Of several the one written last is offered, so a save of every turn that is newer than `RESCUED` comes before it. After a NO the next one that is not covered by it is asked about, at once
(another game, or a save of a wrong clock); once the player has played on, none of them again (`declined_states`, [`kept-games.md`](kept-games.md)). When nothing was written later, a state that is further is still offered ([`kept-games.md`](kept-games.md) "Continue asks"); `RESCUED` is one of those, too.
**A story between two maps of a campaign** is in no save but in the file of its run ([`campaign.md`](campaign.md) section 24, #2103). When that was surely written after everything above, Continue goes on there and asks nothing;
when nobody knows (a wrong clock), it asks about the run first.
In ordinary play nobody sees a question: leaving writes slot 10 last. The load list shows `RESCUED` under "Saved after an error".
**Classic** shows it there, too, and continues with slot 10 alone, as the original.

## What the player sees

- **Classic** shows the original's menu, pixel for pixel.
- **Remake:** LOAD and SAVE open windows of their own, with other places and folders, deleting, names of playthroughs and more than ten slots ([`load-page.md`](load-page.md)).
- **Classic:** when there are saves beyond the ten slots, the load pages get a switch between their two buttons (also Page Up / Page Down): the ten slots, the
  older file of a slot that holds both formats, quick and automatic saves (newest first), the original's saves. With only the ten slots nothing
  is added.
- **Remake:** the first page has a button for every page of the settings ([`menus.md`](menus.md)); the message about a damaged file says what is wrong with it.
- A save that fails shows a box with the reason and the list stays open. A failing automatic save does not stop the turn; its box comes with the
  reports of the turn, one for each save that failed; with several people whoever sits down next reads them, also after a load (#1540). The same goes
  for `--save-to`: the turn has happened, so its windows come (#1534). If the save on leaving fails, the program asks whether to leave anyway.
- Closing the window during a game writes slot 10 like leaving through the menu; if that fails: "Closing the window" above.
- The name field of a place with a damaged file starts empty in the Remake, as in an empty place, so the new save gets the usual name (#597). Classic
  goes on behind the mark for a damaged file, as the original does ([`../re/game-menu.md`](../re/game-menu.md)).
- **Remake, in a battle:** saving and leaving work too, and the save opens in the battle ([`battle-save.md`](battle-save.md)). In Classic the
  window saves the game from before the turn.

## Loading from inside a game

`load_into_session` is the only way into another game. It opens the new map first and then forgets everything of the old one (`Session::forget_game`:
notices, council, end of the game, journal, sidecar); when the file is unusable, every field is put back and the game goes on as before. Tests
compare "load A, play, load B" with loading B directly, and playing on after saving and loading with playing on without it, byte by byte.

## Interface (`app/save_slots.hpp`)

| Function | Use |
|---|---|
| `save_folder`, `save_folder_problem`, `original_save_folders` | the folders above |
| `list_saves`, `read_save_slot` | the lists with name, star date, time, format and state (empty, ready, damaged, network) |
| `save_to_slot`, `write_auto_save`, `write_quick_save`, `write_turn_save` | writing; they return the error text, empty = written |
| `write_closing_save`, `continue_slot` | slot 10 or the second place when the window is closed; what *Continue* loads (#603) |
| `Keeping` (`app/kept_games.hpp`) | keeps what stands in the way before a save is written; the writing functions ask it |
| `keep_as_backup` (there, too) | a copy beside the file; for a file that is no save it is called by `write_game_save` itself, so also for `--save-to` |
| `further_state` (there, too), `further_state_question` | the state of the same game that *Continue* offers |
| `script_close_problem` | why the script command `close` is refused (#576) |
| `load_into_session`, `load_game` | loading; `load_game` adds the rule question of an imported save and closes every screen |

The screens are `ui/game_menu.hpp` (no knowledge of files) and `app/game_menu.hpp` (connects both; `close_program` for the X of the window).

## The switches of the settings page

Stored in `openmoo2.ini` as `game_*` (ship initiative: `ship_initiative`, #228, Classic only: in the Remake a rule of each game, #940). All of them do what they do in the original
([`../re/game-menu.md`](../re/game-menu.md) "The switches", #259), in Classic and in Remake. "Show the moves of other empires" is stored and shown
but has no effect, because it has none in the original. The code is in `app/settings_effects.hpp`, `app/auto_turn.hpp` and the screens.
