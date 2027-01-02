# Kept games: what stands in the way of a save

Status 2026-12-27 (#556, #990, #1113, #1114, #1122, #1575). One rule and one mechanism for everything the program would write over (`app/kept_games.*`). It takes the
place of the single `.backup` beside each slot (#556) and of the file `LATER` (#1122, never released). What another program holds:
[`held-files.md`](held-files.md). The slots themselves: [`save-games.md`](save-games.md).

## The rule in one sentence

**Of each game the end of every way you have played stays, up to five; with more the shortest one goes.** Up to ten games are kept; the one that was not played for the
longest time then becomes a backup.

German, for the wiki: "Von jeder Partie bleibt das Ende jedes Weges, den du gespielt hast, bis zu fünf; sind es mehr, geht der kürzeste. Das gilt für bis zu
zehn Partien; kommt noch eine dazu, wird die am längsten nicht gespielte zu einer Sicherungsdatei."

What a **way** is: a player lost a war at turn 200, went back to 150 on purpose and is at 190 on a better way. These are two ways that part at 150, and both ends stay. A look at
the old save of turn 100 is no way of its own, for 100 lies on the way to 200.

## On the way

The only place that says when a state X lies on the way to a state Y of the same game, so that X may go without a copy (`on_the_way` in `kept_games.cpp`).

**1. Both are of one playing of a map.** An ordinary game has only one. In a campaign it means: the same station, reached with the same results and the same variables (so the same
way through the chart), and the same attempt. Else **neither** lies on the way to the other, however far it is:
- the last state of a map, when the next map has begun: he may want to end that map better;
- a map on another branch, also when both branches have the same number of maps behind them, and the same map reached with other points (#1575);
- an older attempt at the map. That one may have been lost, but its number does not tell it: he can load a save of the first attempt after the second one has begun and play it on for 90 turns.

**An ended map and a running state of the same map are never on the way to each other** (#2002), whatever the result (won, lost or any other) and whichever is
written: neither takes the other's place without a copy. So two states with different results are two ways. Beside an ended map a running state counts with all its turns,
and the one written last stays also when those are few. Whoever leaves at the result, or cannot enter the next map, keeps the state from before.

**2. The orders tell the rest, not the clock.** Every save of this program holds all orders of its game with their dates (the journal, [`commands.md`](commands.md)): in the
`.omsave`, in the companion file of a `.GAM`, in both modes, and whether or not games are recorded. State X lies on the way to state Y when
- the orders of X are the beginning of the orders of Y,
- the next order of Y is not older than the date of X (else a way with few orders of its own would look like the beginning of another one) and is no change of the rules (#1094), and
- Y is at least as far.

**3. Without orders** (a save of the original, a journal that lost its oldest orders, which begins at about a megabyte) only the date and the time are left, and they cannot tell two
ways apart. Then every date is a way of its own, and of the running game a file is kept when it is further, or not older than the state that was loaded; when none was loaded, always. What
the running session wrote or loaded itself, byte for byte, is no other way (#2075).

A state that is on the way to nothing is the **end of a way**. It goes only by the limits: more than five ways of its game, or an eleventh game (then it becomes a backup).

Date and time of the files cannot tell it: who opens the lost war once more and ends one turn has a state that is later *and* further than the game he plays. On paper, in a
model of an invented player's months, the real game was lost in 37 of 100 months with "the furthest and the latest state stay" and in 3 by the orders; only the comparison counts,
not the numbers.

## Which one is newer

The only place that says which of several states was written later (#1853; `written_at`, `written_order` in `kept_games.cpp`). *Continue*, the question "already further",
the slots, the ways that stay and the page LOAD all ask it.

**1. The time of the file says it, as long as both clocks were right.** A time that has not come yet (more than a minute ahead) comes from a clock that was ahead. A time before 2026 of a save this
program has written (an `.omsave`, or a `.GAM` with its companion file) comes from one that was far behind; an original `.GAM` may simply be that old. Between a right time and a wrong one **nobody knows**. Two times
that are both ahead are compared as usual. Two that are far behind are not: an empty battery begins at the same day every time. A clock that was wrong by less than that leaves no trace; its times count as right.
Windows puts many clocks right by one to three seconds every day, and a save written just before that then seems to be newer than one written just after it.

**One thing is certain without any time** (#2904): a state that is kept because a new save of its game takes its place is older than that save. When the times of the two say otherwise, the clock was put back in between, by
seconds or by hours. The program remembers this pair at once, with the answers (`note_replaced`, `declined_states`), and *Continue* asks nothing about that kept state as long as just this save is the one it opens. Beside any
other save, or when the file of either has another time, it is asked about as ever. In every other case of doubt Continue asks: a save of every turn (`AUTOSAVE`) of the map before, written just before the clock was put
back, is named although it is older, for it looks just like a turn of a player who went back to that map. The same after a crash or a full disk, when the pair could not be written into the settings.

**2. At equal times** (a folder that was copied) the further state of a game is the later one, else nobody knows. For an answer two states of one game with the same time and the same date are one.

**3. Where nobody knows, nothing is decided without a word:**
- a slot with both formats shows that of the mode; Continue has slot 10 rather than `CLOSED` by itself, and asks about everything that is not surely older;
- a state counts as "written last" when no other one is surely later. After a wrong clock there can be two, and both are held among the five ways;
- without orders a state goes only for one that is surely later.

- where one of many has to make room (the eleventh game, the oldest backup) a time from far behind counts as just now. This is the only place that takes a side: what may be new does not go.

**4. Every state that may be newer than the one opened is named, each at most once, whether he says YES or NO.** Named means the question is about it, or it is surely older than one that was named.
- **NO** covers that state and every state of its game in the folder that is surely older, each by the time of its file and its date in the game. Then comes the next question, at once.
- **YES** makes it the state the next question compares with. What he leaves for it was named in the question, and with it what is surely older than that or lies on the way to it. So a YES to a save of a wrong clock never hides the one played last.
- A damaged save that may be newer is named, too. That question names the save it offers, not slot 10: when that may be newer it is the next question, when it is further the next Continue asks (#2076).
- A save another program holds just now and that may be newer than what is offered is told before any question ("cannot be read now"), so a YES never ends there. Without slot 10 and `CLOSED` a NO goes on to the next automatic save.
- A further state that is surely older is no part of this: it stays a question of its own ("Continue asks"), after a YES at the next Continue.
- A state that is written, or put into the folder, afterwards is a new question, whatever the clock says then. Whoever loads a save with a wrong time anywhere and plays on is later than it and than all it settles.

All of it is remembered only when he has really played on. The questions say "may be newer" and "the other save" where nobody knows, and "saved while the clock was wrong" behind the state it is true of.

**5. No time of a file is ever changed.** A kept copy has the time of its original, a wrong one too. The lists show and sort by the file's own date in both modes, as the original does
([`../re/game-menu.md`](../re/game-menu.md)).

## What is kept, and when

Before the program writes over a save it looks at what stands there. S is the save in the way, R the running game. "Remake" and "Classic" mean the **game** in
this document, not the program that runs: a game of the Remake loses no state when Classic plays it (#1545). Classic lists no kept file; the Remake finds them all.

| S is | a game of the Remake, whoever writes (automatic save, a slot the player clicks, F5) | a game of Classic |
|---|---|---|
| R, and lies on the way to what is written | nothing to keep | the same |
| R, on another way, or further | kept | written over, as the original |
| R on another map, branch or attempt of the campaign | kept: it is a way of its own ("On the way") | there is no campaign |
| **another game** | kept; when it lies on the way to a kept state of its game, it gets a backup beside the file (`.backup`), as since #556 | the same |
| another game nobody has played yet (no name, first date: the save Classic makes with every new game, #990) | nothing to keep | the same |
| a game that is over for every person in it | nothing to keep | the same |
| no save, or one this program cannot read (damaged, of a newer program) | it is no game, so it takes no place: a backup beside the file, as before | the same |
| a file another program holds | nothing is written over it, whatever it is | the same |

`AUTOSAVE`, `AUTOSAVE2` and so on move on; only the last one, which would go, is looked at.

**Further** is the later date. In a campaign the maps behind the player count first, then the attempt at the map, then the date: a new attempt of turn 20 is
further than the lost one of turn 50. A state with a turn that waits in the middle (#439) is further than the same date without it.

**A change of the rules** (#1094) keeps the running game itself first, under the name "Before the rules were changed". The journal gets a line for the change (`35120 rules 4f2a91c0 +2 -1`), and
the state before such a line is the end of a way of its own: playing on does not make it needless. When a game has more than five ways, both sides of such a change count as at least ten turns, so of many changes the oldest
state goes first. Where the orders are not whole, two states with other rules are never on the way to each other, either.

**The orders do not tell how a battle was fought.** Who loads the state before a battle and fights it once more has two ways with the same orders until he gives the next
one. Until then the one written last stands for both. From the next order on they are two ways.

**Leaving after a mere look writes nothing** (a game of the Remake, in both programs). When nothing was played or ordered since a save was loaded and its file still holds the same bytes, leaving through the menu or by
closing the window leaves slot 10 alone (`nothing_played`): everything a save holds is compared with what was loaded, so orders, notes on the map, build lists, exploring ships, names
and answers in a waiting window count as played, and a loaded turn that waits in the middle and has not run again yet does not (#1118).
**Screens that write into the game when they are only opened do not count** (#1684): the page the information screen
remembers, the colony opened last, a notice that was read on the colony screen, a colony worked out anew by the build screen, and a visit of the leaders without a step. All of it is kept when he plays on (`note_look`).
**Every order the player gives counts**, also one that changes nothing: BUILD on an unchanged design makes it his own, and only the journal knows that. So do the graphs he switches on or off on the
information screen. The name of the home star, asked after every load on the first turn, counts when it is another one. `tests/app/look_only_data_test.cpp` has the table and tries every key.
With several people at one computer to sit down and to go on alone as the last one are no moves either (#1451): the file brings the news again. Whoever has closed one of these windows has played.
Once another state was saved over the loaded file, nothing is a mere look any more, also when the order is taken back afterwards. While
the Rules window of an imported save stands, nothing is written either, also with several people at one computer (#1216): slot 10 keeps its game, and the save that is loaded again
asks again. F5 says there that the rules come first, and choosing another copy of the game data saves nothing either. With a game of Classic slot 10 is written, as in the original.

**NEW GAME in the menu of a running game** saves as leaving does (Remake, #1522): slot 10, else the second place, nothing after a mere look. When neither can be written it asks
"Start a new game anyway?". The question before it says that the game is saved. Classic saves nothing there, as the original, also when a save of the Remake is played in it.

**LOAD in the menu of a running game** does the same (Remake, #1605) and asks "Load anyway?"; the list is read anew when a load fails. The save that is to be loaded is never touched by it: when it is slot 10, the running
game goes to the second place; a kept game or a backup that would have to go stays this once. The quick load (F9) and the load of the slot used last (Alt + F9, Classic only) go back on purpose:
they have a question of their own and save nothing. With several people at one computer it is the same; a campaign that forbids saving asks its own question and writes nothing.

**A finished game** never counts as further. That needs #1130, which has to be in the program before this rule or together with it: until then, closing the
window while the end is shown wrote the finished game over slot 10. Of those that older versions wrote, a save tells it only after a defeat: no person's empire lives in it. Such a state is not kept, takes no place and is never offered. After a
victory or a vote of the council a save has no mark of it; it counts by its date like any other.

## Where it goes

The files `KEPT1`, `KEPT2` and so on in the same folder as the save, `.omsave` or `.GAM` with its companion file: a copy equal to the byte, with the time of the
original file. The number says nothing, it is only a free place; one where a folder stands is passed over.

- **The same game is kept already:** of the kept states and the one that comes, those go that lie on the way to another one; of equal ones the one written last stays.
  One goes only for a state that stays itself, so a mix of saves with and without orders never takes the last one of a way.
- **More than five ways** (`kStatesOfGame`): in a campaign an attempt goes first that a later attempt at the same map got as far as, unless it ended its map (a state further in the story came from it, or the box of its result was open), so losing a map again and again takes no
  place from the end of an earlier map. Else the one goes with which the least is lost beside the others and the running game: first the maps since their ways parted in a campaign, then the
  turns since their ways parted. It is counted anew after each. The one written last stays when it is worth at least four turns; less than that is what a quick load leaves.
- **Example.** Lost at 200, now at 190. He loads 150, saves with F5, plays to 152, loads the F5 state again and plays to 153: 200, 190, 152 and 153 are four ways. A game played straight on has one; who tries things out has four or five after a month.
- **Ten games are kept and an eleventh comes:** first a game in its **first ten turns** makes room, else the game that was **not played for the longest time**, with all its
  states. They become backups (`KEPT3.omsave.backup`), which stand on the page by the time of their file like all others; of one name there are ten at most. When a game was played last is told by the
  newest time of all its saves in the folder, not only of the kept ones; at equal times (a folder that was copied) the lowest date goes. Never the running game, never the one that comes in.
- A kept file that another program holds just now counts for no game and never goes; a state that is there twice for a while does no harm. A kept file that is no save any more
  (damaged) stands on the page as damaged and is the first to make room.

*Why not the least played one?* It would throw away a game begun yesterday in favour of ten old ones. *Why the ten turns?* Who tries out new races leaves many games
after one or two turns. So they take one old place at most, and from then on push out each other. *A game that was won* has no rule of its own.

**Ten** is a constant (`kKeptGames`), no setting: as many as a page of the load list has rows, and a game has about a quarter of a megabyte (more with a recording).

## Which saves are the same game

There is no number of a game in a save, and none is needed: these stay the same from the first turn to the last, and every save has them, also those of the
original and of all older versions (`GameIdentity`):
- the places of all stars, drawn anew for every game, and the names of all rulers and races, in their order; a sign that shows a letter in the fonts of some language counts as the same one as every other, so a save is found again after the game went on with other data (#2149);
- a **campaign** is one game over all its maps and attempts: there only the campaign and the number drawn at its start count (`CAMP`), and the number of the run when it was begun again from a station (`again`, #2103): that is a game of its own.

Race and date alone never make two games one. Two games count as one only when both were started with the same `--seed` and the same choices, which only a
test does; when a window ever offers a seed or "the same galaxy once more", a save needs a number of its own. Counted on 2026-12-25: 7,345 recorded saves of the
original are 81 games by this rule, and none falls apart in up to 895 turns. A game in the original's format (`.GAM`) and the same game in the Remake's (`.omsave`) count as two, else a later Remake state would throw out the only
one that Classic and the original can go on with.

## The order of writing

1. The copy is written under a **free number**, never over a kept file: first the companion file (the one that belongs to the save, also when it still waits as
   `.old`), then the save, each complete under a temporary name.
2. It is **read back** and compared byte for byte, the companion too. In both steps the program waits up to a second for a virus scanner that has just
   opened the fresh file.
3. Only now the player's file is written over.
4. When that has worked, the kept files that have to go are removed (states that lie on the way to another one, the shortest way of six), and the eleventh game becomes a backup. If one
   cannot be removed because another program holds it, it goes the next time; one that has another time than when it was looked at stays, for another program has used its number again.

So at no moment there is one game less, and a kept file that is held or protected never stands in the way. An end in the middle (crash, power, full disk) after step 1
leaves at most a companion file without a save, which is no game; its number is not used again, so it never comes to another save. After step 2 or 3 it leaves a state that is
there twice. The player's file itself is replaced as ever: the old or the new one, with its own companion file (the 16 states of #992).

## When it cannot be kept

Only a full disk, a folder without the right to write, or 99 kept files already are left as reasons.

**A slot the player clicks (a game of the Remake).** This is the one box of the Remake that Classic can show, for else the state would be gone. A click on an occupied slot asks nothing today, as in the original. When the game there cannot be kept, it asks now, before it writes:

> "Slot 3 holds another game: [ruler], stardate 3520.0. A copy cannot be made now. If you save here, it is lost. Save here anyway?"
>
> "Auf Platz 3 liegt eine andere Partie: [Herrscher], Sternzeit 3520.0. Eine Kopie ist gerade nicht möglich. Speicherst du hier, ist sie verloren. Trotzdem hier speichern?"

Of a game of several people this box, the one about a failed save and the questions of *Continue* name no ruler but the number of people ("3 people",
"3 Personen"), for everybody at the computer reads them (#572, #1951). Classic keeps the ruler's name.

ENTER does not count in this box, for the player has just pressed it behind the name of his save; YES needs the mouse or its key. The cause in
detail (disk, folder) goes to the log. **F5** does not ask: it says that the game could not be saved, and writes nothing. A game of **Classic** is written, as in the original; the log says it.

**A slot that is held** is not written over by anybody, also not by a click: nobody can say what is in it. The player reads that it cannot be read now.

**An automatic save of the Remake** (slot 10, leaving, closing the window) never writes over a game that could not be kept, nor over a file that is held:
1. It waits up to a second if the file is held: the first time, and again when he leaves, but not at every turn as long as it stays held.
2. It goes to the second place `CLOSED`, which *Continue* knows (#603), by the same rule. So both games exist. No box: nothing is lost and *Continue* finds it; the
   log and one line in the message list say it.
3. When that cannot be written either, nothing is written. The player reads it and plays on; the program tries again at **every** turn, not only at every fourth, and
   says it again every ten turns as long as it does not work. **Leaving and closing ask "Leave anyway?" every time** neither place could be written, however
   often he was told.

The save of every turn waits as `AUTOSAVE0` when the last one cannot be kept, and takes its place at a later turn (#1110). When it cannot be written at all, it speaks as often.

**Classic** writes slot 10 every fourth turn as the original. When the game there cannot be kept, slot 10 stays as it is and the box that tells of a failed
save today says why; closing the window goes to `CLOSED`, as today. Nothing else.

## Where the player finds them

- **Remake:** under FOLDER, "Backups" on the page LOAD ([`load-page.md`](load-page.md)). Each row: ruler and race, the name of the file (of a `.backup` file only "Backup"), the date in the game, the day it was
  played. In a campaign the map stands there instead of the ruler, who is the same in all its states: "map 2, The second sun" (#1688); of a game of several people how many they are. Loading works as everywhere.
- **Classic:** no page, no box, no other look; its load list leaves `KEPT` files out, as it left the backups out. A Classic player finds a kept game where he finds a
  backup today: in the folder of the saves (until now `SAVE10.GAM.backup`, from now on `KEPT1.GAM` and so on). The log of Classic names file, slot and date whenever it
  keeps one; the page of the Remake shows them all (the kept ones with their file names), and only to look at it changes nothing. The way back is one: he closes the game and copies the two files `KEPT2.GAM`
  and `KEPT2.GAM.openmoo2` to the names of a free slot, for example `SAVE9.GAM` and `SAVE9.GAM.openmoo2`; then Classic's own list shows it. (Loading it in the Remake makes a Remake
  game of it, which does not come back.) The wiki says this in two sentences.
- The program never removes a kept game but by the rules above.

## Continue asks

*Continue* of the Remake loads the save written last. What was written later than slot 10 and `CLOSED` is asked about first ([`save-games.md`](save-games.md) "What Continue opens"). When nothing was, but a **further
state of the same game** lies among the kept games, the saves of every turn, in slot 10, `CLOSED` or `RESCUED`, it asks, too. When there are several, it offers **the one written last**, not the furthest, which may be the lost war:

> "You were already further in this game: stardate 3520.0, played on 24 Dec at 22:10. Your last save: stardate 3510.0. Go on with the later one?"
>
> "Du warst in dieser Partie schon weiter: Sternzeit 3520.0, gespielt am 24.12. um 22:10. Dein letzter Spielstand: Sternzeit 3510.0. Mit dem späteren weiterspielen?"

(In a campaign: "map 3, stardate 3500.5", for a later map begins with the first date again; and "on another way through the campaign" when the state stands on another branch, where the same number is another map, #1577; not for the same maps with other points.) YES loads the later one, NO or Escape the last save. What a NO covers: "Which one is newer", 4. It
is remembered only **when he has really played on** (the next turn has ended). One entry for each game: the start of a hash of the game and the times of the files, not their names
(`game_declined_states` in `[remembered]`, ten games with a hundred times each at most). The runs of campaigns have 41 places of their own there together (two for each of the 20 runs and one for damaged files; the oldest goes), and
push out no game (#2305); an entry is a game's when its times carry a stardate. The line never gets longer than 30,000 signs, which versions before this one read, too: then the longest entry
gives up its oldest time. An older version beside this one keeps ten entries in all once it writes an answer itself. Classic asks nothing, its log says it.

## What lies in the folders today

- **Backups of versions before this one** (`SAVE10.omsave.backup`, `SAVE3.GAM.backup` with `SAVE3.GAM.openmoo2.backup`): "Backups" on the page LOAD lists those that are saves among the kept
  games, and they load with their companion file. The program never writes over them, renames or removes them, and they take none of the ten places.
- **What gets a backup** (a damaged file, a state of another game on the way to a kept one, the eleventh game) has `.backup` behind its name; when a backup with another content is there already, `.backup-2` and so
  on up to ten. Then the oldest of these makes room, never the first one, which may be a game of an older version; the log says it. The page lists those that are saves.
- **An older OpenMOO2 beside this one** finds everything it knows under the same names. It shows `KEPT1` and so on in its list "quick, auto", loads them, and
  never writes over them, since it does not know the name. It goes on making `.backup` files, one for each slot, and writes over its own as before; this version lists them.
- The original game sees none of it: the program never writes into its folder.

## Several programs, several people, no right to write

- **Two people, one folder:** each game has its own place.
- **Two programs at once:** what one of them has written into a slot is another content for the other, which looks at it before it writes (#580). From that look
  until the save stands there a program holds the folder (`core/folder_lock.*`: a named mutex on Windows, a lock on the folder itself on Linux); the other one waits up to
  three seconds. So two never take the same free number, and no game comes between the look and the writing. No file is made for it, and the system takes the lock back when a program
  ends in any way. An older OpenMOO2 and two computers on one network folder do not know it: there a game written in the same few milliseconds can go without a copy.
- **A save folder that cannot be written:** nothing can be kept and nothing can be saved; the sentence is the one for the folder (#1084).

## Classic stays equal

The bytes of every `SAVEn.GAM` are the same as without all this: keeping only reads the old file. A test writes the same Classic game into an empty folder and
over another game and compares the two files, and compares the kept file with the old one, both with their companion files. Another compares the load list of
Classic with and without kept games.

## Tests

| What | How |
|---|---|
| the end of every way stays | looks at 100, 50, 103 and 20 beside the 200; tries from old saves, a sixth way, the one written last with two turns; two ways that parted late and two too many; a way that is played on |
| the real game stays | a dead end at 200 with the save of every turn and the game at 190; the lost war opened again and played on for a turn; an evening with quick save and quick load |
| campaign | the last state of a map; an older attempt; the third map at turn 5 beside five tries on the first one; two branches with the same number of maps, reached with other points or variables; eight lost attempts beside the end of the first map; a branch with two maps beside five ways on another one; a map that was won and is tried again |
| nothing beyond the limit | four players of a campaign with branches and two other games, 45 steps each, and one whose saves have lost their oldest orders: play, order, load any file, end a map, try again, change the game, write into two slots. After every writing each state that was in a file is still there or was passed on the way to one that is, found by going back turn by turn; else its game has all five places taken, and the state that went costs no more maps and turns than each that stays, worked out in the test itself (`tests/app/kept_ways_test.cpp`) |
| without orders | a cut journal: older and newer than the state that was loaded |
| which one is newer | slot 10 in both formats, `CLOSED`, `RESCUED`, a kept state and a numbered slot, each absent or with a right, an equal, a future time or one of an empty battery, of one game or of two, with YES, NO and both in turn: whatever may be newer than the one opened was named, each at most once, nothing is dropped, no time changed (one of the first four damaged in a third of the ways, every 67th of 15,624 rows; all of them twelve ways with `openmoo2_tests "[wrong-clock-all]"`); the cases of #1853 by name (`tests/app/wrong_clock_test.cpp`) |
| a look writes nothing | load and leave by the menu and by the window, both modes; the file gone meanwhile; one order given |
| two ways in turn | 120 kept, 80 in slot 10: load 120, leave: 80 is kept; load 80, leave: 120 is there; 70 of the same way in another file goes, whatever its time |
| each game has its place | two games in turn; eleven games, the first one a backup that loads; a new game left after one turn, ten times; the running game among the oldest; equal times; a newer save in another slot; a kept file that is held; one that is damaged; a number used again by another program |
| the same game | two galaxies with the same names; a campaign over two maps and two attempts; the same game in both formats; a game that is over |
| two programs | two that save into one folder at the same moments; played with eight on 2026-12-26 |
| nothing is lost | full disk after each number of bytes that matters; a `KEPT` file held; the slot held and let go in the middle; a folder at every name; a companion file left over |
| by whom | click, F5, slot 10, every turn, closing, leaving, both modes |
| old files | backups of version #556 in both formats: listed, loaded with their companion, unchanged after twelve more games; twelve damaged files in one slot |
| what is told | every sentence in both languages; again after ten turns; ENTER in the question; nothing new in Classic |
| Continue | YES, NO and played on, Escape and no turn, a further state written later, one written before, the lost war beside the game he plays |
