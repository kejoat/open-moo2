# Rule options: registry, presets, Rules window (issues #165, #156)

Status 2026-12-16. Decisions: ADR [0006](../decisions/0006-rule-set-and-options.md) (two modes, bug-fix menu, option
naming), [`open-decisions.md`](open-decisions.md) sections 0 and 0.1. Code: `src/sim/include/openmoo2/sim/rule_options.hpp`
(registry, presets, validation), `src/ui/include/openmoo2/ui/rules_screen.hpp` (the window), `src/app/src/new_game.cpp`
(the flow). Tests: `tests/sim/rule_options_test.cpp`, `tests/ui/rules_screen_test.cpp`, the vanilla guarantee in
`tests/content/rule_root_test.cpp`.

## Model

- An **option** is a named switch, off by default; "off" is exactly the original 1.31 behaviour. Ids:
  `fix.<area>.<name>` (fix of an unintended bug; Classic and Remake) and `opt.<area>.<name>` (rule change or
  enhancement; Remake only). Words are `[a-z0-9-]`, one dot between the three parts.
- Fields of `RuleOptionDef`: id, kind, `recommended`, `implemented`, name and help text in English and German (the help
  starts with the 1.31 behaviour, then says what the option changes).
  - `recommended` (fixes): Classic "Recommended" contains the implemented fixes that do not change the gameplay. In
    Remake, "Recommended" is every implemented option minus the owner's removals (none yet), so the flag is not read.
  - `implemented = false` marks a **stub**: listed (greyed, "not yet implemented") but it cannot be enabled,
    `validate_rule_options` rejects it and no preset contains it. Set it to true only when the Classic behaviour it
    changes is verified in the running original and the rule is written (ADR 0006).
- **Presets:** Classic None / All / Recommended (default Recommended); Remake None / Recommended (default) / Custom
  ("All" equals Recommended until the owner removes something, so it is not offered). Custom = any other set.
  `detect_preset` names the preset a set equals.
- **Chosen only before a game starts** (open-decisions A5): the Rules window is a step of the new-game flow
  (options screen -> Rules window -> race selection). The set is stored as `option` lines in the save sidecar
  ([`save-sidecar.md`](save-sidecar.md)); a game with any option on is shown as "modified rules". Classic sidecars may
  hold `fix.*` options only.
- **Vanilla guarantee:** options change no rule table; the sidecar's `rules-hash` is the hash of the rule set. With no
  option on (Classic "None", Remake all off) the game uses the Classic rule set unchanged, so the hash is the vanilla
  hash and the original-parity tests run with "None". The registry code that implements an option must therefore
  guard its change behind the option and leave the "off" path untouched.

## The registry

Ids use `[a-z0-9_-]` words as in [`../re/original-bugs.md`](../re/original-bugs.md) section 4 (the source of the
`fix.*` list and the proposed Recommended flags; the flags stay proposals until the owner decides). 37 entries today,
sorted by id in `src/sim/src/rule_options.cpp` (45 with the map generator options below):

- **Fixes of the original-bugs list** (endless loops L1-L8, undefined values U1-U9, logic bugs B1-B9, quirks Q1-Q5):
  `fix.research.*`, `fix.movement.endless_trip`, `fix.design.*`, `fix.ai.*`, `fix.galaxy.*`, `fix.combat.*`,
  `fix.popup.colony_ship_count`, `fix.events.victim_none`, `fix.council.candidate_unset`, `fix.ui.*`,
  `fix.specials.claimed_system_keeps_planets`, `fix.fleets.*`, `fix.colony.repeat_cancel_after_purchase`,
  `fix.turn.economy_step_first` and `fix.galaxy.home_planet_minimum` (the last two not recommended: they change
  results of play). `fix.economy.wide_counters` (Remake only in that list) is not registered.
- **Remake rule changes** (owner, open-decisions 0.1 items 1-3 and 9, so not `fix.*` as the bug list proposes for
  B6-B8): `opt.view.cloaked_ships_stay_hidden`, `opt.tech.cloak_expires_for_all_players`,
  `opt.combat.special_destroys_with_initiative`, `opt.newgame.extra_tech_age_and_cluster_size`.

## Map generator options (`opt.galaxy.*`, issue #169)

Remake only, off by default, **in no preset** (they are game setup, not enhancements: Remake "Recommended" takes every
fix plus the options whose `recommended` flag is set, and these have it clear), fixed before the game starts in the
Rules window ("Rule changes" page) and stored in the save sidecar like any option. Code: `GalaxyOptions` in
`src/sim/include/openmoo2/sim/galaxy_generator.hpp` (a member of `GalaxySettings`), applied in
`src/sim/src/galaxy_generator.cpp`; `galaxy_options_from(ids)` maps the enabled ids, `app/src/new_game.cpp` passes the
session's list. With all off the generator is the 1.31 one exactly (same draws, same order; the parity tests and the
vanilla guarantee run with that). An option that is on removes or adds draws, so the galaxy of a seed differs from
the same seed without it: that is intended and not a parity matter.

| Id | Effect (1.31 behaviour first) | How |
|---|---|---|
| `opt.galaxy.no_black_holes` | black hole stars appear in every galaxy; none | the class weight of the black hole is 0 for every class pick (also the home re-rolls) |
| `opt.galaxy.no_nebulae` | up to four nebulae; none | the nebula count is 0 (no draw), so the nebula steps and the black-hole-in-nebula step do nothing |
| `opt.galaxy.no_orion` | star 0 is the Orion system with its guardian; no Orion system, star 0 stays an ordinary star | the Orion step is skipped (no draws, no guardian ship). The council Orion bonus and the Orion score are not adapted yet: they read star 0's planet |
| `opt.galaxy.no_space_monsters` | the difficulty rolls space monsters; none | the monster count is not increased (the rolls stay) |
| `opt.galaxy.no_splinter_worlds` | planets with a splinter colony special; none | the special is excluded from the weighted pick (also for monster-guarded planets) |
| `opt.galaxy.no_wormholes` | wormhole pairs; none | the wormhole special is excluded from the pick, so none is counted or placed |
| `opt.galaxy.rich_neighbour_planet` | the planet that a home is guaranteed within 4 parsecs can be small and poor; its first planet becomes at least large and mineral rich | after the neighbour step (found or created), the nearest non-home star with a planet within 4 parsecs gets size >= large, minerals >= rich, gravity and farms from the tables; no draws |
| `opt.galaxy.richer_home_systems` | a home system gets planets in at most 3 attempts (can end with 2); attempts continue until it has 4 planets | the attempt loop of the home planet step runs until 4 planets exist (bounded at 60 attempts) |

The first six are the 1.40b23 start switches ("no wormholes / black holes / nebulae / Orion / splinter worlds", plus the
monster switch of the community map generator list) re-derived from our own generator model; the last two are
modelled on its "stronger neighbour planets" and "home planets 2-5" switches in a simplified form (one option each;
values other than "4 planets" and the four separate strength switches are not offered). **Extending to larger
galaxies and more players (#163):** more options are further fields of `GalaxyOptions` and entries
`opt.galaxy.<name>`; numeric choices (star count, player count) are not boolean options and will be new-game settings
next to galaxy size, handled in `NewGameSettings`/`GalaxyRules` (the size table is data), not here.
Tests: `tests/sim/galaxy_generator_test.cpp` ("galaxy options: ..."), one per option on synthetic seeds, each also
proving that the feature exists without the option; `tests/sim/rule_options_test.cpp`.

**Implemented:** `fix.popup.colony_ship_count`, the eight `opt.galaxy.*` options and the two fixes of the tactical
battle `fix.combat.explosion_draws` and `fix.combat.screen_independent_rules` (`sim::TacticalOptions`,
[`../re/original-bugs.md`](../re/original-bugs.md) Q8, Q9; not recommended: they change battle results). With it off (Classic "None", Remake all off) the star system
popup sets `PopupOptions::colony_ship_stack_leftover` (the original's leftover number in the plural colony ship line);
on = the real count (`app.cpp`, reads the option from the session sidecar). All others are stubs (greyed in the
window, in no preset). The other optional 1.40b23 start switches (droids, no housing, no reports, no scanning, race points 10-14) are not registered: undecided.

## How to add an option

1. Add an entry to `kRegistry` in `src/sim/src/rule_options.cpp`, **sorted by id** (the test checks id syntax, order,
   uniqueness and the four texts) and bump the array size. Start with `implemented = false`.
2. Verify the Classic behaviour in the running original (skill `moo2`, `original/README.md`), then write the rule in
   the sim layer behind `if (options.has(id))`-style guard with "off" unchanged, add a unit test for on and off, set
   `implemented = true`.
3. Decide `recommended` (does the fix change the gameplay of a game played without the bug?) and tell the owner; the
   owner may move any option.
4. Update the table above and, for a mode-specific change, `docs/decisions/0006` only if the decision changes.

## The Rules window

Remake-only screen, so there is no original picture to match: see [`ui-screens.md`](ui-screens.md) "Remake-only
screens". Parts: preset row, tabs "Bug fixes" and (Remake only) "Rule changes", the list with a checkbox per option,
a help panel under the list (hovered or selected row; English text for now: the program has no language switch yet and
the original's fonts have no umlauts), a status line ("Original 1.31 rules" or "Modified rules: N option(s) on"),
Back and Accept. Keys: Up/Down select, Space toggles, Tab switches the page, Enter accepts, Escape goes back.

Not done yet: remembering the last choice between games (open-decisions A1 wording), German texts in the window, a
"changes gameplay" hint beyond the Classic list tag, scrolling beyond 11 rows with the mouse.
