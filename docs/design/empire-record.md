# The record of an empire: two own pages of the information screen (#2416)

Status 2026-12-29: **built** (decision S182). Remake only; Classic keeps the five pages of the original and notes nothing.

The information screen of the Remake has two pages of its own:

- **Your empire over time:** six curves of the own empire: income, production, research, food left over, population, command points.
- **This game and your wars:** the turn, the difficulty, the galaxy, the rules, the mods and the last save; colonies founded, conquered and lost, ships built and scrapped; a table of battles and ships against each opponent. A wide window has larger letters, unless the table is too long for them (14 opponents or more at 480 rows, #2578).

Both show only the own empire and what its player knows anyway. An empire he has not met has no name there, and how many empires there are is never told.

## What is noted

`sim/empire_record.*` keeps one `EmpireRecord` for each **person** of a game (nothing for the computer players). It reads the game after a turn and changes nothing in it; no rule asks for it.

| What | From where |
|---|---|
| six numbers of every turn | the sums in the player's record, the same the galaxy map shows |
| battles, ships destroyed and lost, colonies conquered | the reports of the turn that the map of a campaign counts, too (`sim/map_counts.hpp`, `TurnState::counts_for_campaign`); they are switched on for every game of the Remake |
| colonies founded and lost | the planets the empire holds, compared with those of the turn before, and the reports about colonies, summed up for each planet, because one can change hands twice in a turn. Outposts count, and so do natives that join and systems given to the empire |
| ships built | the messages about finished items, which name the builder of that moment; a refit has its mark there and does not count |
| ships scrapped | the orders of this turn in the journal, so an order that is taken back does not count, and the ships the empire had to give up for a debt (the report `deficit`) |

- **Whom a loss is told of:** a ship lost to an empire without a battle (unarmed ships that were caught) stands under "Others", because the window of the turn names no attacker either.
- **Everything is taken from the moment it happens,** never asked of the tables after the turn: a colony or a contact may be another one by then. Whom the empire knows says the mark of the first meeting (+0x60F), which stays when an empire falls and the contact ends.
- **A game that was running before** begins its record with its next turn. The page says so, the curves are empty, and the table names the turn from which it counts.
- **An older program that plays on** keeps the section and notes nothing: those turns are missing, and the curves have a gap there. How planets changed hands in them is not known, so nothing of it is counted: the count of colonies goes on from the planets the empire holds then (#2485).
- **A colony founded by order before the record's first turn end** (the first turn of a game) counts: the journal of the turn names its planet, and it is not taken for one the empire had before (#2541). The same holds for the first turn end after an older program has played. A colony that is the answer to an arrival question before the record's first turn end is not counted: that answer names no planet.
- **A turn that fails or is given up** adds nothing. A turn saved in the middle is noted once, when it has ended (`app::RecordedTurn`).
- At most 2,000 turns of an empire are kept; then the oldest go.

## In the save

Section `stat` of the Remake save ([`remake-save.md`](remake-save.md)), printable ASCII. For each person a line `@<empire>`, then

| Line | Meaning |
|---|---|
| `since <turn>` | the turn the record began with (0 = the start of a game) |
| `<turn> <income> <production> <research> <food> <population> <command used> <command points>` | a turn |
| `colonies <founded> <conquered> <lost>` | |
| `ships <built> <scrapped>` | |
| `war <opponent> <won> <lost> <undecided> <destroyed> <lost ships>` | the opponent: an empire 0 to 12, 100 = monsters, 101 = invaders, 102 = others |
| `planets <planet> ...` | those the empire held at the last turn end, 40 in a line; without a number when it had none |

A line that is none of these is left out, and the log says how many. A person at another computer gets the lines of his own empire without `planets`: these are the numbers of the game, which he must not see ([`one-door.md`](one-door.md)).
A recording plays the same as before; the record is no part of it.

Measured on 2026-12-29 in a real long game that the program played on: 300 turns of one person need 8.1 KB, 350 turns with numbers as large as they get about 11 KB, in a save of 310 KB. Thirteen people with 2,000 turns each stay below 1.5 MB.

## On the screen

- **Menu** (`ui::info_menu`, the only list of what it has): five places. The second and the fifth have the new pages: the technologies and the reference are in the encyclopedia ([`encyclopedia.md`](encyclopedia.md), #2415). While the encyclopedia is switched off, both places hold the old page as well, and a click on the lit place turns to its other page. The switch counts at once, also when the settings lie over the open screen (`InfoScreen::set_book`, #2487).
- **A save keeps only the pages of the original** (`kept_page`), so every program finds a page it knows. A kept page that is not in the menu opens the page of the same place (`page_in_menu`), also with `--info N` (5 and 6 are the new ones).
- **The two buttons**, Growth and This Game, are the painted ones of their places without the word. The new words are put together at run time from letters of the five painted ones (`own_menu_button`), so they look like them, and no picture of the game is in the repository. "Over Time" was not possible: no painted word has a large O.
- **Curves:** one colour, one curve in each plate, so nothing hangs on telling colours apart. The scale begins at 0, or below when a value was. Three plates in a row where the window has room, else two.
- **A turn looked at:** the pointer on a curve, or the keys on the line below the plates: left and right a turn, Page Up and Page Down ten, Home the first, End now. All six plates show that turn.
- **Language:** that of the game data, as the whole screen, also when the program speaks another one (#2487).
- The numbers are those of this moment: orders given since the last turn end count already.

## Tests

`tests/sim/empire_record_test.cpp` (numbers, reports, lines, damaged lines, size), `tests/ui/info_own_pages_test.cpp` (menu, Classic, places, pointer, keys), `tests/app/empire_records_test.cpp` (hot seat, another computer, save, Classic, undo),
`tests/save/remake_save_log_test.cpp` (the section, an older program), `tests/save/player_copy_test.cpp` (what a copy has).
