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
sorted by id in `src/sim/src/rule_options.cpp`:

- **Fixes of the original-bugs list** (endless loops L1-L8, undefined values U1-U9, logic bugs B1-B9, quirks Q1-Q5):
  `fix.research.*`, `fix.movement.endless_trip`, `fix.design.*`, `fix.ai.*`, `fix.galaxy.*`, `fix.combat.*`,
  `fix.popup.colony_ship_count`, `fix.events.victim_none`, `fix.council.candidate_unset`, `fix.ui.*`,
  `fix.specials.claimed_system_keeps_planets`, `fix.fleets.*`, `fix.colony.repeat_cancel_after_purchase`,
  `fix.turn.economy_step_first` and `fix.galaxy.home_planet_minimum` (the last two not recommended: they change
  results of play). `fix.economy.wide_counters` (Remake only in that list) is not registered.
- **Remake rule changes** (owner, open-decisions 0.1 items 1-3 and 9, so not `fix.*` as the bug list proposes for
  B6-B8): `opt.view.cloaked_ships_stay_hidden`, `opt.tech.cloak_expires_for_all_players`,
  `opt.combat.special_destroys_with_initiative`, `opt.newgame.extra_tech_age_and_cluster_size`.

**Implemented:** `fix.popup.colony_ship_count` only. With it off (Classic "None", Remake all off) the star system
popup sets `PopupOptions::colony_ship_stack_leftover` (the original's leftover number in the plural colony ship line);
on = the real count (`app.cpp`, reads the option from the session sidecar). All others are stubs (greyed in the
window, in no preset). The optional 1.40b23 start switches (no wormholes, droids ...) are not registered: undecided.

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
