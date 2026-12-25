# Kept games: what stands in the way of a save

Status 2026-12-25 (#556, #990, #1113, #1114, #1122). One rule and one mechanism for everything the program would write over. It takes the
place of the single `.backup` beside each slot (#556) and of the file `LATER` (#1122, never released). What another program holds:
[`held-files.md`](held-files.md). The slots themselves: [`save-games.md`](save-games.md).

## The rule in one sentence

**Of each game the state played furthest stays, up to five games.** When a sixth comes, the one that was not played for the longest time goes.

German, for the wiki and the load list: "Von jeder Partie bleibt der am weitesten gespielte Stand, bis zu fünf Partien. Kommt eine sechste dazu, geht
die, die am längsten nicht gespielt wurde."

## What is kept, and when

Before the program writes over a save it looks at what stands there.

| What stands there | Who writes | What happens |
|---|---|---|
| the running game, not later than what is written | anybody | nothing to keep |
| the running game, a **later date** | an automatic save of the Remake (slot 10, "every turn", `CLOSED`) | it is kept first |
| the same | the player (a slot he clicked, F5), or Classic | written over: his own choice, or as the original |
| **another game** | anybody, both modes | it is kept first |
| another game nobody has played yet (no name, first date: the save Classic makes with every new game, #990) | anybody | nothing to keep |
| no save, or one this program cannot read (damaged, of a newer program) | anybody | it is no game, so it takes no place: a copy with `.backup` behind its name, as before |
| a file another program holds | anybody | nothing is written over it, whatever it is |

`AUTOSAVE`, `AUTOSAVE2` and so on move on; only the last one, which would go, is looked at.

## Where it goes

The files `KEPT1` to `KEPT5` in the same folder as the save, `.omsave` or `.GAM` with its companion file, a copy equal to the byte with the time of the
original file. The number says nothing, it is only a free place.

**The same game is kept already:** the later date stays. On the same date the file written last stays. So whoever looks something up in one old save after
the other (turn 200, then 100, then 50) still has turn 200. Whoever goes back on purpose and plays another way keeps the state that got furthest, not every branch.

**All five places are taken by other games:** one goes, in this order:
1. a game in its **first ten turns**, the one not played for the longest time first;
2. else the game that was **not played for the longest time** (the time of its file).

- Never the running game's own later state: it is what the player would miss first.
- Never the one that comes in, for it was played last. The one exception: it is itself in its first ten turns and all five are further; then it is not kept.

*Why not the least played one?* It would throw away a game begun yesterday in favour of five old ones. *Why the ten turns?* Who tries out new
races leaves many games after one or two turns; without this they would push the real ones out one after the other. *A finished game* (won or lost) looks
like any other, for its last save was written before the end. It needs no rule: nobody plays it any more, so it is the first to go.

**Five** is a constant (`kKeptGames`), no setting: enough for several people at one computer, about a quarter of a megabyte each (more with a recording),
and with the older backups (below) the page of the load list usually stays one page of ten rows.

## Which saves are the same game

There is no number of a game in a save, and none is needed: these stay the same from the first turn to the last, and every save has them, also those of the
original and of all older versions (`GameIdentity`):
- the places of all stars, drawn anew for every game;
- the names of all rulers and races, in their order;
- in a campaign, whose maps can be the same: its run (`CAMP`: the number drawn at its start, the map, the attempt). A second attempt at the same map is another game.

Race and date alone never make two games one. Two games count as one only when both were started with the same `--seed` and the same choices, which only a
test does.

## The order of writing

The player's file is written last. For a game that is to be kept:

1. The copy is written as `KEPT0`, first the companion file, then the save, each complete under a temporary name.
2. It moves to its number, save and companion together (`move_save_with_sidecar`).
3. It is **read back** there and compared byte for byte, the companion too.
4. Only now the player's file is written over.

An end in the middle (crash, power, full disk) after any step leaves the state in the slot whole, because step 4 has not begun, and at the number either the old kept
game or the new one, each with its own companion file: that is what `move_save_with_sidecar` was proven for with 16 states (#992). A `KEPT0` that is left
over shows in no list and is written anew the next time.

## When it cannot be kept

Disk full, no right to write, `KEPT` held by another program.

**A slot the player clicks.** The Remake asks before it writes, with the true reason: "SAVE3.omsave holds another game, and it cannot be kept now.
Perhaps the disk is full, or KEPT2.omsave is write-protected or open in another program. Save over it anyway?" YES writes, NO goes back to the list.
A click on an occupied slot asks nothing today, as in the original, so this question is new and comes only in this case. (Asked before, not told afterwards:
afterwards he could change nothing.) Classic writes, as the original; the log says it.

**A slot that is held** is not written over by anybody, also not by a click: nobody can say what is in it. The player reads that it cannot be read now.

**An automatic save of the Remake** (slot 10, leaving, closing the window) never writes over a game that could not be kept, nor over a file that is held:
1. For slot 10 it waits up to a second if the file is held.
2. It goes to the second place `CLOSED`, which *Continue* knows (#603), by the same rule. So both games exist. The player reads it once: "The automatic save
   went to CLOSED.omsave, because SAVE10.omsave ..." with the reason.
3. When that cannot be written either, nothing is written. The player reads it once, plays on, and the program tries again at **every** turn, not only at every
   fourth, until it works. After that a new failure is told again.

The save of every turn waits as `AUTOSAVE0` when the last one cannot be kept, and takes its place at a later turn (#1110).

**Classic** writes slot 10 every fourth turn as the original. When the game there cannot be kept, slot 10 stays as it is and the box that tells of a failed
save today says why; closing the window goes to `CLOSED`, as today. Nothing else.

## Where the player finds them

- **Remake:** a page of its own in the load list, "kept" ("aufgehoben"), after "quick, auto". It is there only when there is something on it. Each row: ruler
  and race, the date in the game, the day it was played. Loading works as everywhere. The next saves go to the usual places; the kept file stays.
- **Classic:** no page, no box, no other look. Its load list leaves `KEPT` files out, as it left the backups out. To get one back there: load it in the Remake, or
  copy `KEPT1.GAM` and `KEPT1.GAM.openmoo2` to the names of a free slot.
- The program never removes a kept game but by the rule of the sixth.

## Continue asks

*Continue* of the Remake loads the save written last. When a **later date of the same game** lies among the kept games, the saves of every turn or in `CLOSED`,
it asks first:

> "This game has a later state: KEPT1.omsave, stardate 3520.0. Your last save is of stardate 3510.0. Load the later state?"
>
> "Von dieser Partie gibt es einen späteren Stand: KEPT1.omsave, Sternzeit 3520.0. Dein letzter Spielstand ist von Sternzeit 3510.0. Den späteren Stand laden?"

YES loads the later one. NO loads the last save, and the program remembers that this very state was declined (`game_declined_state` in `[remembered]`), so whoever
went back on purpose is asked once and not every evening. A still later state is a new question. Classic asks nothing, its log says it.

## What lies in the folders today

- **Backups of versions before this one** (`SAVE10.omsave.backup`, `SAVE3.GAM.backup` with `SAVE3.GAM.openmoo2.backup`): the page "kept" lists them, too, and
  they load with their companion file. The program never writes over them, renames or removes them, and they take none of the five places.
- **A damaged file** gets `.backup` behind its name; when a backup with another content is there already, `.backup-2` and so on. So no older backup is lost.
- **An older OpenMOO2 beside this one** finds everything it knows under the same names. It shows `KEPT1` and so on in its list "quick, auto", loads them, and
  never writes over them, since it does not know the name. It goes on making `.backup` files; this version lists them.
- The original game sees none of it: the program never writes into its folder.

## Several programs, several people, no right to write

- **Two people, one folder:** each game has its own place; that is what the five are for.
- **Two programs at once:** what one of them has written into a slot is another content for the other, which looks at it before it writes (#580). Two that keep
  a game in the same fraction of a second could take the same number; the comparison in step 3 finds it unless the other comes even later. Not closed: it would need a lock file that could stay behind.
- **A save folder that cannot be written:** nothing can be kept and nothing can be saved; the sentence is the one for the folder (#1084).

## Classic stays equal

The bytes of every `SAVEn.GAM` are the same as without all this: keeping only reads the old file. A test writes the same Classic game into an empty folder and
over another game and compares the two files, and compares the kept file with the old one, both with their companion files. Another compares the load list of
Classic with and without kept games.

## Tests

| What | How |
|---|---|
| the furthest state stays | turn 200, back to 100, back to 50; back to 50, on to 70, back to 60; the same date twice |
| each game has its place | two games in turn; six games; a new game left after one turn, ten times; the running game among the oldest |
| the same game | two galaxies with the same names; a campaign map a second time; an original save |
| nothing is lost | full disk after each number of bytes that matters; `KEPT` held, write-protected, a folder in its place; the slot held and let go in the middle; an end after each step |
| by whom | click, F5, slot 10, every turn, closing, leaving, both modes |
| old files | backups of version #556 in both formats: listed, loaded with their companion, unchanged after ten more saves |
| what is told | every sentence in both languages; once until it works again; nothing new in Classic |
| Continue | asks once, YES, NO, a still later state, the same date |
