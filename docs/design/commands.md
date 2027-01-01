# Player commands: how orders reach the simulation (issue #184)

Status 2026-12-17. Design note for ADR [0005](../decisions/0005-architecture-and-determinism.md) "Commands": every
player action is a command that the simulation validates and applies; the UI, tests, replays, later AI controllers,
hotseat and network play all use the same entry point. RE of the first order type:
[`../re/build-queue.md`](../re/build-queue.md).

## The pieces

| Piece | Where | What |
|---|---|---|
| `sim::Command` | `src/sim/include/openmoo2/sim/commands.hpp` | the empire that orders (`player`) and one order (a `std::variant` of plain structs) |
| `sim::apply_command(TurnState&, const TurnRules&, const Command&)` | `src/sim/src/commands.cpp` | validates against the state and the rule tables; applies only a valid order; returns `CommandResult` (refusal code, one-sentence message with the values, BC and production for BUY) |
| text form | `sim::to_text` / `sim::parse_command` | one line per command, e.g. `buy 0 2`, `build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1`; refits follow the seven items as `refit <ship> <design slot> <leader to pool 0/1>` groups (#208) |
| `app::issue_command(Session&, const Command&)` | `src/app` | runs the command on the session's game (`to_turn_state` of the loaded save, `apply_command`, `apply_turn_state` into a copy that becomes the session's save), logs it, appends it to the journal, counts `Session::revision` up |
| journal | save sidecar, key `command` (format version 2); in a Remake save the `jrnl` section ([`remake-save.md`](remake-save.md)) | `"<stardate x 10> <command text>"` per applied command, oldest first ([`save-sidecar.md`](save-sidecar.md)) |
| limits | `sim::kMostOrderText` | the text of an order has at most 16384 characters (a move of 2000 ships has up to 10 000); a line of the journal has at most 4096, a longer order goes on in further lines; a recording holds what an order beyond `kMostOrderText` left instead of its text (a build list with very many refits); one answer (`agreed`, `declined`) stands in front of it. Random texts: `fuzz_order` (`tests/fuzz/order_fuzz.cpp`) and `tests/sim/commands_test.cpp` |
| `--order TEXT` | command line | applies a command after `--load`, before `--turns` (headless tests, the independent test agent) |

Rules of the layer:

- **Deterministic and pure:** no I/O, no clock; no random draws except where the original draws (the diplomacy answers, a message
  read with `ReadReport`, `ScrapShips`, `AnswerEmpire`, `TalkScene`, in Classic the step `ask` of `LeaderOrders`), from the state's generator as the original does;
  `OpenBuildScreen` draws from a copy and puts the generator back (the
  unit tests check the generator state of every other command); the same
  state (generator included) and command always give the same result. The sim does not log (ADR 0005); the app logs every command (info
  when applied, warning with the refusal code and message when refused).
- **All or nothing:** every check runs before the first write; a refused command leaves the state byte for byte
  unchanged (tested).
- **Never without a file of the game data (#541):** names, the nebulae and the explosions' sizes come from the player's
  archives while an order, a turn or a new game runs (`src/app/src/game_inputs.hpp`). When one of them cannot be read,
  nothing happens: the error names the file, the game stays byte for byte the same, the player gets a notice and can try
  again (a turn: TURN once more; a file that has come back is found). The reader tries a file that another program holds
  a second time after 150 ms. A battle, the council or a question in the middle of a turn that cannot be shown gives the
  turn up (a turn from a save keeps its record, [`battle-save.md`](battle-save.md)); a question after the turn waits until TURN is pressed, and its box says
  to put the file back or to import again. In the Remake (#1803) the choice of a research field opens with black behind it when the scientist's pictures are
  missing, and a colony that builds nothing whose screen cannot be shown does not hold the turn (its queue stays empty, a box names the colony and the file, and the next one
  is asked). A question about conquered people on that screen still holds the turn. Data of versions before 1.3 never had some text files
  (`ESTRINGS`, `HESTRNGS`, `KENTEXT1`, `JIMTEXT2`, `RSTRING0`, `BILLTEX2`): a turn runs without all of them, but no game can be
  started or loaded from such data, and the program says so at the start (#1799, [`first-start.md`](first-start.md)).
- **The original's validation, not the screen's:** the sim accepts exactly what the original's screens can produce
  (the build screen offers only buildable items, so the sim checks the same build rule) and refuses the rest with a
  stable code (`CommandRefusal`, `to_string` for logs). Notices and confirmations of the original stay in the UI: the
  UI asks, then sends the command.
- **Recalculation as the screens do it:** after a change the colony and its owner's sums are recalculated with the
  original's single-colony recalculation (`Ai::colony_calculation`, `colony_recalc_one`), so readouts are current.
- **State:** commands work on `sim::TurnState` (the save's record tables in the original layout) and borrow the economy
  port's tables for the duration of one command (no copy), like the turn loop's steps.
- **Rule values** come from the rule tables (`economy.buy_rate`, the building costs and the AI port's enabling
  technologies); structure (which code means what) stays in the code.

## Order type 1: colony production

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `SetBuildQueue{colony, items[7], autobuild}` | OK of the build screen (screen 0x19) | empire in the game, own colony, not an outpost; empty slots are closed up; buildings, trade goods and housing at most once; a building or special item must pass the build check (or already be queued); building 11 no more often than free planets at the star; a repeat marker only after a real item; ships under construction only from the colony's own queue; a bought first item stays first; new ship items (design slots -50..-54 with the build check, -12 / -11 / -17 with their technology, -16 with the largest-hull technology; -13 is `bad_item`) need a free ship record of the empire (`no_free_ship`) | dropped ships under construction are released (mode 5, destination none, an officer back to the pool), new ship items take ship records (mode 6) and are written as `-(slot + 100)`, the seven codes and the flag are written, the colony recalculated |
| `BuyProduction{colony}` | BUY on the colony screen, the colonies list and the build screen | as above plus: not bought this turn (`already_bought`), no blockade of the buyer at the star, item not housing / trade goods and cost to buy above 0 (`not_buyable`), treasury enough (`cannot_afford`, the result's `bc` = missing BC) | treasury - cost to buy; +0x12C = cost - progress; the colony recalculated |

**The design of the click (#1258).** The original makes a new ship or a refit at the click, we make it at OK. When its design slot has got
another design in between, the order brings the 99 bytes of the old one along: `KeptDesign` (by the place of the item) and `RefitOrder::kept`; in the text
`ship-kept ITEM 0 BYTES` and `refit-kept SHIP OFFICER BYTES` after the seven items, BYTES as 198 hexadecimal digits. Without a change the order is the
same text as ever. An order without these words, from an older save or recording, takes the slot as it always did, so old games
and recordings play the same; the form of the save does not change. A program from before 2026-12-26 cannot read the new words: it goes
on with the save, but stops a recording there. The bytes are checked (`cmd::check_kept_design`; `bad_design`, for a refit
`bad_refit`): a warship of hull 0..5 with a name, known parts, room for them, and a price above 0. The price is not compared with the owner's of
today: with several people at one computer the slots hold prices made with the techniques and the government of the last one who sat there. This check is looser than BUILD's,
because the computer players' routine makes the first designs of a game. A refit that is taken out again or cancelled is never refused because of its slot.

**The largest warship of simple battles (#2071).** Item -16 brings its design along the same way (`ship-kept`) when a colony, outpost or transport ship was clicked after it: they share the sixth
design slot. Only with Tactical Combat off and without `fix.design.largest_class_simple`; the slot's own bytes are taken unchecked, as the item without the words takes them. Programs from
2026-12-26 up to this one refuse such an order (`bad_design`).

**The clicks of Classic (#2128).** The original makes a new ship at the click, in the lowest free record, and frees it when the item is taken out; a listed ship keeps its record until OK. So in a Classic game the
order tells the clicks that took or freed a record (`SetBuildQueue::clicks`), in their order, four words each behind the seven items: `ship-new CODE PLACE DESIGN` (place 0..6 in the list, 7 = not there any more; the
design as in `ship-kept`, `-` = that of the slot), `ship-out N 0 0` (the N-th `ship-new` of the order, from 0, was taken out), `refit-out SHIP 0 0` (a refit was taken out, its ship is lost), `refit-lost SHIP 0 0` (a refit fell out of the list behind a moved pair: the ship stays under refit in no list). The order names no numbers of
new ships: the game makes them click by click and finds the numbers itself, so the order means the same in the table of another person. CANCEL sends such an order, too, with the list as it was. The Remake sends none of
these words, and an order without them, from before, does what it always did: old games and recordings play on the same. A program from before 2026-12-29 cannot read them. `ship-kept` does not
stand beside them. After hundreds of clicks on one visit (about forty with a changed design) the screen forgets old ships that were taken out, first those whose next click did it, so that the order stays below its longest text.

**UI wiring (2026-12-17, issue #193):** CHANGE on the colony screen and the queue text of a colonies list row open the
build screen (`ui::BuildScreen`, [`../re/build-screen.md`](../re/build-screen.md)); it edits a working copy and OK sends
`SetBuildQueue` through `app::issue_command`. BUY on the colony screen (mouse field (590,123) 38 x 22), on every row of
the colonies list and the build screen's `B` key go through `app::buy_flow`: `save::preview_buy` (the sim's
`preview_buy`, `apply_command` on a copy of the state) says what the command would do, the app shows the original's
notice box for a refusal or the question box that sends `BuyProduction` on YES. The list rebuilds its rows when
`Session::revision` changed, keeping sort and scroll position. The boxes and the build screen are compared pixel for
pixel with captures of the original (build-screen.md "Verification").

**Known gaps (follow-ups):** the animated item pictures of the build screen.

## Journal

The session keeps the journal of the loaded sidecar and appends every applied command with the stardate it was given
at; every sidecar written in the session carries the whole journal, a Remake save the newest orders up to 1 MiB (#670; `save::journal_is_whole` tells whether some may be missing). Commands are applied to the state at once, so the
save always holds their result; the journal records how the state came about (while it is whole: replays from an older save of the same
game, bug reports, the network log later). Size: about 30 bytes per command, a few kilobytes per hundred turns.
Classic games keep a journal too (it is not a rule option).

An order longer than one line (`save::journal_lines`, #1332) goes on in lines `<stardate x 10> + <rest>`, cut at a
blank: joined by blanks they are the order again. Programs before that version read such lines and do nothing with them.

## Verification

- Unit tests (`tests/sim/commands_test.cpp`): text form, buying (costs, carry, refusals, nothing changed on a refusal,
  no draws), the queue rules on a hand-made state.
- Data-gated parity (`tests/sim/commands_parity_test.cpp`, `OPENMOO2_ORDER_CASES`): the original 1.31 in headless
  DOSBox loads a save, the orders are given on its screens, the game is saved right after (generator pinned) and after
  one turn; the remake loads the same save and applies the same commands. 2026-12-16, three cases (a queue edit with
  removal and reordering; queue + BUY of the spy item; queue + BUY of freighters): the whole colony table, the treasury
  and the ship table equal the original's after the orders; after the turn the ordered colony's queue, progress, carry
  and buildings and the treasury are equal. Since 2026-12-27 the last completed item (+0x123) is compared, too: only a
  colony of the person may have -1 in the original's save, once its notice was seen.

## Order types 2 to 4 (2026-12-17)

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `MoveColonists{colony, pop, job}` (text form `jobs P COLONY POP JOB`) | two clicks on the colony screen: a population row (pick up) and a job row (drop); [`colony-jobs.md`](../re/colony-jobs.md) | own non-outpost colony; `bad_pop` (index, job above 2); `pop_locked` (kind 9 picked or sent anywhere but farming, kind 8 sent to another job); `no_food_here` (farming on a planet with +0xE0 = 0); `job_full` (42 in the row, no free field) | the colonist and the identical ones after it, plus every idle colonist, get the job and the working bit; the colony is recalculated. If only some can take it, the order is accepted and `CommandResult::rest` names the reason for the others, who go on as before |
| `SendColonists{from, pop, to, job, count}` (text form `send P COLONY POP TARGET JOB COUNT`, job -1 = keep) | colonists in hand in the colonies list put down in another colony ([`colony-jobs.md`](../re/colony-jobs.md) "Sending colonists to another colony") | both colonies the empire's own (`unknown_colony`, `not_owner`); `bad_pop` (the same colony, index, job); `pop_locked` (a native); `cannot_settle` (the first one that cannot go: an outpost as target, a blockade, the last colonist, a conquered one, no room, too few freighters or too many under way) | the first `count` of the picked up leave: to a colony at the same star at once, else they travel and each uses five freighters |
| `ChooseResearch{field, app}` (text form `research P FIELD APP`) | a line of the research box or of the choice dialog ([`research-screen.md`](../re/research-screen.md)) | the empire plays; `bad_field` (not the first researchable field of a column, the target field included), `bad_app` (not among the field's up to 4 selectable apps, the placeholder 0, or the repeatable field's one app) | target field (+0x321) and app (+0x322); the points collected stay |
| `MoveShips{ships, star, colonise_planet}` (text form `move P STAR PLANET SHIP...`) | a ship icon of the fleet panel marked and a click on a star ([`fleet-movement.md`](../re/fleet-movement.md)); the planets list's SEND buttons | the empire plays; `no_ships`, `bad_star`, `bad_ship` (free slot, other empire, mode above 2, listed twice, not at one place, colonise order for several ships or a non-colony ship), `bad_planet` (not a planet of the star), `trip_refused` (the planner: range, black hole lane, no drive, hyperspace flux; its message names the reason and the range gap) | the planner's trip is stored in every ship (`set_destination`: mode 2, 1000 + star, speed, turns left); a colony ship's target-planet word becomes 0xFFFF, or the colonise order (+0x24 = 1, +0x1C = planet) is stored |

| `ColoniseShip{ship, accept}` (text form `colonise P SHIP 1\|0`) | YES / NO of the question for a ship whose colonise order names a free planet ([`../re/colonise-question.md`](../re/colonise-question.md)) | the empire plays; `bad_ship` (not the ship that asks now), `bad_planet` (YES and the planet is taken), `no_free_colony` (YES and no colony slot reserved) | YES: colony (colony ship) or bare outpost record (outpost ship) on the planet, ship freed; NO: the star does not ask again before another such ship arrives, finished colony bases there are paid back |
| `SettleStar{star, planet}` (text form `settle P STAR PLANET`, planet -1 = close the choice) | the planet choice after a turn: finished settlement base, colony or outpost ship without a (free) ordered planet | the empire plays; `bad_star` (not the star that asks now), `bad_planet`, `no_free_colony` as above | as above; the base's builder loses the finished base; -1 is the NO above, 100 BC for every base |
| `FoundByShip{ship, planet}` (text form `found P SHIP PLANET`) | the colonise and outpost buttons of the fleet panel with their planet choice ([`../re/fleet-panel.md`](../re/fleet-panel.md)) | the empire plays; `bad_ship` (no own colony or outpost ship in orbit), `bad_star` (the star is not under the empire's sole control), `bad_planet`, `no_free_colony` | colony or outpost on the planet, ship freed |
| `NameStar{star, name}` (text form `name-star P STAR NAME`, the name is the rest of the line; a name with a letter outside ASCII, of a game that went on with other data, is `name-star-signs P STAR NAME` with `%XX` for every byte but letters and digits, #2149) | ACCEPT / Enter of the star name prompt after a colony ship's landing scene ([`../re/colonise-question.md`](../re/colonise-question.md), #205) | the empire plays; `bad_star`; `not_allowed` (the star has not exactly one colonised body, or it is not the empire's colony: the original asks only then); `bad_name` (after dropping the spaces at both ends: empty, longer than 14 characters or a control character) | the star's name field (15 bytes, the rest zero) |
| `ReadReport{kind, number}` (text form `read P KIND NUMBER [WORDINGS]`; kind 0 all, 1 breakthrough, 2 arrival, 3 message, 4 leader, 5 spies, 6 no room) | a window that opens after a turn was read ([`../re/turn-reports.md`](../re/turn-reports.md) section 1, #257): the original changes the game when it closes | the empire plays; `bad_star` (arrival: no report of this star waits; no room: no settlers ask there); `not_possible` (message: the empire has nothing to say, or its message asks for an answer; leader: the leader is not the empire's or has no new level; spies: the record is not for the empire; no room: a colony record is free, the question wants an answer) | no room (Remake, #1382): the star does not ask again in this turn, the settlers wait; breakthrough: player byte +0x30 is cleared; arrival: the empire's bit of star byte +0x34, and the find mark (+0x28) when it was the empire's; message: the scene's tune and wording are drawn from the generator as the original does (`WORDINGS` = how many wordings the player's data has for the message, 0 = no draws; #269), then what was said happens (the treaties end, war, a gift changes hands), and byte +0x657 is cleared; leader: the leader's level mark (+0x38) is cleared; spies: the record number `NUMBER` of the spy list is marked as shown (+1 = 0xFFFF); all: the marks of an empire that sees everything. When nothing waits any more the empire's `reports_done` bit is set |

**UI wiring (2026-12-17):** the colony screen sends `MoveColonists` after the two clicks (click on a row icon, click on a
row; the screen rebuilds itself from the game when `Session::revision` changed); the research box's pick sends
`ChooseResearch` and closes; after a turn (`TURN`, also `--turns N`) the advisor dialog opens when the viewer has no target
or a finished one (see `research-screen.md`); a row click of the planets list with a SEND button chosen sends `MoveShips` with the colonise
order for the nearest ship of that kind (after the original's questions and with its message box, #204); after a turn the question of the colonise order (`ColoniseShip`) or the planet choice (`SettleStar`) opens over the map, one after the other for every star that asks (#255); the fleet panel's colonise and outpost buttons send `FoundByShip`. A colony YES then shows the landing scene and, for a star with one colonised body, the star name prompt
whose ACCEPT sends `NameStar` (#205).

**Colonies list (#251):** colonists in hand put down in their own colony send `MoveColonists`, in another colony `SendColonists`
([`../re/colony-jobs.md`](../re/colony-jobs.md) "Sending colonists to another colony") after the original's questions; the refusal boxes come first.

## Order type 5: diplomacy (2026-12-17, issue #190)

`ProposeTreaty`, `BreakTreaty`, `DeclareWar`, `Surrender`, `ToggleIgnore`, `SetSpyMode`, `SendSpies` (#935): the audience scene's proposals and the
diplomacy screen's buttons, RE'd and compared byte for byte with the original in [`../re/diplomacy-actions.md`](../re/diplomacy-actions.md)
(18 live cases). Results carry the reply message number, the answer and a counter-offer (`CommandResult::answer`, `reply`,
`offer_*`); the UI asks `save::preview_command` first when it needs to know whether a counter-offer comes. Text forms:
`propose P O KIND ACCEPT [PAY_KIND PAY_VALUE]` (what a human adds as a better offer: 1 money, 2 a system, 4 a technology), `break P O WHICH`, `war P O NOW`, `surrender P O`, `ignore P O`, `spy-mode P O MODE`, `spies P FROM TO COUNT`, `demand P O KIND
TARGET`, `gift P O KIND AMOUNT` (second session, 24 more cases). `exchange P O GIVE TAKE`. The results also carry the generator states the scene picks its wordings with (#249). `audience_offers` gives the UI the usable
entries and the lists of the pickers.

**Two humans at one computer (#291):** `Command::consent` carries the answer of the human who is spoken to; text form `agreed ` or `declined `
before the order (`agreed propose 0 1 7 0`). Without it every order of an audience with a human is refused (`unsupported`), and so it is outside game
mode 1. The answer takes the place of the computer player's decision, the effects are the same; gifts and ends of treaties do not touch the memory
only computer players have.

`OpenBuildScreen{seed_colony}` (text form `build-screen P COLONY`, #1031) is no order of the player either: the build screen gives it when it opens in a game with simple
battles. The original makes the design of the largest ship class afresh then (0xB4041 calls 0x56460, which draws from a generator that starts from the colony shown before; the game's own one is not touched, #1972) and leaves it in the sixth design
slot, from which item -16 is built; `<` and `>` open the screen anew. Classic and a new Remake game give it. Where the simple design holds
(`fix.design.largest_class_simple`, and a Remake game begun before #1818, see [`rule-options.md`](rule-options.md) "Running games") the screen only gives it
in the Remake when a support ship stands in the sixth slot: the simple design replaces it, without a draw. Refused (`unsupported`) else and with tactical
battles. The screen's order takes back nothing and ends no undo ([`undo.md`](undo.md)), also at another computer (#2136). In the Remake it is not given when the slot holds that very design already, and it takes the place of the screen's order
before it, in the journal and in the recording, when no other order stands between (#2137): the routine clears the whole slot first, so the design before leaves nothing behind. Whoever goes back to the replaced design (a save after a program error) has a recording up to the place before both, and the design as a change. In the Remake an order for a support ship gives the sixth slot back
afterwards, so the largest class is never a support ship; Classic keeps the original's way.

`SeeColoniesList{}` (text form `colonies-list P`, #2049) is no order of the player and changes nothing in the save: the colonies list gives it when it opens in Classic, once a turn. The
original's list leaves bytes on the stack that the computer empires' defence reads in the next turn ([`../re/ai-fleet-planner.md`](../re/ai-fleet-planner.md) section 5); the turn looks for the
order in the journal beside the save. Recordings hold games of the Remake only ([`replay.md`](replay.md)), so none has it.

`LeaveGame{to_computer, personality, objective, class_mix, theme}` (text form `leave-game P` or `leave-game P PERSONALITY OBJECTIVE MIX THEME`, #2766, S206): the person of the empire leaves a network game. Only the
computer that decides gives it, from the room; from a guest it is refused. With the four numbers a computer player goes on: they are drawn as for a new game by race, picks and difficulty (`ai_init`), from a
generator of their own, so the game's luck stays as it is. Without them the empire ends like one that has lost its last colony: its colonies and ships go, its leaders die, spies return, all treaties
with it end, nobody gets points for it, and the news of the next turn name it. Refused (`unknown_player`) for an empire no person plays.

`AnswerMod{script, answer, turn}` (text form `mod-answer P SCRIPT TURN ANSWER`, script and answer counted from 0, #2845): the person answers a question of a mod ([`scripting.md`](scripting.md) section 13). It is checked against `TurnState::mod_questions`, which the
program fills for this order alone, and refused (`not_possible`) when this person, script and turn have no open question or not so many answers; `unknown_player` for an empire no person plays. Nothing of the game moves, also no fleet follows its pilot. The program gives the answer to the
script's own lines. The turn in it keeps an answer that comes late from counting for a later question.

`TalkScene{other, opens}` (text form `talk P O 0|1`, #411) is no order of the player: the scene of two humans gives it when it opens (1) and when it changes
sides (0). It only makes the draws the original's scene makes: one when it changes sides, three or four when it opens (four where there are lists for an
exchange). With a computer player only the opening is accepted; between two humans it is refused outside game mode 1.

**Requests of other empires (#270, 2026-12-19):** `AnswerEmpire{empire, accept, take}` (text form `answer P EMPIRE 0|1 TECH`) answers the
question an empire came with after a turn; `take` is the technology the player chooses in an exchange (0 otherwise). Refusals: `not_possible`
(the empire asks nothing, or does not offer that technology). Effects per message and the replies:
[`../re/diplomacy-actions.md`](../re/diplomacy-actions.md) "Requests of other empires". The command makes the draws of the whole scene and
clears the message byte; a statement is heard with `ReadReport` kind 3 instead.

## Order type 6: the empire (2026-12-19, issue #243)

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `SetTaxRate{percent}` (text form `tax P PERCENT`) | a rate of the tax box behind the money picture ([`../re/galaxy-map.md`](../re/galaxy-map.md) "The boxes behind the panel values") | the empire plays; `bad_tax_rate` (not 0, 10, 20, 30, 40 or 50) | player +0x31; the empire's colonies and sums are recalculated at once |
| `ScrapFreighters{count}` (text form `scrap-freighters P COUNT`) | ACCEPT of the freighter box | the empire plays; `bad_freighters` (0, or more than the freighters that carry no colonists) | player +0x36 goes down, recalculation; nothing is paid back |

## Order type 7: leaders (2026-12-19, issue #247)

RE: [`../re/leaders-screen.md`](../re/leaders-screen.md) "Actions", [`../re/leaders.md`](../re/leaders.md) section 12. Code:
`sim/leader_orders.*` (the rules), `sim/src/commands_leaders.cpp` (text form, dispatch).

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `LeaderOrders{steps}`, a step = hire, pool, dismiss, assign or (Classic only, #1399) ask = the box "hire him?" was opened, with the leader record and, for assign, the ship slot or star; text `leaders P {hire L \| pool L \| dismiss L \| assign L TARGET \| ask L}...` | one whole visit of the leaders screen, sent when it is left | the empire plays; the leader serves it or waits for its answer (`bad_leader`); hire: on offer (`not_possible`) and paid for (`cannot_afford`, `bc` = missing BC); pool, assign: in service; assign: an own combat ship in service (`bad_ship`) or a star with an own colony (`bad_star`) where he does not serve yet. One refused step refuses the whole visit. No step at all = the screen was only looked at | every step as on the screen, then what leaving the screen does (pooled leaders idle, the empire recalculated) |
| `AnswerLeaderOffer{accept}`, text `leader-offer P 0\|1` | HIRE / REJECT of the popup after a turn | a leader waits (player +0x5A1), hire: paid for | hired for the cost, or on offer for 30 turns; +0x5A1 = 0xFF |
| `ChoosePicksAgain{picks}`, text `race-picks P B0 .. B30` (the 31 pick values of [`../re/new-game.md`](../re/new-game.md): government 0, 2, 4, 6, nine stat groups 0..3, the abilities 0 / 1) | ACCEPT of the screen after technology #62 (#261) | `not_possible`: the technology is known and nothing was chosen yet; `bad_picks`: clicks on the screen can lead there and the picks left are not negative | the second pick block (+0x8BE) and +0x8DD = 1; in use from the next turn on |

**One command per visit**, because the original computes travel times and recalculations from the state at opening: a leader moved away
and back in one visit travels 0 turns, in two visits 5. The screen keeps the list of steps, shows the view of a copy of the game after
each (`save::to_leaders_view_after`) and sends the list on RETURN, Escape or any key that leaves the screen.

## Order type 8: selling a building (2026-12-19, issue #245)

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `SellBuilding{colony, building}`, text `sell P COLONY BUILDING` | a click on a building of the colony screen and YES ([`../re/colony-screen.md`](../re/colony-screen.md) "Orders on the screen") | own non-outpost colony; `bad_item` (no id 1..48, or the capital); `item_not_available` (the colony has none); `already_sold` (one sale per colony and turn) | the building goes as after a battle, half of its cost is added to the treasury, the colony is recalculated; no draws |

Code: `sim/src/colony_orders.cpp`. The colony screen gives `MoveColonists`, `SendColonists` and `SellBuilding` from `app/src/colony_actions.cpp`.

## Order type 9: ship designs (#246)

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `StoreDesign{slot, design}` | BUILD of the ship design screen | empire in the game (`unknown_player`); everything else is `bad_design` with the reason in the message: Tactical Combat on, slot 0..4, a name of 1..15 characters, not only blanks (blanks at its ends are dropped), a picture of the hull class, known shield, computer, weapons and systems, arcs, shots and modifications the weapon box offers, the weapon that fits only once, no system twice or excluded by another, no shield with special 7, and the hull must hold it all | the 99 bytes of the slot, with the best drive, armour and fuel, cost, speed and stardate; no money |
| `RefitOrder::design` in `SetBuildQueue` | BUILD of the design screen for a refit | as above for the ship's own design (`bad_refit`), the hull class stays | the design goes through the empire's sixth record into the ship, like a chosen slot |

`design-fill P SLOT SPEC` is the same order given by the key that fills the free slots (`StoreDesign::filled`, #700,
[`design-fill.md`](design-fill.md)): checked and stored alike; only the journal remembers that the program made the design.

A part the slot holds already stays allowed even when the empire could not choose it now, and a modification of its weapon also with another
arc or rack, because the weapon box leaves it on without showing it (#1324). Text form: `design P SLOT SPEC` and, after
the items of `build-queue`, `refit-design SHIP OFFICER SPEC`. SPEC is one word, `hull:picture:shield:computer/weapon,count,arc,mods,shots;.../special,.../name`,
numbers of the rule tables, empty slots at the end left out, every byte of the name that is neither a letter nor a digit as `%XX`:
`design 0 2 1:9:2:1/4,3,1,2,0;14,1,16,0,5/7/Qtest%201`. The rules are in `sim/src/design_order.cpp`; the screen's working copy
(`sim::DesignEditor`) uses the same routines, so what BUILD offers the order takes. Checks: `tests/sim/design_editor_test.cpp`, the order
cases against saves of the original and the stored records of the design cases ([`../re/ship-design-screen.md`](../re/ship-design-screen.md)
"Verification").

## Order type 10: conquered people (2026-12-19, issue #264)

| Command | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `TreatConquered{colony, annihilate}`, text `conquered P COLONY 0\|1` | YES (1) or NO (0) of the question on the colony screen ([`../re/colony-screen.md`](../re/colony-screen.md) "Boxes") | own non-outpost colony; `not_possible`: its people become citizens already (+0x12F = 3), or the government (4, 5) kills nobody | +0x12F = 0 or 3, the colony is recalculated; no draws |

Code: `sim/src/colony_orders.cpp`, the question in `app/src/colony_actions.cpp`.

## The fleet orders (#248, 2026-12-19)

`sim/fleet_orders.*` (the rules and the facts behind the screens' questions), `sim/src/commands_fleet.cpp`. A list of ships must be the
empire's own ships on the map, none twice, all at one place (`no_ships`, `bad_ship`). Splitting a fleet is no order of its own: it is a
`MoveShips` with some of its ships. Originals: [`../re/fleets-screen.md`](../re/fleets-screen.md) "Orders",
[`../re/fleet-panel.md`](../re/fleet-panel.md) "Buttons".

| Command, text form | Original | Validation (refusal code) | Effect |
|---|---|---|---|
| `ScrapShips{ships}`, `scrap P SHIP...` | SCRAP of the fleets screen after its questions | the ships | gone; at a star with an own colony a quarter of the cost each and, for a ship another empire built, technologies (the only fleet order that draws random numbers); officers back to the pool |
| `RelocateShips{from, to}`, `relocate P FROM TO` | RELOCATE and two star clicks; F5 and a star; Alt+F5 | `bad_star` (start without an own colony, unexplored, black hole, guardian; goal unexplored or a black hole), `trip_refused` (a black hole between them) | star `from` sends its new ships to `to`; `to` -1 or the same star ends it; `from` -1 = every relocation of the empire, unchecked as in the original (with `fix.ui.relocate_unexplored` an unexplored star or a black hole is refused as the goal) |
| `EngageStar{star}`, `engage P STAR` | the panel's engage button | `not_possible` (no warship there or no hold mark) | the hold mark of the empire is cleared |
| `UnloadTransports{colony, ships}`, `unload P COLONY SHIP...` | the transport button | `unknown_colony`, `bad_ship` (no transport in orbit at that star) | 4 infantry per ship until the barracks are full, unloaded ships gone |
| `PortalAttack{ships}`, `portal-attack P SHIP...` | the attack button | `not_possible` (no portal), `trip_refused` | a move order to the extra star |
| `RenameShip{ship, name}`, `rename-ship P SHIP NAME` | the name field of the ship window ([`../re/ship-window.md`](../re/ship-window.md)) | `bad_ship`, `not_allowed` (empty or longer than 15 characters) | the ship's name; in the text form every byte that is neither a letter nor a digit is `%XX` |

Relocated ships leave in `sim::send_new_ships`, which `sim::finish_turn_reports` calls at the end of a turn, or after the last answer when a
ship asks to settle or another empire has a message, as the original does. With several people at one computer they leave when their owner sits down.

## What a turn state has and a save does not

A `sim::TurnState` made from a save lacks what the save does not hold. Outside a turn that was the reason for wrong trips (#1431, #1432, #1433),
so whoever makes such a state and changes the game with it fills these first:

| Field of `TurnState` | Who needs it | Filled by |
|---|---|---|
| `diplomacy.flux_state` (hyperspace flux) | the trip planner, fleets and planners of the computer players | `save::to_turn_state` itself, from the events; again before every step of a turn and every move |
| `movement_shell.nebulae` | every trip that is planned, counted or flown | `fill_nebulae`: every order (`issue_command`), the preview of a trip, exploring ships, sitting down, a change of the rules, the start of a campaign map, a goal reached in a test of the editor, a turn. This list was incomplete three times, so the program looks by itself: a trip counted without them is an error in the log and fails every test case tagged `[app]` (`tests/missing_nebulae.cpp`, #2261). A copy whose trips nobody reads (previews, the message log) says so with `nebulae_asked` |
| `economy_shell.job_memory` / `job_memory` (only without `fix.economy.job_memory`) | every calculation of a colony | `jobs_remembered`: every order, sitting down, a turn |
| `hull_names`, names of colony ship, outpost ship, transport and scout, `monster_names`, `ship_name_format*` | new designs, new ships, monsters | `fill_ship_texts`: every order, a turn, a map of a campaign. Not when sitting down: nothing is designed or built there |
| `ship_names`, `invader_names`, `prize_ship_name` | designs of the computer players and the invaders | `fill_ship_names`: a turn, answers and diplomacy (the only orders that give a computer player a technology), a map of a campaign |
| `effect_pictures`, `tactical_*`, `planet_names`, `base_names` | battles | a turn; no battle outside one |
| `council.winner`, `people_equal`, `invaders.prices`, the zoom in `map_scale` | steps of a turn | a turn; no order reads them |
| `ai_data`, `ai_needs`, `ai_strengths`, `ai_fleet_data`, `espionage.star_stat` | the computer players' planners | made by the turn itself before they are read; no order starts a planner |

Copies that are thrown away (previews, the message log after a turn) do without the nebulae: nothing of a trip is shown from them.


Each new order type: RE of the exact effect and validation (verified / hypothesis), a struct in the variant with its
text form, the checks and the effect in `commands.cpp` with rule tables, the UI wiring, unit tests, a data-gated case
from the original, and an independent test agent.
