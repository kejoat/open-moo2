# Build lists (#295)

A Remake comfort (switch `build_lists`, on; off in Classic): the player's own named lists of buildings, put on one or
several colonies at once and, if he wants, on every new colony by themselves. **No rule changes:** a list becomes normal
`SetBuildQueue` commands, checked by the simulation and written to the journal like the build screen's own; there is no
random draw. The original's queue keeps its seven places.

## For the player

**Q** on a colony, its build screen or the colonies list opens the window of the lists; Q, or the player's own key for it, closes it (E, N and Space keep their meaning there, #2560).

| Button | Effect |
|---|---|
| USE, Enter, double click | puts the chosen list on this colony; opened from the colonies list it first asks for the colonies (one click each, ALL, NONE) |
| NEW, EDIT | the editor: a name (up to 24 bytes, umlauts and the sharp s included), all buildings on the left, the list on the right |
| DELETE | twice: the second press deletes |
| right column | which new colonies get the list by themselves: none, every, rich, poor |

- **Editor:** a click on the left adds a building (or takes it out again), a click on the right picks an entry up, the next
  click puts it there, a second click on the same entry removes it. FROM QUEUE takes what the colony has ordered and what
  waits there, without ships.
- **With the keyboard alone** (#1352): in the editor Tab goes from the name to the buildings, to the list, to the buttons and back, the arrows
  and paging keys mark a row, Space does what a click on it does; letters always go into the name. On the buttons (#2559) the arrows go
  round those that can be pressed, Enter and Space press the lit one; everywhere else, also as soon as the mouse has moved, Enter is ACCEPT. A held Space
  presses once, and a second quick one after a button does nothing. After FROM QUEUE and CLEAR, which are
  dim then, the light is on the list, or on the buildings when the list is empty. Escape puts a picked entry back first (#2556). In the
  window of the lists the arrows and paging keys choose (#2563). Where the colonies are
  chosen the arrows mark one and Space switches it, A marks all, N none.
- **A list holds** each building once and at the end trade goods or housing, if wanted. Ships and spies are not in lists:
  designs change and belong to one game.
- **Put on a colony** the list goes behind what is ordered already, but before trade goods, housing and a repeated item,
  which would never end. What stands or is ordered already is left out, also a building that a bigger one has replaced
  (`kBuildingsReplaced`, the same table as the simulation's check, #1350), and what the colony can never build (again) although nothing
  of it stands (`Ai::never_buildable`, #2283): work on the planet that is done (17, 37, 44; all three on a toxic planet, whose climate nothing changes), and under a government without morale 9, 20 and 31.
  48 waits: a planet of the star can still become asteroids.
- **The list's trade goods or housing** takes the place of the other one at the end of the queue (every new colony
  starts with trade goods), and the window's note says so. Only when the list is put on or the colony is new, never when
  waiting items come in later: an order given by hand since then stays. A repeated item is never replaced.
- **A repeated item bought this turn** stays first and keeps its mark, whatever the rule options say: the whole list waits
  and goes before it at the next turn (#932).
- **What does not fit waits:** a building not yet known, one that needs another first, everything beyond the seven places.
  At the start of every turn the program orders what has become possible, in the order of the list.
- A new list replaces what waited at the colony. The line "Nothing shall wait any more" in the window forgets it. What
  is ordered already stays.
- **A plan ends with its colony:** when the colony is conquered, destroyed or replaced, what waited there is forgotten,
  also while the comfort is off (#2073). Taking it back brings nothing back.
- **New colonies:** at most one list for each kind. "Rich" = rich and ultra-rich minerals, "poor" = poor and ultra-poor;
  they go before "every". Outposts get none; conquered colonies get none, because their buildings and orders differ. Natives who join inside
  a turn are a new colony too: the program notes it (`bwai`: `<empire> <colony> new`) and puts the list on when their
  player's turn starts, with several people for the right one, at another computer with that computer's lists. With
  the comfort off at that moment the note is dropped: the list never comes later over the player's own orders.
- The lists are kept in the settings of the program, for all games and all humans of a hot seat.

## Decisions

| Question | Decision, why |
|---|---|
| Where do lists live? | settings file: they shall serve in the next game too |
| Where does what waits live? | in the game: section `bwai` of the Remake save. A save in the original's format has no place for it, so there it is lost; the queues themselves are normal |
| When is it brought in? | after the turn, before the reports and the log are made, so a colony with something to come does not ask for orders. In a hot seat when the human takes the seat, only for his own colonies |
| Several items of the same turn | the simulation decides what is possible (`BuildScreenView::building_ids`); nothing is guessed from the technology |
| A command is refused | everything waits for the next turn, with a line in the log file |
| Build screen open | its edits are sent first, as with OK: the question about endless items before others, or the setting that deletes them (#1711); then the list; then the screen shows the new queue. Refused edits get OK's message, and the list is not put on (#1712) |

## Formats

Settings: `build_list = <none|every|rich|poor> | <items> | <name>`, one line per list, at most 30; items are building
numbers, `trade`, `housing`. Of two lines for the same kind of new colony the last one gets it. Lines that are not
understood give a warning and are skipped.

Save, section `bwai`: `<empire> <colony> <items>` or `<empire> <colony> new`, one line per colony ([`remake-save.md`](remake-save.md)).

## Code and tests

| Part | Files |
|---|---|
| lists, their lines | `core/build_lists.*`, `core/comfort_settings.*` |
| a list meets a queue | `sim/build_plan.*` (`plan_build_list`) |
| windows | `ui/build_lists_screen.*` (lists, editor, colonies) |
| orders, new colonies, what waits | `app/build_lists.*`; called from `app::end_turn`, `app::take_seat`, `app::sit_down_far`, loading a save and the colonising handlers in `app.cpp` |

Tests: `tests/core/build_lists_test.cpp`, `tests/sim/build_plan_test.cpp`, `tests/ui/build_lists_screen_test.cpp`,
`tests/save/remake_save_log_test.cpp`, `tests/app/build_lists_test.cpp` (with a real save).
