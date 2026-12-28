# Colony jobs: moving colonists between farming, industry and research (issue #184)

Status 2026-12-17. How the 1.31 colony screen moves colonists, and the command that does it
(`sim::MoveColonists`, `docs/design/commands.md`). *Verified* = observed in the running original (English 1.31, headless,
memory reads after every click and saves before / after one turn); *static* = read from the code only.

## The two clicks (verified)

A job change is two clicks, with a "carried" state in between (a screen mode flag):

1. **Pick up.** A click in a population row (the three rows at y = 62 + 30 job, x 310 to 510; the click field is the whole
   row, 30 high) takes the colonist under the pointer: the first icon whose slot ends at or right of the pointer (310 + pitch x (k + 1) >= x: the pixel where a slot ends is still his, *verified* 2026-12-28, a recorded click, #1974), or the last icon
   when the pointer is right of them all. A row without colonists does nothing. The colonist *and every identical colonist
   after it in the pop list* lose their working bit (`0x200`): same job, same class (kind 9 / kind 8 / other), same race
   nibble, same origin bit (`0x400`); identical colonists *before* it stay. A colonist of kind 9 cannot be picked up (the
   screen shows a help text). The colony is recalculated: the picked colonists produce nothing, so the readouts fall at once.
   Verified: farmers 0..3 of a colony, click on the third icon: pops 2 and 3 lose the working bit, food 8 -> 4.
2. **Drop.** A click in any of the three rows (job 0 farmers, 1 workers, 2 scientists) sends **every** colonist of the colony
   that does not work (the carried ones and any that were idle before) to that job:
   - a colonist that already has the job just works again (no change; clicking the row it came from undoes the pick-up);
   - otherwise the colonist takes the job if the new-job check allows it, and the colony is recalculated (verified: the two
     farmers dropped on the workers row became workers, industry 6 -> 9).
   The check per colonist: kind 9 (class 3) may only farm; kind 8 (class 4) keeps its job; the row must hold fewer than 42
   working colonists; farmers also need a free field (colony byte +0xE0 = number of fields, 0 = no farming). They are checked one after
   the other: the first who is refused stops the drop, those before him work in the new job, he and the others stay in
   hand under a box with the reason (static; picking up a kind 9 colonist is verified 2026-12-19).
   A drop that finds no idle colonist left ends the carried state.

## Sending colonists to another colony (#251)

Colonists in hand on the colonies list can be put down in another row: on a job cell (they arrive with that job) or on the
name (they keep their job). To another star that takes five freighters per colonist. *Verified* = seen live, with the order's bytes equal.

Checks in this order; the first that fits ends the order with a box (E string numbers):

| Check | Text |
|---|---|
| the colony belongs to somebody else | 0x211 |
| the star they leave is blockaded | 0x207 |
| an event holds the star they leave (code 25), or a plague rages where they live (16) | 0xE4 |
| the target is an outpost | 0x1FD |
| the last colonist would leave | 0x241 *verified* |
| a conquered colonist (bit 0x400), restful or not | 0x20E *verified* |
| fewer freighters than 5 for every colonist under way and this one (all of the empire count, also those that carry food: 0xFEE4C, *read* 2026-12-28) | 0x184 *verified* |
| 25 transports are under way | 0x24D |

A blockade of the **goal** refuses nothing, it is one more line of the report (0x84); an event at the goal's star is not told at all, and
who arrives while it lasts is lost ([`turn-sequence.md`](turn-sequence.md) section 8, step 33) (*static*, 0xFEE4C and 0xB9E94 read again 2026-12-24, #927).

Job refusals of a drop (0xBA5DA, *verified (oracle)* 2026-12-27: people, kind 8 and kind 9 from every job to every job, fields full, one free, none): 0x20A (kind 9 shall do anything but farm),
0x20C (kind 8 shall change its job), 0x187 (no free field, *verified* 2026-12-24 also in the running game; 42 in the row: only read); picking up kind 9: 0x17E
(*verified*). Then a question when the target is full or cannot feed them (0x209, 0x205, 0x203, 0x206, 0x204); NO gives the box
0xFE / 0xFD / 0xFC. Boxes for a refusal have the title 0x1D6, the report 0x1D5 with the texts 0x1D1 + 0x84 + 0x83 and
the turns under way. Within one star the colonists move at once, the report still says "0 turns" (a quirk of the original).
When a later colonist is refused, the report about those who left says "0 turns" as well and leaves out the blockade (*static*, original-bugs R146).

A transport is one of 25 four-byte records of the empire (count +0x40, records from +0x42, freighters owned +0x36, free ones +0x38);
`sim::send_colonists` writes them like the original.

The colony screen sends them through its system panel or its box with the colonies ([`colony-screen.md`](colony-screen.md) "Orders on the screen", #245).

**A quirk (#651):** the job test of colonists put down in another row reads the fields of the colony they *leave*: without fields there they cannot
become farmers of a world that has some, and the other way round farmers are accepted for a world without fields (*verified* 2026-12-24, the whole
routine in the oracle on a save of a recorded game).

In the original the colonists in hand are idle in the game state; the remake keeps them only in the screen (a copy of the game without their work is
shown) and gives one order when they are put down, so leaving the screen needs no clean-up. The order names a place in the list, and a sale may mix the
list meanwhile (building 15): the screen then looks for the same number of like colonists again (`save::last_colonists_like`, #1473).

## The command

`MoveColonists{colony, pop, job}` = both clicks at once: pick up colonist `pop` (index in the colony's pop list), drop on
`job`. When only some can take the job, they do and `CommandResult::rest` says why the others cannot (the screen keeps those in hand); the order
is refused when nobody can: `bad_pop` (index past the pop
count, job above 2), `pop_locked` (kind 9 picked, kind 9 sent to a job other than farming, kind 8 sent to another job),
`no_food_here` (farming on a planet without food), `job_full` (42 in the row, or no free field). The effect writes the job bits (7..8) and the working bit of the pop words
and recalculates the colony (`Ai::colony_calculation`, as for BUY). The text form is `jobs <player> <colony> <pop> <job>`.

`SendColonists{colony, pop, target, job, count}` = pick up and put down in another colony; job -1 keeps the jobs. The text form is
`send <player> <colony> <pop> <target> <job> <count>`. The questions are asked by the screen before the order.

## Parity (verified 2026-12-17)

Three orders on the start save, each given on the colony screen of the original, saved right after (generator pinned) and
after one turn; the remake applies the same command to the same save (`OPENMOO2_ORDER_CASES`, data-gated test): one
farmer pair to workers; the scientist pair to farmers; two orders in a row (both workers to scientists, then all four farmers
to workers). The whole colony table is equal after the orders and after the turn (pops, production, treasury).

## Routines (own names, `labels.csv`)

`colony_job_fields_check` (the two-click handler of the colony screen), `colony_pops_pick_up`, `colony_pops_drop`,
`colony_pops_identical`, `colony_pop_new_job`, `colony_first_idle_pop`, `colony_pop_state`, `colony_pop_under_pointer`.
