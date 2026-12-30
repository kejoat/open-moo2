# The messages of a network game (issue #1971, network play step 3)

Status 2026-12-28: **built and tested inside one program; no player meets it, and nothing here opens a network.** It is step 3 of [`network-steps.md`](network-steps.md) and puts what the one door says and hears ([`one-door.md`](one-door.md)) into bytes.
Remake only. A game at one computer never comes here.

In short:

- A message is a row of checked numbers, texts and lists with a largest size. One description serves for writing and reading, so the two cannot drift apart.
- Whole messages go over a line that may lose, double, mix and delay packets. Each arrives once and in its order, or the line ends with a reason.
- Before a game the two programs compare a list: program, rules, mods, campaign.
- Whatever breaks a rule ends one line. The game and the other guests go on.
- A whole hotseat game with every request and answer as bytes over a very bad line stays the same, byte for byte.

## 1. The parts

| Part | File |
|---|---|
| numbers, texts and lists as bytes, checked | `net/wire.hpp` |
| whole messages over a line | `net/channel.hpp` |
| the two interfaces of S52: `Connector` (a line to another program), `Finder` (how two people find each other) | `net/connection.hpp` |
| the form of each message | `app/net_messages.hpp`, `app/src/net_messages.cpp` |
| the compared list | `app/game_list.hpp` |
| the two ends: `NetHost`, `NetGuest` | `app/net_play.hpp` |
| the bad line for tests | `tests/net/bad_line.hpp` |
| the line of the library, the code word ([`network-library.md`](network-library.md)) | `net/library_line.hpp`, `net/word_door.hpp` |

The module `net` lies between `ui` and `app`, uses only `core` and knows nothing of the game. Nothing in it waits, reads a clock or starts a thread: the time comes in as an argument. One exception: the network library behind
`library_line.hpp` runs a thread of its own, and its end waits up to three seconds for the last words of closed lines.

`Connector` and `Finder` have no form in the program yet. Step 4 tries a library behind the first, step 10 puts the codes behind the second; in step 5 the word a person types is the address itself.

## 2. Packets

A line carries packets of at least 512 bytes. All numbers are little-endian.

| Packet | Bytes |
|---|---|
| piece (0) | number of the message (4), its kind (1), round (4), "answer please" (1), place of the piece (4), bytes of a piece (4), bytes of the message (4), first 8 bytes of its SHA-256, length (4) and data |
| word (1) | number of the message (4), round (4), whole or not (1), the places of up to 64 missing pieces (4 + 4 each) |
| alive (2) | nothing |
| goodbye (3) | the reason (1) |

- One message is on its way in each direction, the next one goes out when the word "whole" has come. Its number is one higher.
- Up to 64 pieces or 256 KiB go out at once; the last one asks for an answer, and the other side names what it misses. Without an answer the last piece goes again after 0.5 s, then after twice the time, up to 4 s. Each time is a new **round**, and a word about an older round starts nothing, so doubled packets do not grow into a flood.
- A sign of life goes out after 2 s without anything to say. After 15 s without any packet the line has ended.

**Checked in this order:** the packet has its form; the number is the one that is due; this kind of message may come now; the message is not larger than its kind may be; a piece of a message in several pieces has at least 256 bytes; it has the length its place needs. Memory is taken for
bytes that have arrived, never for a size that is announced; only a bit for each piece is set aside, at most 4 KiB. The sum is a check against damage; who is at the other end is for the library to prove (step 4).

**Limits of a line:** 32 messages waiting to be sent; sixteen times the size of a message (and 64 KiB) sent for it, and twice as much taken for one that comes in; 256 packets read at once. Beyond them the line ends with "too much".

## 3. Messages

A number has the size of its type. A text or a list has its length in front (4 bytes), a value that may be missing a byte 0 or 1. Every number has a least and a largest value, every text a largest length and the signs it may have. The exact fields stand in `net_messages.cpp`, one function for each part;
`tests/fuzz/make_net_seeds.py` writes the same form with nothing but this page and those names.

| Kind | From | Holds | Largest |
|---|---|---|---|
| hello (1) | both | "OpenMOO2", form (2 bytes), version, build, both with the signs of the list (section 4). This beginning never changes, so that any two versions can name each other | 1 KiB |
| list (2) | both | section 5 | 64 KiB |
| seat (3) | both | guest: his secret, 16 bytes, zeros when he is new; host: the empire (2 bytes) and the secret | 1 KiB |
| request (4) | guest | number, which one, its fields; an order as text | 17 KiB |
| lines of his own (5) | guest | the requests "keep" and "done" with his log, notes, waiting items and exploring ships | 2 MiB |
| answer (6) | host | number, code, result, news, talk, copy | 6 MiB |
| question (7) | host | number, the fields its window shows, copy | 6 MiB |
| reply (8) | guest | number of the question, two numbers | 1 KiB |
| turn (9) | host | date, whether the turn runs, who has not finished, seconds left | 1 KiB |

- **The copy** (at most 4 MiB) goes as the bytes that differ from the last copy over the same line, or from an empty one when that is less; its size and the first 8 bytes of its SHA-256 go with it. An order then costs a few hundred bytes instead of 200 to 300 KB. A new line begins with a whole copy.
- **A question** is written field by field for each kind of window, once in `door_host.cpp` and once here. A new field stays at home until somebody adds it at both places.
- **Too many lines of his own:** the oldest messages of his log go until the rest fits.
- **An order or a name that is none** (too long, a control character) goes as an empty one, which the deciding computer refuses, as it would the long one.
- **A change of any form** raises `kNetForm`. Two programs of the same build always have the same one.

### What the guest checks

A host can be a changed program, too. The guest reads a copy like a save, then asks for numbers that lead nowhere (`save::broken_link`), because the screens use them as places in tables. The one odd number a copy has is allowed: the goal 1500 of a ship whose order is hidden. The numbers of mods that come with it must fit
his rule tables. His seat has to be a living person of that game, and stay the same over every new line. During a turn the numbers of empires and stars and the size of the tables stay as they were; only the tables of stars and planets may grow.
When a copy is not taken, he has to sit down again.

- **An answer** may only come while a request is open.
- **A question** needs its copy, checked in the same way, and may only name stars, colonies, planets and people that this copy has.
- **A box of the turn** goes as numbers and names; his program makes the sentence. Of a refused order a sentence comes along, for the log only. When something cannot be taken, the player reads words of his own program, and the values stand in the log.

## 4. Nothing about the computer

No message has a folder, the name of a file, the name of a user or a text of the operating system. The names in it are those of the game. Three places make sure of it:

- ids, versions and numbers in the list allow only letters, digits and `. - _ +`, so a path cannot stand there;
- of a refusal the host sends what the person's copy said, never an error of his own computer;
- of the boxes of a turn only those of numbers and names are sent; a sentence of the host's program stays there.

What everybody sees is each other's internet address; the hint about that (S53) comes with the page of step 5.

## 5. The list that is compared (S51)

`make_game_list()` makes it, `compare_lists()` says what differs, `difference_text()` says it in English and German. Both programs compare, so both read the same.

| Entry | Differs |
|---|---|
| version and build | refused, both named |
| number of the rule tables, before any mod | refused |
| switched-on mods: id, version, number of the file | refused, each named: missing, too much, another version, only a folder |
| campaign: the same | refused. The guest cannot name his yet (step 13), so a campaign is always refused |
| number of the data: sizes of the explosions, cells of the nebulae | allowed, one sentence: the turns shown for a journey may be one off |
| only from the host: the switches of his game, the number of the rules with the numbers of its mods | his count. Refused when the guest's program does not know a switch |

**Seven switches have to be on** in every network game, or the people would not have the game of one computer: `fix.combat.explosion_draws`, `fix.combat.screen_independent_rules`, `fix.design.own_prices`, `fix.design.refit_value`, `fix.economy.job_memory`, `fix.invaders.tables_in_save`,
`fix.turn.order_of_people`. All are on in the recommended rules. A game without one is refused with the name of the switch.

The numbers a mod has changed come with the first copy, so a guest who joins a saved game has them.

## 6. The two ends

`NetHost` stands between the lines and the `HostTable`, `NetGuest` between the line and the `Door`.

1. Both say hello. Another form, version or build: goodbye with the reason, after the own hello has arrived.
2. Both send their lists and compare.
3. The guest asks for a seat. A new one gets the first free seat and a secret. Whoever brings the secret gets his seat back, and an older line of his ends.
4. Then requests, answers, questions and "turn". Before his seat a guest can send nothing but the next step, nothing above 64 KiB, and has 15 s.

**The line breaks:** the guest's program connects again with his secret and sends the same request with the same number. The deciding computer carries a number out once ([`one-door.md`](one-door.md)), so nothing is lost or done twice. A question that waits for him comes again: the open window stays, and an answer he has given is sent once more.
His program knows such a question by its number, fields and copy. So the numbers of the questions begin somewhere else at every start of the deciding program: after a crash and a load the same question is a new one, and he is asked (#2377).

**A question at the guest:** `NetGuest` keeps it (`question()`) until the program answers it (`reply()`), and looks after the line meanwhile. A newer one takes its place.

**Each wait has an end:** a request 10 s, then it is sent again, five times; a question 2 minutes, then it counts as "nothing" (step 7 brings the time the group has set). The council has 15 minutes, because its statements and votes are read before (#2388).

**Limits of a guest:** 50 requests in a second, the others wait, and lines of his own count as ten; at most eight lines without a seat; and those of a turn, 2000 orders and 10,000 requests, as in step 2.

**Why a line can end** (`net::Ended`): goodbye, cut, silent, broken packet, broken message, too large, at the wrong time, too much, another version, other rules, mods or campaign, no seat, came back over another line, too many lines. After "another version", "other rules", "no seat" and "came back" his program does not
try again.

## 7. Not there yet

| What | When |
|---|---|
| a real line, encryption, the proof of who is at the other end; the code word goes under the hello and proves both ends to each other **before** anything of this page is sent. Tried out in step 4 ([`network-library.md`](network-library.md)) | 5 |
| the `Connector` names where a line comes from, so that the limits for lines without a seat count for each address (the trial of step 4 does it beside the interface) | 5 |
| pages to host and join, sentences for each reason, the secret kept for the next start of the program, a real source of random numbers for it | 5 |
| the turn runs in a thread of its own, and the host has to look after the lines meanwhile: `NetHost::pump` runs only while a question waits, and after 15 s without a word a guest takes the line for dead | 5 |
| windows of a turn that only tell something do not hold it up, and all questions of one person in a turn share one time | 5 |
| the costs of requests are weighed against each other once more, with the thread of the turn | 5 |
| the windows of a question at the guest check the numbers of a fight before they show them: troops and record come as they are | 5 |
| five wrong tries from one address end it for ten minutes | 5 |
| the group's time for a turn | 7 |
| the host sends "turn" by himself | 5 |

## 8. Tests

| Test | Shows |
|---|---|
| `tests/net/wire_test.cpp` | both directions of one description; every limit; no memory for a claimed length |
| `tests/net/channel_test.cpp` | 60 messages of up to 200 KB in both directions over lines that lose up to a third, double, mix and delay; packets of 512 bytes and of 512 KiB; every end with its reason; packets of strangers; somebody who asks for the same pieces for ever |
| `tests/app/net_messages_test.cpp` | every kind there and back with a value in every field; each cut at every length; thousands of changed bytes; no sentences and no free text; what a question must not have |
| `tests/app/game_list_test.cpp` | each difference, its sentences, nothing of the computer in it |
| `tests/app/net_game_test.cpp` | the hotseat games of step 2 over a good and a very bad line, the same bytes after every order; coming back; refused programs; strangers with noise, wrong and too large messages; limits; a question over a cut and while he thinks; a guest who is told what he has not asked for; all bytes searched for private words |
| `fuzz_net_channel`, `fuzz_net_message` | random packets and messages, seeds from `tests/fuzz/make_net_seeds.py` |
