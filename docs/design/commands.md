# Player commands: how orders reach the simulation (issue #184)

Status 2026-12-16. Design note for ADR [0005](../decisions/0005-architecture-and-determinism.md) "Commands": every
player action is a command that the simulation validates and applies; the UI, tests, replays, later AI controllers,
hotseat and network play all use the same entry point. RE of the first order type:
[`../re/build-queue.md`](../re/build-queue.md).

## The pieces

| Piece | Where | What |
|---|---|---|
| `sim::Command` | `src/sim/include/openmoo2/sim/commands.hpp` | the empire that orders (`player`) and one order (a `std::variant` of plain structs) |
| `sim::apply_command(TurnState&, const TurnRules&, const Command&)` | `src/sim/src/commands.cpp` | validates against the state and the rule tables; applies only a valid order; returns `CommandResult` (refusal code, one-sentence message with the values, BC and production for BUY) |
| text form | `sim::to_text` / `sim::parse_command` | one line per command, e.g. `buy 0 2`, `build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1` |
| `app::issue_command(Session&, const Command&)` | `src/app` | runs the command on the session's game (`to_turn_state` of the loaded save, `apply_command`, `apply_turn_state` into a copy that becomes the session's save), logs it, appends it to the journal, counts `Session::revision` up |
| journal | save sidecar, key `command` (format version 2) | `"<stardate x 10> <command text>"` per applied command, oldest first ([`save-sidecar.md`](save-sidecar.md)) |
| `--order TEXT` | command line | applies a command after `--load`, before `--turns` (headless tests, the independent test agent) |

Rules of the layer:

- **Deterministic and pure:** no I/O, no clock, no random draws (the unit tests check the generator state); the same
  state and command always give the same result. The sim does not log (ADR 0005); the app logs every command (info
  when applied, warning with the refusal code and message when refused).
- **All or nothing:** every check runs before the first write; a refused command leaves the state byte for byte
  unchanged (tested).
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

**UI wiring (2026-12-17, issue #193):** CHANGE on the colony screen and the queue text of a colonies list row open the
build screen (`ui::BuildScreen`, [`../re/build-screen.md`](../re/build-screen.md)); it edits a working copy and OK sends
`SetBuildQueue` through `app::issue_command`. BUY on the colony screen (mouse field (590,123) 38 x 22), on every row of
the colonies list and the build screen's `B` key go through `app::buy_flow`: `save::preview_buy` (the sim's
`preview_buy`, `apply_command` on a copy of the state) says what the command would do, the app shows the original's
notice box for a refusal or the question box that sends `BuyProduction` on YES. The list rebuilds its rows when
`Session::revision` changed, keeping sort and scroll position. The boxes and the build screen are compared pixel for
pixel with captures of the original (build-screen.md "Verification").

**Known gaps (follow-ups):** the animated item pictures of the build screen, REFIT / DESIGN, the next / previous colony
arrows, the ship names with a counter (the text part of the name option), the refit price of a finished refit.

## Journal

The session keeps the journal of the loaded sidecar and appends every applied command with the stardate it was given
at; every sidecar written in the session carries the whole journal. Commands are applied to the state at once, so the
save always holds their result; the journal records how the state came about (replays from an older save of the same
game, bug reports, the network log later). Size: about 30 bytes per command, a few kilobytes per hundred turns.
Classic games keep a journal too (it is not a rule option).

## Verification

- Unit tests (`tests/sim/commands_test.cpp`): text form, buying (costs, carry, refusals, nothing changed on a refusal,
  no draws), the queue rules on a hand-made state.
- Data-gated parity (`tests/sim/commands_parity_test.cpp`, `OPENMOO2_ORDER_CASES`): the original 1.31 in headless
  DOSBox loads a save, the orders are given on its screens, the game is saved right after (generator pinned) and after
  one turn; the remake loads the same save and applies the same commands. 2026-12-16, three cases (a queue edit with
  removal and reordering; queue + BUY of the spy item; queue + BUY of freighters): the whole colony table, the treasury
  and the ship table equal the original's after the orders; after the turn the ordered colony's queue, progress, carry
  and buildings and the treasury are equal, except two gaps of the turn port found here (the last completed item
  +0x123, and a finished spy refunded by the turn port, whose spy routine is not ported).

## What the next order types need

| Order | Original | Needs |
|---|---|---|
| colony jobs (move a colonist) | clicks on the pop icons of the colony screen and the colonies list | RE of the move (the pop word's job bits, the "cluster" cursor, outposts / unemployed), `SetJobs{colony, pop, job}` or a whole job list, recalculation as above; the screens' pop fields exist |
| fleet orders | galaxy map: select a fleet, click a star; planets list | RE of the order (ship mode 2, destination, trip turns), range and supply checks (`movement` port, trip planner #146), fleet selection UI, `MoveFleet{ships, star}`; the turn's movement is ported |
| research | the research box (#126, read-only) | RE of the choice (target field and application, `research_dialog_build_list`), `ChooseResearch{field, app}`, validation from the research port's list |
| ship design, refit | design screen (#175, read-only), build screen | ship record creation (mode 6), design copy, refit price (`build_refit_price`) |
| tax rate, diplomacy, espionage, leaders | their screens | RE per screen; each one a struct in the `Command` variant and a section here |

Each new order type: RE of the exact effect and validation (verified / hypothesis), a struct in the variant with its
text form, the checks and the effect in `commands.cpp` with rule tables, the UI wiring, unit tests, a data-gated case
from the original, and an independent test agent.
