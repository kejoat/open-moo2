# Colony jobs: moving colonists between farming, industry and research (issue #184)

Status 2026-12-17. How the 1.31 colony screen moves colonists, and the command that does it
(`sim::MoveColonists`, `docs/design/commands.md`). *Verified* = observed in the running original (English 1.31, headless,
memory reads after every click and saves before / after one turn); *static* = read from the code only.

## The two clicks (verified)

A job change is two clicks, with a "carried" state in between (a screen mode flag):

1. **Pick up.** A click in a population row (the three rows at y = 62 + 30 job, x 310 to 510; the click field is the whole
   row, 30 high) takes the colonist under the pointer: the icon whose slot right edge is past the pointer, or the last icon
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
   The check per colonist: kind 9 (class 3) may only farm; kind 8 (class 4) keeps its job; the colony must hold fewer than 42
   working colonists; and nobody may be moved to farming on a planet that grows no food (colony byte +0xE0 = 0). Refusals show
   a help text and leave the colonists carried (static; the first two rules and the planet rule were not provoked live).
   A drop that finds no idle colonist left ends the carried state.

Other screens: the colonies list has pop icons in three columns per row with the same pick-up; its drop can also land on
another colony's row, which transports the colonists (settling check, confirmation and the transport messages): **not modelled** (follow-up).

## The command

`MoveColonists{colony, pop, job}` = both clicks at once: pick up colonist `pop` (index in the colony's pop list), drop on
`job`. Refusals (the sim refuses all or nothing instead of leaving the colonists carried): `bad_pop` (index past the pop
count, job above 2), `pop_locked` (kind 9 picked, kind 9 sent to a job other than farming, kind 8 sent to another job),
`no_food_here` (farming on a planet without food). The effect writes the job bits (7..8) and the working bit of the pop words
and recalculates the colony (`Ai::colony_calculation`, as for BUY). The text form is `jobs <player> <colony> <pop> <job>`.

## Parity (verified 2026-12-17)

Three orders on the start save, each given on the colony screen of the original, saved right after (generator pinned) and
after one turn; the remake applies the same command to the same save (`OPENMOO2_ORDER_CASES`, data-gated test): one
farmer pair to workers; the scientist pair to farmers; two orders in a row (both workers to scientists, then all four farmers
to workers). The whole colony table is equal after the orders and after the turn (pops, production, treasury).

## Routines (own names, `labels.csv`)

`colony_job_fields_check` (the two-click handler of the colony screen), `colony_pops_pick_up`, `colony_pops_drop`,
`colony_pops_identical`, `colony_pop_new_job`, `colony_first_idle_pop`, `colony_pop_state`, `colony_pop_under_pointer`.
