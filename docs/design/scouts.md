# Ships that explore by themselves (#301)

Status 2026-12-22. A comfort of the Remake (switch `scouts`, on by default, forced off in Classic). It changes no rule,
no random draw and nothing in a save of the original's format.

## Use

On the fleet panel or the fleets screen, mark ships and press **E**. Every marked **warship** (scouts are warships)
then explores on its own; other ships are not touched. When all marked ships explore already, E ends it.

- At once, and at the start of every turn, each exploring ship that waits at a star gets an ordinary move order to the
  unexplored star with the shortest trip (then the shortest distance, then the lower number).
- Left out: explored stars, black holes, stars out of reach, stars another own fleet or exploring ship is flying to,
  and stars the player **knows** to be dangerous: a monster or guardian he sees there, ships or colonies of an empire
  he is at war with. What he does not know plays no part, so a ship may still run into a monster.
- When a ship finds no star left, it stops exploring and a box says so (and whether guarded stars were left out). After the key it also says how many of the marked ships do explore (#1702).
- While an event keeps every ship from travelling (hyperspace flux), exploring ships wait and go on afterwards.
- Any order by hand for the ship (a move, scrapping, a refit, ...) ends the exploring.
- The fleet panel marks exploring ships with an **E** and shows a strip with their number and a button to stop.

In a hot seat game every human has their own exploring ships.

## How

Every order is a `MoveShips` command of the player through `app::issue_command`: checked by the simulation as any
other, written to the command journal; a replay needs no knowledge of this comfort. The key "send to the last
destination" keeps the player's own last destination.

| What | Where |
|---|---|
| choosing the star, known dangers (pure) | `sim/explore.*` |
| the order, the turn's pass, ending it | `app/scouts.*` |
| fleet panel mark and strip | `app/src/panel_extras.cpp`, `ui::FleetPanelHooks::footer` / `cell_mark` |
| save | `core/scouts.*`, Remake save section `xplr` ([`remake-save.md`](remake-save.md)) |

A ship is remembered by its slot in the ship table and a hash of its name. All ships of a design have one name, so the list is
cleaned at every turn end (for every empire) and after loading, also while the switch is off (#1469, #2073): a new ship in the slot of a lost one is under
construction for at least a turn and does not inherit the order.

Not built: the issue's "a guarded star asks once". Guarded stars are left out without a question; the player can send
the ship there by hand.

**What it costs** (2026-12-29, #2122, 13 empires, 254 stars, turn 200): about 7 ms a ship, before 8.5. Every ship's order is one of its own, with its undo step,
its line in the recording and its note for the others at the computer: reading the game 0.8 ms, texts 0.5, a copy 0.4, writing back 1.8 (before 4.0). About 3 ms
go to planning the ways to the unexplored stars; planning them together saves hardly anything, for the way itself is the work. Measured with the hidden test
`[.scouts-time]`.

Tests: `tests/sim/explore_test.cpp`, `tests/core/scouts_test.cpp`, `tests/ui/fleet_panel_test.cpp`,
`tests/app/scouts_test.cpp` (real saves: needs `MOO2_LBX_DIR` and `OPENMOO2_SCOUT_SAVES`).
