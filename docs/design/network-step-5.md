# Network play, step 5: open a game and join it in the home network (issue #2455)

Status 2027-01-01: **all six pieces of section 6 are built** (piece 4: #2766, piece 5: #2877, piece 6: #2595). Remake only. Classic keeps the notice it always had and refuses the start options. What is decided stands in [`network-play.md`](network-play.md), the order of
the steps in [`network-steps.md`](network-steps.md), the parts this step puts together in [`one-door.md`](one-door.md) and [`network-messages.md`](network-messages.md).

In short:

- One computer opens a game and calculates it. The others join it by its address and play one after the other, each with their own screens, language and settings.
- **Only the thread of the window touches the lines.** The thread of the turn never does. So the lines are looked after at every moment, also while a turn is calculated.
- No guest can hold up the others for longer than a fixed time, and the person at the deciding computer can end every wait for them with a click. That person has the same time as a guest (section 2, "The person at the deciding computer").
- **The library is in the build** (S189, #2483), with libsodium. A game is open for the home network; other homes come in only by a switch that is off in every new game (section 5).

## 1. What the player sees

All windows are made of what the program has: the console of the hotseat with its metal frame and drawn sides (21:9), its rows and buttons, the text field, the box with a title, the notice. Every row and button takes part in the keyboard light, every text has
English and German words and stands the larger letters. Words are examples.

**Open a game.** MULTI PLAYER, NETWORK, START leads to the pages of a new game, as with HOTSEAT; LOAD to the saves of games for several. Behind both comes the waiting room.

```
 +------------------ GAME IN THE HOME NETWORK ------------------+
 |  Tell the others:   192.168.1.20 : 47624                     |
 |                                                              |
 |  [banner] Anna   race A   here, at this computer             |
 |  [banner] Ben    race B   here                    [REMOVE]   |
 |  [banner] Cleo   race D   gone                    [NEW CODE] |
 |  [banner] free   race C   code KRTM ABCD          [MINE]     |
 |           5 computer players                                 |
 |                                                              |
 |  Whoever joins sees this address, the names and races above  |
 |  and the settings of the game. Windows may ask whether the   |
 |  program may use the network: private networks are enough.   |
 |                                                              |
 |        [ BEGIN ]     [ SETTINGS ]     [ CLOSE THE GAME ]     |
 +--------------------------------------------------------------+
```

- A seat is **free**, **here**, **gone** or **mine** (played at this computer, as in a hotseat game). BEGIN is dark while a seat is free.
- **Every free seat has a code of its own,** eight letters without I and O, made by the program. It leads to exactly that seat, so nobody chooses one, and nobody who knows one code can get at another seat. Reading it out is the consent; there is no further question.
- The code stays the same until somebody has proved it; then it is used up, and the seat is that person's, also when their program is turned away for other mods or another version. Until they sit there once, BEGIN stays dark. Whoever comes back needs no code, their program has kept a secret.
- **NEW CODE** works as long as nobody sits there: for a free seat, for somebody on the way to it, for somebody who is gone, also while somebody here plays for them. The old code and the old secret are worth nothing from then on.
- From twenty wrong codes on, the row says how many there were, and a line below that somebody is guessing. A free seat can also be **closed**: after 2000 wrong codes in all it takes nobody, and its button is OFFER AGAIN.
- Everybody chooses race, name and banner at their own computer, with the pages the program has ("A new game" below).

**How it looks** (S207): the metal box in which the people of a game at one computer are collected, made larger. With up to seven seats a row has large letters, with eight the second line of each gets smaller ones; more rows scroll with the wheel.

**What the buttons do** (`app/src/net_room_flow.*`):

- **Behind START** come the settings, the rules, and race, name and banner of the person at the deciding computer. Then the room opens; "Tactical Combat" is off. **Behind LOAD** whoever sat elsewhere has the seat again. A save of a hotseat game opens like a new one. When this computer cannot listen, one sentence says so, and nothing of the game stays open.
- **Until BEGIN nobody plays,** neither here nor there: "turn" says that the people gather, a request to sit down gets "not now", and the consoles say that the game begins when everybody is here.
- **REMOVE** asks each time (S206) and names the save that is made before: the seat waits for somebody new, a computer player goes on with the empire, or the empire leaves the game. Without that save nobody is removed. What the last two do to the game is the order `LeaveGame` in [`commands.md`](commands.md); its treaties, colonies, ships, leaders and spies stay with an empire that a computer player takes, and it votes in the council like the others of its kind.
- **CLOSE THE GAME** asks, saves as every way out of a game does, tells the others and leads to the main menu.
- **ROOM** on the console opens the same room over the game that runs. BEGIN is BACK there, and Escape leads back, too.

**A new game in the room** (piece 5, `app/game_to_be.hpp`). The galaxy is made with BEGIN, not before. Until then the room holds only the settings, the seats and the choices.

- The room opens with two seats. ONE MORE SEAT takes the place of a computer player, as long as there is one. Every seat but the first can become a computer player's, as long as two people stay: a free one at once with REMOVE, one with a person after the question of REMOVE. Nothing is saved then, there is no game yet.
- Two people cannot have the same race picture or banner, as in HOTSEAT. Whoever chooses first has it. The other one reads that it is taken now and chooses again; when only the banner is gone, race and name stay.
- A choice can be changed until BEGIN. BEGIN is dark while a seat is free or somebody has not chosen. Somebody who has chosen and is gone holds up nobody.
- MINE leads to the same pages at the deciding computer, RACE in that row opens them again.
- **Every choice is checked at the deciding computer,** also its own ones: a race and a banner that exist, a name of at most 19 letters without control characters, and for a race of one's own picks that the sheet can give with the prices and the budget of this game (`sim::race_can_be_made`). A wrong one changes nothing and ends nothing.
- When somebody else gets a seat (REMOVE, NEW CODE), its choice goes.
- **A seat has a number until the game is made,** and that is no empire: the people become the first empires, in the order of their seats. So "seat" names no empire before BEGIN, and comes once more with it. Everybody keeps the secret. When the game cannot be made (no room for the empires, a missing file), nobody hears of it: the room stays with everybody in it, and the host reads why.
- Before the first turn a guest knows the settings, and name, race and banner of each person; never anybody's picks, nothing of the galaxy and not its seed. How many computer players there are stands in the room only until the game is made, and not when the number is random (#705).

**Join.** NETWORK, JOIN:

```
 +---------------------- JOIN A GAME ----------------------+
 |  Address  [192.168.1.20          ]   Code [KRTM ABCD]   |
 |  Last ones:  192.168.1.20   Anna, turn 34               |
 |                                                         |
 |  The computer that opened the game calculates it and    |
 |  can see everything in it. It sees your address.        |
 |               [ JOIN ]        [ CANCEL ]                |
 +---------------------------------------------------------+
```

The address is four numbers, and a port behind a colon when it is another than 47624 (`app/net_address.hpp`). Nobody is called before JOIN or a place is pressed. "Last ones" shows the newest five of the 16 places that are kept, with the person who sits at that computer and the stardate of the last look; one click joins with that seat. Two games at the same address are two places. When the seat is none of the game that is open there, the program tries his other ones at that address and then asks as somebody new.
One press is one try: the page says what happens, CANCEL ends it at once, and afterwards one sentence says why it did not work and the address still stands in the field.

The code's field takes small letters, blanks and dashes; what cannot be a code is refused before anything is sent. For a game whose secret the program has kept, no code is asked for: with several seats at one address it proves one secret after the other, and never sends one. When all are refused, one sentence says that the other side can give a new code, and the secrets stay. After a wrong code the program does not try again by itself, and the code stands in the field to be corrected. When the processor lacks what the encryption needs, one sentence says so
instead of both pages.

Then the same room without the buttons of the other side: RACE in his own row while a new game gathers, SETTINGS, and LEAVE THE GAME, after which the seat stays his. When it does not work, one sentence says why and what helps:

| Reason | Sentence |
|---|---|
| nobody answers (15 s) | Nobody answers at this address. Is the game open there, and does the firewall let it through? |
| wrong code, or the line broke while the code was checked: from outside both look the same | The code is not right, or the line broke. Please type it again. |
| too many wrong tries, or too many who knock | Too many tries. Please wait ten minutes. |
| the line broke | The connection broke. |
| another version, rules, mods | both versions, or each part that differs, named |
| the seat was taken back, or got a new code | There is no seat for you in this game. Whoever opened it can give you a new code. |
| the same seat came from another computer | Your seat is now played at another computer. |

Whoever is thrown out of the room or the game reads the same sentence in a box, with TRY AGAIN where that can help, ANOTHER ADDRESS (the page, with the address in it) and MAIN MENU.

**Playing.** Nothing new: the map, all screens, TURN. Talks with another person are dark and say so until step 8.

**Waiting for the others.** The console, for everybody who is not playing:

```
 +------------- TURN 34 -------------+     at the deciding computer also:
 |  [banner] Anna     done           |       [ SAVE ]  [ ROOM ]
 |  [banner] Ben      is playing     |       [ PLAY FOR BEN ]   when Ben is gone
 |  [banner] Cleo     waits          |       [ DO NOT WAIT ]    in a turn, after 30 s
 +-----------------------------------+
```

SAVE opens the game menu with its saves. PLAY FOR asks whose empire when several people are gone, then the question of S186; a free seat can be played in the same way until somebody new has it (S206).

The order is that of the rows; whoever is gone is passed over and comes at the end (`next_in_row`). At the deciding computer nobody sits down for a guest or while somebody plays, and the turn begins by itself when the last person is through, wherever they sit. When a person's turn comes, their map opens by itself. While the turn runs, the line under the title says "The turn is calculated" or "Ben decides about a battle".

**A question of a turn** opens at the computer of the person it is for, as at one computer. Windows that only tell something come one after the other and hold up nobody: the turn goes on. One thing can look different: the fleets at a star may stand in another order, because the copy of a guest numbers the ships anew, so that the numbers tell nobody how many the others have built.

**A broken line.** The guest keeps the open screen, with one line at the top: "No connection, trying again (12 s)". An order waits at most two seconds for the line, so a short break costs nobody his place; after that orders are refused at once until it is back. When the other computer goes off without a word, that takes up to 15 seconds longer: so long nobody can know it. The program tries again by itself for a minute, then the box asks TRY AGAIN or MAIN MENU; a try that nobody answers may run on for 15 seconds before it. After an order that got no answer, the map closes when the line is back: they sit down anew and read that what they did meanwhile may not count.
The other side sees "gone" in the row.
The console of a guest has the button LEAVE, also before his first map. However often the other computer changes its mind, his screen follows at most six times at once and then once in five seconds: nobody there can pile box on box or make it flicker.

**Coming back.** With one click on the last address, also after a restart of the program: the same seat, the same moment of the turn, the open question. If the deciding computer has loaded an older state or begun another game, one sentence says so when they sit down, with the stardate. The map stays open without a connection. When it is not their turn there any more, because somebody was called to play for them or another state was loaded, it closes by itself and they sit down anew. What they have ordered is in the game already, unless that was the one replaced. The windows of the last turn come before the next map. An answer they gave without a connection counts when the turn still waits for it; if not, one sentence says that the game went on without it. When another game is open there, everything closes that belongs to the one before, and the console names nobody before they have sat down in it. If the computer plays their empire in that game, they have no seat in it and read so; the seat waits for a game with a person on it.

**Ending.** The deciding computer: CLOSE THE GAME asks first, saves as every Remake game does, and tells everybody. A guest: MAIN MENU leaves, the seat stays theirs. When the game is over, everybody sees the end of their own empire; the hall of fame is written at the
deciding computer only. Whoever falls in between is told so and leaves the list of those who are waited for: they can stay at the console and see whose turn it is, or go to the main menu.

### The room as data (piece 4, step 1, #2766)

`NetHost::waiting_room()` gives the deciding computer a copy of the room at that moment (`app/net_room.hpp`). Ask again after a frame and before acting on a choice. A guest may have come back in between.
The rows follow the living people in the save. Each gives the empire, name, race name and picture number, and banner. Computer players still in the game count together. They have no rows. A seat kept for a guest whose empire has fallen or is played by the computer in this save has no row either.

The table gives the reason each button is dark. A dash means it is available (`Block::none`). The BEGIN column gives the effect of this row alone.

| What the host knows | Row | BEGIN | REMOVE | NEW CODE | MINE | PLAY FOR |
|---|---|---|---|---|---|---|
| At this computer | `mine` | – | mine | mine | mine | mine |
| Offered, nobody on it | `free` | free | free | – | – | – |
| Code proved, not seated yet | `joining` | joining | – | – | joining | joining |
| Guest on the line with a confirmed seat | `here` | – | – | here | here | here |
| Guest gone, seat still theirs | `gone` | –, or joining as long as they never sat there | – | – | gone | – |
| Somebody here plays for the absent guest | `stand_in` | – | – | – | stand_in | stand_in |
| Guest back while somebody still plays for them | `back` | – | – | here | stand_in | stand_in |
| Turn being calculated | Same rows, lines kept up to date | turn_running | turn_running | turn_running | turn_running | turn_running |
| Closed, game over or no living person | No rows | no_game | | | | |

- BEGIN waits for all free living seats, then for any first confirmations still missing. Afterwards the host records the reason and the moment it noticed the loss on its own clock, also while somebody plays for the guest. Both clear on return.
- PLAY FOR stands on the console alone and needs the question of S186. A returning guest gets `here` as soon as the host hands the seat back under section 2. These values describe choices only. REMOVE in a running game asks each time what becomes of the empire (S206), also for a guest who is gone.
- Before the turn's thread starts, the host keeps the public list and count from `HostTable::roster()`. During calculation the room uses that copy and the current lines. It reads no game or table.
- A difference in the game data gives a warning on the connected guest's row. A seat that nobody has shows its code and how many wrong ones there were.
- The last four lines that ended without a seat appear newest first. Each has the reason and what prevented play, the first difference of each kind. Room and console show the newest that says something, the console for a minute, as the sentences of `difference_text()` and nothing else from the line. No new message goes over the line.

`tests/app/net_program_test.cpp` uses the programs, their own clock and a made-up line for these states, including a return before a click, a return while somebody plays for the guest, and a return while the save is out of reach during a turn.

## 2. What the deciding computer does at every moment

| Moment | Lines | Requests of guests |
|---|---|---|
| the waiting room | looked after in every frame | none; only hello, list, seat |
| somebody plays, here or there | in every frame | answered at once, at most so many costs in a second |
| **the turn is calculated** | every 50 ms, out of the hook that keeps the window alive (`Session::while_turn_runs`) | kept, answered after the turn |
| **the turn waits for a person at another computer** | in every frame: the window's loop runs | kept |
| the turn waits for a window at this computer | in every frame | kept |
| saving, loading | before and after; both are short | after |
| a box of the system or of the program is open | in every frame | as before the box |

- **The turn's thread** stops at a question as it does today and hands it to the window's thread. New is only where the answer comes from: a window here, or a line. So a question to a guest is written down in the record of the turn like any other, and a save made while the turn waits goes on at the same place.
- `NetHost` gets two words: *the turn begins* and *the turn is over*. In between it touches neither the game nor the table. Its waiting question is no loop any more: it is put, looked at in every frame, and answered or given up.
- The question is made while the turn's thread stands still, by the window's thread, as every window of a battle today.

**Time.** Nobody waits for ever, and nobody can stretch it:

| What | At most |
|---|---|
| the first word after connecting; the seat, and the sign that it has arrived | 3 s; 15 s |
| a line without a sign of life | 15 s |
| a request | 10 s, five times; the time stands still while the turn runs |
| one question that decides something | 2 minutes, and 15 s more for each window that came before it unread, at most 2 more |
| all questions of one person in one turn | 5 minutes together; afterwards each counts as "nothing" at once |
| somebody who let a question run out | is not asked again in this turn |
| the council | 15 minutes, once |
| the person at the deciding computer | may end a wait after 30 s |

So a person who is gone costs the others at most 2 minutes in a turn. The time the group sets for a whole turn is step 7.

**Who plays here, who elsewhere, and what the rules see.** Three facts. Each has one place that answers, and none is worked out from another:

1. **Who plays, and where.** Only people whose empire lives count; `far_people` may still name one who has fallen. `person_elsewhere()` says whether one of the living sits elsewhere. Only `send_elsewhere()` and `bring_back()` change where somebody sits, and they take the view with them (map, message log).
2. **Whether people sit down one after the other.** `played_by_seats()`: a hotseat game, or one with a living person elsewhere. The program asks this and nothing else: before a map opens, whose log a line belongs to, who gets the news, what a save holds.
3. **What the rules see.** The mode in the save, `hotseat_game()`. With one person left it is "single", wherever they sit, because only such a game has a council. `one_person_left()` sets it when the next one is called after a turn, the same moment as at one computer. Only the rules ask for it, and what one person hides from another within a turn.

- **The news belong to the turn that ran.** It gave them out, or left them for whoever sits down (`SeatMemory::news_wait`). A seat that changes hands in between loses none, and a save says it, too.
- **A seat changes hands between two turns only.** The last person of a game never gets up from it. Who comes back while somebody plays for them gets the seat when that turn begins to run; its questions go to them already.
- **After a load or a new game** the program knows who sits elsewhere before it asks anything else (`NetGame::game_changed()`).
- **Nobody waits for a click at a computer where nobody plays,** and nobody loses a window that is for them. Which window stays is in the table "Who has to click" below.
- **When the game is over,** or the deciding computer is in its main menu, everybody hears it with "turn", and nothing a guest asks for is carried out any more. A box tells a guest, who can wait for the next game there or go to the main menu.

**Who has to click**

The question for every window: who else waits while it is open? A person who has to play is waited for anyway, so a box over their list or map stops nobody. Whoever is through, or not there at all, must stop nobody.

| What lies there | A box of the program (a file, a setting, a save that failed) | A window of the turn that only tells | A question | A menu opened by hand, and boxes over it |
|---|---|---|---|---|
| **Host, somebody plays here:** their map or a window over it | stays | - | - | stays |
| **Host, the list of the players:** somebody here is next. It lights the line of that person only, the others are dark as whoever is through; while somebody elsewhere plays, the console stands there | stays, over the list; when nobody here has to play any more, because whoever was played for is back, its words go onto the console | - | - | stays |
| **Host, the console:** whoever sits here is through or comes later, or is called while the others play | its words go onto the console | its words go onto the console (what is left of a turn) | - | stays, and the game goes on below it; the room goes when somebody here has to play |
| **Host, the turn runs** | waits until the turn is over | stays, as long as the time for it lasts: it opens only for somebody who sits here | the same | stays, and the turn goes on below it |
| **Host, nobody plays here:** the console, or a map or a turn that is over by mistake | its words go onto the console, and that takes the place of the map or the turn | goes to the others; what is left goes onto the console | goes to the others | stays, and the game goes on below it |
| **Guest, their map or a window of the turn** | stays | stays, the turn goes on | stays, as long as the time for it lasts | stays |
| **Guest, the console, or between two windows of the turn** | waits until their map is there | opens | opens | stays |

- One step of the main loop does all of it (`windows_of_the_round()`): it opens what the program has to say where the table says "stays", and looks at the end what lies on top (`nobody_clicks()`). The tests call the same step.
- Only the top screen of the program has a clock. So the main loop gives a moment to what waits below a menu, too (`ScreenStack::go_on_covered()`): the console, the list of the players or the turn does its next step at its own place, and what lies over it stays.
- Words on the console stay there, each sentence once, and come as a box when somebody sits down at the host again.
- `Screen::waits_for_others()` says that a screen goes on by itself when others have done something: the console, the running turn, the windows of a turn at a guest. The list of the players does not: it waits for a person here.

**Who knows what, and in which order**

A line carries the messages in their order and none twice, but it can break behind each of them. Then the one side knows something that the other does not know it knows. Two rules keep that small: **what belongs together is one message**, and **a guest acts only on what this very line has told them**, never on what they remember of the one before.

| Message | Before it | After it | The line breaks before it is there | It is there, but the sender does not hear of that |
|---|---|---|---|---|
| **the proof** of a code or a secret, before any message | the code is good | the code is used up, the seat is theirs, and both programs have the same new secret | the host has heard the guest's proof: the secret counts and the code does, too, until the last word of the proof is there. Before that nothing has changed | the guest comes back with the secret |
| **hello** and the lists | for each seat one line is on its way at most; a newer one ends it | the seat stays theirs, whatever comes of it | no seat changes hands | a refusal stands in the room |
| **room**, to everybody in it while the people gather, and **choice**, from a guest | the room as it was; the choice is not looked at yet | everybody sees who is there and who has what; the room says with the number of his choice what came of it | the whole room goes over the next line; a choice that nobody has looked at goes again | the next room says it; the same choice twice is the same choice |
| **seat**, to the guest with the turns played for them and "turn" | the line has proved which seat it is, so nobody gets another one. Somebody who has sat there may also see a fallen empire | they sit there when receipt is confirmed | the seat is theirs all the same; BEGIN waits until they have sat there once | the same |
| **turn**, to the guest: where the game stands, and the last question for which their answer counted | what they see is the state before; an order that does not fit any more is refused | the map opens, closes, or the console says who plays | "seat" over the next line says the same, as it is then | nothing: it is said again only when it changes |
| **a report**, to each participant | the host keeps a line for each guest, including a mixed battle without a local window | the guest uses their own words, the planet from this copy and only this battle's attack notice. Nobody waits | it follows "seat" on the next line. After a load or if the row filled up, the host's line covers a missing window | a repeat has the same number. The guest skips it |
| **a question**, to the guest, behind the reports | the turn waits, at most its time. A save keeps earlier battle choices even if the seats later change | they may answer, also without a line | it comes over the next line with the same number, as long as the turn waits | the same, with the window still open |
| **reply**, to the host | the turn waits | it counts, once | it goes again when the question comes again. If the turn does not wait for it any more, and "turn" does not name it as one that counted, the guest reads once that the game went on without the answer | the question does not come again, "turn" names it, and nothing is said |
| **sit** and its answer | "not now" while a turn runs, reports are on the way or the request names an old turn. The guest tries again when "turn" says so | the map, news and own log. After a stand-in the guest imports the history but keeps their own wording for each report just opened, matched by game, seat and window | the request goes again with the same number | the answer comes again. A new game or load starts with its own saved log |
| **keep** or the log in **done** | the host still has the guest's battle lines | only a matching line in the upload replaces a pending report | the host's copy stays in the log | repeating the request leaves one line |
| **an order** and its answer | it is not carried out | carried out once | it goes again for two seconds, then the map closes when the line is back: they sit down anew and read that it may not count | the same number again brings the same answer |
| **done** and its answer | it is their turn | it is not; the turn can run at once, and its reports come | the console stands there, "seat" says that they still play, and the map opens again | the same number again brings the same answer, also while the turn runs; "seat" says where the game stands |

`network turn: a walk through every break between two messages` goes this way with a line that breaks at any packet, pauses of every length, answers in time and too late, somebody who plays for them, strangers at the door, and loads. The rows are what it checks.

**What a guest may do, and what comes of it**

| The guest | Here |
|---|---|
| lies: wrong numbers, orders for others, orders without end | as today ([`one-door.md`](one-door.md) "What is checked"): refused, or the line ends; the game goes on |
| sleeps | after 15 s "gone"; a question waits its time; the seat stays theirs |
| crashes | the same; the new program brings the secret of the seat |
| comes back with an **older or newer program** | refused, both versions named, on both screens; the seat stays free for them |
| comes back with **other data** (language, edition) | let in: their numbers do not count ([`network-messages.md`](network-messages.md) section 5) |
| comes back with other rules or mods | refused, each named |
| comes back while the old line still stands | the old line ends |
| never comes back | the person at the deciding computer may play the seat (S186) or save and stop |

**When the deciding computer stops or crashes,** its save has the game, the numbers of each person and the seats (`app/saved_seats.hpp`, section `seat` in [`remake-save.md`](remake-save.md)):

- **Whose seats are at other computers,** also while somebody here plays for one of them. Opened again, the game has the same people on the same seats, and nobody at this computer is called for them. Opened without a network game, nothing of it is shown, not even its waiting turn, before a question is answered (S204, `app/src/alone_question.*`). Until then the session has no game at all, the question holds it: so no menu, key, replay, start option or save can reach it. GO ON ALONE makes all seats those of this computer, and the player sees the other empires; MAIN MENU leaves the save as it was. The same question comes when the game was closed for the others and goes on here. Classic has no such question: it plays every game as one at one computer.
- **The news of the turn** that somebody elsewhere has got and not read. The game itself only says that they were told. They come again to whoever sits on that seat next, at either computer, once. News of another turn, or in the form of another version of the messages, do not count.
- **A random number of the game.** Under it this computer finds the secrets of the seats. By the number alone nobody gets a seat.

The secrets are not in it: both ends need them for the proof, so each program keeps its own in `network-seats.txt` beside its settings (`app/seat_store.hpp`), made so that only the person's own account can open it (`core/private_file.hpp`); on a disk that knows no such rights nothing is kept.
A line that is damaged, all zeros or the same for two seats does not count, and that seat needs a new code. Files of versions 1 and 2 do not count either: their secrets went over the line. The 16 games used last stay, at each end; those of a game that is over go at once. A file of a newer program, or one that another program holds, is not written over. When the seats cannot be written, the room says so in one line and a guest reads it once, and it is tried again every five seconds. A save that is passed on gives nobody a seat: at another computer the seats are free.
A guest's seat is written at once, with the person at the other computer and the date, and afterwards at most every five seconds. No message can change a secret: it follows from the proof of a code. His program keeps at most four seats for one address, so that no host can push his other seats out of the file.
While a network game or the page to join is open, the memory picture of a crash on Windows holds the stacks of the threads and nothing they point to. The guests' programs try again; the first answer says that the computer was started anew, and nobody's program answers a question by itself.

**A game that is loaded while others are here** brings the people this computer knows for it: whoever is here and has another seat in it, or none, reads that another game was loaded and that they need a new code. Where it knows nobody, all seats are free. Only another state of the same game leaves everybody where they are. The seats change when the load is over: a game that cannot be loaded after all changes none.
**Left as it is:** the secrets of a game do not go when its save is deleted, only when the game is over or 16 others were played since. The program itself deletes no save by order of the player, that happens in the system's file manager; to know that a game is in no other save it would have to read all saves in all folders the player has. What stays is a line of about a hundred bytes that opens nothing without the save.

**The person at the deciding computer** is a person like the others, and must not hold them up either.

| What could hold up the turn | How it ends |
|---|---|
| a question or any other window of the turn there, and the call to it | 2 minutes for each, 5 for all of a turn, 15 for the council; then "nothing", everything over it closes, and the console says that the game went on without the answer. The time runs only while a guest is on the line, and not while the computer sleeps |
| a menu or box that is open over it | the game goes on below it |
| a battle on the screen there | a new network game calculates all battles. In a loaded game a battle of the people there alone can use the battle screen; it has no limit before the time of the group (step 7) |
| their own orders between two turns | no limit before the time of the group (step 7), as for everybody |

Built already: "turn" names whoever the turn waits for, also when it is the person at the deciding computer. So the console of the others can say "Anna reads about a battle".

**Playing for somebody who is gone** (S186, built in `NetHost::play_here`) keeps the seat for them, unlike REMOVE, which ends the secret. A free seat stays free meanwhile: somebody new gets it in the same way and hears of no turns that were played. They come back as always and get the seat as soon as nobody sits at the game for them and no turn runs; until then their console says who plays. The last person of a game gets it when the turn begins to run that somebody plays for them (section 2, "Who plays here"). "turn" names the empires that are
played for others, so everybody sees it, and the one who comes back hears the turns.

**Battles are calculated** by the short calculation of the original. AUTO on the battle screen can end differently. A new network game has "Tactical Combat" off for everybody. A saved game keeps its rule. Before setting up each battle the turn checks both sides. If either sits at another computer, even with a broken line, the turn takes the short calculation and sends the ordinary report.
The waiting room says "Battles with players at other computers are calculated." Battles by hand over the line follow with step 9.

**A save during the turn** remembers which battles used the short calculation even with tactical combat on. Up to the saved question the record decides, then the current seats do. An older record follows its original tactical path. The previous version warns and starts the calculation again if it finds the new line and everyone had finished their orders (see [battle saves](battle-save.md)).

**An unread battle** stays in the guest's log. Each window would need a copy of its moment, about 200 KB, so a save leaves the windows out. A local report writes both sides' lines. Without a local window the host writes them itself. A guest's copy is kept even with the host's own log off. At 64 windows or 32 MiB the oldest windows can go. The guest takes the host's wording for a missing report. Two identical battles have different window numbers.

## 3. Open points of the other pages

| Point | Answer | Piece |
|---|---|---|
| the lines while a turn is calculated; the turn in a thread of its own | section 2 | 1 |
| windows that only tell something do not hold up the turn; one time for all questions of a person | section 2 | 1 |
| the host sends "turn" by itself | when a turn begins and ends, when somebody begins, ends or is asked, and to each who sits down. It gets two fields: who plays, and for whom the turn waits | 1 |
| a request and a question that wait for each other | the guest's program ends the wait for its request as soon as a question is there or the turn runs | 1 |
| an old question that stays open at the guest | "turn" closes it; an answer to a question nobody knows is ignored | 1 |
| what each request costs | counted by what was measured: sitting down as ten, own lines as 25 | 1 |
| which battle windows of others open at the deciding computer | only those in which a person who sits there takes part, as in the original's network game (read, not seen); S187 | 1 |
| a place for whoever comes back when many strangers are at the door | the oldest without a right hello goes, not the new one | 1 |
| a real source for the secrets | that of the operating system | 2 |
| the interface of a line | why it ended, for the sentence on the page; `stop_listening()` says "nobody new comes in, whoever is there stays" | 2 |
| limits by address | 64 lines without a proof in all, and when they are taken one of the address with the most goes; five wrong codes from one address end it for ten minutes, 2000 for one code close the seat until it is offered again. They stand with the code, before `NetHost`, which gets proven lines only; its own limits stay for the lines inside one computer | 6 |
| two programs side by side | hidden start options `--host PORT`, `--join ADDRESS`, `--network PORT`; 127.0.0.1 only, for good | 2 |
| which address is near | one rule for all who ask (`net/address.hpp`): the line, the room and the page to join | 6 |
| windows of the questions at the guest, their numbers checked before they are shown; the console while waiting | troops, record and sides are compared with the copy; what does not fit is left out and logged | 3 |
| the film of a ground battle | the question brings who hits whom, blow by blow; never the state of the luck | 3 |
| the land behind it draws buildings of a colony that is not theirs | the kinds that window can draw, as yes or no, for this one colony | 3 |
| the last person of a game sits elsewhere | built: for the rules a game of one, for everything else a person who has to sit down (section 2, "Who plays here") | 2 |
| the deciding computer crashes while somebody sits at their turn | built: the news of the turn go into the save and come again (section 2) | 4 |
| the secrets for the next start | at both ends in a file of its own beside the settings, readable for the own account only; never in the save, the log, a crash report or a recording; deleted with the game. An entry that is damaged is not used: the seat then needs a new code. The rules stand on the page of the library (#2457). Built (section 2) | 4 |
| two values that live only in memory (row 8 of `network-steps.md`) | the switch for the first is on in every network game; the second needs no place: an accepted election ends the game in its own turn, whoever has won, so no later save can miss it (tested) | done |
| pages, a sentence for each reason, the secret kept for the next start | section 1; the last 16 games in a file beside the settings | 4, 5 |
| the code proves both ends before lists and secrets go out | tried out with step 4 (#2457): each line proves its seat, by the code the first time, by the secret later. `NetHost` puts the guest on that seat, not on the first free one; the 16 bytes it gives out today go. Only one line for each seat waits there, the newer takes the place of the older | 6 |
| the library needs its moments | who has come is asked for in every frame, also in a turn and after the game was closed (`NetHost::pump` does); a guest's program looks after it, too, for a while after its line has ended | 2, 6 |

**Waits for later steps:** all at the same time (6); a time for the turn, the computer plays for somebody who is gone, the game moves to another computer (7); letters (8); battles by hand and bombs one by one (9); other homes, short codes for them, passing data on (10); a program that need not stay open (11);
campaigns (13). Finding games in the home network without an address is not planned yet; it fits behind `Finder`.

## 4. Decided by the owner on 2026-12-29 and 2026-12-31

1. **The deciding computer shows only its own battles** (S187): a window opens there only when a person who sits there takes part. Built with piece 1.
2. **The person at the deciding computer may play for somebody who is gone** (S186), after a question that says that the other empire will be seen. The button appears only when somebody is gone. Whoever comes back gets the seat again and reads in which turns somebody played for them.
3. **A saved network game may go on without the others** (S204), after a question that says that their empires will be seen.
4. **REMOVE asks each time** what becomes of the empire (S206): a free seat, a computer player, or the empire leaves the game. The game is saved before.
5. **The room has the look of the metal box** of the hot-seat set-up (S207).

Everything else on this page is a default of this plan, not a decision of the owner.

## 5. Safety

- **It listens only while a person has opened a game** and ends with that game: in the main menu, whatever leads there, with CONTINUE, LOAD or a new game from it, and when the game is over. The others hear that the game is over, and the port is closed.
  One way keeps the line open: LOAD of another save **inside** the running game, when somebody elsewhere has a seat in that one. Whoever has, plays on; all others need a new code; and the switch for other homes goes off, which the room says. Without such a seat the network game ends here, too. Never at the start of the program, never because of a setting, a save or a mod. The room and the console say that the game is open as long as it is, and the log notes the beginning and the end.
- **Only the home network.** It takes lines from private addresses only: this computer, 10/8, 172.16/12, 192.168/16, 169.254/16, fe80::/10, fc00::/7. The line looks at the address before it accepts anything (`changed()` in `library_line.cpp`); whoever comes from elsewhere is turned away. That a program is there can be seen from outside all the same: the library answers the first greeting of anybody by itself.
  A switch in the room (CHANGE beside the address), off at every new game and never saved, lets others in, after a page that says what that means. 100.64/10, which private networks over the internet use, counts as another home. Switched off again, everybody from elsewhere who has proved nothing yet goes; whoever has a seat stays until the line ends, and the box says so.
  The program asks no router to open a port.
- **One address, never all.** The port is open at one address of this computer: the one of the card that leads out of the network, or another one that the person chooses in the room. Never at `0.0.0.0`, never for IPv6, never at an address that everybody on the internet reaches by itself.
  Every ten seconds the program looks whether the computer still has that address. It goes back to the one the person wants as soon as that is there again, and by itself only to another address of the same network; the room says that it has changed, and whoever has a seat joins there with a new code.
  Into any other network (a virtual machine, a company) only CHANGE leads. Until then the room says that nobody can join. An address at which the port cannot be opened yet is tried at each look. CHANGE opens the new port first and closes the old one after it, so a failure changes nothing.
- **Who is called:** an address at home at once, any other one only after a question, each time, because whoever listens there sees the caller's address on the internet.
- **Without a window nothing of this opens:** `--host`, `--join` and `--network` stay on 127.0.0.1, and a headless program without them has no way to other computers at all. The line itself has a limit that holds for listening and for calling (`LineLibrary::limit`): this computer in every program without a window,
  and nothing at all in a test program, unless a variable says that it runs on a server (`tests/net/stay_here.cpp`). Only the program itself hands out the way to NETWORK (`NetStart::offer_network`). So no test on somebody's computer can bring up a window of the firewall.
- **What others see** stands in the room before anybody can join: the address, names, races, settings. Nothing about the computer goes out ([`network-messages.md`](network-messages.md) section 4).
- **Nobody can work out the luck of the game** (#2595). The state of the random numbers is one number of 32 bits, as in the original. Measured: 32 answers of one bit each (which of two wordings a counter-offer has) lead to exactly one state, in 20 s on one core; the seed of a galaxy was found in the same time from the map alone.
  So every draw of the set-up has a number of its own from the operating system (`sim::DrawSource`, `app/src/new_game_draws.*`), and the running game gets a new state from there after every order of a guest that drew, and at the start and the end of each turn (`app/src/net_luck.*`). The recording keeps each as a change and plays as before. Rules and chances stay the same.
  Hotseat, a game alone, Classic and a campaign keep their one seed and stream, draw for draw. A turn out of a save goes on with the state it was started with. `--seed` counts in a network game only without a window.
- **Nobody can talk without end:** one seat may say 8 MiB at once and 256 KiB in a second after that, over all its lines (`NetHost::may_say`); in a turn an honest program says at most twice 2 MiB. Beyond it the line ends and the seat stays.
- **Every message is checked as today,** and the new ones (room, choice of a race) get the same: a largest size, checked numbers, a place in the random tests.
- **Limits:** for lines without a proof and for wrong codes as in [`network-library.md`](network-library.md) section 4; as many seats as the game has people; sizes and requests as today; times as in section 2.
- **The library is the one of S189, and no other.** It starts with the first use of NETWORK, not with the program.
- **Tests** listen on 127.0.0.1. The few that use an address of the network, and the game between several computers (`tests/net/two_computers.py`: each end in a network of its own, joined by virtual cables, with other homes, a bad line and a change of address), run on GitHub's machines only.
- Before players get it: a check by somebody who has not built it.

## 6. The pieces

Each was one hand-in, joined before the next began. Until piece 6 the entry NETWORK showed the notice that it is no part of the version yet; macOS still shows it, because it has no line.

| # | Piece | Afterwards | Tests |
|---|---|---|---|
| 1, built | **The deciding computer at every moment:** lines looked after while the turn's thread works, questions put instead of waited for, one time for each person, "turn" by itself, windows that only tell; the guest's side of it | whatever carries the lines later, a long turn throws nobody out and nobody can hold up the others. Useful alone: it closes the open points of steps 2 and 3 | one program, a clock of its own: a turn of 60 s with two guests; a question answered, late, never, over a cut; a bombing, the council, windows that only tell; the same bytes as the hotseat game; a save while the turn waits for a guest, also as a file with real windows; the memory checks. **Not tried:** the other kinds of question one by one through the turn's screen (their form is tested in steps 2 and 3). The tool that looks for races between threads ran over the network tests with pieces 2 and 3 (#2489): none found |
| 2, built | **The network game in the running program:** the main loop, whose map opens when, the turn that begins by itself, the start options, two programs on one computer over the line of the library (#2482) | two real programs play a whole game | two whole programs with their screens in one test, a bad line between them, the same bytes as at one computer; then two `--headless` programs; other addresses refused |
| 3, built | **The guest's program:** console, windows of the questions, no connection, coming back | a guest can play everything in it | each window once from an English to a German program; the pictures of a guest against those of the same person at one computer; numbers that do not fit. **Not tried:** the pictures, and through two whole programs every window but those of a battle and the talk before it (#2493) |
| 4, built | **The room, for a game that exists** (started or loaded): seats with a place for their codes, gone, play for them, close, and why somebody was sent away, with both versions (`NetHost::refused()`); seats in the save, secrets beside the settings | the person at the deciding computer has everything in hand | each state and button; crash and load; keyboard light, larger letters, 21:9; Classic unchanged |
| 5, built | **The page to join, reasons, own race** in the room (#2877) | complete but for the home network | each reason; two who want the same banner or race; what a guest chooses is checked like a new game's |
| 6, built | **The home network** (#2595): the library of step 4 behind `Connector`, a code for each seat that proves both ends, limits by address, the hint | people play in the home network | loss and delay of the library; wrong codes; two real programs with a code between them (the right one, a wrong one, the end after too many tries); addresses from outside; a check by somebody else |

Piece 6 needs the library in the game (S189); 1 to 5 do not wait for it. Help, website and the notes for players come with 6, because nobody can use it before.
