# Battle forecast before an attack (#303)

Status 2026-12-22. A comfort of the Remake (switch `battle_forecast`, **off** by default, forced off in Classic). It
reads only: no rule, no draw of the game's generator and nothing in a save changes.

## Use

- **The window that asks whom to attack** shows a strip below it: one line for every side that can be attacked at this
  star, with "good chances", "an even fight", "poor chances" or "unknown".
- **The fleet panel** shows the same for the marked ships while the pointer is on a star where the player sees monsters
  or a fleet of an empire he is at war with.

The words come from 48 automatic battles: "good" from 4 of 5 won, "poor" up to 1 of 5, else "even".

## What goes in

| Side | Taken |
|---|---|
| own | the armed ships as they are (officer, damage, special devices) |
| another empire | only owner and hull class of the ships seen. The automatic battle arms every ship with its owner's best equipment, which the race report shows; officers, special devices and damage are left out |
| monsters, invaders | as they stand, without officer and damage; the strip's last line says so and speaks of the best equipment only for empires (#374) |

"Unknown" when the player sees no ship of that side or has not met the empire. Defences of a planet and the minefield of
its system are not counted and the line says so. The estimate is for the **automatic** battle; a battle fought by hand can end differently, and the
strip says "rough estimate".

## How

`sim::forecast_battle` copies the campaign tables for every run, reduces the other empire's ship records to what is
known and calls the campaign's automatic battle on the copy with a generator of its own with fixed seeds, so the same
sides give the same words. One estimate of up to eight ships took at most 17 ms on the owner's PC (40 pairs from real
saves).

| What | Where |
|---|---|
| the runs (pure) | `sim/battle_forecast.*` |
| the sides from the player's sight, the words | `app/forecast.*` |
| strips | `app/panel_extras.cpp`, `ui::TargetDialog::set_footer` |

Tests: `tests/sim/battle_forecast_test.cpp`; `tests/app/forecast_test.cpp` (real saves: needs `MOO2_LBX_DIR` and
`OPENMOO2_SCOUT_SAVES`) checks that the tables and the generator are unchanged.
