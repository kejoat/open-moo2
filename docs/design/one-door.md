# One door: every change of a game goes through one place (issue #1722, network play step 2)

Status 2026-12-27: **built and tested inside one program; no player meets it yet, and there is no network in it.** It is step 2 of [`network-steps.md`](network-steps.md). The game at one computer is as it was: `Session::door` is empty there, and nothing below runs.
Remake only.

In short:

- A person at another computer has an ordinary session that holds only **his copy** ([`player-copy.md`](player-copy.md)). What he orders goes as a message to the computer that decides; the answer brings his new copy.
- The screens do not know it. They call `issue_command` and the other functions they always called; these ask `Session::door`.
- Every record in his copy has **a number of his own**, so gaps in the numbers tell nothing any more.
- Test: people at other computers play the same game as at one computer, byte for byte.

## The two sides

| Part | File |
|---|---|
| the messages, `Door` (the person's side), `HostTable` (the side that decides) | `app/door.hpp` |
| the person's side: ask, take the new copy, sit down | `app/src/door_far.cpp` |
| the side that decides: check, try on the copy, translate, carry out, ask in a turn | `app/src/door_host.cpp` |
| numbers of his own | `save/person_numbers.hpp` |
| orders with other numbers | `sim/order_numbers.hpp` |

A `Line` is a function: one request there, its answer back, or nothing when the line broke. The messages as bytes, and a `Line` that sends them: [`network-messages.md`](network-messages.md) (#1971). Step 5 puts a network behind it.

| Request | What it does | The answer has |
|---|---|---|
| sit | he sits down for this turn, or comes back to it | his copy, his log and notes, the news as numbers |
| order | the text form of an order, with his numbers | the result, whether luck was drawn, his new copy |
| preview | the counter-offer to a treaty he would propose | the counter-offer, or nothing |
| talk | what a talk with an empire offers: menu, technologies, systems, exchanges; also what he may choose when the empire itself has asked for an exchange (#2292) | the lists |
| mark | what a screen notes without an order: a colony was opened, a notice read, a page of the information screen, the home star's name | his new copy |
| back | the game as after request number n: he takes orders back | his new copy |
| keep | his log, notes, waiting items and exploring ships, for the save of the game; an order taken back later keeps them (#2376) | |
| done | his turn is over; the same lines | whether he was the last one |

A turn with windows does this through `TurnGuests` (`Session::guests`, #2455, [`network-messages.md`](network-messages.md) section 6), a turn without them through `HostTable::hooks`; both put a question and take its answer with the same functions.

In a turn the side that decides asks: kind and numbers of the question, and what he may know at that moment (`TurnQuestion`). Two numbers come back.

**Requests are counted.** The same number again gets the same answer and changes nothing, so a lost answer is no problem: his program sends the request again, five times. After that nobody knows whether it was carried out, so his program refuses everything until he has sat down again, and then gets the game as it is.

**A number out of the row** gets the answer `out_of_step`: the deciding computer was started anew, or his seat was taken back for a while. His program then counts from 1 again and sits down. The deciding computer tells him that it sees him for the first time (`first_time`); his log, notes, waiting items and
exploring ships then come from its save, because the game may be an older one, in which his numbers mean something else.
The same happens when the deciding computer loads or begins another game in the running program: the `HostTable` notices that the session has forgotten who sits elsewhere, keeps the people and empties their chairs (#2380).

On an ordinary return the guest keeps their log and adds any pending battle lines whose windows never came. After a stand-in the guest takes the host's history but keeps their own wording for reports already opened in this game. The two programs match each occurrence by seat, game and window number. The host keeps a pending line until the guest returns it in their log. After a load only the saved line remains (see [network step 5](network-step-5.md)).

**Whoever comes back in the middle of his turn** does not begin it again: his program orders the waiting items and sends out the exploring ships once a turn (`keep` says that it has done so), and the reports come again only until he has read them all.

## What is checked at the side that decides

- **Who it is** says the connection. The empire inside an order is written over.
- **Each order is tried on his copy first.** What the copy refuses is refused with the copy's answer; "that belongs to somebody else" would tell that there is something. When the copy agrees and the game does not, he gets the code of the refusal without its sentence.
  Not tried on the copy: demands, gifts, exchanges and the answer to an empire's request, because they depend on what the other side thinks. The lists he picks from came from the game. A refusal of these has always the same code, because the kind of it would tell something, too.
- **What an order brings along is compared with what this computer knows, never with itself.** Most orders name things by their number, and the rules look them up. Some carry a value that a screen took from somewhere. One function looks at those, `check_what_came()` in `door_check.cpp`, before anything else sees the order; what this computer has told a person in this turn stands in `ToldHim`. A new order with such a value gets its check there.

  | Value | Compared with |
  |---|---|
  | the design of a ship or a refit whose slot has got another one since | what his six slots have held in this turn; the bytes of the game take its place, so only the letters of the name may differ. When the deciding program was started anew in the middle of his turn, he has to choose that ship again |
  | the clicks of Classic's build screen | nothing: no game of Classic is played over a line, so they are refused |
  | the two technologies of an exchange | the lines the empire has offered him in this turn, until an order brings a new list |
  | the colony shown before, from which the design of a build screen starts its luck | the colonies in his copy; any other number counts like none, because an honest program can still name one that is lost |
  | the number of wordings of a message | replaced by that of this computer's data |
  | money, systems, technologies and empires in treaties, gifts, demands and answers to an empire | the lists the rules make themselves |

- **Whose turn it is** the door asks for itself: while the person at the deciding computer lets another one answer in a talk, it is still the turn of the first.
- **Whoever has heard a counter-offer has to answer it.** With any other request than that very proposal it is a no, as in the scene at one computer, where nobody gets out of the question without one. An answer that is refused is none: the question stays open.
- **The agreement of another person** is never taken from an order. Until letters exist (step 8) such an order is refused.
- **Beforehand** he only hears the counter-offer to a treaty he would propose. Whether a plain proposal would be accepted he hears when he makes it, and what any other order would bring tells the luck.
- **What an empire offers in a talk** he hears only of one he has met.
- **The terms of a waiting message** (a demand, a present) stand in his copy as they will be paid (#2135): settled anew for each copy, because his own orders change what is left. Only the copy is settled, so the game and its recording stay as they are. A message that nothing is left of
  is read by the deciding computer, with the order that the window gives at one computer.
- **An empire that asks for an exchange** has a price in mind, and the list weighs what the others know. Neither is in his copy, so the list comes from here (`techs_to_choose`), and nothing but the list. When no answer comes, the window is not shown and the request waits: with an empty list he could only refuse. TURN then sits him down anew and the windows come again; is it somebody else's turn by now, he gets the console.
- **The answers to questions of a turn:** only a target that is at that star, and no fleet that stands at a colony of its owner there; only a choice the window offers, taken from the function that gives the window its buttons (#2379). Anything else counts as "nothing".
- **The box after a film** (what the guardian left behind) opens only where the winner sits (#2378). The other windows that are for everybody at one computer open at the deciding computer only when somebody who sits there takes part (S187, `HostTable::goes_to`, #2455).
- **A question of a turn has only what its window shows.** It is put together field by field, so a new field stays at home until somebody adds it here. The defender does not hear which technologies the attacker has captured, and nobody how many hits a bombing fleet had.
- **The names in such a window** come with its copy (`save::ToldNow`, #2292), also of an empire he has not met: name, race and colour of the sides it names, and what the words of a leader who speaks before an attack can name; the name of a star only with the eight messages that say it. Only what he reads; that they have met is not in it, nor what the empire wants.
- **What a window shows and a copy must not hold** comes with the question. Over an enemy colony: how many buildings stand there, its best shield, the work of the first colonist and whether its troops have the better weapons (`ColonyTold`, #2386); which buildings they are is not told, and nothing of people or troops that are not there. In a ground battle: name, rank and kind of both officers, and the better weapons of the troops that are there (`GroundTold`, #2387). The defender's better tanks are told always: they set the pace of all troops in the window, also when none is there.
- **The council** meets when one person is left. If they sit at another computer, the question goes there (`CouncilTold`, #2388): who stands, who has voted how and with how many votes, never why. His program makes the chamber from it and from the names in the copy. Two numbers come back, his vote and his answer to a ruling, as soon as nothing changes them any more: the ceremony of an elected person runs after that, for show. Without an answer he abstains and refuses, as if nobody sat at the computer. The words of a ceremony are picked with a number for show.
- **The number of wordings** of a message is that of the deciding computer, because luck is drawn from it.
- **The record of his empire** (#2416) is noted by the deciding computer. He gets his own with every copy, without the numbers of the planets; his program never sends it back.
- **No answer has the state of the luck in it.** Where the original's scenes pick a wording with it, a number for show stands instead.

**Limits**, so that a program that was changed cannot fill the memory or make the game unsavable:

| What | At most | Beyond it |
|---|---|---|
| orders of one person in a turn; what a build screen orders by itself counts as a request only, a long order once more for every KiB | 2000 | refused |
| requests of one person in a turn, orders included | 10,000 | refused; sitting down and the end of the turn always work. A window that gets no list for this reason is left out and holds nothing, so TURN goes on |
| states he can go back to | 400, twice as many as his own program keeps | the oldest goes. A mark of a screen and what it orders by itself make no new state |
| lines of each kind in `keep` and `done` | 8192 | nothing of it is taken |
| what is kept of them | the last waiting list of each of his colonies, the last entry of each of his ships, notes at stars there are, 2000 messages | left out |

**A box of the turn** goes as numbers and names (`is_lost_planet_box`, #1971; `_` stands between the names, because a bar can be a letter, #2217), and his program makes the sentence. A sentence of this computer's program stays here.

## Numbers of his own

His numbers for planets, colonies and ships are the places in three lists (`PersonNumbers`).

- They follow from what his copies have shown him, and from nothing else. Two games that differ only in something he does not know give the same copy, byte for byte.
- **A planet** keeps its number for good. New ones come star by star.
- **A colony** has its number as long as he knows of it. One that is lost and founded again on the same planet in the same turn keeps it.
- **A ship of a stranger** has its number while he sees it. When he sees it again, it is a new one to him. His own ships keep theirs, also with a new name or after a refit.
- **A number is given out again, but not in the same turn.** The plan said "never again". That does not work: a table has 500 places, and in a long game one sees more ships than that.
- New records of one moment are sorted by what he sees of them, not by their place in the game.
- **Free places** of the tables are in the copy only as far as one order needs them (seven ships, one colony). How many the turn keeps for him would tell about how many ships there are in all.
- Orders that name several ships are sorted by the numbers of the game, so that his numbers decide nothing there.

- **More than 256 planets:** a message, a colonist under way and the report of a sabotage have only a byte for the planet in the original's tables. Whoever knows more planets than that gets a copy with one star and five planet records more, where they have the whole number.

The lists are saved with the game (section `nums`, [`remake-save.md`](remake-save.md)), so he finds the same numbers after loading. A game in which nobody sat elsewhere has no such section.

- **The design a build screen makes** (simple battles) starts from the number of the colony shown before, which is his own number here. So it can be another one than at one computer; it is the same in his copy and in the game.

What tells how many there are and stays: his numbers count what he has learned of so far, which he knows.

## The news

The turn's news were finished sentences. Now they are made in two steps: numbers and names of the game first (`gather_turn_news`, which also draws), then the sentences (`tell_turn_news`) in the language of whoever reads them. For a person at another computer everything goes that the
story does not say (`only_what_is_told`): which values a story uses stands in its text. The box about a lost planet travels as numbers and names, too.
A save that holds such a box about a dead leader (#2192) for a person at another computer reads wrongly in a program from before that box: it tells that the planet was destroyed.
The same holds for the box about spies who left in a debt (#2216): a program from before it tells of a destroyed planet without a name.

## What is not there yet

| What | When |
|---|---|
| the film of a ground battle: it fights the battle again from the state of the luck, which is not sent. The question comes with the result only | step 5 |
| stopping the bombs one by one: all fall, then he is asked what comes next | step 9 |
| windows of the questions in the running program at the other side, and the console while he waits | step 5 |
| the land behind a ground battle draws the buildings of the colony; of a colony that is not his, his copy has seven kinds only | step 5 |
| the computer that decides crashes while he sits at his turn: after loading he has the game, but the news of that turn do not come again | step 5 |
| the last person of a game sits elsewhere. TURN ends his seat, no turn runs on his copy, but the deciding computer keeps boxes and news for him as for several since #2482; to be tried with real stories | step 5 |
| campaigns: their marks and boxes do not go through the door | step 13 |

His program orders by itself what waits outside the build lists and sends out exploring ships. It does so by his numbers, so several exploring ships can choose their stars in another order than at one computer.

The rules of a running game are changed only at the computer that decides, and only it saves.

## Tests

| Test | Shows |
|---|---|
| `tests/app/one_door_test.cpp`, no data | 12 to 16 turns with two and three people, one or all of them elsewhere: the same bytes after every sitting down, end of a seat and turn, in one of the games after every order, too, with news, battles, talks and all windows after a turn; a line that loses every third request and every fourth answer; coming back after a cut, also with a new program; taking back; orders for others, at the wrong time, nonsense; a program that sends lines, marks and orders without end; a program that stays open while the deciding one is started anew; what goes with a preview and with a question of the turn; no turn on a copy; no place of the program changes the game past the door |
| `tests/save/person_numbers_test.cpp`, no data | one body, ship and colony more that he does not know: the same copy; all numbers lead where they should over 25 turns; orders there and back do the same at the copy and the game; a lost ship's place taken by another; messages, events, officers and people under way; the lines of a save, also broken ones; 13 empires; more than 256 planets |
| `tests/save/remake_save_test.cpp`, no data | the numbers of 13 people who know every record of the largest game are saved and read; a program that does not know the section keeps it; too many are refused with a message |
