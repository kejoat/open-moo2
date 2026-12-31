# Network play: what our turn needs now, the steps, the first playable one (issue #23)

Status 2026-12-28: **a plan; steps 0 (#1460), 1 (#1567, [`player-copy.md`](player-copy.md)), 2 (#1722, [`one-door.md`](one-door.md)) and 3 (#1971, [`network-messages.md`](network-messages.md)) are built, which need no network.** What is decided stands in [`network-play.md`](network-play.md) (S16, S46 to S48, S50 to S53, S66, S96 to S98) and is not
repeated or changed here. This page fills the gap between those decisions and the first line of code. Everything not marked "decided" is a proposal until the owner has said yes.
It was made on 2026-12-24 by reading the code (commit 70d4a337b); rows 1, 2, 3 and 9 of section 2 were checked again on 2026-12-27. Remake only: Classic keeps the notice it shows today.

In short:

- **A network game is a hotseat game whose chairs stand at other computers.** The host runs the hotseat of today; the others get a copy of the game in which everything they may not know is blank, and
  send orders in the text form that exists.
- Because one computer decides (S46), two computers never have to calculate the same turn. But ten places made the result depend on personal settings, on the player's data or on who presses TURN last. Those that
  disturbed recordings and hotseat are repaired (rows 1 to 3 of section 2).
- **The first playable step:** two people play a whole game over a direct connection, one after the other, battles calculated by the computer.
- The largest single piece is the player's copy, the second largest the battle screen. Both are tested without people, the first one even without data of the game.

## 1. What our code can carry today

| Decided | There today | Missing |
|---|---|---|
| **S46** one computer decides, the others send orders | every order goes through one function, `issue_command` (`app/src/app.cpp`), checked by the rules, all or nothing; text form both ways (`sim/src/commands.cpp`); the turn is one function on one game (`end_turn`, `app.cpp`); several humans take part in it (`app/src/hotseat.cpp`) | a way to send; a game for the guest: the screens read the **whole** game, `session.save` stands at hundreds of places in `app/src` |
| S46 "receive what they may see" | the map is made through a view of one empire (`sim/player_view.hpp`); a test says that another human's orders do not change it (`tests/save/seats_test.cpp`, "a human's map shows nothing ...") | the other views (`save/*.hpp`, `to_..._view`) take the whole game and leave out what they do not show |
| **S47** turns at different times and live | hotseat: any order of the humans, a mark for who is done, a save at any moment, his windows wait for each | more than one human at work at once: the game has **one** current player, and the owner marks of the stars are those of whoever sits there (`sim/src/turn.cpp`, `take_seat`) |
| **S48** short codes, the project's server passes data on | nothing | all of it (steps 4 and 10) |
| **S50** battles live, with or without a time limit, or all calculated; save and leave | calculated: the rule "Tactical Combat off" exists and works with several humans. Saving: the turn is written down as answers and moves and played again (`app/turn_record.hpp`, section `TURN`, [`battle-save.md`](battle-save.md)). AUTO for each side, also switched off again | a limit of time; the battle screen steps the battle itself (`app/src/turn_run.cpp`), so a second computer cannot watch it yet |
| **S51** same version, rules, mods | the list both programs compare (#1971, `app/game_list.hpp`); loading a save compares its rules as well (#936, [`remake-save.md`](remake-save.md) "Other rules") | the campaign of a guest (step 13) |
| **S52** one interface each for finding and connecting | both, in the module `net` (#1971, `net/connection.hpp`) | something behind them (steps 4 and 10) |
| **S53** encrypted, hint about addresses | nothing | comes with the library (section 9), which leaves one gap: who is at the other end |
| **S66** GameNetworkingSockets | our pinned package list offers 1.6.1 | trial with a security check and a report to the owner before it is added |
| **S16** the project's server | the program runs without a window (`--headless`) | a server that **calculates** needs the player's data, see 2 (rows 5 and 6): a turn does not run without them |

Built and usable as it is: byte differences of two games (`replay_patch`, `apply_replay_patch`, `app/replay_record.hpp`), the check number of a game (`replay_digest`), the check of all links in a strange save
(`save/src/links.cpp`), the sorting of all orders into "can be taken back" and "cannot" (`app/src/undo.cpp`; a new kind of order does not compile without it), bounds checks in every table
(`sim/record_table.hpp`).

## 2. What two computers could calculate differently

Looked for: order of maps and sets, floating point, threads, time, language, settings, versions of the data, the shortened list of orders. **Not a problem:** no unordered container in the rules; the only floating point
number is a square root that is corrected to the exact whole number (`sim/src/ai_data.cpp`); every `std::sort` in the rules sorts keys that occur once or
cannot be told apart; nobody else touches the game while the turn's own thread runs.

What is left. "Now" = before the first public version, because recordings, hotseat and saves meet it too.

| # | Place | What differs | Who notices today | Proposal | When |
|---|---|---|---|---|---|
| 1 | `Events::pick_star_owned`, `Ai::sync_design`, `with_ship_design`, `set_up_economy`, `BattleSearch::run` | **who ended the turn last, or was asked for a target last** | nobody in a new game of the Remake | **done:** each empire designs by its own technologies (`fix.design.own_prices`, #938), a refit is valued with its owner's (`fix.design.refit_value`, #999), the attacker stands on the left and a changed treaty is told to all (`TurnState::people_equal`, #938, #598), events at a star do not ask whose map it is (`fix.turn.order_of_people`, #1460) | done |
| 2 | `collect_turn_reports` | the personal setting "news of events" | nobody in the Remake | **done:** always drawn, only shown or not (#939) | done |
| 3 | `app/moved_settings.hpp`, `sim/src/tactical_setup.cpp` | personal settings that count in battles: ship initiative, missile warning, fast animations | whoever leaves out the repairs of the last column | **done:** initiative is a rule of each game (`opt.combat.ship_initiative`, #940); missile warning and speed do not count with `fix.combat.screen_independent_rules` (#940, #744), which has to be on in every network game, as `fix.combat.explosion_draws` | done |
| 4 | `app/src/turn_reports.cpp` | **the date of the computer**: on 1 April one message more, in the local time zone | a turn at midnight | the computer that decides asks once, the others get the message | with step 2 |
| 5 | `app/src/game_inputs.cpp` (`fill_effect_pictures`, `fill_nebulae`) | sizes of the explosion pictures and the cells of the nebulae come from the player's **data files** and count in battles and travel | another edition or changed files | **done:** a number over exactly these values is in the list that is compared (`counted_data_number`, #1971); the host's count | done |
| 6 | `app/src/game_inputs.cpp` | **words of the data** are written into the game: names of ships, monsters, designs, titles of leaders. A check number over a whole game differs by language | recordings refuse data of another language (`app/src/replay_player.cpp`) | names are left out of every check number, as the battle's does (`app/src/turn_run.cpp`); a mixed game shows such names in the host's language, with the right letters (#2149) | step 1 |
| 7 | `sim/src/turn_windows.cpp`, `sim/commands.hpp` | **how many wordings** a message has in the player's data is part of the order "read", and that many are drawn from | another edition or language draws otherwise | allowed as it is while one computer decides; a guest's number is never used, the host takes its own | done |
| 8 | `app/src/app.cpp` (`invader_prices`, `council_winner`) | two values live only in the program's memory, unless `fix.invaders.tables_in_save` is on | a game that is loaded goes on differently from one that is not | **done:** that fix is on in every network game; the second value never outlives its turn: an accepted election ends the game at the end of the same turn (#2766) | done |
| 9 | `app::take_seat` | **sitting down is no order**, but changes marks. The news draw no luck of the game any more (`fix.turn.order_of_people`). **Left: orders that draw** (talks, a technology out of a scrapped ship, a message read) take from one common luck, so what they bring depends on which of two people gives such an order first. **Also left:** when all people lose their last colony in the same turn, the score page and the line in the hall of fame belong to whoever ended the turn last (`council.cpp`, `end_check`; the original does the same) | nobody, one computer | right for one computer that decides: who comes first at the host is first. Luck of his own for each person would need a new value in the save; not before step 6 | with step 6, if at all |
| 10 | `save/src/remake_save.cpp` (#670) | **the list of orders loses its oldest lines** in a very long game | whoever believes it is whole (task 700) | the network never uses it as the truth: the game itself is sent, orders carry numbers of their own | known |

Two more, seen on the way: an audience asks "what would you say" without the game's bug fixes (in `app.cpp`), while the order counts with them. No difference in what the player sees was found; in
a network game the host answers both, with one set of rules. And the kind of game "network" of the original (2) **must not be used**: with it the turn fights no battles at all
(`sim/src/battles.cpp`), refuses every talk of two humans (`sim/src/commands_diplomacy.cpp`) and clears marks (`sim/src/movement.cpp`). Our network game is kind 1, several at one computer.

### What gives the game away

The host must never send these, and today's screens read them:

| What | Where it is read | Instead |
|---|---|---|
| **the state of the random numbers.** Whoever has it once knows every later roll of the game | the game itself (header, `rng_seed`); `sim/commands.hpp`; `app/src/turn_windows.cpp`; `save/src/races_screen.cpp`; `sim/colony_attack.hpp`; `app/src/settings_effects.cpp` | a number for show, made from the date and the empire (#1567; one made from the state, also by SHA-256, gives the state away, because all of its 32 bits can be tried): the screens only pick words and places with it. One exception: the film of a ground battle fights the battle again from its number (`colony_attack.hpp`), so there the host has to send who hits whom |
| **the seed of the galaxy** (header, 4 bytes at 264). With it a guest makes the same galaxy at home and sees every planet | saves | blank |
| the sentence of a refused order: it names values, for example how much an empire dislikes the player (`sim/src/commands_diplomacy.cpp`) | log, notices | only the code of the refusal is sent |
| rests in unused records (`save/links.hpp`) | nobody | only records the player may know are copied, the rest is zero |

## 3. How it works

**The player's copy** (built, `save::copy_for`, [`player-copy.md`](player-copy.md)): a game of the same form, filled from a list of what this empire may know; everything else is blank. The list has every byte of
every record with who may know it and why (`save/src/player_copy_rules.hpp`); a byte without a rule does not compile. All screens stay as they are, because they still read a game. Scripts of mods need the same copy (S17).

**One door.** `issue_command`, taking a seat, ending the turn, taking back, the windows after the turn and the questions of a turn go through one interface with two forms: *here* (what happens today) and *far* (send, wait for the answer).
The two forms differ in one file, not in the more than 40 places that give orders.

**The turn's questions.** The turn already stops in the middle and waits for an answer (`app/src/turn_run.cpp`). For a guest the question goes out as numbers with a fresh copy of the game at that moment, his program shows the window, two numbers
come back. No answer in time = the answer "nothing" that exists (`kNoBattleAnswer`).

**Orders.** First every order is sent and answered at once. When all play at the same time (step 6) the orders are split by the rule of taking back: what can be taken back (building, moving, taxes, research) needs nothing hidden and draws nothing, so the
guest's program carries it out on his copy and sends it along; what cannot (talks, founding, reading a report, a leader's offer) is sent with everything before it and waits for the host. So taking back works, a slow line is not felt,
and later a turn can be played without a connection.

**What stays with the guest:** his notes, his log, his view of the map, his settings, his language. What his program orders by itself at the start of a turn (ships that explore, waiting build items) are his orders like all others.

**Messages** (built, [`network-messages.md`](network-messages.md)): a short list, each with a largest size; numbers and the text form of orders, never names of files. The copy goes as what has changed since the last one.

Measured before for recordings ([`replay.md`](replay.md)): a whole game of 143 stars has 222 KB, the difference of a turn 1.4 KB on average. So a slow line is enough.

**Every wait has an end:** an order gets an answer within 10 seconds or the guest's program says "no connection" and asks again with the same number (the host carries a number out once); a question ends with "nothing"; a turn ends by the time the group has set, if it has set one (S97).

## 4. The list that is compared (S51)

Built (#1971, [`network-messages.md`](network-messages.md) section 5): one list for each player, one function that compares two of them and says in words what differs. The same function for mods and campaigns ([campaign plan](campaign-next.md) 6.6, mods plan section 9, step 11).

| Entry | Differs: |
|---|---|
| version **and build** (short number of the commit) | refused, both named |
| base rules, `rules_hash`, options; with mods the changed numbers from the host | the host's count and are shown; a program that cannot apply them is refused |
| every switched-on mod and the campaign: id, version, check number of the file | refused, "... has 1.1.0, needed is 1.2.0"; no file is sent |
| number of the data that count in the rules (row 5) | allowed; one line says that the turns shown for a journey may be one off, the host's count |
| language, screen, comforts, look | never compared |

## 5. What went wrong in the original, and why it cannot happen here

Report numbers of #655 (lines 79 to 95 of its result).

| Report | There | Here |
|---|---|---|
| 79, 80 battle after a new technology, after a late change of the race | both computers calculate; not everything is sent | one calculates; a guest calculates nothing that counts |
| 81 two battles against the same monsters | one entry for each kind of monster | battles of a turn run one after the other; when two run at once later, each has a number of its own |
| 82, 83 shuttles, mine field | two computers roll or step differently | only the host rolls; a guest gets what happened |
| 84 dismissed leader comes back weaker | the message forgot his level | orders are sent, never records; the host does what it does for itself |
| 85 very large fleets | one message larger than its room | every message has a largest size, larger ones are cut in pieces and put together with a check; test with 2000 ships and the largest galaxy |
| **86, 91 boarding where nobody arrives: both wait for ever** | the order was not sent because it did nothing, but its answer was waited for | **every order gets an answer, also one that does nothing or is refused; every wait has an end.** Test: each kind of order once without effect |
| 87 shuttles capture the last ship | both must notice the end at the same point | the host says "over", as an answer like any other |
| **88 the bonus of a found system is lost** | a mark on the guest's computer never reached the host | "read" is an order (`ReadReport`, arrival) and clears the mark at the host; besides `fix.specials.claimed_system_keeps_planets` is on by default in the Remake. Test: a find by a guest, the next turn, the bonus is there |
| 89 computer players fight during a human battle | the host answers nobody while it calculates | the turn runs in a thread of its own already, but the window waits for it (`app/src/turn_run.cpp`); with step 2 it looks again and again instead, and serves the connection meanwhile. Test: a turn that takes 60 seconds, nobody is thrown out |
| 90 right button after loading | state of a menu | is no part of a network message |
| 92, 93 goodbye, surrender | whether a message comes was not certain | every scene ends with an answer or by time |
| 94, 95 list of an exchange, page of a list | one list, one page for all | the list is made for each by the host; pages stay with the guest |

## 6. The steps

S = up to a day, M = a few days, L = a week or more of agent work. Each one is one hand-in with a check in the running program.

| # | Step | Afterwards | Size | Needs |
|---|---|---|---|---|
| 0 | **The turn knows no chair:** rows 1, 2 and 3 of section 2; a build number beside the version. **Done** (#938, #939, #940, #943, #999, #1460) | hotseat is fair, recordings and saves are ready; useful without any network | M | nothing |
| 1 | **The player's copy** with its list of fields and its tests | proof that nobody sees more than he may; hotseat and scripts can use it. **Done** (#1567) | M | 0 |
| 2 | **One door**, two programs' worth of session inside one program, no network | a hotseat game played through copies and messages ends in the same bytes. **Done** (#1722) | M to L | 1 |
| 3 | **Messages:** sizes, numbers, the compared list, reader tested with random data; module `net` with the two interfaces of S52. **Done** (#1971) | everything that can be tested without a line is tested | M | 2 |
| 4 | **Trial of the library** (S66): fixed version, security check, report to the owner; two programs on one computer, with artificial loss and delay | the owner says yes or no; no line of the game depends on it yet. **Tried out** (#2457), the answer is yes, with libsodium (S189) | M | nothing, beside 0 to 3 |
| 5 | **First playable:** host and join by address and code word, one after the other, battles calculated, coming back | two people play a whole game | M | 3, 4 |
| 6 | **All at the same time**, up to 8 people; orders on the own copy; taking back; two want the same | the game does not feel slow any more; the group chooses this or one after the other (S98) | M to L | 5 |
| 7 | **Slow or gone** (S97): time for a turn or none, the computer plays for him, he comes back; the host leaves | nobody is stuck | M | 5 |
| 8 | **Letters between two people** (S96) | peace, trade, exchange between people | M | 5 |
| 9 | **Battles on the battle screen** (S50): each at his computer, others may watch, time limit, save and leave | live battles | L | 6, 7 |
| 10 | **Codes and passing on** (S48): the project's server swaps the addresses, tries the direct way, else passes the data on | playing from home without touching the router | M, and the server in its own repository (S16) | 5 |
| 11 | **Different times:** the host need not be open all the time; "it is your turn" at the next start; a turn as a file | a long game with one turn a day | M | 6, 8 |
| 12 | **The project's server:** list of open games, then games it calculates itself | strangers find each other; no player has to stay online | L | 10, 11 |
| 13 | Campaigns in the compared list (mods are compared already) | S51 is whole | S | 3, the common file of the sister plans |

**Order:** 0 to 3 are done, 4 is tried out and decided (S189), its library is in the build (#2483), and 5 is begun. After 5 two agents can work at once: 6 and 9 (live), 8, 10 and 11 (different times), so that neither kind waits for the other (S47). 7 before anything goes to players.
All of it belongs to version 1.0, which waits for every step: home network, internet, all at the same time, live battles, one turn a day, and the server that calculates (S194).

**Step 4** has a `net::Connector` over the library (`net/library_line.hpp`, #2483), which works inside one computer only until the home network opens. **Step 5** has a plan of its own, [`network-step-5.md`](network-step-5.md): `NetHost` and `NetGuest` (`app/net_play.hpp`) play a whole game over any line that gives packets,
and the running program can hold such a game (`app/net_game.hpp`).

## 7. The first playable step (5)

**What two people can do with it.** Anna starts a new game for two people (or loads a hotseat game), chooses "the second one plays at another computer" and reads out her address and a code word. Ben types both. A short hint says that each sees the
other's internet address (S53). The programs compare their lists. Then they play **a whole game against each other and against computer players, one after the other**, each at his own computer, in his own language, with all
screens, all windows after a turn and all questions of a battle. The computer calculates Ben's battles even if Anna loaded a game with Tactical Combat on. Anna's program saves. When the line breaks or Ben's computer sleeps, Anna sees it, can wait, save and stop, or go on with Ben at her own
computer, because it is a hotseat game. Ben comes back with one click to the same place.

Ben gets his battle report once in his own language when the line comes back. If Anna saves and reloads before then, Ben's log has the result in Anna's language. The [order of the messages](network-step-5.md) explains when each program writes the line.

**Not in it:** both at once (6), a time limit (7), talks between the two (8; the entry is dark and says so), battles by hand (9), codes instead of an address (10; at home the router has to let the game through, or both are in one network), more than two people.

**What is new to see:** a page to host, a page to join, the empty console with "Ben is playing, turn 34" and three buttons (save, wait, go on here). All in the look of the hotseat console.

**What can go wrong:** the address is wrong or the router blocks (a sentence for each, after 15 seconds); different builds (both named); Ben closes the window in the middle of a question (it waits for him, the turn goes on where it was); the host crashes (the
automatic save, Ben's program says "the game went back to turn 33"); Windows asks whether the program may use the network (the page says so before).

**How it is tested without people and without a second computer:**

1. In the test program, no data: host and guest as two sessions in one process; `give_orders` of `seats_test.cpp` plays both, 40 and 200 turns. **The game must equal the same game in hotseat byte for byte** after every turn. (Sitting down is done in the same order.)
2. The line is cut after message 1, 2, 3 ... of ten turns, each time the guest comes back: the same bytes at the end.
3. Two real programs on one computer, `--headless`, address 127.0.0.1 only (so that no window of the firewall opens; to be checked in step 4), each with its own `--save-dir` and `--settings`, driven by input scripts, with the player's data on the owner's PC. The host's save is
   compared with that of the same script in hotseat, the guest's pictures with those of the same human in hotseat (but for the wording of messages, which a guest picks with a number for show). New start options `--host PORT` and `--join ADDRESS`, for tests also useful by hand.
4. The same with 100 to 2000 ms delay and 1 to 20 % loss, which the library can simulate.
5. English host and German guest: every window once, no English sentence on the German side but names of ships.
6. A program that sends nonsense, 24 hours of random data in the reader, orders in the wrong place: the host's game stays as it was.
7. Classic: the menu entry shows today's notice, the start options are refused.

## 8. The other steps

**0. The turn knows no chair.** Done. `tests/app/same_game_test.cpp` plays 50 turns with three people, each giving his orders right after sitting down, in all six orders, in another order every turn and with other personal settings for each:
the same bytes, with random events, news and invaders on the way. Classic and games begun before keep the original's way, because every repair is a switch of the game. For later: these switches have to be on in every network game (rows 1 and 3), and
row 9 names what still depends on who is first.

**1. The player's copy.** Done: [`player-copy.md`](player-copy.md) has the rules, what still can be read from a copy, what a copy cannot do, and the tests.

**2. One door.** Done: [`one-door.md`](one-door.md) has the messages, the numbers of his own for each person, what is checked, what is not there yet, and the tests. Corrected on the way:
- "A number is never used again for another one" does not work: the tables have a fixed number of places, and in a long game one sees more ships than that. A number is given out again, but not in the same turn.
- Not every order can be tried on the copy first. Demands, gifts, exchanges and the answer to a request depend on what the other side thinks; there he gets only the code of a refusal.
- The free places for new ships that the turn keeps for him tell about how many ships there are in all. The copy has only as many as one order needs.
- What step 5 has to do besides: the ground battle's film, the windows of a turn's questions at the guest, the numbers of the news in the save, `fix.economy.job_memory` on in every network game. Step 6 must raise the number of free places in the copy, because a guest then gives many orders before a new copy comes.

**3. Messages.** Done: [`network-messages.md`](network-messages.md) has the form, the limits, the compared list, both ends and the tests. Corrected on the way:
- The list may have 64 KiB, not 16: the names of all switches of a game alone need 8. An order may have 17 KiB, because a move of 2000 ships has up to 10,000 characters ([`commands.md`](commands.md)).
- The copy needs no check number without names: it goes from one computer to one other, and both calculate the number over the bytes that were sent.
- The code word is proved under the hello, by a layer of its own ([`network-library.md`](network-library.md) section 4). The first message of both sides keeps its beginning for ever, so programs of all versions can name each other.
- A lost packet is asked for again by our own code, because the interface promises nothing about its line. With a library that repeats by itself it costs one small packet for each message.

*What step 4 has:* one class to write, a `net::Connector` whose connections give packets of 512 bytes to 512 KiB. The tests of `tests/app/net_game_test.cpp` run over it when it takes the place of the bad line. The library cuts its own packets, so `largest_packet()` may be its largest message.
*What step 5 has to do:* section 7 of the page. The largest point: the host must look after the lines while a turn is calculated.

**6. At the same time.** Decided (S98): before the game the group chooses between all at once, which is preset, and one after the other. The owner marks and the current player are no longer in the common game while people play, only in each copy. Two want the same (a leader, a free planet): who comes first at the host gets it, the other one is told in his next answer. Orders of one player change the others' copies only at the
turn's end, except what they would see at once in hotseat today; so nobody gains by waiting. The host compares the guest's check number at every TURN: a difference is logged, the host's copy counts, and in tests it is a
failure. *Tests:* every order of long games on the copy and on the game gives the same copy; 2 to 8 guests with random timing, the game is sound and nobody's order is lost.

**7. Slow or gone.** Decided (S97): before the game the group sets a time for each turn, or none. When it is over, the turn runs with the orders given so far. After three such turns in a row the computer plays for that person until he is back; the host gives more time with one click. What exists: a human is one byte in his record (0x28 = 100); a computer player has its aims there. *To find out in the step:* what else a computer player needs that a human's record lacks. While the computer plays for somebody it does nothing that cannot be undone: no war, no treaty, no surrender. When the host
leaves for good, the whole game goes to another player's computer only if all agree, because it holds everybody's secrets. *Tests:* each human replaced for 30 turns and back; the computer players of an ordinary game stay byte for byte equal.

**8. Letters.** Decided (S96): two people talk about peace, trade and exchange with a letter, and the other one answers it when he has time. (Proposal: until then it waits in the game, also over a save.) Every order that needs the other human carries his answer today (`Command::consent`). Over the network this word may only come from **his** connection; the proposer's program can never set it. *Tests:* all cases of `human_talk.cpp`, answer late, answer twice, no answer, one leaves.

**9. Battles.** The battle runs at the host; the guest's screen gets the state and what happened (the events for the animations exist, `sim/tactical_events.hpp`) and sends orders. The random numbers of a battle never leave the host, so a guest cannot replay the moves at home; that is why the
screen has to be parted from the engine, the largest change of all steps. Time over: AUTO plays his ships until he is back, then he can switch it off (both exist). Different speeds of animation: nobody waits for pictures of the other.
*Tests:* 60 random battles of `battle_save_test.cpp` with one side far away, the same bytes; every order without effect; the line cut at every order.

**10. Codes.** A code is eight letters without similar ones, valid once and for ten minutes, and leads at the server to nothing but the two addresses. The data that the server passes on is encrypted between the players; the server cannot read it. *Tests:* a small server of our own in the test; wrong, old, used codes;
no direct way.

**11. Different times.** Works from the same parts: the guest's program plays on its copy, orders that need the host wait with a mark, the host gives the turn to all when everybody is done. *Limit to be told plainly:* a talk with a computer player needs the host, so it is answered when both programs are open; with the project's server always.

**12. The project's server that calculates** needs a copy of the original's data files of its own (rows 5 and 6 of section 2). They stay on it and are never given to a player. Until then a player's computer calculates and the server only finds and passes on.

## 9. The library, looked up on 2026-12-24

[GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets), BSD-3-Clause. Newest version **1.6.1 of 2026-10-03** ([releases](https://api.github.com/repos/ValveSoftware/GameNetworkingSockets/releases)); four versions in 2026 after a pause since 2022.

- **Changed since the decision:** its own way through routers is out of trial since 1.6.0 (2026-06-03), is on by default and can now also use a passing server (TURN) and IPv6. Our pinned package list has 1.6.1 with it switched on
  ([port](https://raw.githubusercontent.com/microsoft/vcpkg/bfef7b7805d1437faf4c3acca14a4f096d573f67/ports/gamenetworkingsockets/vcpkg.json)). It brings OpenSSL and protobuf.
- **Swapping the addresses is ours** ([P2P page](https://github.com/ValveSoftware/GameNetworkingSockets/blob/master/README_P2P.md)): the library wants a small service that hands over a few short messages, slow and lossy is enough. That is the
  code server of step 10. Finding games in the home network is not in it.
- **Tried out in step 4** (#2457, 2026-12-29): the check, the trial with two programs, the sizes and the choice of the encryption library stand in [`network-library.md`](network-library.md). The gap it found: the open version of the library
  cannot prove **who** is at the other end. A layer of ours under the messages does it with the code word.
- **Known holes:** four of 2020, rated up to 9.8, all closed in 1.2.0 ([example](https://nvd.nist.gov/vuln/detail/CVE-2020-6018)); 1.5.0 names "security fixes" without details. A short search found nothing newer.
- **Limits:** one message at most 512 KiB, so we cut larger ones. For tests it has a pair of ends inside one program and can add loss and delay
  ([settings](https://github.com/ValveSoftware/GameNetworkingSockets/blob/master/include/steam/steamnetworkingtypes.h)).

## 10. Three kinds of people

**The friend whose computer sleeps in the middle of a battle.** The host notices after 15 seconds without a sign of life. The turn stands where it stands (as in a save made in a battle). The others see "waiting for Ben, 3 minutes left" or what the group has chosen. His program wakes, comes back with its secret, gets a fresh copy and the open question.
If his time was over, AUTO or "nothing" has answered, and his log says so. Nobody has to start anything anew.

**The one who cheats.**

| Tries | Gets |
|---|---|
| reads the memory of his program | only his copy |
| foretells rolls, makes the galaxy at home | no state, no seed |
| gives orders for another empire | the host writes the number of the empire itself, from the connection |
| says "the other one agreed" | refused, that word is not taken from him |
| impossible orders | refused by the same check as every order |
| pulls the plug before a lost battle | the battle goes on without him |
| asks a computer player a thousand times | every question about a treaty has to be answered with yes or no, and costs what it costs at one computer |
| sends the same order twice | carried out once |
| **is the host** | sees everything and can change the game. That is the price of S46, said in one line on the page to join. An older save loaded by the host is told to all, with the number of the turn |

**The stranger with broken packets.** Before the code word is right (steps 4 and 5) nothing larger than 1 KiB is read and no game is touched, and five wrong tries from one address end it for ten minutes. Until then nothing above 64 KiB is read before somebody has a seat ([`network-messages.md`](network-messages.md)). Sizes are checked before memory is taken. After an unreadable message the connection ends, the game does not. At most
50 orders in a second, 2000 in a turn, for each player. Texts (names of stars, ships, rulers) go through the checks of the orders and are never used as a format or a file name. The reader of orders
and recordings has fixed limits (#942). The program never opens a port by itself, only while somebody hosts. Before players get it: a security check by an agent that has not built it.

## 11. Risks, the largest first

1. **The player's copy.** Hundreds of places read a whole game; a field that is missing in the list makes a screen wrong, one too many gives a secret away. Answer: the list is short of everything at first, and the tests of step 1 compare all views, not some.
2. **The battle screen is the engine** (step 9). It can become larger than all steps before it. That is why battles are calculated first.
3. **Foreign code that strangers can reach** from the internet: the library with libsodium and protobuf. Each hole there means a release of ours. It stands behind an interface; the reader of our own messages is small and tested with random data.
4. **Who is at the other end** (section 9). If the library offers no clean way, step 5 stays in the home network until there is one.
5. **Waiting is dull.** The first playable step proves the machine, it is not yet fun with slow players; 6 must follow soon.
6. **Two kinds of games, one code** (S47). Each step from 6 on is tried in both.

## 12. What the sister plans give and get

| Plan | Gives | Gets |
|---|---|---|
| Campaign (#287) | the common file, its check number, the function that compares (6.0, 6.2, 6.6) | exactly one human for each map stays as it is; answers in a story are orders, so nothing has to change for several people later |
| Mods (#158) | number of the changed rules, lines of the changed numbers for all at the start | the player's copy, which its scripts need as well (S17) |
| Battle save (#439), hotseat (#291) | the turn as answers and moves; chairs, windows, console | rows 1 to 3 of section 2 repaired |

## 13. Decided by the owner on 2026-12-24

All three questions of this plan are answered; none is open.

1. **A live game** (S98): the group chooses before the game, all at once is preset. The first playable version has one after the other.
2. **Somebody is slow or gone** (S97): the group sets a time or none; after three missed turns in a row the computer plays until the person is back; the host can give more time.
3. **A talk between two people** (S96): a letter that the other one answers when he has time.

The steps, their order and their sizes were proposed here; steps 0 to 3 are built (section 7).

Not looked at: how the original behaves in a running network game (no two linked instances were run; what is said about it comes from #655), whether the build machines allow connections inside one computer, macOS.
