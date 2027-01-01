# The player's copy: what one person may know of a game (issue #1567, network play step 1)

Status 2026-12-27: **built and tested; used by the door of step 2 ([`one-door.md`](one-door.md)), which no player meets yet.** `save::copy_for(game, person, view, journal)` (`src/save/include/openmoo2/save/player_copy.hpp`) makes from a whole game a game of the same form in which everything
this person may not know is blank. Every screen reads it as it reads a game. It is step 1 of [`network-steps.md`](network-steps.md): the computer that decides will send exactly this and nothing else, and whatever
is in it can be read by a changed program. Scripts of mods can take the same copy (S17). Remake only; a game at one computer goes on with the whole game, so nothing changes there or in Classic.

## The rules

They stand in one place, `src/save/src/player_copy_rules.hpp`: a list for each kind of record (header, colony, planet, star, leader, empire, ship, what stands behind the ships), from its first byte to its last. Each line
has the place, the size, who may know it, what stands there instead, a name and the reason, mostly the page of `docs/re` with the screen that shows it.

**A field cannot be forgotten.** A gap or an overlap in a list does not compile. Neither does a field by empire that a record for 13 empires has and the list has not. The parts of a game and of its sidecar are taken apart by
name in `player_copy.cpp`, so a new member does not compile either. Whoever adds one has to say who may know it.
A rule can cover a range with many fields; when one more of them gets a name in the field tables (`save/fields.hpp`), a test turns red until somebody has decided. The part of a save for 13 empires has a check of its size.
**What no check sees:** code that begins to use a byte of such a range without naming it there.

| Who | Knows |
|---|---|
| everybody | places, sizes and colours of the stars, nebulae, black holes, date, how the game was set up, who is gone, who has ended his turn |
| owner | everything of his empire, colonies, ships and leaders but the lines "never"; of a leader who died in his service the name (#2503) |
| identity | ruler, race, colour: of an empire he has met, heard of or sees (a colony at an explored star, a ship, a gate, a report), of the humans, and of whom a met empire is allied or at war with |
| statistics | traits and government: met, heard of, gone, or whose people live in his colonies |
| graph | the history: met and alive |
| contact | character, aim, known technologies, alliances and wars, the number of its spies at him, without those another person has sent in this turn (#1521): what the race report shows |
| explored | planets, colonies with their people, artifacts, gates at a star he has been to |
| outline | at any other star: that a met empire has a colony there, on which planet, and whether it is an outpost |
| sight | a ship his map shows: name, class, kind, picture, place, goal, damage |
| never | the state of the luck, the seed of the galaxy, all thoughts of computer players (also those in his own record about him), the invaders, the next council, dates and delays of events (of one that runs at his colony or star: only that it runs and where), plans, rests in unused records |

Who sees all by his race, or by an officer who knows the galaxy, knows every star, and the statistics and graph of every empire, but no report of one he has not met, no ship his map does not show, and with the officer no
buildings. All as his screens have it today: the copy asks the same functions (`galaxy_view`, `star_mark`), it has no second opinion.

Some values decide by themselves (`special`):

- **Luck:** a number for show instead, made of the date and the empire. The plan had a check number of the state (SHA-256); that is not enough: the state has 32 bits, so every possible one can be tried.
- **A foreign ship:** of its weapons only that it is armed; armour and the one device that strengthens the hull only when it is damaged, because the damage bar counts with them. A ship with orders stands in orbit, one that can
  still be sent elsewhere has no goal (goal number 1500, as in the view). Monsters are given whole: the battle forecast takes them as they are.
- **Buildings** of a foreign colony: the seven the star box names, and only with a colony or ship of his there.
- **How many people have room** on the planet of a foreign colony he can see is a number in the list of planets. It is made of which kinds of people live there, three traits of theirs, one technology and one building, so these
  are in the copy, too. A changed program can read them apart; the screen shows only what they give together.
- **How an empire feels** about him: only whether it still talks to him.
- **Income** of an empire that pays him tribute: the smallest one that gives the sum he gets, else his own income would be counted wrongly after an order.
- **A message** of another empire to him brings the values its text names; without a message they are blank. The messages of the turn summary hold more than their sentences say: who killed a spy "nobody knows by whom", which ship of a stranger was lost and where. He gets what the sentence says and the names of exactly the records it
  names (`sim::summary_records`; every kind stands in a table of the test).
- **A wormhole** is known to who has been at one of its ends, also to an ally, because his range goes through it.

**What another person's orders have changed in this turn** (ships scrapped or sent to be refitted, a sold building, colonists sent away, #1617) he gets as it was before the turn, and no note that there is something ([`remake-save.md`](remake-save.md), section `gone`).

**Beside the game** (`copy_sidecar_for`) he gets the rules and options, the numbers of the mods the game goes by, his own log, notes, waiting items and exploring ships. Not: the journal (the orders of all), the recording, a turn in the middle, waiting windows, the check
number of the save (a guess could be tested with it), a campaign's files, and lines this program does not know.

## What still can be read from it

`copy_for` keeps the numbers of the game, and they tell something:

- **Planets** are numbered star by star. The gap between the known planets of two stars gives the number of bodies at the unexplored stars between them, exactly when there is only one such star.
- **Colonies and ships** get the next free number. The number of his newest one hints at how many all empires have together, and a gap says that there is one he does not know.
- A message about the lost ship of a stranger holds the number of that ship.
- The counts end behind the last record he knows. The scale of the history graph is made of the largest values of all empires.

**The cure is numbers of his own for each person** (#1722, [`one-door.md`](one-door.md)): what goes to another computer is `numbered_copy_for`, never `copy_for` alone. The scale of the history graph is the only point of this list that is left there.

## What the copy cannot do

| What | Why | Who does it |
|---|---|---|
| talks with a computer player: the systems to demand and to give, the pairs of an exchange, every answer | they weigh the other side's supply range, research and feelings, and draw luck | the computer that decides; the lists come with its answer. The rest of the menu is right in the copy, and all of it between two people |
| the choice when a computer player asks for an exchange (#2292) | the price it has in mind and what the others know are blank | the computer that decides sends the list |
| founding, reading a message, a leader's offer, scrapping a captured ship | draws luck, or tells something new | the computer that decides |
| the news about others (events, monsters, the ranking) | the events of others are blank in the copy | the computer that decides sends each story as numbers (`app::TurnNews`) |
| the warning of a wave of the invaders | their ships and dates are blank | the computer that decides sends the notice (`sim::InvaderNotice`) |
| turns to a star with a foreign field that stops ships | no screen tells of the field; the planner of the whole game does, by its number of turns | the computer that decides; its number counts |

**The answer of a refused order can tell a secret:** "that colony belongs to somebody else" says that there is one. So the computer that decides tries every order on the copy first; what the copy refuses is refused with the
copy's answer.

All orders that can be taken back (`app/src/undo.cpp`) give on the copy the same answer, and afterwards the same copy, as on the whole game. New ships of a build list too: the turn keeps free slots for each empire, and he knows
his own.

**The screens tell no more than the copy.** Three small signs of the whole game that told of empires he has not met are repaired (`ViewOptions::unmet_hidden`, #1614 #1615 #1616), and the tests compare them.
Only one difference is left: when a hidden ship stands first in a fleet of which he sees another one, two icons at one place can lie on each other the other way round.

**Whoever receives a copy** checks it like a save (`app::copy_from_bytes`, #1971): a number that leads nowhere refuses it, and so does a copy in which he has no seat. A copy holds one odd number that no save has, the goal 1500 of a ship whose order is hidden; it is allowed there.

## Time and size

Measured on 2026-12-27 on the owner's PC, optimised build:

| Game | One copy takes | Size | Bytes that are not empty |
|---|---|---|---|
| 5 empires, 36 stars, turn 12 | 0.6 ms | 208,000 bytes | 1,489 |
| 13 empires, 36 stars, turn 45 | 0.8 ms | 246,465 bytes | 2,889 |
| 13 empires, 213 stars, every one of the 500 ships in use | 1.5 ms | 282,675 bytes | 3,610 |

So a copy after every order costs nothing that anybody feels, and packed, or as a difference to the last one, it is a few kilobytes.

## Tests

| Test | Shows |
|---|---|
| `tests/save/player_copy_test.cpp`, no data; with `MOO2_SAVE_DIR` the same over real saves, every empire as if a person played it | eight games made by the program, seven of them played on (2 and 4 humans, room for 2000 ships, alliances, war, tribute, an officer who knows the galaxy, a race that sees all, 13 empires, the most stars): the views behind the screens equal; a copy of a copy is the same; who sat there last does not matter; orders on both; twin games that differ in a secret |
| `tests/app/player_copy_data_test.cpp`, player's data | every screen drawn from both, with pointer and clicks all over it; the secrets of `tests/app/secrets.hpp` (#1470) change no byte |
| `openmoo2_tests "[.copy-perf]"` | time and size |
