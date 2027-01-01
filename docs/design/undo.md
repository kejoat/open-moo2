# Taking back orders (#302)

Status 2026-12-22. A comfort of the Remake ([`comfort-features.md`](comfort-features.md)): switch `undo_orders` (on),
key **U** (own keys: "Take back an order"), off in Classic.

## What the player gets

**U** on the galaxy map, over a fleet panel, on a colony screen, in the colonies and planets lists, among the
officers or the races (the fleet panel and the officers' screen close; on the fleets screen U is the original's
filter) takes back the last order of
this turn, one after the other. A message names what came back. When there is nothing more, the message says why.

An order that changes nothing is no step: the build screen left as it was (OK, **<**, **>**), the tax rate or the
research target that is already set. It stays given and recorded; U goes straight to the last order that did something.
The test is one for all screens: the new save holds the same as the one before it (#1919). The design that the build screen makes by itself when it opens
(#1818) is no step either and takes none away: taking back the order before it gives the screen's order once more. After a look at many build screens it gives only the last of these orders (#2137). The last 200 steps are kept;
beyond that the message says so. A step holds a whole save (about a quarter of a megabyte in the original's sizes, at
most 1.3 MB in the largest Remake game).

| The chain ends with | Why |
|---|---|
| the end of the turn (also handing the turn in with several players) | it has happened |
| a colony or outpost founded, or the question about one answered, a star named | it has happened |
| any word with another empire: proposals, treaties, war, gifts, demands, answers to requests | the other side has heard it |
| an order that drew a random number (scrapping a ship another empire built, for example) | the player has seen the result |
| a message of another empire after the turn heard, the answer to a leader's offer, a second choice of race picks | asked only once |
| a change of the game's rules (#1094) | the orders were given under the old ones; the way back is the kept game |
| a loaded or new game, a change no order made | it is another game |
| more orders than are kept (200) | only the last ones are kept |

The orders given in the windows after a turn (the research choice, the lists of the colonies without a project, the fate of conquered people) can be taken back on the map (#1229). The windows that only
tell something (arrivals, a leader's new level, spies, the end of the reports) end nothing: their marks are made once more after the order before them went back. One that drew a
number ends the chain, as every draw. When the choice after a finished research field (#1229) or the answer about conquered people (#2255) was taken back, the button TURN asks for it
again before it ends the turn, also when undo was switched off meanwhile; until then the page of the rules names what it waits for. An answer given on another screen instead (the
research box, the colony) counts as well: back on the map the reports of the turn are read (`close_answered_reports()`).

Nothing crosses a hand-over between players at one computer. A network game (later) allows it only until the turn is
handed in: the same rule.

## How it works

Every order makes a new save in memory and never changes the old one. A step therefore keeps the save as it was, the
length of the command journal, the items that wait outside the build queues (#295) and the last destination of the
fleet keys (#296) and the ships that explore by themselves (#301). Taking a step back puts exactly these back: the state is equal byte for byte, the random generator
included, and the journal no longer holds the order. The remembered job values (#718, only without `fix.economy.job_memory`) are
in no save: a step keeps them beside it, so the next turn comes out as if the order had never been given. Purchases, sold buildings and scrapped ships need nothing of their
own: the treasury, the marks "bought" and "sold", the ship records and the officers are all part of the save.

The orders of a mod (#2847): all orders of one press of its button, or of one start of a turn, are one step, "orders of a mod". The note behind them has a button TAKE BACK that does the same, also with this comfort off (`app/src/mod_orders.cpp`).

Exploring: **E**, STOP and the order by hand that ends it are one step each, with the move orders E gave. The move
orders the program gives the exploring ships at the start of a turn (or of a seat) belong to the turn and are not taken
back; they are recorded for the replay like the player's own orders.

`app/undo.hpp` (`UndoHistory`): `ordered()` is told every applied command, `observe()` runs after every input event, the comfort keys among them (#2257),
and every tick (what changed since is one step, so one click is one step), `end_chain()` ends the chain, `absorb()` takes in
what the program does by itself (the design of the build screen, of which only the last one counts; marks of the screens, each once however often the player looked (#2268), the filling of an empty list at its first place, before the reports are read; the trade goods given to an empty build list on leaving a
colony; the marks of the windows after a turn, `mark_report_read()` in `turn_windows.cpp`; conquered people who become citizens because the government kills nobody); taking the order before it back makes such a change once more where it still applies, so only the player's
order goes back. Every order type is named in `app/src/undo.cpp`; a new one does not compile without a rule. Steps live in
memory only (at most 200) and are never saved.

Colonists left in hand in the colonies list (`fix.ui.list_put_back` off) are such a mark, too: made again, it looks for the colonists themselves, not for their old place in the
list, which the order taken back may have changed (#2259).

## Tests

`tests/app/undo_answers_test.cpp`: answers taken back and asked again, a comfort key as a step, colonists in hand, the time of 100 steps with many looks between them.
`tests/app/undo_test.cpp`: every order type sorted in; bytes, journal and generator after taking back; the ends of the
chain; `tests/app/undo_windows_data_test.cpp`: orders in the windows after turns of real games; with `MOO2_SAVE_DIR` real orders on real games. `tests/app/undo_scouts_test.cpp` (`MOO2_LBX_DIR`,
`OPENMOO2_SCOUT_SAVES`): E, STOP, an order by hand and the turns' automatic orders, taken back and replayed.
