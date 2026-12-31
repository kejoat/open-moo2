# Saving and leaving the game in a battle (#439)

Status 2026-12-23. **Remake only**, switch `save_in_battle` (on). Decided as S50 (first of all for network play, where
the players agree whether a battle may be saved and left); useful for one player as well.

Every moment between TURN and the free map, and what a save does there: [`turn-moments.md`](turn-moments.md).

## What the player gets

| In a space battle | Remake | Classic, or the switch is off |
|---|---|---|
| Esc (after the options panel is closed) | the GAME menu: save, load, new game, quit | nothing |
| F5 / F9 | quick save / quick load | nothing |
| quit in the GAME menu, close the window | writes slot 10 **in the battle** | the window: writes slot 10 with the game **before the turn** |
| the program crashes | the last save counts; nothing is written during a battle by itself | the same |

A save made in a battle opens in the battle: the same ships, places, turn, orders, weapons, missiles and fighters under
way, damage and random state. The rest of the turn that waits behind the battle follows when it is over. With several
humans at one computer the console first calls the one whose battle it is; a battle of two humans opens at once.

**Colours** (#546): over a battle the menu, its lists and the box of an empty slot look as on the map. Their pictures and
texts are made for the map's colours; `ui::MenuColours` gives each the closest colour of the palette below, made again only
when that palette changes. A new menu that may open over another screen draws through it too. The other boxes (questions,
notices) recolour their own pictures, as before. The menu opens over the map and over a space battle only.

**The other pauses of a turn** (whom to attack, what to do with a beaten colony, a bombing, the reports) are saved in
the same way when the window is closed there or F5 is pressed (#1133): the game opens with the same question.

**A bombing** opens halted (#2188), whether the bombs were falling or not when it was saved: the bombs that have fallen count, and the next one
falls only after BOMBARD (or DROP ALL). One exception: when no colonist is left and only buildings stand, the window has no button to halt the bombs or to
go on, so the rest falls by itself, as without a save. So the save need not say whether the player had pressed HALT, saves of older programs open the same way, and
older programs read ours. Of all these windows it is the only one in which the clock alone changes the game; the others wait for an answer or show what
is decided already. A space battle is as it was: with AUTO on it plays on, as it did before it was saved.

**A ground battle** is a film of a fight that is decided already. F5 works there; the loaded game shows it from its
beginning, with the same end. Nothing more is worth the effort for a scene of a few seconds.

**The original** has no way to save or leave during a battle: its field table of the battle
([`../re/input-fields.md`](../re/input-fields.md) "Battle") has no field and no key for it.

## How it works

The turn waits in the middle of its calculation, in a thread of its own ([`../../src/app/src/turn_run.hpp`](../../src/app/src/turn_run.hpp)),
so its state cannot simply be written down. But **a turn is computed from the game before it and the player's answers
alone**. So the save holds:

1. the game before the turn, as every save, and
2. a new section `TURN`: what the player has answered so far and every move of the battles.

Loading plays the turn again up to that place, without showing anything, and goes on there. The council
([`../re/council-screens.md`](../re/council-screens.md)) waits in the same way: it needs no entry, because nothing is
asked after it.

Chosen over a picture of the memory in the middle of the turn: that would need a format for the tables of every step
and of the battle, a way back into the middle of the calculation, and care with every later change. The record is
small (a battle of 200 orders: a few KB), readable, and right by construction, which the tests show byte for byte.

**Moves of a battle** (`sim/tactical_moves.hpp`): the steps of the computer and the orders, in order, with AUTO switched
off and the switches of the options panel. `ui::TacticalScreen` writes down everything that changes the battle.

**The checksum.** The section ends with the SHA-256 of what the turn waited with: the state of the battle, or the colonies
and planets at a question, with the random state and without texts, so that game data of another language does no harm.
When it does not come out again, because another version of the program computes the battle differently, the game goes on
**before the end of the turn** and a notice says so. The same when the turn ends without coming to the saved place at all, with
answers or moves left over (#547): nothing of that turn counts. Nothing else is lost. With several humans, who were all done, that
turn runs again after the notice.

**The end of a battle** (#1118). The order that decides a battle (AUTO, DONE, a retreat, a self-destruction, a boarding) ends it at once
in the rules; its last flights and explosions are still played, and the finished battle stays open for two seconds. A save of this time,
also by closing the window, holds all moves and the checksum of the battle's end. Loading does not show the end again: the turn goes on
right after the battle, with its result, and opens what comes next (a question, or the map of the new turn). When a result box still
waited, it opens first. Older programs wrote no checksum at this place, and could not go on from such a save when nothing was asked after
the battle. These saves load as well: a record without a checksum whose last battle is over stands right after that battle. Nothing in such
a save tells how the battle ended then. When a rule of battles has changed since, it may end otherwise without a word, or it is still open and
is played on; only moves that do not fit the battle are noticed.

**Saved again before the turn has gone on** (#1182). A loaded turn starts with the first tick of its screen. A box over it (the rules of this
game are not those it was played with) or a window closed while the program still loads puts that off. Every save of this time, also slot 10
written over the file that was just read, holds the section `TURN` as it was read, whatever the switch says. Only a record that cannot be read
is not written again: the save then holds the game before the turn, which is what the notice says.

**Time:** a battle is played again in well under a second (at most 0.11 s in 12 turns with their battles, 2026-12-23).

**Leaving a turn** (quitting, loading another game) drops it: the thread ends at the hook where it waits and changes
nothing any more.

**A file of the game data is missing** for the battle or question that is to open (#541): the turn is given up, a notice names
the file.
- A turn of this run of the program: nothing of it stays, also no battle that was already fought in it. The game is the one
  before the turn, saves hold no section `TURN`, and TURN starts the turn anew.
- A turn from a save: the record stays (`TurnRecord::kept`). Every save, also the one made when the program is left while the
  notice is open, holds it again unchanged, whatever the switch says. TURN, or loading, goes on when the file is back. Until
  then the program refuses orders: they would make another turn of it.
- With several humans the console calls the one back whose map is shown, when somebody else sat at the computer.

### Section `TURN`

Text, critical (a program that does not know it refuses the file instead of losing the battle), written only while a
turn waits. One entry per line, in this order; the size of the whole section is at most 1 MiB.

| Line | Meaning |
|---|---|
| `options N`, `switches a b c d e` | the original's settings the turn started with (as in a recording), the five switches of a battle |
| `council-winner N` | the empire whose election was accepted, -1 = none |
| `invader-prices ...` | the invaders' tables, when the program has them |
| `jobs ...` | the remembered job values the turn began with (#1028), only without `fix.economy.job_memory` and when they are not those of a load; an older program does not know the line and begins the turn anew |
| `calculated N` | count from 1 only the fights that would enter tactical setup. Each line marks one that went straight to the short calculation. Up to the saved question all other fights follow the original path, including any recorded tactical fallback. Current seats decide only after that question |
| `answer Q A B` | question of kind Q (`BattleQuestion::Kind`) and its answer |
| `drop` | the player let the next bomb fall in a bombing that is still open |
| `battle` | a battle; its moves follow |
| `step N` | N steps of the computer |
| `order <order>`, `... xN` | an order ([`../tools/tactical-state.md`](../tools/tactical-state.md)), N times in a row |
| `stop-auto S`, `missile-warning`, `speed`, `shields`, `legal-boxes`, `grid` `0/1` | AUTO off for side S; the switches |
| `given-up` | the screen could not end the battle, the auto-resolve fought it |
| `boxes N` | N result boxes of the last step or order (boarding, raid, a monster taking a ship) still waited for a click. No upper limit: every shuttle that arrives in a step can bring one (#1623). AUTO switched off or a switch of the panel may follow that step (#1627) |
| `to-wait S ...` | ships that still get WAIT as they come up, after Shift + W (#1154), only while there are some; an older program does not know the line and begins the turn anew |
| `camera ...` | what a window larger than 640x480 shows of the battlefield: width, first column, three layers, the battle's column, the current ship and its cell; with more than 480 rows then height, first row, three layers, the battle's row. Another size, or an older save without the rows, begins anew |
| `told` | the open question has left its line in the message log already |
| `check <sha256>` | the checksum of what waits: the open battle, the end of a battle that is over (#1118), or the question. None at the council. A battle's counts the lists of all sides, and hangars that are not full (#1636); that of an older save, without them, is taken as well |

With no such exception the program writes no `calculated` line. The previous version cannot read a turn with this line. It warns the player and goes back to the state before the calculation. If all seats had finished their orders the turn runs again after the notice. Otherwise the player ends the turn again. Completed turns in a recording already have a way to keep the result (`taken`). A forced calculation uses it. Older recordings play as written, without consulting the seats.

**A turn saved before a question was added** (#870, the leader's speech, kind 10) goes on without it, as it was played: the next answer of
the record is another one, or the record says `told`, which the older program wrote at the popup after it. The scene of the technologies captured
with a colony (#1196, kind 11) is left out in the same way: the next answer is another one, or the record is at its end and its checksum is
not that of this moment (every later question comes after more random numbers).

**Export:** a game saved in a battle does not fit the original's format. `openmoo2-tool save convert` refuses it with a
sentence that says to finish the turn first. Older saves have no such section and load as before.

## A window after the turn (#554)

The windows after a turn that only tell something (a wave of the invaders, the news, reports of the program, an arrival, a leader's new level,
the spies, a statement of another empire, the turn summary) count as read when they open: the original draws from its generator at
that moment. A save made while one of them is open, also by closing the program's window, therefore holds **the game as it was before the
window**, with the journal and the recording of that moment. After loading, the same window opens with the same words, because the same draws
follow from the same state; then the others. News, reports, the invaders' message and the summary stand in no table of the game, so the save has
the section `wind` for them ([`remake-save.md`](remake-save.md)).

- **What asks something** (an offer of an empire or a leader, a field to research, a planet to settle) is not marked before the answer, so it
  always came back; nothing changed there.
- When an order was given over the window (a colony opened from the summary), the save holds the game with that order and the window counts as read.
- The landing of a new colony (#1145): the colony stands in the save already, `wind` has the planet (`landing N`) as long as the scene or
  the prompt for the star's name is open. After loading, the scene begins anew, then prompt, colony screen and notice as before (after a
  landing by a button on the map: the map). Once the prompt is answered or closed it does not come again.
- Several humans: what waits belongs to one empire and waits until its human sits down.
- Classic saves as before: its files have no place for this, and the original cannot be left at a window.

Code: `app/open_windows.hpp`; the windows are opened in `turn_prompt` (`app.cpp`).

- A human whose empire the turn has ended and who has not been told yet stands in the same section (`fallen N`, #599): after loading, the
  console tells him first.
- Several humans: the empires that left the game in the turn stand there for each human who has not sat down since (`ended N M`, #1437), so
  his news name all of them after loading, too.

## Whose map stands behind a window (#606)

Remake, several humans at one computer. A window that speaks to one human stands over **his** map (his money, his known stars, the place he
looked at last), and the console calls him first when somebody else sits there. A window for everybody stands over the empty console. Classic
keeps the original's way: every window over the map of the human who was asked for a target last or ended the turn last, and nobody is called.

| Window | Speaks to | Behind it | The call says |
|---|---|---|---|
| whom to attack (with its notices and the question about a treaty) | the attacker | his map | a decision |
| what to do with a beaten colony; the bombing | the attacker | his map | a decision |
| a monster asks for money | the owner of the colony | his map | a decision |
| the leader of a computer empire says why he attacks (#870) | the human who is attacked | own picture | news |
| ships without weapons are lost | their owner | his map | news |
| the technologies captured with a colony (#1196) | the conqueror | own picture | news |
| film of the beaten guardian and the box with what it left behind | the winner | his map (the film fills the screen) | news |
| space battle with one human | that human | own picture | a decision |
| space battle of two humans | both | own picture | nobody is called; who decides after it is called, both sat there |
| an attack is announced; the report of a computed battle; the result of a bombing | everybody | console | |
| ground battle; the other films | everybody | own picture | |
| a call, "your empire has fallen", "it is your turn", choice of the next player | whom it names | console | |
| the turn could not run (a file is missing) | who ended the turn last | his map | his turn |
| the saved battle cannot go on | everybody | console | |
| all windows after the turn (invaders, news, reports, research, race picks, leader, settling, arrival, spies, messages, summary, idle and conquered colonies) | who has sat down | his map | |

No council is called with several humans. When the game is over, its end is for everybody.
**The call always comes** (#1533): without the pictures of the console the screen is black with the same words, and without those of the choice of
the next player the first who is not done is called. No error leads to a map before somebody has clicked.
Code: `human_of` in `app/src/turn_run.cpp`; test: `tests/app/seat_windows_data_test.cpp`.

## Limits

- `--turns` and `--order` start from before the turn.
- The shade of a ship below a shield depends on the window the battle was chosen in; after loading it is the galaxy
  map's.
- An animation that was running is not shown again; the battle stands at its end. Was it the end of the battle, the turn goes on (#1118).
- A question that was answered while its window still stood is asked again. The same with the vote at the council.
- A result box that waited for a click (after a boarding, a raid, or a monster taking a ship), or was still to come
  behind such an animation, is shown again after loading, also when that move ended the battle. The other boxes of a
  battle (a refusal, a question, the number of marines) answer a click that has changed nothing yet: they are not
  saved, the player clicks again.

## Tests

- `tests/ui/battle_save_test.cpp`: 60 random battles (one or two humans, with and without initiative, on four
  sizes of the window) saved, left and loaded over and over equal the same battles played through, after every order; the moves give
  the battle at any moment, also while the computer plays; damaged moves.
- `tests/app/battle_end_test.cpp`: made-up battles (one or two humans, beams and missiles, seven ways to end them, among
  them AUTO, Z and DONE) saved with F5, by the autosave and by closing the window while their end is shown and after it; as they are, and those
  of F5 as an older program wrote them, all go on to the same game (#1118). A full disk, and files cut in the middle. Saves of a waiting turn
  written again before it has gone on: at once, under a box, ten times in a row, a record that cannot be read, Classic (#1182).
- `tests/app/turn_record_test.cpp`, `tests/save/remake_save_log_test.cpp`: the record and the section.
- `tests/app/open_windows_test.cpp`, `tests/app/open_windows_data_test.cpp` (the player's data, same group): every window after a turn, left and
  loaded while it is open, comes again and ends in the same game.
- `tests/app/seat_windows_data_test.cpp` (the player's data): two humans, both orders of ending the turn, every window of the table above but the
  notices about a missing file; the logs, the fallen in a save, sitting down without a file.
- `tests/app/battle_save_data_test.cpp` (the player's data, group `battle-save` of the comparison suite): whole turns
  left at every question, every few orders and at the end of a battle end like the turns played through, byte for byte, with the same
  message log; loading another game, quitting, a wrong checksum, a battle that never comes (#547), Classic; a missing file in a turn
  of this run and in a loaded one, with saving, leaving and going on (#541).
