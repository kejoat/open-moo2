# Several humans at one computer (issue #291)

Status 2026-12-24, 1.31 English. Method: headless DOSBox Staging 0.83.1 (two instances), a new game of two humans played for ten turns
with a save on every map, crafted saves (an empire of a late game turned into a human, fleets put at one star), and the routines of the
program. *Verified* = seen in the running original, *static* = read from the code, *hypothesis* = neither. No game texts here; texts are
named by archive and number (H strings = `HESTRNGS.LBX`).

## Who is a human, whose turn it is

| Where | What |
|---|---|
| save header 0x2D (memory 0x191F3A) | **game mode**: 0 one human, 1 several at one computer, 2 network, 3 modem (*verified* 0, 1) |
| save 0x31BE2 (0x19199C) | the human at the computer (*verified*) |
| player +0x28 | 100 = a human (*verified*) |
| player +0x24 | 1 = the empire is gone (*verified*, [`videos.md`](videos.md)) |
| player +0x2D | 1 = the human's turn is over; the turn's end clears it for every empire (*verified*) |
| save 0x31FC8 | a bit per human: his reports of the turn are through (*verified*) |
| save 0x3283F (0x1A350E) | a bit per human: he has heard the news, set after the last story; a turn without news leaves it alone (*verified*) |

The remake used to read the mode from 0x32698, a byte inside the message queue that was 0 in every save seen; the header byte is right.

## Set-up (*verified*, every screen pixel equal)

Main menu, multi player -> **kind of game** -> options of a new game -> race, ruler, banner of the first human -> **box with the humans** ->
(race, ruler, banner of the next human -> box) ... -> question -> galaxy -> **choice of the next player**.

**Kind of game.** Four choices on the left (network, modem, null modem, several at one computer), of which one is lit; start, load, join and line
settings on the right, an entertainment service and cancel below. The choice is remembered in the game's settings file (byte 0x191BF2, 1..4; a fresh
install starts with the network). With several humans at one computer, joining and the line settings are dark. Keys: N, M, U, H for the choices, S, L, J, C,
T for the buttons, Escape cancels. Choices and buttons count when the button is let go ([`input-fields.md`](input-fields.md), *verified* 2026-12-28; until 2026-12-29 this said that a choice changes when pressed).

**Box with the humans.** It opens after the first human has chosen (so at least one human is always there). It shows the numbers 1 .. players, bright
for a human, dark for a computer player. *Add*: race, ruler name and banner of the next human. *Begin* asks first: "start with N humans and M
computer players" (H 0xA3 with 0xA4, 0xA5), with one human whether a game of one is meant (H 0xA2; YES makes it one: mode 0). *Cancel* or Escape
goes back to the kind of game. When every place has a human the galaxy starts without a question (*verified* 2026-12-24: a galaxy for two, the banner of the second human led straight to the choice of the next player).

**Race, ruler, banner of the next human.** A race another human has cannot be chosen: its button lights up under the pointer, the portrait stays empty
and a note stands there instead (`KENTEXT.LBX` message 72); a click only puts the light out. This also holds for the picture of a custom race. A banner
colour another human has is missing from the panel. Escape on the race screen goes back to the box (without a human yet: to the kind of game), on the
banner screen to the ruler's name (*verified* 2026-12-24).

**The list of saves behind LOAD** (*verified* 2026-12-24) is a screen of its own over the console, not the main menu's list: `MULTIGM.LBX` 255 (several
humans at one computer; 18 network, 254 modem), centred in x, its top at 37 + (399 - height) / 2. Ten rows, 27 apart, the first text field 66 below the top
and 38 right of the left edge: name (font 2, 9 further right, centred in 22 rows), at 243 stardate and file date in two lines (font 1), the second line and at 380 a sign 2 lower than the font is high:
258 no game for several, 259 several at one computer, 260 network or modem. The list puts sixteen greens of its own over the palette from
0x90 on (4, 8, 1) .. (5, 50, 4). Text: slot 0 = 0x90, the others 0x93 for a row that cannot be loaded, 0x97 for one that can, 0x99 under the pointer,
where the name alone pulses (-2 .. 4). A game of any kind for several humans is bright, a game of one and an empty slot (E "empty slot", date "invalid")
are dark. **One click on a bright row loads it, when the button is let go on it** (*verified* 2026-12-28) and leads to the choice of the next player; there is no LOAD button. A dark row opens a notice (H 0xFD)
whose number is one too low, and the dates have no month: two faults of the original, kept in Classic unless the bug-fix menu mends them (`fix.ui.load_list_month`,
`fix.ui.load_slot_number`, #604). No save for several at all: notice H 0xF4 instead of the list (*verified* 2026-12-24). Escape or cancel (`MULTIGM.LBX` 257 at (191, 344)) goes back to the kind of game.

**A game played over a network or a line** (modes 2 and 3) goes on with all its humans at one computer (*verified* 2026-12-24, #605). Nothing is asked: the
list remembers the mode of the set-up over the load and writes it back (0xF489A, 0xF48B8), so the game has mode 1 from then on; and it sets +0x2B, the number of
the human's computer in the network, to -1 for every empire, in a game that was at one computer all along too. Nothing else of the save changes. The
choice of the next player follows:

- Every living human has a row, open for a click, whoever saved the game: a network game never sets the mark of a turn that is over (+0x2D; 0x83443 sets it in
  mode 1 only).
- **Who had left the game is no human any more** (the host gives his empire to the computer, +0x28 and +0x2B; *static*, 0xFC1ED, 0xFA7C8), so he has no row and his
  empire is played by the computer. Seen with four humans of whom one had left.
- With one human left there is no choice: the mode becomes 0 and his map opens at once.

How an ordinary game gets such a save (*static*): SAVE in the GAME menu, which stays lit in a network game while LOAD and NEW are dark; and the automatic save, which
every computer writes into slot 10 each turn after its human's reports (0xFE8A5; every fourth turn in modes 0 and 1). The computer that saves is the one whose human is
the current one. The saves for the experiment were recorded games of two and four humans with the mode, the numbers +0x2B, +0x2D and the current human set by these rules;
**not known** is whether a real network game leaves other bytes different, above all the bits of the reports that are through.

The other ways refuse such a save: the lists of the main menu and the GAME menu with H 0xB4, and *continue* is dark (*verified*).

**The galaxy.** The humans are the first players of the list, in the order in which they chose. The computer players draw their races and colours after
them as in a game of one; a taken one is drawn again. *Verified*: from the same seed the remake makes the same map for both humans.

## Pictures of `MULTIGM.LBX` (palette 11 of `FONTS.LBX`; places *verified* by matching every picture)

| Entry | What | Place |
|---|---|---|
| 0 | the full-screen console | (0, 0) |
| 1 | panel of the kind of game, 482 x 335 | (79, 72) |
| 2 .. 5 | the four choices, frame 1 = lit | (138, 163), (138, 194), (138, 227), (138, 259) |
| 7 .. 10 | start, load, join, line settings; frame 1 = pressed, 2 = dark | (348, 163), (348, 194), (348, 227), (348, 259) |
| 6, 256 | cancel, the service | (255, 358), (189, 292) |
| 11 | box with the humans, 408 x 245 | (116, 117) |
| 12 .. 14 | add, begin, cancel; frame 1 = pressed | (241, 216), (241, 253), (256, 317) |
| 19, 20, 21 | choice of the next player: top with the first row (479 x 81), one more row (36 high), bottom (38 high) | x 80; y = (480 - 81 - 36 n - 38) / 2 for n humans |
| 18, 254, 255 | list of saves: network, modem, one computer | see "The list of saves behind LOAD" |
| 258 .. 260 | its signs: one human, several, a line | |
| 46 + 8 race + colour | small banner, 25 x 28 | (120, top + 65 + 36 k) |

Numbers of the box: font 1 at (130, 187 + 9 k), colours 0x9A and 0x9F (human) or 0x9C, shadow in colour 0. Rows of the choice: font 4, letter
spacing 1, at (196, top + 72 + 36 k), colours b = 0x70 + 6 x banner colour: slot 0 = b, the others l, slot 2 = l - 1, with l = b + 4 (open) or b + 2
(turn over).

## The choice of the next player (screen 0x11, 0xF3AE4)

It stands between any two turns and hides everything of the human before: the console, and one row per living human with ruler, race and
**score** (H 0xFC; a signed 16-bit number with commas). **The humans choose the order themselves**, anew in every turn: a click on the banner or the
row of somebody whose turn is not over yet sits him down. Those who are done are dark, have no banner and take no click. The row under the pointer
pulses (its colours move by -2 .. 2 steps). There are no keys. *Verified.*

- **One human left** (the others are gone): the mode becomes 0 and the game goes on as a game of one, without this screen (*verified* with a crafted
  save).
- **Everybody is done**: the turn runs at once, also after loading such a save (*verified*; the automatic save is one).

On the map of the next human the **banners of those who are done** hang in the upper frame, left: `BUFFER0.LBX` 265 + colour (11 x 14, 8 frames)
at (73 + 11 k, 5). While more than one human is missing they show frame 5; they fly while the last one is at work (*verified* with two and four humans).

**What the game keeps per human**: the scale of the map, the places of the star box and the fleet box and the fleet they showed (0x88F5D, 0x88E5A,
*static*; the scale *verified* 2026-12-24: one human zoomed in, the other saw the whole galaxy, a turn later the first was zoomed in again), and the
page of the information screen (his record +0xE5F, *verified*). The map opens over his own home.

**What is the same for all** (*verified* 2026-12-24 with two humans: one changes it, ends his turn, the other looks): the filters of the fleets screen;
order and scroll place of the colonies list; order and restrictions of the planets list (its scroll place starts at the top at every opening, also for
the same human); the page of the leaders screen; the tab of the race report; the filters of the weapon box in the ship design. They belong to the program:
loading another game leaves them alone, too. The design itself comes from the own slot of the one who opens it.

## A turn

1. The humans give their orders one after the other. Orders work at once on the one game, so a later human meets what an earlier one has
   changed (a leader hired, a treaty signed).
2. With TURN of the last one the automatic save is written (every fourth stardate, slot 10) and the turn runs once for all, as for one human.
3. **During the turn** the questions of battles open over the map of the human who was asked for a target last. Every dialog names the race it
   speaks to; nothing calls the human to the computer (*verified*).
   From then on the game counts that human as the one at the computer (0xE7CDB writes 0x19199C). The marks at the stars (+0x14), made again at the end of steps 25 and 29,
   show what **he** knows, and step 26 looks for the star of its events (kinds 14, 15, 19 to 23, 25) by these marks: who was asked last
   decides whether such an event comes and where (*verified (oracle)* 2026-12-24, #927: in one recorded game 3 of 17 events differ with the marks of the human before, in another 0 of 25).
   Repair: `fix.turn.order_of_people` (#1460), on in the Remake.
4. The choice of the next player follows. **The windows after the turn** ([`turn-reports.md`](turn-reports.md) section 1) open for each human when he
   sits down, in the order of that section and with their random draws at that moment (*verified*: research, colony without a project, leader offer).
   His reports-done bit, the questions of colony ships and the owner marks of the stars (star +0x14, what *he* knows) are also made then.

**The news** (*verified* 2026-12-24 with two and three humans) open for each human as the first window after he has sat down, right after his map has
appeared, before the race picks, the leader's offer, messages of other empires, the turn summary and colonies without a project. Everybody hears every
story in the same order (that of the event slots), also of events that have nothing to do with him; a story about himself uses the words for "your
empire". The opening lines are drawn anew for each, so they differ. **A story about a monster that attacked a star is told only to the first human who
sits down:** telling it clears the target in the slot, and a running monster without a target has no story (seen for kind 20 with a crafted slot; kind
19 keeps its target, *static*). The Remake keeps the target until the last human has heard it.

**Nothing of a battle is told again.** The questions, the notice and the report stand on the screen once, during the turn, for whoever sits there; when
a human sits down later, nothing tells him of a battle, neither one of his own nor one he had no part in.

**No council** is ever called in modes 1 to 3, and the option "turns without waiting" counts as off (*static*, [`turn-sequence.md`](turn-sequence.md)). The council: *verified* 2026-12-24 with one save in which a meeting is due (only the test that half of the stars are settled taken out in memory, both times): as a game of one human the end of the turn asks
0x168AF and the council opens; as a game of two at one computer the turn passes and 0x168AF is not called.

## Battles of two humans (*verified*)

- The human who attacks is asked for the target (the dialog names his race), the notice about the attack opens for the defender, then the fight, then
  the report; all on one screen. If both could attack, the order of the battle search decides who is asked.
- **Tactical Combat on:** both fight on the same screen. The ships come in the order of the battle, and whoever owns the ship gives its orders; AUTO
  is kept per side: a click while the computer plays takes back that of the side whose ship is moving, whoever sits there (0x29616, *verified (oracle)* 2026-12-25). No screen stands between the two.
- **Tactical Combat off:** the fight is computed and one report shown.

- **Against a computer player** (*verified* 2026-12-24, two and three humans, one of them without a part): a human who attacks gets the question about his
  target and, with a treaty, whether he risks a war, but no notice; a computer player that attacks a human is announced by the notice. The questions of
  several humans follow each other at once, over the map of the one who is asked; nobody is called.
- **The report** opens only with Tactical Combat off, once, over the same map. With it on nothing follows the fight but the question about the beaten
  colony.
- **Retreat** (*verified* 2026-12-24, both orders): RETREAT asks nothing, marks the ship and goes to the next one; a ship that cannot move only gets a
  notice. The ships leave at the start of their side's next turn, one after the other (1.5 s and sound 52 each), so the other human still has his whole
  turn. When the attackers are gone the battle ends and the turn goes on without a report; when the defenders are gone the attacker gets the question
  about the colony (bombard, invade, nothing).

## Talks of two humans (*verified*: a peace, a trade treaty, a gift of money, a refused demand; the effects of all entries *verified (oracle)* 2026-12-25)

The audience is the one with a computer player ([`diplomacy-audience.md`](diplomacy-audience.md)); the ambassador's picture is that of the other
human's race, and a line at the top names him by his number and ruler (font 4, centred on x 320, y 10, in his colour). After a proposal **the scene
changes sides**: the picture fades out, the first human's ambassador appears, and the second human answers at once at the same computer: accept, reject, or,
when the **proposer** can give a system, a technology or more than 100 BC, "a better offer" (0x1B35A; *verified* 2026-12-28 with a proposer who had none of them: two answers). **A demand has
two answers** and a heading of its own (JIMTEXT2 0; *verified* the same day with a tribute). **The demand of a system shows the system** (0x1B3B5; *verified* 2026-12-30, #2068, accepted and
refused): the ambassador and the name of the one who demands, the sentence of the demand, the heading of an offered system (JIMTEXT 75), not that of the other demands, and under the two answers the map of the stars with the star's name, the colonists there and the planets, laid out as for a
system that is part of a better offer (below), here with the right picture. The stars have the colours of the map the first human chose from. The map does not react to the pointer. After the answer the scene changes back.
The fields of the answers are those of every audience, x 10 .. 255, y 138 + 21 i .. 159 + 21 i (*verified* 2026-12-28). Then the scene changes back with the answer. A treaty is in force
at once. The other entries work the same way: demands and exchanges are answered by the other human; gifts, a declaration of war, a broken treaty and a
surrender are only shown to him, a click ends it. The question or notice is a fixed text (`JIMTEXT2.LBX` 13 .. 31, 42 .. 46, 66; the header 67), the
answer the speaker then sees is the one a computer player would give (the same diplomacy messages with their random wordings). A gift between humans
leaves the memory of gifts alone. After the end of a treaty that sentence is 0x99 (pact, alliance), 0x9C (trade), 0x9E (research) or 0xAB (tribute), after a declaration of war always 0xA0, whatever character byte his record holds. No answer of a
person starts a war by itself: what a computer empire does at the end of a treaty ([`diplomacy-actions.md`](diplomacy-actions.md)) is left out. *Verified (oracle)* 2026-12-25 on changed states of recorded games: proposals, ended treaties, wars, demands,
gifts, exchanges and surrenders, accepted and refused; our program gives the same tables in every case. His own messages from computer players wait for his turn.

Proposals cost patience as with a computer player: each lowers all four counters by 10 (0x524C3) and the one of its own kind by another 20 (trade and research +0x69F, peace +0x6BF, pacts and
alliances +0x68F; the peace, the trade and a demand *verified* by the saves).

**Exchange of technologies** (*verified* 2026-12-20, captures `ex2` .. `ex7`): the entry is lit when both may take something. The first human picks what
he wants (the list of the computer player's audience); the scene changes sides, a line says "<first> would like <technology>" (JIMTEXT2 48, code
0x80 the asker, 0x85 the technology) and the second human picks what he wants for it from the first one's technologies, or *cancel* (the scene changes
back and the same line stays). Then the first human is asked "is it a trade" (agree or forget it) with the usual offer line. Agree: the exchange is
made (JIMTEXT2 49); forget it: JIMTEXT2 50 and nothing changes. **It costs no patience** (the counters stay, unlike an exchange with a computer
player) and draws nothing (*verified* by the saves).

**Better offer** (*verified*, captures `bo1` .. `bo15`, 0x1BD5B): the second human's question about a proposal has a third entry (ask for a better
offer) when the proposer has something to add (above). The third changes the scene back with a line (JIMTEXT2 51, code 0x80 = the answering human), which stays until the offer is made, and a menu of
what the proposer adds (heading JIMTEXT2 54): a system (52), a technology (53), money (64), cancel. Only what he can give has a line: a system that may
be handed over, a technology of use to the other (at most eight are listed), money with more than 100 BC. *Cancel*, here or in a list, is a
refusal of the proposal. *Verified (oracle)* 2026-12-25 (#1105), 252 talks on changed states of recorded games: 41 offers of money, 38 of a technology and 10 of a system accepted, 35 refused, 128 cancelled at every place: a treaty and the goods only with a yes,
the answer 0x8A in every other case, the cost in patience once in all of them; our program gives the same tables.

- **Money, technology:** the scene changes sides again: "do you accept" (JIMTEXT2 9) with the offer and *cancel*.
- **A system** (0x1A1FD): the other human is asked as well, "will you accept this system" (JIMTEXT 78, heading 75, entries 79 and 80) over the map of the
  stars. Under the map stand the star (JIMTEXT2 58), the number of the owner's colonists there (56) and size and climate of each of his colonies, with a
  mark (57) at his capital, whose lines are brighter (*static*). **A bug of the original:** the sides change, but the picture and the header are
  those the first human sees, so the second one is asked by his own ambassador; nothing changes back after the answer. `fix.ui.system_question_side` (#1384) shows the picture and the name of the one who offers;
  after the answer the speaker's scene is there again, without a new draw. The question also sets the map's
  choice of a background (0x191F0A, save 0x31BE8) to 0; the remake does not.

Accepting signs the treaty and the offer changes hands; anything else shows the refusal of a proposal. The proposal costs its patience once, accepted or
not. `ProposeTreaty` has `pay_kind` (1 money, 2 system, 4 technology) and `pay_value` for it (text form `propose P O K A PAYKIND PAYVALUE`).

**Every change of sides starts a new scene** (0x1B881, *verified*): the whole first picture of the room, then the hologram from its first frame, with a
clock of its own. Because the room is copied to the screen as a whole, the outline of the first message is complete (`AudienceState::restarted`,
[`diplomacy-audience.md`](diplomacy-audience.md) "What is copied to the screen"). The entry under the pointer is lit at once.

**Draws of the generator** (*verified*, counted after every click): three when the audience opens, one at every change of sides (the music of the room,
`rnd(3)`), one for the wording of an answer from the diplomacy messages. The fixed texts, the pickers and leaving draw nothing. The map may draw by itself.
The three at the opening are the music and twice the greeting, first prepared and then shown; the shown one is the pick of the third (*verified* with a
capture). A computer player's scene draws once more there, for the lists of the exchange ([`diplomacy-audience.md`](diplomacy-audience.md) "Draws of an audience"). After a declaration of war: one to the
other side, one back, one of the penalty in the relations and one for the wording of his answer; after a surrender one there and one back, then the scene ends without words, and RETURN on the races
screen ends the turn of the one who surrendered (*verified* 2026-12-23). The remake makes these draws in play since #411: `sim::TalkScene`, given by the
scene when it opens and at every change of sides, so they stand in the journal with the orders.

## Saving, loading, leaving

- The GAME menu is the one of a single game (*verified*). The save holds the human at the computer and who is done. The list of saves marks such a game
  with the second sign ([`game-menu.md`](game-menu.md), entry 17).
- **An automatic save with a battle in its turn** (*verified* 2026-12-24, #655): the turn runs at once, before any map has opened, and the right button still means "cancel" as in the menus
  (word 0x17C4B0 = 0; the map sets it to 1). In that battle a ship cannot be turned with the right button. Started from the maps, the same battle takes the clicks.
- After loading the choice of the next player opens (*verified*), also for *continue* in the main menu. The first turn asks each human for the name of
  his home star.
- Nobody can leave a running game alone: a human is out when his empire is gone; he then has no row any more (*static*).

## The end

**A human falls** (*verified* 2026-12-24; without a colony left, and beaten in a battle by another human): nothing is shown to him, neither in the battle
nor after the turn.

- **Three or more humans:** the next choice of the next player has no row for him any more. The others hear of it in the news, each when he sits down.
- **Two humans:** the mode becomes 0 and the map of the one who is left fades in at once, without the choice of the next player and whoever sits there;
  then his news open, with the story of the fallen empire.

When no human lives the losing end plays (*verified*: the score page and the table for the empire at the computer, who need not be the first; `LOSERFIN` ran through
without a key on 2026-12-26, then the page of the second human came, who had ended the turn last).

**A human wins** (*verified* 2026-12-26, two and three humans, Tactical Combat off): the end of a single game plays once, right after the turn, over whoever sits there.
Nobody is called, the choice of the next player does not come back, and the others are told nothing. The page, the message and the line of the hall of fame are the winner's.

| How | Clips | Seen with |
|---|---|---|
| one empire is left: the others lost their last colony in this turn | `GENWINFN` | the second human wins while the first ends the turn last (three humans), and two humans both ways round |
| the last enemy is another human and loses his last colony in a battle | `GENWINFN`; the page counts the beaten empire and its people | question, notice, report and ground battle over the attacker's map; the first human had ended the turn last |
| the home of the invaders is beaten, everybody else lives | `ANWINFIN`, `GENWINFN` | no question; the report stands over the map of the human who ended the turn last, who is not the winner |

Classic does the same in all three (same clips, page and line; the same 17 of 80 ships lost at the invaders' home).

## Fades and sounds (*verified* 2026-12-24)

Recorded picture by picture on the invisible screen, sounds by the calls of the play routines (entry numbers of `SOUND.LBX`). A fade has ten steps of two
pictures of the 70 Hz screen (0.29 s), as everywhere ([`new-game.md`](new-game.md) "Fades between screens").

| From -> to | Old picture | Black | New picture | Sound |
|---|---|---|---|---|
| main menu -> kind of game; its cancel | fades out | 0.1 s | fades in | 41 |
| kind of game -> options; -> its list of saves | fades out | 0.4 s | at once | 40 |
| options -> race; box -> race of the next human | fades out | 0.1 s | fades in | 40 |
| race -> ruler's name -> banner; box -> question | stays | - | at once | 40, 41 |
| race <-> its pictures (custom), back with Escape too | stays | - | at once (*verified* 2026-12-30, #2640: one step, no dark picture; Escape on the race screen fades) | 40 for the click |
| banner -> box; list of saves -> kind of game | fades out | 0.1 s | fades in | 41, 40 |
| question -> galaxy -> choice of the next player | fades out | the galaxy is made (1.5 s) | at once | 41 |
| TURN -> choice of the next player | fades out | about 1 s, only the pointer | at once | 40 |
| row -> map of that human | fades out | 0.1 s | fades in | 41 |
| last TURN -> question of a battle | fades out | the turn | the map at once, the question 0.3 s later | 40 |
| last TURN -> choice of the next player | fades out | the turn | at once | 40 |
| last TURN -> map of the only human left | fades out | the turn | fades in | 40 |
| talk: every change of sides, also before the question about a system | fades out | 0.2 s | at once | 41, music of the room |

Keys sound like the field they press; the news play their own music (118), which fades out when they end. **There is no sound for a new turn.** After the
question about a system nothing fades, because nothing changes sides.

## The remake

| Part | Where |
|---|---|
| screens | `ui/hotseat_screens.hpp`: `MultiplayerSetupScreen`, `MultiplayerLoadScreen` (Classic), `HotseatSetupScreen`, `NextPlayerScreen`, `HandOverScreen` |
| talks | `ui/human_answer_screen.hpp`, `app/src/human_talk.cpp`, `Command::consent` ([`../design/commands.md`](../design/commands.md)) |
| flow | `app/hotseat.hpp`: `open_next_player`, `take_seat`, `end_seat`; the set-up in `app/src/hotseat_setup.cpp` |
| state | `save/seats.hpp` (mode, humans, done marks), `sim::take_seat` (owner marks, report probe), `sim::HumanSetup` for a new game |

Classic is the original above; the kinds of game over a line only show a notice (network play is #23), and the choice starts with several humans at one
computer. The **Remake** differs so that nobody sees anything of another empire:

- the rows of the next player show no score;
- ships that somebody else sent off in this turn still stand in orbit, without the icon, line and course of a fleet with orders, on the map, in the
  boxes, lists, search, log and replay, until the turn runs (`ViewOptions::orders_of_others_hidden`, #1185; what the original shows there was not looked at);
  in a talk the demand to remove a fleet counts them as well, so neither the menu nor a refusal tells of the order (#1509);
- the report about another person names their spies here without those sent or called back in this turn (`spies_before_orders`, taken from the journal; #1521);
- ships that another person scraps, unloads or sends to be refitted stay as they were for the others until the turn runs, also in the demand of a talk, the damage bars and the
  battle forecast; a sold building and colonists who were sent away stay in the same way wherever others see that colony or something is worked out from it: the window of the star, the planets beside an own colony, the planets list and its boxes, the officers' screen (people, their limit, bases; #1765), with what a sold building did beyond its colony: a gate keeps its icon in the
  star's window and a shield keeps the planet barren (#2099). The one building that slows other empires' ships near its star (45) goes on doing so until the turn
  runs: the owner's bit in the star's mask and the turns of the others' ships stay (`save::hold_back_orders`, Remake only), so their boxes, plans and new
  orders tell nothing; the seller reads the new turns at once, also in the copy of a player at another computer. The turn lets the sale take effect first (`sim::release_held_interdiction`), and so does `openmoo2-tool save convert` to the original's
  file, there without the nebulae of the player's data (#2099). The other way round, an officer who is dismissed or moved while the ship flies counts at once for his empire, and the others read the old turns until the turn runs, also when the ship is scrapped afterwards; whoever sells building 45 himself after that keeps the old turns of this fleet, too, and a ship that was scrapped gets faster for him like those that still fly (#2114). Known remainder: a fleet whose officer has left stands still after that sale while every other one gets faster, which is a hint in itself. A sold base that let ships under way take orders goes on hiding their goal from the others. One exception, on purpose: the offer of a star system in a talk names the colonists who are there now (`offered_colonists`), for the buyer gets those (`SaveFile::before_orders`, `save/before_orders.hpp`; the Remake save
  keeps it in the section `gone`; #1617). `tests/app/orders_seen_test.cpp` has a line for every kind of order. **Seen at once** are what changes the world for everybody: a founded
  colony (and the ship it used up), the name of a star or a ship, a hired leader, treaties, gifts and technologies that were agreed on, also a technology learnt from a scrapped ship;
- the switches of the command line open no screen and give no order before somebody has sat down (#1510);
- ships of another person between two stars that still take orders (docs/re/fleet-panel.md "Ships in transit take orders", by his technology and his bases) show neither
  goal, turns nor line, before and after he sends them elsewhere, and the message log says nothing of them until they arrive (`FleetSight::goal_hidden`, #1265). Ships of
  computer players and those out of his reach show them as ever. The original and Classic show the goal (read in the code, not played);
- map zoom and position, open boxes, list filters, the tab of the race report, the star looked at last (LEADERS on the fleets screen) and the
  filter of the message log are kept per human, not for all; the places N and Shift + N jumped to are forgotten at a hand-over;
- when a battle needs the decision of a human who is not at the computer, the empty console calls him first, also after loading a game in which
  everybody is done; what everybody may see (the notice of an attack, reports, a battle of two humans) stands over the empty console instead of
  one human's map;
- `human_at_computer` (`app/hotseat.hpp`) is the one answer to who sits there; `Session::viewer` still names the last one. Between two turns, after
  loading and at a window for everybody it is nobody: the replay, the notes, the message log and the own research in the encyclopedia stay shut;
- a window that speaks to one human stands over his map, whoever ended the turn last (#606; the list of all windows:
  [`../design/battle-save.md`](../design/battle-save.md) "Whose map stands behind a window");
- a human whose empire falls in the turn is told so on the console before anybody else comes, also after loading a game that was saved before (#599); with
  one human left the console then calls him before his news and map open;
- a changed treaty is told to every human who knows one of the two empires; the original first asks whether the human who ended the turn last knows one,
  and if not tells nobody (0x1FEF5, *static*; #598);
- the lines of a turn go into each human's message log when he sits down, also when the turn has left only one (#598);
- when a file of his map or his news cannot be read, nobody sits down: a notice names the file, nothing counts as told, the next click tries again (#602);
- the name a save gets by itself is the turn and the stardate, not ruler, race and number of colonies;
- quick load, like every load, leads to the choice of the next player;
- while the other human answers in a talk he is the one who sits there (`AnswersInTalk`), until the talk goes back or is broken off;
- LOAD in the kind of game opens the list of the main menu, which refuses a game of one human there; a network game goes on as in the original, and
  the main menu's own list says where to open it (#605).

## Verification

- `tests/app/hotseat_data_test.cpp` with `local/refs/ui-hotseat/cases.txt`: the program is driven from the main menu or a save and compared with
  captures, every pixel but the pointer and running animations.
- `tests/app/hotseat_turn_data_test.cpp` with `turns.txt`: turns of two humans recorded in the original; every byte of the save is
  equal (colonies, planets, stars, leaders, players, ships, generator, marks, queues), except the save's name, the program's options and the map's view.
  The talks (peace, trade, gift, demand, exchange agreed, forgotten and cancelled, better offers of money, a technology and a system, accepted and
  refused) are equal including the generator.
- The same talks, a talk without any order, a declaration of war and a surrender played with the mouse in both programs: eleven saves after the talk equal
  in every byte the test compares, generator included (`save:` in the cases of `hotseat_data_test.cpp`, 2026-12-23, #411).
- `tests/app/seat_windows_data_test.cpp`: the Remake's points above (#598, #599, #602, #606), turns made from one save, both orders of ending the turn.
- `tests/save/seats_test.cpp` (no game data): games of two and of four humans over 40 turns by command list, equal after saving and loading at every
  step; a human's map is the same before and after another human's orders.

## Open

- Closing the window of the program has no counterpart in the original.
- Sounds: the remake plays the click of a plain field (41) where the original plays that of a button (40), as on all its screens
  ([`game-audio.md`](game-audio.md)).
