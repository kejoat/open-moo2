# Kept games: what stands in the way of a save

Status 2026-12-25 (#556, #990, #1113, #1114, #1122). One rule and one mechanism for everything the program would write over (`app/kept_games.*`). It takes the
place of the single `.backup` beside each slot (#556) and of the file `LATER` (#1122, never released). What another program holds:
[`held-files.md`](held-files.md). The slots themselves: [`save-games.md`](save-games.md).

## The rule in one sentence

**A kept state goes only when a newer one of the same game has got just as far.** Up to ten games are kept; when one more comes, the one that was not
played for the longest time goes.

German, for the wiki: "Ein aufgehobener Stand verschwindet erst, wenn ein neuerer derselben Partie genauso weit ist. Bis zu zehn Partien werden aufgehoben; kommt
noch eine dazu, geht die, die am längsten nicht gespielt wurde."

Why not simply the furthest state: a player lost a war at turn 200, went back to 150 on purpose and is at 190 on a better way. The 200 is further, the 190 is the game he
plays. Neither has got as far as the other *and* is newer, so both stay, and a short look at turn 100 takes neither away.

## What is kept, and when

Before the program writes over a save it looks at what stands there. S is the save in the way, R the running game.

| S is | Remake, whoever writes (automatic save, a slot the player clicks, F5) | Classic |
|---|---|---|
| R, not further than what is written, and older than the state R was loaded from | nothing to keep: the new save is newer and as far | the same |
| R, **further** than what is written, or **not older** than the state R was loaded from ("Two ways of one game" below) | kept | written over, as the original |
| **another game** | kept | kept, as since #556 |
| another game nobody has played yet (no name, first date: the save Classic makes with every new game, #990) | nothing to keep | the same |
| a game that is over for every person in it | nothing to keep | the same |
| no save, or one this program cannot read (damaged, of a newer program) | it is no game, so it takes no place: a copy with `.backup` behind its name, as before | the same |
| a file another program holds | nothing is written over it, whatever it is | the same |

`AUTOSAVE`, `AUTOSAVE2` and so on move on; only the last one, which would go, is looked at.

**Further** is the later date. In a campaign the maps behind the player count first, then the attempt at the map, then the date: a new attempt of turn 20 is
further than the lost one of turn 50. **Newer** is the state whose file was written later; a time in the future (a clock that was wrong once) counts as now.

**Leaving after a mere look writes nothing** (Remake). When nothing was played or ordered since a save was loaded and its file is still there, leaving through the menu or by
closing the window leaves slot 10 alone (`nothing_played`): everything a save holds is compared with what was loaded. Classic writes slot 10 as the original.

**A finished game** never counts as further. That needs #1130, which has to be in the program before this rule or together with it: until then, closing the
window while the end is shown wrote the finished game over slot 10. Of those that older versions wrote, a save tells it only after a defeat: no person's empire lives in it. Such a state is not kept, takes no place and is never offered. After a
victory or a vote of the council a save has no mark of it; it counts by its date like any other.

## Where it goes

The files `KEPT1`, `KEPT2` and so on in the same folder as the save, `.omsave` or `.GAM` with its companion file: a copy equal to the byte, with the time of the
original file. The number says nothing, it is only a free place; one where a folder stands is passed over.

- **The same game is kept already:** of the kept states and the one that comes, those go that a newer one has caught up with. The others stay, at most **five** for each game
  (`kStatesOfGame`); above that the least far goes, never the latest. Most games have one or two.
- **Example.** Lost at 200, now at 190. He loads 150, saves with F5, plays four turns to 152, loads the F5 state again and plays four turns: 200, 190 and 152 are kept. As soon
  as he has got to 153 and that state comes, 152 goes.
- What comes is itself not kept when a newer kept state has got as far: a named slot of long ago. Then the Remake asks before a click writes over it, when it is
  another game ("When it cannot be kept" below).
- **Ten games are kept and an eleventh comes:** first go games in their **first ten turns**, else the game that was **not played for the longest time**, with all its
  states. That is told by the newest time of all saves of that game in the folder, not only of the kept ones; at equal times (a folder that was copied) the
  lowest date goes. Never the running game, never the one that comes in.
- A kept file that another program holds just now counts for no game and never goes; a state that is there twice for a while does no harm. A kept file that is no save any more
  (damaged) stands on the page as damaged and is the first to go.

*Why not the least played one?* It would throw away a game begun yesterday in favour of ten old ones. *Why the ten turns?* Who tries out new races leaves many games
after one or two turns. So they take one old place at most, and from then on push out each other. *A game that was won* has no rule of its own: it goes when it
is the one not played for the longest time.

**Ten** is a constant (`kKeptGames`), no setting: as many as a page of the load list has rows, and a game has about a quarter of a megabyte (more with a recording).

## Two ways of one game

Turn 120 is kept, and the player goes on another way from turn 60 to turn 80 in slot 10. Now he loads the kept state, by mistake or on purpose (a YES to *Continue*),
and leaves: slot 10 is written with turn 120, and turn 80 is not further. So the program knows when the state was written from which the running game was loaded. **A file of
this game that is not older, and that this run of the program did not write itself, is another way** and is kept. Turn 120 stays, too, for the 80 is newer but not as far.
Both can always be found, and it is still one of the ten games.

## Which saves are the same game

There is no number of a game in a save, and none is needed: these stay the same from the first turn to the last, and every save has them, also those of the
original and of all older versions (`GameIdentity`):
- the places of all stars, drawn anew for every game, and the names of all rulers and races, in their order;
- a **campaign** is one game over all its maps and attempts: there only the campaign and the number drawn at its start count (`CAMP`).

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
4. When that has worked, the kept files that have to go are removed (the states a newer one has caught up with, the eleventh game). If one cannot be removed because another program
   holds it, it goes the next time; one that has another time than when it was looked at stays, for another program has used its number again.

So at no moment there is one game less, and a kept file that is held or protected never stands in the way. An end in the middle (crash, power, full disk) after step 1
leaves at most a companion file without a save, which is no game; its number is not used again, so it never comes to another save. After step 2 or 3 it leaves a state that is
there twice. The player's file itself is replaced as ever: the old or the new one, with its own companion file (the 16 states of #992).

## When it cannot be kept

Only a full disk or a folder without the right to write is left as a reason.

**A slot the player clicks (Remake).** A click on an occupied slot asks nothing today, as in the original. In two cases it asks now, before it writes:
- the game there cannot be kept;
- it is another game, of which a newer state that is as far or further is kept already, so this one would go. The slot has a name somebody gave it, so it does not vanish
  without a word.

> "Slot 3 holds another game: [ruler], stardate 3520.0. A copy cannot be made now. If you save here, it is lost. Save here anyway?"
>
> "Auf Platz 3 liegt eine andere Partie: [Herrscher], Sternzeit 3520.0. Eine Kopie ist gerade nicht möglich. Speicherst du hier, ist sie verloren. Trotzdem hier speichern?"

In the second case the middle is "A later state of it is kept (stardate 3570.0), this one would be lost." / "Aufgehoben ist ein späterer Stand davon (Sternzeit
3570.0), dieser ginge verloren." ENTER does not count in this box, for the player has just pressed it behind the name of his save; YES needs the mouse or its key. The cause in
detail (disk, folder) goes to the log. **F5** does not ask: it says that the game could not be saved, and writes nothing. **Classic** writes, as the original; the log says it.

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

- **Remake:** a page of its own in the load list, "kept" ("aufgehoben"), after "quick, auto". It is there only when there is something on it. Each row: the name of the
  file, ruler and race, the date in the game, the day it was played. Loading works as everywhere.
- **Classic:** no page, no box, no other look; its load list leaves `KEPT` files out, as it left the backups out. A Classic player finds a kept game where he finds a
  backup today: in the folder of the saves (until now `SAVE10.GAM.backup`, from now on `KEPT1.GAM` and so on). The log of Classic names file, slot and date whenever it
  keeps one; the page of the Remake shows them all with their file names, and only to look at it changes nothing. The way back is one: he closes the game and copies the two files `KEPT2.GAM`
  and `KEPT2.GAM.openmoo2` to the names of a free slot, for example `SAVE9.GAM` and `SAVE9.GAM.openmoo2`; then Classic's own list shows it. (Loading it in the Remake makes a Remake
  game of it, which does not come back.) The wiki says this in two sentences.
- The program never removes a kept game but by the rules above.

## Continue asks

*Continue* of the Remake loads the save written last. When a **further state of the same game** lies among the kept games, the saves of every turn, in slot 10 or in
`CLOSED`, it asks first. When there are several, it offers **the one written last**, not the furthest, which may be the lost war:

> "You were already further in this game: stardate 3520.0, played on 24 Dec at 22:10. Your last save: stardate 3510.0. Go on with the later one?"
>
> "Du warst in dieser Partie schon weiter: Sternzeit 3520.0, gespielt am 24.12. um 22:10. Dein letzter Spielstand: Sternzeit 3510.0. Mit dem späteren weiterspielen?"

(In a campaign: "map 3, stardate 3500.5", for a later map begins with the first date again.) YES loads the later one, NO or Escape the last save. After a NO the program asks no more
for this game about anything that was written up to the time of that state, however far it is; but it remembers that only **when he has really played on** (the next turn has ended). One
such mark for each game: the start of a hash of the game and the time of the file, not its name (`game_declined_states` in `[remembered]`, ten at most). A further state that was written later is a new
question. Classic asks nothing, its log says it.

## What lies in the folders today

- **Backups of versions before this one** (`SAVE10.omsave.backup`, `SAVE3.GAM.backup` with `SAVE3.GAM.openmoo2.backup`): the page "kept" lists those that are saves behind the kept
  games, and they load with their companion file. The program never writes over them, renames or removes them, and they take none of the ten places.
- **A damaged file** gets `.backup` behind its name; when a backup with another content is there already, `.backup-2` and so on up to ten. Then the oldest of these
  makes room, never the first one, which may be a game of an older version; the log says it.
- **An older OpenMOO2 beside this one** finds everything it knows under the same names. It shows `KEPT1` and so on in its list "quick, auto", loads them, and
  never writes over them, since it does not know the name. It goes on making `.backup` files, one for each slot, and writes over its own as before; this version lists them.
- The original game sees none of it: the program never writes into its folder.

## Several programs, several people, no right to write

- **Two people, one folder:** each game has its own place.
- **Two programs at once:** what one of them has written into a slot is another content for the other, which looks at it before it writes (#580). Two that keep
  a game in the same fraction of a second could take the same free number; reading back finds it unless the other comes even later. Not closed: it would need a lock file that could stay behind.
- **A save folder that cannot be written:** nothing can be kept and nothing can be saved; the sentence is the one for the folder (#1084).

## Classic stays equal

The bytes of every `SAVEn.GAM` are the same as without all this: keeping only reads the old file. A test writes the same Classic game into an empty folder and
over another game and compares the two files, and compares the kept file with the old one, both with their companion files. Another compares the load list of
Classic with and without kept games.

## Tests

| What | How |
|---|---|
| a state goes only when a newer one has caught up | turn 200, back to 100, 50, 30 and so on; on to 70, back to 60; the same date twice; a dead end at 200 with the save of every turn and the game at 190; an evening with quick save and quick load; a file with a time in the future |
| a look writes nothing | load and leave by the menu and by the window, both modes; the file gone meanwhile; one order given |
| two ways | 120 kept, 80 in slot 10: load 120, leave: 80 is kept; load 80, leave: 120 is there; 70 of the same way in another file goes behind the 80 |
| each game has its place | two games in turn; eleven games; a new game left after one turn, ten times; the running game among the oldest; equal times; a newer save in another slot; a kept file that is held; one that is damaged; a number used again by another program |
| the same game | two galaxies with the same names; a campaign over two maps and two attempts; the same game in both formats; a game that is over |
| nothing is lost | full disk after each number of bytes that matters; a `KEPT` file held; the slot held and let go in the middle; a folder at every name; a companion file left over |
| by whom | click, F5, slot 10, every turn, closing, leaving, both modes |
| old files | backups of version #556 in both formats: listed, loaded with their companion, unchanged after twelve more games; twelve damaged files in one slot |
| what is told | every sentence in both languages; again after ten turns; ENTER in the question; nothing new in Classic |
| Continue | YES, NO and played on, Escape and no turn, a further state written later, one written before, the lost war beside the game he plays |
