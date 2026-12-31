# Rule options: registry, presets, Rules window (issues #165, #156)

Status 2026-12-19. Decisions: ADR [0006](../decisions/0006-rule-set-and-options.md) (two modes, bug-fix menu, option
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
    Remake, "Recommended" is every implemented fix without the ones held back (`kHeldBack` in `rule_options.cpp`, each with its
    reason; the list there is the only one: the website's pages take names and number from the register, which
    `check_fix_register.py` holds to it, and the help of each of these switches says that it is not recommended) plus the options with the flag.
  - `implemented = false` marks a **stub**: listed (greyed, "not yet implemented") but it cannot be enabled,
    `validate_rule_options` rejects it and no preset contains it. Set it to true only when the Classic behaviour it
    changes is verified in the running original and the rule is written (ADR 0006).
  - `remake_always` (#1030): the Remake did what the switch does before the switch existed; it was made because Classic got the
    original's way. See "Running games" below.
- **Presets:** Classic None / All / Recommended (default Recommended); Remake None / Recommended (default) / Custom
  ("All" is not offered: beside the fixes held back it would switch on every option, and many options exclude each other). Custom = any other set.
  `detect_preset` names the preset a set equals.
- **Chosen before a game starts** (open-decisions A5): the Rules window is a step of the new-game flow; in a running game of the
  Remake the harmless ones can be changed (S130, "Rules of a running game" below)
  (options screen -> Rules window -> race selection). The set is stored as `option` lines in the save sidecar
  ([`save-sidecar.md`](save-sidecar.md)); a game with any option on is shown as "modified rules". Classic sidecars may
  hold `fix.*` options only.
- **Vanilla guarantee:** options change no rule table; the sidecar's `rules-hash` is the hash of the rule set. With no
  option on (Classic "None", Remake all off) the game uses the Classic rule set unchanged, so the hash is the vanilla
  hash and the original-parity tests run with "None". The registry code that implements an option must therefore
  guard its change behind the option and leave the "off" path untouched.

## One way to the rules, and the numbers of mods

`app::play_rules(session)` gives the rules of the running game, `app::new_game_rules(session)` those of a game that is being set up, `app::race_rules` and
`app::new_game_race_rules` the costs of the race picks. Since #158 the tables belong to the **game**, too: the lines `Sidecar::rule_changes` (from mods or a
save) are laid over the program's tables once and kept, then the switches come on top. `rules_identity(session)` is the number of the rules a save or a recording
notes. Without changed numbers everything is the same object as before.

## The registry

Ids use `[a-z0-9_-]` words. Why each repair exists, what is right, its default and its history stand in the register of
all bug fixes ([`fix-register.md`](fix-register.md)); this file says how the switches work in the code. 276 entries today,
sorted by id in `src/sim/src/rule_options.cpp` (map generator options below included). **A switch without any effect on
a game is not offered** (#239): ten entries for places no state of a game reaches, or that the remake does not show, were
taken out ([`../re/original-bugs.md`](../re/original-bugs.md) 2.4 says why); a remembered choice drops them. `fix.events.arrival_without_zoom` repairs something only
Classic does (#1233), so only Classic offers it (`classic_only`); in settings, saves, recordings and campaigns of the Remake it is left out without a word.
Still offered without an effect: the structural ids of 1.40b23 in the last row of "Implemented fixes" (an open point).

- **Fixes of the original-bugs list** (endless loops, undefined values, logic bugs, quirks):
  `fix.research.*`, `fix.design.*`, `fix.ai.*`, `fix.galaxy.*`, `fix.combat.*`, `fix.newgame.advanced_start_lists`,
  `fix.popup.colony_numbers`, `fix.popup.colony_ship_count`, `fix.popup.freighter_box`, `fix.ui.*`,
  `fix.specials.claimed_system_keeps_planets`, `fix.fleets.*`, `fix.colony.repeat_cancel_after_purchase`,
  `fix.turn.economy_step_first` and `fix.galaxy.home_planet_minimum`. Which fix is in Classic's "Recommended" says its row, and in
  the code the flag `recommended`; in the Remake every fix is in "Recommended" but those held back (`kHeldBack`). `fix.economy.wide_counters` (Remake only in that list) is not registered.
- **Remake rule changes** (owner, open-decisions 0.1 items 1-3 and 9, so not `fix.*` as the bug list proposes for
  B6-B8): `opt.view.cloaked_ships_stay_hidden`, `opt.tech.cloak_expires_for_all_players`,
  `opt.combat.special_destroys_with_initiative`; the former `opt.newgame.extra_tech_age_and_cluster_size` is now two
  options, `opt.newgame.post_warp_start` and `opt.galaxy.star_cluster` (below).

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
| `opt.galaxy.half_stars`, `opt.galaxy.three_quarter_stars` | 20, 36, 54 or 71 stars; half or three quarters of them on the same map, for fewer empires (#1693) | `galaxy_dimensions` (`GalaxyOptions::stars_percent`), a smaller grid; ways longer than the original's 8 parsecs are allowed only after 100 maps in vain; a save of the original can hold the galaxy |
| `opt.galaxy.quarter_more_stars`, `opt.galaxy.half_more_stars`, `opt.galaxy.three_quarters_more_stars`, `opt.galaxy.double_stars`, `opt.galaxy.triple_stars` | the same on maps up to 1518 x 1200; 1.25, 1.5, 1.75, 2 or 3 times the stars on maps 1.1, 1.2, 1.3, 1.4 or 1.8 times as wide and high, the map shown whole at a smaller scale (#163, #435, #1693); one number of stars at most | `galaxy_dimensions`: the size row's stars, extents, whole-map scale and planet limit times the step, a wider grid, placement at the row's scale; more star and planet slots, so the game is Remake-save only ([`large-galaxies.md`](large-galaxies.md)) |
| `opt.galaxy.shape_16_9`, `opt.galaxy.shape_21_9`, `opt.galaxy.shape_32_9` | the map is about as wide as high (1.27 : 1); 1.44, 1.96 or 3.06 times the stars and the room, at most 254 stars (#1430), in the form of the window (#1683); one of the three at most | `galaxy_dimensions` (`widen`, `fit_window`), after all other options; more star slots than the original's table, so Remake-save only ([`large-galaxies.md`](large-galaxies.md)) |
| `opt.galaxy.wide`, `opt.galaxy.wide_21_9`, `opt.galaxy.wide_32_9` | the wide shapes until 2026-12-26 (#432, #1083): the original's number of stars on a map 6/5, 7/5 or 7/4 as wide and as much lower | no longer offered (`sim::earlier_shape`, `GalaxyOptions::shape_same_stars`); games and campaigns that name them keep them |
| `opt.galaxy.no_black_holes` | black hole stars appear in every galaxy; none | the class weight of the black hole is 0 for every class pick (also the home re-rolls) |
| `opt.galaxy.no_nebulae` | up to four nebulae; none | the nebula count is 0 (no draw), so the nebula steps and the black-hole-in-nebula step do nothing |
| `opt.galaxy.no_orion` | star 0 is the Orion system with its guardian; no Orion system, star 0 stays an ordinary star | the Orion step is skipped (no draws, no guardian ship). The council Orion bonus and the Orion score do not apply either (`CouncilRules::no_orion`, `EndgameRules::no_orion`, #197) |
| `opt.galaxy.no_space_monsters` | the difficulty rolls space monsters; none | the monster count is not increased (the rolls stay) |
| `opt.galaxy.no_splinter_worlds` | planets with a splinter colony special; none | the special is excluded from the weighted pick (also for monster-guarded planets) |
| `opt.galaxy.no_wormholes` | wormhole pairs; none | the wormhole special is excluded from the pick, so none is counted or placed |
| `opt.galaxy.star_cluster` | every size has its own map; the stars of the chosen size stand on the map of the next smaller size (small stays) | `galaxy_dimensions`: extents and whole-map scale of the smaller row, placement at three quarters of its scale, the map constants follow the extents. Huge gives the numbers of 1.40b23's "cluster" size (71 stars, scale 15 / 20). Combines with the star steps and the shapes |
| `opt.galaxy.rich_neighbour_planet` | the planet that a home is guaranteed within 4 parsecs can be small and poor; its first planet becomes at least large and mineral rich | after the neighbour step (found or created), the nearest non-home star with a planet within 4 parsecs gets size >= large, minerals >= rich, gravity and farms from the tables; no draws. With `fix.galaxy.neighbour_promise` the improved planet is one that can be settled (below) |
| `opt.galaxy.richer_home_systems` | a home system gets planets in at most 3 attempts (can end with 1, the home planet); attempts continue until it has 4 planets | the attempt loop of the home planet step runs until 4 planets exist (bounded at 60 attempts) |

The six `opt.galaxy.no_*` switches are the 1.40b23 start switches ("no wormholes / black holes / nebulae / Orion / splinter worlds", plus the
monster switch of the community map generator list) re-derived from our own generator model; the last two are
modelled on its "stronger neighbour planets" and "home planets 2-5" switches in a simplified form (one option each, for four and
five home planets; other values and the four separate strength switches are not offered). The star steps are
step 1 of larger galaxies (#163, [`large-galaxies.md`](large-galaxies.md)); its sizes are code constants next to the
option, so the vanilla rule set stays unchanged. The number of empires is not a boolean option:
it is a new-game setting ([`more-empires.md`](more-empires.md), section 4.6).
Tests: `tests/sim/galaxy_generator_test.cpp` ("galaxy options: ..."), one per option on synthetic seeds, each also
proving that the feature exists without the option; `tests/sim/rule_options_test.cpp`; `tests/save/large_galaxy_test.cpp`
for the star steps and `wide` (sizes, lanes, a 20-turn game, the Remake save round trip).

**Stepped settings** (#169, #1693 to #1698, [`map-generator-options.md`](map-generator-options.md)): eleven settings with two to eight
steps each (planets, planet size, minerals, climates, special finds, no space monsters, space monsters, home systems, home distance, number of stars, shape).
Every step other than the original's is an `opt.galaxy.*` id of the registry; the steps of one setting exclude each other
(`validate_rule_options` rejects two). **A setting is one row** with the chosen step at the right, in the Rules window and in the window behind its "Galaxy" button
(`has_rule_line` is true for its first id only, so every count of rules counts it once); a click takes the next step. `opt.galaxy.no_space_monsters` is a setting with only on and off, an
ordinary switch in the Rules window; while it is on, the row of the monsters is dimmed and keeps its step.

**`opt.newgame.post_warp_start`** (Remake only, in no preset): at an *average* start every empire also knows the
technologies up to 250 research points but one (app 66, field 4: the list taken from 1.40b23 lacks it), 5 of those it adds only with Tactical Combat on, and four research fields get the state
1.40b23 gives them ([`../re/fixes-140b23.md`](../re/fixes-140b23.md), appendix). Code: `post_warp()` in
`src/save/src/new_game_state.cpp`, after the start fleets; the ship designs are then made once more. No effect on the
other two levels.

**`opt.newgame.room_for_ships`** (Remake only, on in "Recommended"; decision S152, #1382): a new game that no save of the
original can hold (72 stars or more, 25, 35, 45 or 67 stars, more than 256 planets, another shape, more than eight empires) gets 2000 ship records and a colony record
for every planet record, and the last free ship records go round all living empires. The switch is read once, when the
tables are made (`NewGameStateInput::room_for_ships`); after that the size of the tables says it, so it means nothing in a
running game. Why only in these games: [`large-galaxies.md`](large-galaxies.md).

**Implemented:** every entry. The battle fixes act through
`sim::TacticalOptions` (`fix.combat.explosion_draws`, `fix.combat.screen_independent_rules`,
`fix.combat.immobile_ship_end`, `fix.combat.fast_ships_without_drive` and most of "Repairs of movement, boarding and display" below; [`../re/original-bugs.md`](../re/original-bugs.md) Q8, Q9, L10, Q21; only
`fix.combat.immobile_ship_end` and `fix.combat.battle_signs` are in Classic "Recommended"). With `fix.popup.colony_ship_count` off (Classic "None", Remake all off) the star system
popup sets `PopupOptions::colony_ship_stack_leftover` (the original's leftover number in the plural colony ship line);
on = the real count (`app.cpp`, reads the option from the session sidecar). A stub (none today)
would be greyed in the window and in no preset. The other optional 1.40b23 start switches (droids, no housing, no reports, no scanning, race points 10-14) are not registered: undecided.

## Repairs of damage and special weapons (#744 to #765)

What 1.31 does and how it was checked: [`../re/original-bugs.md`](../re/original-bugs.md) 2.6. Code: `sim::DamageFixes` (`damage_fixes.hpp`), one flag for each switch, in
`CombatRules::fixes`; the work is done in `combat_damage_fixes.cpp` (records) and `tactical_damage_fixes.cpp` (map). Tests: `tests/sim/damage_fixes_test.cpp`, each without and with
the switch. All but `opt.combat.one_shot_each` are on in the Remake's "Recommended" (that one is an option and off there: in 100 battles of one large ship with four trap weapons against two others the side with two won 26 without and 0 with it): for six of them the help, the manual or the original's own code for the same thing elsewhere
states the rule, for the other four it is our judgement (`basis` in the register says which). None is in Classic's, because
all change what happens in a battle. Only `fix.combat.missile_field_share` changes how many random numbers a step takes, and `fix.combat.hidden_ship_untouchable` takes none for a ship it
leaves out; after a repaired result a battle goes on differently, of course.

| Id | With the fix | Computer player |
|---|---|---|
| `fix.combat.broken_cloak` | the cloak state goes to 0 when special 6 or 23 breaks and none of the two works any more; the defence value follows at the next round, as after a shot | sees the ship as every other |
| `fix.combat.captured_carrier_fighters` | targets, weapons, hit points and defence of a stack go by the side of the stack, not by the present owner of its launcher; a stack goes home only to a launcher of its own side and never takes its own launcher as an enemy, because that target means "home"; boarding fighters attack for the side of the stack | rates such stacks by the same side |
| `fix.combat.defence_range_at_moment` | while a ship flies, its record holds the cell where it is during the shots of 0x36ed1, and the old cell afterwards; so also for a missile or fighter that reaches it in flight, for its point defence and shield side (#1828) | its own fire uses the same rule; it does not plan its flights by it, as in 1.31 |
| `fix.combat.fighter_aim_point` | no half hit radius is added to the x of the aim point; the reach of the launch from the right gets one square shorter | the same flight |
| `fix.combat.fighter_beam_maximum` | min(damage, maximum) after the formula of 0x3ad57, as the beams of ships have it | reckoned with the maximum already in 1.31 |
| `fix.combat.fighters_reload` | the slot keeps its units; the number of fighters in it is kept beside the record (`CombatState::fighters_aboard`) and the next stack has that many. While loaded bays are not full, the weapon list, the target's list of the wide panel and the window of SCAN write "5/12" instead of "x1" (`hangar_load`, #1152). The planet slot gets full bays every tenth round, as before | rates a slot by the fighters in it |
| `fix.combat.frozen_ship_out` | boarding: refusal `board_frozen`; specials 28, 37 and 38 of a frozen ship are not asked; the units of weapons 32 and 37 are counted over all slots before a victim goes free | never boarded such ships; its retreat and its missiles go by the same devices |
| `fix.combat.hidden_ship_untouchable` | boarding: refusal `board_hidden`; the blast 0xade18 leaves out ships in cloak state 4, so it also draws no numbers for them | never boarded such ships; it does not count them when it judges an area weapon |
| `fix.combat.missile_field_share` | one draw `rnd(100) <= 50` for each unit that arrives; 1.31 stops drawing at the shrinking count. This repair takes more draws than 1.31 | did not think about the field in 1.31 and does not now |
| `opt.combat.one_shot_each` | weapons 37 and 38 take one unit off the loaded shots, as weapon 32 does; 38 does the damage of one unit for each shot. A bombardment fires all units, as nobody aims again there | its loop asks the slot again until its shots are gone, so it takes a new target for each |
| `fix.combat.repaired_parts_work` | after a repair: units of a slot = points / points of a unit, rounded up, when it got points; the damaged bit goes when all points are there; the full shield strength is worked out again when it was 0. End of battle: the units of the design. A device that was broken before the battle has no points in it: damage and repair skip it when they look for the slot of a device (1.31 counts it and marks the wrong one) | its estimates read the same records |
| `fix.combat.strong_volleys` | all sums of damage in the plans go through `TacticalBattle::volley`: without the switch the low 16 bits with a sign, with it the whole number; the worth of a target is worked out in 64 bits (#2034). Sums from -32,768 to 32,767 give the same results as without it; a product below zero (weapon 38 at a planet with shield building 23, Q15) stays the unsigned 32 bits of 1.31, else the ship would have no target | target, role, retreat, overkill, worth of a missile stack, strength and mode of a side. AUTO of a person uses the same plans |
| `fix.combat.keep_target` | the target a ship had, and that of its fleet, count ten and five times in full (`TacticalBattle::favoured`); without the switch at most 60,000 (#2299). Differs only when another enemy is worth more than 60,000. On in new games of the Remake (S180), off in Classic. Measured (`tests/sim/keep_target_battles_test.cpp`): no difference in 600 whole games; in battles of the computer's own designs at most 2 in 100 go another way and no more are won; equal fleets of 6 or 12 of the largest hulls full of the best missiles, which only a person builds: the side with it wins 60 or 84 of 100 instead of 50 | the target of each weapon in the plans 1 and 3; the others do not ask for the target before. AUTO of a person uses the same plans |

`fix.combat.screen_independent_rules` also covers the speed setting of the animations since #744: ships, stacks and launches always go in the small steps of the normal speed; at the faster
speed the screen is told only every sixth step of a flight, every third of a launch and every second picture of a blast, so it looks as fast as before.

## Two rules the owner chose for battles (#730, #737)

Both on in the Remake's "Recommended", off in Classic, where the menu of the bug fixes offers them. Code: `Combat::initiative` (`CombatRules::fix_initiative_fraction`) and
`TacticalOptions::defence_off`. Tests: `tests/sim/battle_order_fixes_test.cpp`. The Remake copied the original in both before, so neither has `remake_always`.

| Id | With the fix | Computer player |
|---|---|---|
| `fix.combat.initiative_fraction` | the turn order is sorted by 10 x speed + beam attack instead of speed + attack / 10, truncated; equal values come in the order the original's sort leaves them. Only with ship initiative | its ships stand in the same list; nothing else uses the value, no choice of a computer player and no quick battle |
| `fix.combat.point_defence_off` | clicks on a weapon: on (1), held for one volley (0, point defence still fires), completely off (-2, `kWeaponShut`), on. The original's "off" (-1) is not reached by a click any more | plays as before: it uses -1 as a note during its turn. "Completely off" counts only while a person steers the ship. Under AUTO, or when a computer player has taken it, the ship defends itself as in the original (all but the area weapon, which stays silent while it is off), and at the end of its turn all its weapons are on again |

## Four choices of the owner for battles (#731, #739, #756, #760)

Off at first, so every game goes on as it was. The three `opt.*` rules are Remake only, Classic refuses them; `fix.invaders.home_fighters` (S136) is offered in both modes and held back from every
"Recommended". Tests: `tests/sim/battle_rules_test.cpp`, `tests/sim/tactical_home_test.cpp`, each also without the switch. The automatic battle (Tactical Combat off, and the battle forecast made of
it) has neither distances nor fighters nor black holes that close in: there none of the four does anything.

**How much the distance counts: five steps on one line** (#1699, owner 2026-12-27; `RuleChoice`, `DistanceWeight`). No option on = normal = the original. The names stand in the window; a click goes normal, strong, very strong, very weak, weak.

| Step | Option | Chance, D = attack - defence, P = penalty of the range band (0, 10, 20, 30, 40, 55, 70, 85) |
|---|---|---|
| very weak | `opt.combat.distance_counts_much_less` | 61 + D - min(P, 55) / 3 |
| weak | `opt.combat.distance_counts_less` | 61 + D - min(P, 55) x 2 / 3 |
| normal | none | 61 + D - min(P, 55) |
| strong | `opt.combat.distance_counts_more`, the switch of #731 with its formula | min(100, 61 + D) + max(0, D - 39) / 2 - P |
| very strong | `opt.combat.distance_counts_much_more` | min(100, 61 + D) + max(0, D - 39) / 2 - P x 5 / 4 |

All between 5 and 100, and "strong" and "very strong" never above normal. The first proposal, factors of 0.5 to 2 on P, does not work with the original's formula: its threshold ends at 95, so P never costs more than 55, and
from D = 94 on every shot hits at any distance whatever P is. So the weaker steps take a part of what the distance really costs, and the stronger ones are built on the formula of #731.

| D | Step | to 3 cells (P 0) | 7 to 9 (P 20) | 10 to 12 (P 30) | 16 to 18 (P 55) | from 22 (P 85) |
|---|---|---|---|---|---|---|
| 0 | very weak, weak | 61, 61 | 55, 48 | 51, 41 | 43, 25 | 43, 25 |
| | **normal** | 61 | 41 | 31 | 6 | 6 |
| | strong, very strong | 61, 61 | 41, 36 | 31, 24 | 6, 5 | 5, 5 |
| 60 | very weak, weak | 100, 100 | 100, 100 | 100, 100 | 100, 85 | 100, 85 |
| | **normal** | 100 | 100 | 91 | 66 | 66 |
| | strong, very strong | 100, 100 | 90, 85 | 80, 73 | 55, 42 | 25, 5 |
| 100 | very weak, weak | 100, 100 | 100, 100 | 100, 100 | 100, 100 | 100, 100 |
| | **normal** | 100 | 100 | 100 | 100 | 100 |
| | strong, very strong | 100, 100 | 100, 100 | 100, 93 | 75, 62 | 45, 24 |

- **Where:** `Combat::beam_threshold` (the weaker steps move the smallest roll that hits, so the hits are spread over the damage of the weapon as before) and `Combat::least_throw` (the stronger ones turn low throws into misses). One draw a shot in
  every step. What a hit does at a distance (the percentages of `range_damage`) does not change.
- **Who and what:** both sides, every beam, also of defence mounts, at ships, missiles, planets and bases. Not concerned: the weapon that always hits, missiles, fighters, bombs. The chance on the screen and the computer players' estimate of a shot at a ship or stack (`expected_beam_damage`: target, range, retreat, defensive fire) take the same two functions. **One estimate does not:** how many missiles and fighters the beams will stop (`TacticalBattle::avg_kills`) reckons with the original's penalty in every step. It helps to choose how close a side fights, always asks for 4 to 6 cells, and is off by 7 points at most. It stays, because the step "strong" has to play as before in recordings.
- **Computed battles** (Tactical Combat off, the forecast) know no distance: the rule does nothing there, and its text says so.
- **Old games, recordings and settings:** the id of #731 is the step "strong" and plays the same; the other three are new names. Classic refuses all four. All are open in a running game: they are read inside a battle only.
- **Point defence** keeps its own fault (#765): the step changes the chance it has, not how it judges the distance.

**Measured** (2026-12-27, hidden test `[.distance-battles]`, `tests/sim/distance_battles_test.cpp`; 100 battles in each row and step, 6 ships a side made by the computer players' design routine, both sides played by the
computer, attacker and defender swapped, the same fleets for every step; the five numbers are very weak, weak, normal, strong, very strong):

| Fleets | Technology | Won by the first | Rounds | All beams that hit, % | Beams that hit from 13 cells on, % |
|---|---|---|---|---|---|
| beams against beams | early | 54, 59, 56, 51, 56 | 13.1, 13.4, 14.0, 13.4, 13.6 | 91, 88, 84, 81, 79 | 78, 61, 42, 14, 9 |
| beams against beams | middle | 47, 49, 44, 44, 48 | 12.4, 14.4, 14.9, 14.9, 14.7 | 52, 56, 55, 55, 54 | 50, 32, 23, 23, 21 |
| beams against beams | late | 54, 49, 46, 51, 40 | 4.6, 5.3, 5.5, 5.5, 6.1 | 89, 87, 84, 81, 78 | 89, 85, 74, 55, 45 |
| beams against missiles | early | 100, 100, 100, 100, 100 | 11.9, 12.4, 12.4, 12.8, 12.7 | 94, 92, 90, 87, 87 | 78, 61, 43, 14, 9 |
| beams against missiles | middle | 60, 46, 24, 22, 16 | 12.9, 13.9, 12.4, 12.4, 11.8 | 52, 54, 50, 50, 49 | 49, 33, 24, 24, 21 |
| beams against missiles | late | 100, 100, 100, 100, 100 | 3.8, 3.9, 3.9, 4.0, 4.1 | 91, 90, 87, 83, 81 | 89, 85, 74, 55, 45 |
| beams with the best crew against beams | early | 100, 100, 100, 100, 100 | 2.1, 2.1, 2.0, 2.0, 2.0 | 78, 75, 75, 17, 14 | 78, 75, 75, 16, 13 |
| beams with the best crew against beams | middle | 100, 100, 100, 100, 100 | 2.0, 2.0, 2.0, 2.0, 2.0 | 68, 60, 53, 46, 40 | 67, 58, 50, 44, 37 |
| beams with the best crew against beams | late | 100, 100, 100, 100, 100 | 2.6, 2.6, 2.5, 2.5, 2.5 | 75, 72, 68, 64, 62 | 59, 53, 46, 36, 32 |

- **Every step is felt at a distance,** most where one side shoots clearly better. In even battles with middle technology "strong" equals normal, because the formula of #731 only touches an attack more than 39 above the defence.
- **No step makes battles endless:** all 4,500 ended, none of the rows needs clearly more rounds than normal.
- **Who wins** stays open between equal beam fleets. Against missiles with middle technology it matters: beams win 60 of 100 with very weak, 24 with normal, 16 with very strong. So the weaker steps help beams, the stronger ones missiles.

**The step "strong", `opt.combat.distance_counts_more`** (S141). 1.31: chance = 61 + D - P percent, where D = attack - defence and P = the penalty of the range band, but the threshold ends at 95, so a D of 94 and more hits at
every distance. With the rule: chance = min(100, 61 + D) + max(0, D - 39) / 2 - P, between 5 and 100.

| D | near by | 10 to 12 squares | from 22 squares |
|---|---|---|---|
| 60 | 100, with the rule 100 | 91, 80 | 66, 25 |
| 100 | 100, 100 | 100, 100 | 100, 45 |
| 150 | 100, 100 | 100, 100 | 100, 70 |

- **One throw as before, and its damage as before.** The rule only turns the lowest throws of 1.31 into misses (`Combat::least_throw`); its chance is never above that of 1.31, so a throw that hits with it also hits
  without it and keeps its roll, and the roll decides the damage. The hits that are left are the better ones, so their mean damage is a little higher. Without a distance to overcome (P not above 0) nothing changes.
- **What counts:** every beam, also at missiles, at the planet and at bases. A heavy mount halves the band as before, a defence mount doubles it and has its +25 against the penalty, the special that divides the
  penalty by 3 and the weapons that double it keep that. **Not concerned:** the weapon that always hits, missiles, torpedoes, fighters, bombs, special weapons and the released energy, which know no such penalty.
- **Computer players** reckon with it in the estimate that nearly all their decisions use (`expected_beam_damage`: target, range to keep, retreat, defensive fire; the exception stands above), and the chance on the screen comes from the shot itself (`shot_forecast`).
- **Measured** (2026-12-26, 300 battles in each row and way, both sides played by the computer, fleets of 4 to 12 ships of equal price made by its design routine, sides swapped, the same random numbers):

  | Fleets | Technology | Won, without and with | Rounds | Beams that hit | From 22 squares |
  |---|---|---|---|---|---|
  | beams against beams, equal | early | 121, 126 | 13.7, 13.6 | 47 %, 46 % | 17 %, 12 % |
  | | middle | 143, 140 | 20.3, 20.3 | 52 %, 52 % | 52 %, 35 % |
  | | all | 157, 145 | 15.4, 15.3 | 44 %, 44 % | 71 %, 50 % |
  | beams against missiles, equal | early | 161, 165 | 12.9, 12.9 | 44 %, 44 % | 14 %, 10 % |
  | | middle | 139, 134 | 9.0, 9.1 | 49 %, 47 % | 38 %, 26 % |
  | | all | 186, 186 | 14.7, 14.8 | 51 %, 50 % | 51 %, 43 % |
  | beams with the best crew against beams | early | 291, 290 | 6.6, 6.8 | 55 %, 48 % | 38 %, 19 % |
  | | middle | 268, 269 | 13.1, 13.2 | 59 %, 58 % | 52 %, 38 % |
  | | all | 253, 249 | 10.3, 10.5 | 61 %, 59 % | 63 %, 49 % |
  | beams with the best crew against missiles | early | 293, 291 | 6.4, 6.7 | 66 %, 57 % | 56 %, 28 % |
  | | middle | 257, 251 | 5.7, 5.8 | 71 %, 65 % | 59 %, 41 % |
  | | all | 247, 242 | 11.2, 11.6 | 78 %, 76 % | 73 %, 57 % |

  "Won" = battles the first fleet won; "beams that hit" = mean chance of all beams fired in the battle, both sides. So the rule bites far away and for the stronger attack, as wanted, but it hardly decides who wins: most differences are within chance (300 even battles give about 17 more or fewer). Beams do not become too weak against missiles, battles do not get longer, and the computer players come as close as before instead of missing from afar: no softer number is proposed.

**`opt.combat.black_holes_all_lost` and `opt.combat.black_holes_defender_lost`** (S140) are two ways of one rule (`RuleChoice` in `rule_options.hpp`): they exclude each other, the rules window shows one line, and a click
takes the next way. No option on = the original's way. It is only about two ships that hold **each other** and are due (third count) in the same
round; every other hold is counted as in the original, also at the same moment.

| Case | Original | All lost | Defender lost |
|---|---|---|---|
| A (attacker) and D (defender) hold each other | A is lost, D is free | both; if they were the last, nobody has won (result 666, as when an explosion takes the last two) | D is lost, A is free |
| A holds D1 and D2, D1 holds A | A is lost, both D are free | A and D1; that frees D2 | D1; A is free and still holds D2, who is lost in his turn |
| a ring (A1 holds D1, D1 A2, A2 D2, D2 A1), a chain, a ship held by one that nobody holds | both A; who is held by a lost ship is free | as the original | as the original |
| due in different rounds | the one that is due first; that frees the other | the same | the same |

- "Defender lost" takes the defender's ship of such a pair before the original's count; the attacker's is free then. At the invaders' home the original does that already (there the invaders move first).
- "All lost" notes the pairs before the count and takes whoever of them is left after it. The defender's ship goes in the same moment, before the extra turn of the time device it may have.
- A ship that is trapped in such an extra turn has as long as in the original (`TacticalBattle::black_holes`, `Combat::vortex_pairs`).
- A ship cannot be held by two others: a held ship is no target for the weapon any more.
- With ship initiative the holes close in only with `opt.combat.special_destroys_with_initiative`, and then the rule counts there as well.

**`opt.combat.officers_help_fighters`** (S137). 1.31 gives the percentage of the officer's skill to beams, missiles, bombs and special weapons of the whole side, not to the beams 0x3ad57 and bombs 0x3ac20 of its fighters.

- With the rule both limits of the fighters' weapon go up by it, rounded as those of a ship's beam (`Combat::fighter_damage`). Shuttles carry troops and do no damage; the officers' skill for
  boarding counts for them already, in 1.31 too (`resolve_capture`).
- **When it ends:** the original asks for the officers' aim at every attack and counts only ships that are still in the battle and on that side (`fleet_pilot_bonus`). The damage does the same: when the officer's ship is lost, taken or gone home, the
  fighters lose the bonus, also those under way. The percentage of the ships' own weapons is fixed at the start of the battle, as in 1.31.
- **Computer players:** 1.31 already counts the skill in its estimate of fighters, wrongly; with the rule it takes the officers of the side the fighters belong to, also when a ship
  judges enemy fighters as a target. The *weapon* it asks for there is that of the ship's own side, as in 1.31. The test whether a stack can hurt a ship knows the higher damage, too. The screen names no damage for fighters, so nothing changes there.
- **Measured** (2026-12-26, 200 battles in each row, 6 equal carriers a side played by the computer, sides swapped, on the first side an officer who gives 37 percent): with middle technology the first side won 88 without the officer, 143 with him and 160 with him and the rule; with all technologies 97, 143 and 157. A strike of fighters did 42 instead of 33 points on average, and 38 instead of 29, both sides counted together.

**`fix.invaders.home_fighters`** (S136). The original's table of the defenders has no fighters, the attack ship of the medium class has three units of weapon 31 (`invader_design`); no other class has any. With the switch the defenders of that class carry
the same three, behind their other weapons, loaded like those of every ship. In addition to the bombs, not in their place: the attack ship has both in the same hull. That this was meant is a *hypothesis*.
The computer launches them (tested). Read when a battle is set up, so it works with `fix.invaders.tables_in_save`, which changes how many ships there are.
**Measured** (2026-12-26, 200 battles in each row and way, played by the computer: 45 to 100 of the largest ships of its design routine with all technologies and a very good crew against three sizes of the home fleet, difficulty 2):

| Home fleet: medium, large, largest ships | 45 attackers | 70 | 100 |
|---|---|---|---|
| 3, 1, 1 | 117 won, with the switch 105 | 156, 155 | 175, 173 |
| 6, 3, 1 | 83, 72 | 139, 137 | 164, 161 |
| 10, 4, 2 | 51, 38 | 113, 100 | 149, 146 |

In the four closest cases together the attacker won 364 of 800 battles without and 315 with it (46 and 39 of 100). With 8 to 30 attackers and a plain crew nearly every battle was lost both ways (0 to 40 of 200 won).

**Running games (#1094):** all four are read inside a battle only and leave nothing behind in the tables of the game, so a change between two turns counts from the next battle on: harmless. The two ways of the black holes have to be changed together.

## Plans of the computer players (#1725)

Nine faults of the original in what the computer players plan, each with a switch: `fix.ai.strong_ships`, `settlers_when_behind`, `ships_on_order`, `spy_groups`, `heavy_mount`, `shortage_as_wealth`, `design_rival`, `better_shield` and, found later, `spy_targets` (#2215; what each does:
the table below). A tenth was ours: the colonies of an empire in reach of a star are counted up to 255 now (`Ai::data_pass`, no switch; only a large galaxy has room for more, #1739).

**Measured** (2026-12-27, `[.rule-games]`: everybody is played by the computer, 300 turns, 3, 5 and 8 empires, medium and huge galaxies, levels 2 to 4, with invaders; pairs of games that begin alike):

| At the end, all empires together | Seven switches, tactical battles (72 pairs) | Seven switches, simple battles (72) | `ships_on_order` alone, simple (71) |
|---|---|---|---|
| colonies | 42.6, with them 41.4 | 42.2, 41.3 | 41.9, 45.2 |
| warships | 28.0, 25.8 (8 % less, chance alone gives 7) | 30.5, 30.0 | 30.1, **20.8** (31 % less, chance 6) |
| technologies | 328, 323 | 286, 287 | 286, **329** |
| pairs at war | 0.9, 0.9 | 0.8, 0.8 | |
| empires that fell | 0.8, 0.9 | 1.2, 1.2 | 1.3, 0.7 |
| milliseconds a turn | 16, 14 | 16, 15 | |

- **`ships_on_order` is held back:** the computer players order less and end with a third fewer warships, which makes them weaker in war. The other seven together change nothing that chance does not change as well.
- `better_shield` alone (72 pairs, tactical battles): 5 % fewer people (chance 2), 4 % fewer colonies (2), 10 % fewer warships (6). That is at the edge of what chance gives, and it is gone with the others on.
- `strong_ships`, `settlers_when_behind`, `spy_groups` and `heavy_mount` alone gave the same game to the last value in all 18 pairs, the first three also in three games with 213 stars: what they mend is rare. That they work is shown by the tests.
- Not measured for these eight: a person against the computer, more than 8 empires, the two easiest levels. That, and the sum of all recommended switches against the
  original's rules, is what [`../tools/balance.md`](../tools/balance.md) measures for every batch (#2069).
- `spy_targets`, measured on its own (#2215, 2026-12-29, 400 games of 300 turns, 2 to 13 empires, all levels, half of them with a person): the same game to the last value in all 400, added to the original's rules
  and to the recommended ones. It never came to the fault there. With the first empire's defence raised above 100 by hand from turn 1 on (another 400), 6 of 10 games go another way; at turn 300 the
  computer empires' people change by +0.5 % (± 1.9) under the original's rules and -0.1 % (± 2.2) under the recommended ones, their production by -0.5 % (± 6.0) and +5.4 % (± 5.8), what their technologies are worth
  by +2.5 % (± 3.5) and +4.4 % (± 3.9): they rob each other again instead of losing their spies at one place.

**Person's side:** `better_shield` also decides which warship an empire without money scraps first, `shortage_as_wealth` what colonies build that build automatically and whom roaming monsters visit.

**Running games:** all nine are open. They are read when a plan is made and leave nothing behind but the orders and designs themselves.

## What shifts the difficulty (#2405)

Every switch that makes the game easier or harder than the original is documented with its measured effect: [`balance.md`](balance.md) and the website's page "Difficulty: Remake and original".

## How to add an option

1. Add an entry to `kRegistry` in `src/sim/src/rule_options.cpp`, **sorted by id** (the test checks id syntax, order,
   uniqueness and the four texts); the list counts itself. Start with `implemented = false`.
2. Verify the Classic behaviour in the running original (skill `moo2`, `original/README.md`), then write the rule in
   the sim layer behind `if (options.has(id))`-style guard with "off" unchanged, add a unit test for on and off, set
   `implemented = true`. Name the id in a test; a screen's switch in a test of app, ui or campaign, one that runs
   without game data ("A test asks for every switch"; CI refuses a switch without).
3. Decide `recommended` (does the fix change the gameplay of a game played without the bug?) and tell the owner; the
   owner may move any option.
   Did the Remake already do what the switch does? Then set `remake_always` too, or running games get the fault of the original
   that they never had.
   Is there no switch, and the same orders give another game than before? Then raise `kTurnCalculation`, so that recordings know it
   ([`replay.md`](replay.md) "Another version of the program").
4. A repair of a fault of the original gets its entry in the register ([`fix-register.md`](fix-register.md)); any other
   `opt.*` id goes into its `no_repair` list. `scripts/ci/check_fix_register.py` refuses a switch without one.
   The entry says in `difficulty` whether the switch shifts the difficulty; if it does, it needs its row ([`balance.md`](balance.md)).
5. **May it change in a running game?** Give it a mark in `src/sim/src/running_rules.cpp`; without one it is locked and a test fails.
   How to judge: "Rules of a running game" below.
6. **One short sentence** in `src/sim/src/rule_lines.cpp`, English and German, for the line at the bottom of the Rules window: what the player has with the switch on, at most about 85 letters, understandable
   without anything else. A test fails without it, another one measures it.
7. Which screens show the value or the choice the switch changes? They take `play_rules(session)` (next section). A screen that works out a rule by itself has to be
   changed by hand: nothing finds it.
8. Update the table above and, for a mode-specific change, `docs/decisions/0006` only if the decision changes.

## A test asks for every switch (#2317)

`scripts/ci/check_switch_tests.py` (CI) asks three things of each implemented switch: a test names it (not only one that handles ids as a list); one that
`src/app`, `src/ui` or `src/campaign` asks by name is named by a test of app, ui or campaign; a flag `rule_fixes.cpp` sets from it is read. Who needs none stands
in the check with the reason. A screen's switch is asked through a function in `src/app/src/switch_asks.hpp` or through the view it changes, and
`tests/app/switch_reaches_screen_test.cpp` turns it on alone. A test with game data does not count: the server skips it. **Not found:** a test that names a switch without looking, a place that stops calling its function,
and a flag without a reader whose name another table's flag has.

## One way to the rules (#1112)

What a screen shows before the turn must be what the turn does, with every switch. So nobody in the program gets the rule tables as they were read:
`Session::rules` is an `app::RulesOfGame` (`app/rules_of_game.hpp`), into which the tables go and out of which they come only with the switches of a game.

| Who asks | Takes |
|---|---|
| a screen, an order, the turn | `play_rules(session)`: every table of the turn, the repairs of a tactical battle (`battle`) and the ids they were made with |
| the making of a new game | `new_game_rules(session)`: the same with the choice of the Rules window, with the tables of the start and the galaxy |
| a file that is not the running game: a save that is just being opened, a battle (`--tactical`) | `rules_of_file(session, ids)` |
| a view of the map or a list | `session_view_options(session)`: the switches, and that the Remake hides the orders of others; the views have no default for it |
| a question about one switch | `rule_option_on(session, id)` |
| saves and recordings | `rules_identity(session)`: rule set, hash, own tables |
| the costs of race picks, which no switch reaches | `race_rules(session)`, `new_game_race_rules(session)` |

One set is made for each list of ids and stays as long as the tables (about 30 KB each, a handful in a run), so nothing old is answered after a load and a reference into a
set never points to nothing; the turn's thread may ask, too. Whoever keeps a part of a set longer than one statement keeps the pointer: then everybody sees which moment his
rules are of. A raw table does not compile. `scripts/ci/check_game_rules.py` (CI) refuses the ways around it in all of `src`: the tables by name, switches put into a copy by
hand, a view without options or a default for them, a part kept without its pointer. **Not found by either:** a screen that works out a rule without asking the tables, and a switch asked by its
name in one place and forgotten in another.

## The Rules window

The original has no such screen; it is drawn like the custom race screen, which belongs to the same steps (#233,
[`native-look.md`](native-look.md)). Left: the presets (None, in Classic also All, Recommended, Custom, which lights up when single options
are switched) and the pages "Bug fixes" and (Remake only) "Rule changes" with the number of options on / available. Right: the options of
the page, grouped by the area in their id (`rules_group`), with a box each; a remark behind the name tells what is only planned and, in
Classic, which corrections change how the game plays. Buttons Back and Accept, in the Remake also Original and Galaxy.
Keys: Up/Down select, Left/Right go to the other column (Remake, where the list has two; Left goes on to the presets), Space toggles, Tab switches the page, Page Up/Down, Home and End scroll, Enter accepts, Escape goes back. Mouse:
the wheel scrolls by 3 rows, the scroll bar has arrows and a thumb to drag (#197); the right button opens the explanation as a help
box, beside the options it goes back.

**The Remake (S150, #1094):** the list has the whole height (22 lines at 480 rows, 26 at 540, 60 at 1080) and the whole width, from 942 columns on in two columns ([`widescreen.md`](widescreen.md) "The screens of a new game", #1448). **One line at the very bottom** says what is under the pointer: what the rule
does in one sentence (`src/sim/src/rule_lines.cpp`), for a locked one why it is locked, after a click that did nothing why, and when nothing is pointed at how to get more. A right click or **E** opens the whole
explanation as a help box. What is new, why nothing can be changed now, fewer empires than wanted and the mods of a new game stand at the left below the pages (`side_notes`). The window is the same before a game, on the page of the
settings and in a running game: the same places and the same four buttons; what does nothing there is dark (Galaxy in a running game, all but Back when it can only be read), and the line at the bottom says why. Page Up and Page Down take the marked rule
along. **Classic** keeps the shorter list with six lines of explanation below it (`whole_height`), pixel for pixel.

For playing without a mouse (#1387, #1687) the window has keys of its own. Left goes from the list to the column of the presets and begins at the lit one; there Up and
Down go through the presets, the three places and the two pages, Space is the click, Delete empties a place, Right goes back to the marked rule. G is Galaxy, O is Original, E explains
what is marked. Its places are `rules_preset_rect`, `rules_place_rect`, `rules_page_rect`, `rules_line_rect` of the lines in sight and `button_places()`.

### Two views of one choice (#1690, #1691, Remake only)

The Rules window and the Galaxy window ([`map-generator-options.md`](map-generator-options.md)) show the same choice. One takes the place of the other (`Transition::replace`),
so there is never one below the other: `RulesWindowParts` is the working copy (rules, number of empires, page, marked rule, the player's own sets) and goes from window to window.

| Button | Rules window | Galaxy window |
|---|---|---|
| left | Back before a new game, Cancel in the settings: closes, nothing is kept | the same word and the same effect |
| Original (O) | the preset "None": all rules, the galaxy's included | the settings of the galaxy only (also Home) |
| Galaxy (G) / Rules (R) | to the other window, every change stays | the same |
| Accept (Enter) | keeps both and closes, or goes on to the choice of the race | the same |

- The buttons stand in the middle 640 columns in both windows, so nothing jumps when they change places. Escape and a right click beside everything are the left button.
- Escape in the race choice leads to the page of the options, as before, from whichever window ACCEPT came.
- **Settings page "Gameplay":** the row "Galaxy changes..." opens the Galaxy window first (`open_rules_of_settings(..., galaxy)`); its value says how many settings are not as in the
  original. In a running game the row is locked: a galaxy is there already.
- **Where Galaxy is dark:** in a running game, over an imported save, and in a campaign that has set its rules or its stars.

### "Custom" is kept, and three places of the player's own (#1686, #1687, Remake only)

- **"Custom"** is the last own choice. It is the state of the window after the last switch, in the list or in the Galaxy window, that is no preset. Picking a preset or a place, storing
  and emptying one do not touch it, a click brings it back exactly. It is dark only as long as there never was one; a click then says how to get one. What the settings file says about
  it counts: after a place was loaded and accepted, `custom_rules = none` says that no own choice was made yet. Only a file of an older version says nothing; there it is the choice the
  window opens with.
- **"Preset 1" to "Preset 3"** below it: a click on an empty one stores what is set now, a click on a filled one sets it, a right click empties it (Ctrl + left click where one button has
  to do, #1601). The line at the bottom says which of these a click does and what it has done. A place is lit as long as exactly its rules are set; "Custom" is not lit then, unless it is the same.
- **Kept with Accept,** like everything in the window; Cancel leaves the places as they were. An Accept that ends in a box or a question (no room for the empires, the warning of a running
  game) keeps nothing until it is really taken. From the settings they wait for the page's own Accept, too.
- **Two windows at once:** F10 opens the settings over the Rules window of a new game. Each window writes only what the player has changed in it, and shows the rest as the settings have it now.
- **In the settings file** `custom_rules` and `own_rules_1` to `own_rules_3`, in the words of the remembered choice below. So a stored preset takes in later repairs, a rule that is gone is
  left out, and one that came later is off and marked "new" when the set is picked. The words are written again only when the player changes the set: an older program does not lose what
  only a newer one knows.
- **Running game:** a set changes the open rules, and the note says how many locked ones stay. "Custom" is there what the game had when the window opened; it does not touch the one of the
  next new game. The same for an imported save. **Campaign:** only what its author left open. A window that can only be read stores, sets and empties nothing.
- **Classic** has none of it: "Custom" is only a state there, the window is as it was (`rules_windows_test.cpp`).
- **All orders:** `tests/app/rules_walk_test.cpp` goes through every order of the player's steps up to a depth and long random ones, and compares window, settings and new game with a model.

**Language and umlauts (#194)**: the window's own texts (and the registry's `name_de` / `help_de`) are UTF-8 in the
source. The language is the comfort setting `language = auto|en|de` (settings file; default `auto` = that of the game data,
German for a German edition) or `--language en|de` on the command line (the command line is never written back). The
game's fonts have no umlaut glyphs (the German edition's language font puts them on ASCII symbol codes,
`docs/re/formats/lbx-text.md`, and the remake's own texts never use those), so the window draws them the way the font
allows: `render::with_composed_umlauts` fills the Latin-1 codes of A/O/U/a/o/u with a diaeresis in every font that has
no glyph there, composed from the base letter and two dots two rows above its top; `render::utf8_to_font_text` maps
the text to those codes (the sharp s of the English fonts is two letters s). With the fonts of the German edition the
codes show its real letters, the sharp s included. It works with any edition's data, English or German, and never
changes the original's font data. The settings screen uses the same mechanism.

**Remembered choice (#194, #1027)**: accepting the Rules window **of a new game** (not the one of an imported save, #241)
stores the choice in the settings file, `last_rules_classic` or `last_rules_remake`; the line is absent until a game was
started in that mode. The next Rules window of that mode starts with it instead of the default preset. The file holds
**what was chosen, not what it meant that day** (`sim/remembered_rules.hpp`):

- a preset is its word, `recommended`, `none` or (Classic) `all`, so it takes in every switch that comes later;
- an own choice is its ids, and with a minus before them the recommended ones it leaves out. It stays as it was. What is
  recommended by now and stands in neither form is new (what the Remake always did is not: it is on, see below): the window marks it "new" and says in one line how many there are and
  how to get them. In the Remake the line also says that they are **off** and stands above the names of the mods (#2838): new repairs stay off for whoever has rules of their own (S203), and they have to notice it. After the next Accept they are known, and the line is gone.
- **A short list written by hand** (#1491) says what differs from "Recommended": `-fix.ai.secret_attacks` is all recommended rules without this one,
  `opt.combat.officers_help_fighters` all recommended and this one. The program names every recommended rule, on or with a minus, so a list that says nothing about
  more than half of the old quiet repairs (`kOldSteps`) is not one of its own. A list without a minus is measured only against the repairs up to its newest one,
  so an own choice of an older version stays as it was. A preset's word in a list says what it changes: `none, opt.x` is that rule alone. The Remake tells once in
  a box how it reads such a list, the log at every start.
  **The price:** a version before #1027 wrote "None" plus a few ticks as a plain list too. Ticks of quiet repairs alone stay as they are; with anything else among
  them (for example `opt.galaxy.wide` alone) the list cannot be told from one written by hand and now counts as "Recommended" plus these.
- Files from before #1027 hold every choice as a plain list, also a preset; an update then left "Recommended" standing at the
  repairs of its day. A list that was a preset in any version since #194 is read as that preset. The table behind it
  (`kOldSteps`) is closed: no new switch needs a line in it. In an own list of that time, what came after its newest id is new.
- An empty value means "None". Ids that no longer exist, are stubs or belong to the other mode are dropped
  (`sim::sanitize_rule_options`, logged).
- A program from before #1027 does not know the words and offers "None" for them once.

It is a comfort setting in the sense of `settings.md`: it only pre-selects and is never part of a save (the game's own set is
in its sidecar, as ids, and an update changes nothing in it); Classic keeps it (`effective_comfort_settings`), the "Defaults"
button of the settings screen keeps it and the language. Headless runs write it only when `--settings FILE` is given.

**Running games (#1030, Remake):** a game keeps the options it was begun with, so a new repair does not reach it. That is wrong for
one kind of switch: one the Remake did not need, because it was right anyway, and that was made only when Classic learned the
original's way. Those have `remake_always` in the registry, 21 today: `fix.colony.bought_item_locked`, `fix.combat.fled_ship_saved` (below), `fix.design.refit_value`, `fix.diplomacy.exchange_demanded_tech`, `fix.events.monster_end_told`,
`fix.newgame.mutation_choices`, `fix.ui.battle_report_names`, `fix.ui.captured_label`, `fix.ui.fleet_scroll_bar`, `fix.ui.list_put_back`, `fix.ui.lone_repeat`, `fix.ui.map_stays`,
`fix.ui.message_to_colony`, `fix.ui.panel_place`, `fix.ui.planets_both_ships`, `fix.ui.queue_moves`, `fix.ui.refused_boarding_list`, `fix.ui.right_button_after_load`, `fix.ui.score_icons`,
`fix.ui.scrap_message` and `fix.ui.troop_numbers`. The rule for all of them (`saved_options`, `read_saved_options` in
`sim/remembered_rules.hpp`):

- a Remake save lists the enabled ids, and with a minus before them those of the 21 that are off (`option -fix.ui.lone_repeat`).
  Older programs keep such a line and read nothing from it: a switch that is off and unknown changes nothing, and nobody is told (#936);
- one of the 21 that a save names in neither form is on. A save of 2026-12-17 to 2026-12-24 has no lines with a minus; there the
  newest id it has tells which switches its program knew (the table of the remembered choice), and one of those that is missing
  was left out on purpose;
- the options in a recording (#300) and an own choice in the settings file follow the same rule;
- an original or Classic save taken over into the Remake (#203) has them on, and the Rules window that opens then shows them so; for a Classic save with its
  companion file it opens when these switches were added, with one sentence why (#1819);
- a Classic sidecar taken over (#1982) holds `fix.*` lines only and never says what is off: the game has exactly the ticked repairs and the 21
  (`sim::imported_options`); nothing is guessed from the age or the length of the list;
- the preset "None" of a new game or in that window switches all of them off, as chosen. `"preset": "none"` of a campaign leaves
  them on: its author means the rules of the original, and nobody is asked before it starts;
- Classic is not concerned: there the original's way was always right.

`fix.combat.fled_ship_saved` is of this kind for another reason (#1033): the Remake had the fault of the original, but did not show it, because until the repair of #988 such a
ship did not get away at all. Without the mark the repair of #988 would have taken ships from running games that were safe there before.

Not of this kind: `fix.economy.job_memory` (without it the Remake always remembered the values within a turn, as the original;
only between two orders it did not until #718, and its rating of the colonies did not before #1820), `fix.combat.fast_ships_without_drive` and the other repairs of battles, colonies
and research (the Remake had copied the original before), and the switches of the generator and of the windows before a new game.
In a battle of the Remake the right button works with every choice of rules: only the Remake has saves from the middle of a battle.

**The mark of the original's way (#1818, #1820).** Where a Remake game of before did something else than the original without a switch, and new games shall not,
the game says so with one line among its options, `-way.original` (`sim::kOriginalWays`). It is written like a switch of a newer program that is off, so older
programs keep it and say nothing. New Remake games and games taken over from Classic or the original have it; a game begun before has none and goes on as it
was. It counts for two things: with simple battles the build screen makes the original's design of the largest class, and the rating of the colonies uses the
job memory. The Rules window does not show it and keeps it.

**A switch taken apart (#1062):** the refusal of another empire's outpost was a part of `fix.colony.base_needs_place` for some hours (batches 137 to 139) and is
`fix.colony.foreign_outpost_safe` now, off. A game begun with the old switch loses that part, unless the player had ticked the old switch himself. A list of ids does
not say who ticked it, so `sim/remembered_rules.cpp` looks at the rest: every preset but "None" has the quiet repairs, so a Remake game that has fewer than
half of them began with nothing and was ticked by hand; there the new switch is on. A save or an own choice of such a list that has it off says so
(`option -fix.colony.foreign_outpost_safe`). Classic files hold only `fix.*` lines (an older program would drop the whole file), so there the part is simply off.

**From the settings (#540, #1691, Remake):** the page Gameplay opens the same window, or the Galaxy window first. Outside a game it changes `last_rules_remake`, so what the next new
game is offered first; in a running game it shows that game's rules (`RulesUse`, `open_rules_of_settings`).

## Picks for your own race (#1887)

`opt.newgame.race_picks_0` to `_30` are the ways of one rule (`RuleChoice`: 10 is off, then 15, 20, 25, 30, 0, 5). Remake only, in no preset.

- **The sheet** of a new game opens with that budget (`sim::race_limits_of`, `app/src/new_game.cpp`), for every person at the computer. Weak sides still give at most 10 back. A premade race that is chosen
  with its picture, and the race kept from the last game, keep their picks: when they are more than the budget, ACCEPT refuses until picks are taken away (the original's message). Ready-made races
  without the sheet and computer players are not touched.
- **A campaign** does not offer the rule (`campaign::rule_is_open`): its author sets the number (`own_race.picks`).
- **Score:** as with 10 picks, so the same race scores the same whatever the budget: 100 % plus 10 % for each of 10 picks that is not spent, never below 100 %. The final score has always been counted
  from 10 (`endgame.pick_budget`); the sheet shows the same number.
- **Race picks chosen again** (technology of the game): still 4 picks, on top of what the race left of the smaller of the budget and 10 (`pending_picks_again`). The same holds, without the rule, for a race that spent more than 10
  (a campaign, a mod's prices, a save without its settings): it gets the 4 alone, never fewer. The window shows the score the end counts. It has no other way out than ACCEPT, so a refused ACCEPT of a race that clicks cannot bring
  back begins again with the owned race (`PicksAgain::begin_again_if_stuck`; never with the original's numbers).
- It counts while a game is made; in a running game it is locked (`game_made`).

## Rules of a running game (#1094, S130)

Remake only, status 2026-12-26. In Classic and in campaigns a game keeps the rules it was begun with: the file of a campaign names them, and each new map takes them from there.

**The marks** (`sim::RunningMark`, `src/sim/src/running_rules.cpp`): each switch is `open` (it can be switched both ways, 195 today) or locked with one of three reasons:
`game_made` (it counts only while a game is made, 65), `does_not_fit` (what the game has already would not fit the other rule, 4), `no_effect` (it changes nothing in the Remake, 12).
A switch without a mark is locked, and `tests/sim/running_rules_test.cpp` fails for it. Before a switch is marked open, somebody has read every place that asks it: what does it store in the game or in the
program's memory, does anything count from an earlier moment, is something written by one rule and read by the other, what do computer players in the middle of a plan do, what do a save and a recording say?
In doubt it is locked. The ways of one rule (`RuleChoice`) have the same mark. The hidden test `[.running-rules]` (below) has to pass.

| Locked, and it does not look so | Why |
|---|---|
| `fix.galaxy.nebula_mark` | the marks of the stars come from the making of the galaxy, but flights and battles ask the switch every turn |
| `opt.galaxy.no_orion` | the council and the score ask it all through the game |
| `fix.invaders.tables_in_save` | its prices count from the start of the game and are lost with the program otherwise |
| `fix.research.repair_tech_offer` | the start of a game takes the technology away, but every later reveal of a hidden technology asks the switch, too (#1238) |

**When:** on the galaxy map with nothing else open below the settings (`SettingsHost::over_map`, `only_map_open`: the map is the lowest screen of the game; what began the game, the main menu and the page
of a new game, may still lie under it), no turn that runs, no window that waits (`rules_fixed_now`). Screens take some rules when they open, so
none may be open. Otherwise the window can only be read and says why. In a network game only the person at the computer that runs it can
change them, a guest cannot. **Several people at one computer:** as long as nobody has ended the turn, and the warning asks them to agree. They sit together, so one
question is enough; votes over several turns would leave a game with rules nobody can see.

**The window** (`RulesUse::running`): locked lines are dark with the word "locked" behind them, or with their value where a line has more than on and off (the galaxy, the picks: #2461), their box still tells whether they are on, and the line at the bottom says why. A preset changes the open ones and says how many locked ones are
not as it has them. What was recommended after the game was begun is marked "new" and off; nothing changes by itself. For that a save names every recommended switch it leaves out with a minus
(`sim::saved_options`); what it names in neither form is new (`sim::newer_options`) until the player has opened this window once, whatever he does there (S150); the next save knows it. A window that can only be read does not count. A switch that only a newer program knows is neither shown nor changed and stays in the save as it is (`known_ones`). In a save from before #1094, a recommended switch that is off counts as
new when the save's newest switch is older, unless the player had begun with "None"; so one he had left out by hand after 2026-12-24 may be called new once.

**Accept with changes** opens a warning (`ui::RulesChangeScreen`) with what goes on and off and the name of the copy. Cancel changes nothing, the ticks behind it included. Then one function does it all
(`app::change_running_rules`): it refuses a locked switch whoever asks, and
1. keeps the game as it is now (`keep_before_rules`, a kept game: [`kept-games.md`](kept-games.md)); without a copy nothing changes;
2. puts the game right (`sim::settle_changed_rules`): sums that were stored under the old rules (`fix.economy.food_from_production`, `fix.economy.job_memory`), an attack of a monster that was told already
   (`fix.events.monster_news`), the prices in the design slots of every human (`opt.research.repeat_each_tech` and its half price both ways, `fix.design.own_prices` and `fix.design.research_prices` when switched on: the slots hold the price
   of the last technology gain; nothing else of a slot changes and nothing is drawn; computer players keep theirs until their next technology; a design that no longer fits its hull stays and can be built,
   the design screen shows it as ever), and the speed and turns left of the fleets under way (`fix.leaders.navigator_at_once` when switched on; counted with the nebulae, which are not in a save, #2261) (#1982). Ships already in a queue keep the price they were ordered at, so a bought one is finished on time;
3. forgets what the program remembers of the old rules (job values, command points, known fleets), ends the chain of orders that can be taken back, and writes a line into the journal and the message log;
4. begins the recording anew there ([`replay.md`](replay.md)); a replay goes on over the change.

**The proof with real games:** `openmoo2_tests "[.running-rules]"` with `MOO2_LBX_DIR` and `MOO2_SAVE_DIR`: every open switch by itself, all at once and "None", each in a game of the player's own. 25 turns with it the
other way, 25 turns back; after each change the game is saved and loaded by a second program, and both play the next turn alike; no record names one that is not there; at the end the recording is played from
its beginning. `OPENMOO2_RUNNING_RULES_PART=3/8` plays the third of eight parts, so that eight programs share the work. One that fails there is locked.

## Numbers without a switch (#1777)

Some numbers of the original have 8 or 16 bits and begin again at 0, or below it, in a game that is long or large enough. In the Remake they do not: `sim::use_whole_numbers` sets a mark in the
rules, `app::RulesOfGame` calls it for every game of the Remake, also when Classic has loaded it ([`modes.md`](modes.md)), and never for a game of Classic. There is no switch, because nobody would want the other way and an ordinary game never comes there.

| Number | Classic, as the original | Remake |
|---|---|---|
| research a star about to explode still needs | 16 bits with a sign: saved at once from about 2,500 points a turn on | in full (`sim::work_left`), saved with the section `WIDE` ([`remake-save.md`](remake-save.md)) |
| biological hits of one bombing | 16 bits with a sign | stops at 32,767, far more than a colony has people |
| transports, colony ships, missing freighters in the plan of a computer empire | begin again after 255 | stop at 255, above every limit the plan has for them |
| level of a repeatable field | begins again after 255 | stops at 255; the field can be researched on at that price |
| turn of the next council | below zero from turn 32,743 on: a council every turn | worked out from the same 16 bits (`Council::next_meeting`) |
| votes of the council (sum, tallies, votes needed) and what a voter thinks of a candidate; above 32,767 only with a mod | 16 bits with a sign: with more votes in all, somebody is elected without a vote | in full (#2176) |
| parts, sum and percent of the final score; above 32,767 only with a mod or the longer tables | 16 bits: a large part is a loss of points | in full; the score itself stops at 32,767, all the hall of fame's file can hold (#2179) |
| captured colonists | begin again after 65,535; the page draws no pictures of them from 32,768 on | stop at 65,535, always with their pictures (#2183) |

A planet above number 255 is another matter: there the tables are longer, see [`large-galaxies.md`](large-galaxies.md). Tests: `tests/sim/whole_numbers_test.cpp`, `council_view_test.cpp`, `score_view_test.cpp`.

The same mark, without a switch, repairs two answers of an empire without a home world (player +0x29 = none) in the Remake; Classic keeps them:

- A new officer for a ship between the stars needs 5 turns. The original takes "no home world" and "no star here" for the same place and puts him on board at once (#2665; `leader_orders_test.cpp`).
- Every colony can build the capitol. The original reads the record of colony 0 instead, so a capitol standing there, even another empire's, forbids it (#2666; `same_turn_test.cpp`).

## Implemented fixes (#194)

A fix is a flag in the rule struct it acts on (`ResearchRules`, `DesignRules`, `TurnSmallRules`), set per game by
`sim::apply_rule_fixes(TurnRules&, ids)` (`src/sim/src/rule_fixes.cpp`) from the sidecar's option list when the app
builds the rules of a game ("One way to the rules" above); the tables and the rule set hash are untouched, and every flag defaults to
"off" = the original. Tests: `tests/sim/rule_fixes_test.cpp`, each with Classic None and the fix side by side.

| Id | 1.31 behaviour (Classic None) | With the fix | Mark of the 1.31 behaviour |
|---|---|---|---|
| `fix.popup.colony_numbers` | the box that explains a colony's research can show too high a total on a planet with a special find, and small parts lose their zero (0.05 reads .5) | the right total and the right parts; the game itself counts right | verified (U9, R103) |
| `fix.popup.freighter_box` | every freighter in use: a click on the freighters shows a notice about something else; in the box the plus key takes a freighter away and the minus key adds one | the right notice, and the keys do what stands on them | verified (U14) |
| `fix.research.chain_self_loop` | the chain walk through the self-linked field never ends; the port's loop guard reports an error (`advance_chain` false) | the walk ends where it stands (true) | static (original-bugs L1) |
| `fix.research.ai_pick_nothing_finishable` | the AI target pick widens its limit for ever when no candidate has a weight; the guard gives `nullopt` | the AI picks nothing (the result of "no weights", -1): it has no target field and looks again next turn (#1267) | static (L2) |
| `fix.design.miniaturization_loop` | a field chain that comes back to itself is walked until the guard stops it (1000 steps, `faults` + 1) | the chain ends at the first repeated field, each field counts once, no fault | static (L4) |
| `fix.specials.claimed_system_keeps_planets` | the turn after a ship claims a system special, the reset also wipes the planet specials of that system | only the claim marker is reset, planet specials stay | verified (B1, 2026-12-16 synthetic state; original-bugs 2.3) |
| `fix.colony.repeat_cancel_after_purchase` | a build queue order may drop the repeat marker of slot 1 although slot 0 was bought this turn (money stays as production) | such an order is refused as `bought_item_locked`, nothing changes; keeping the marker is fine | static (original-bugs B3; `fixes-140b23.md` item 4) |
| `fix.colony.refit_taken_back` | the ship of a refit changes at the choice, so taking the refit out of the queue again, or leaving the build screen with CANCEL, Escape or a right click, loses it (#996) | nothing is sent before OK: a refit of this visit that is taken back is forgotten, the ship stays in every byte, there is no question, and it stands in the refit list again (`BuildScreenView::refit_kept`); BUY orders only the first item's refit, and that with the YES to the price, the others go on waiting; putting a build list on the colony (Q) and going to another colony send the edits as OK does; an order that names such a ship does nothing to it (`SetBuildQueue`). A refit ordered on an earlier visit is lost with its ship as before. Not in Classic "Recommended" (S112), on in the Remake | verified (live, original-bugs R134) |
| `fix.colony.lost_refit_officer` | a ship of size class 2 and above that is refitted is lost with its yard (sold, destroyed, sold in a debt). Its record is freed (0xB1E19), its officer keeps state 1 and the ship's number as the place: paid, but serving nowhere | the officer goes to the pool as after CANCEL (`Economy::release_queued_ship`). Since 2026-12-29 (#2128) also for a refit the player takes out of the list by a click, where Classic without the switch forgets him, too. Not recommended in Classic | the loss of the ship: routines of the original; that nothing else frees the officer: verified 2026-12-26 (original-bugs R136) |
| `fix.colony.bought_item_locked` | the build screen stays open after BUY and keeps the picked line; picked in slot 0 the next item goes before the bought one and gets its production (#719) | the purchase puts that line down (`BuildScreenView::bought_locked`), and a build queue order with another first item is refused as `bought_item_locked`. **What counts as bought:** the first item, as long as progress and bought production together are its price (`Economy::first_item_bought`; for a building also the lower price it had while what it replaces still stood). A bought item can leave the queue by itself: a large ship with its yard and a troop ship with the barracks (sold, or destroyed by a spy before the production step), terraforming with the shield of a hostile world, building 9 or 48 when another colony finishes it first. Then nothing is locked, neither an empty queue nor the item that has moved up; the paid production stays in the colony and goes to what is built next, as in the original (`BuildScreenView::bought_gone`, #1180; before, such a colony took no order any more). The turns shown for a bought item count what is stored and paid against its price of now, so an upgrade whose older building was sold since does not say 1 turn (#2027). The same test decides for `fix.colony.repeat_cancel_after_purchase`. Recommended | verified (live, original-bugs R105) |
| `fix.fleets.settlers_together` | the turn notes only the kind of the first settler it meets at a star (highest ship record), so the other kind has no right to settle when only its own places are left (`controller_pass`) | every kind that waits counts; a ship without a place left does not ask in front of the others (`next_star`), and after a YES the other ship still asks for the planet it was sent to (#2070). Computer empires settle with both too. Recommended | verified (oracle and live, original-bugs R109) |
| `fix.fleets.captured_not_relocated` | the end of an empire's reports (0xFE793) sends every ship with the mark "new this turn" along the relocation of its star, also one that was captured or taken over in the turn somebody else built it | `send_new_ships` takes the mark off and leaves a ship of another builder where it is. Not recommended in Classic: a ship stays that would have left. Computer empires have no relocations and lose the mark before, so nothing changes for them (#2265) | verified for the sending (oracle), static for the mark, original-bugs R240 |
| `fix.fleets.turns_after_lost_colony` | the destruction of a colony with building 45 makes the marks of its star anew but does not count the turns of foreign fleets under way again, as every other end of the building does | `ColonyLoss::destroy_colony` calls the recount too. Ships in a wormhole or a gate keep their one turn, so the other fault of the recount (V204) is not carried on. The flight itself is not touched; computer empires read the number. Not recommended in Classic | static (original-bugs R220, #2263) |
| `fix.colony.base_needs_place` | building 11 is offered for every planet without a colony or with any outpost, bases of the star's other colonies are not counted; a finished base without a free planet or own outpost is paid back at once; after a founding that fills the star the other bases are paid back without a message; one YES to the give-up question pays back all | `free_planets_at_star` counts free planets and own outposts less the bases ordered or finished in the star's other own colonies (what is in the queue already may stay); a report box names the bases paid back; YES gives back the base that asked, the next one asks for itself. Computer empires only ever order for a planet without a colony: unchanged. Recommended | verified (oracle, original-bugs R111 to R113) |
| `fix.colony.foreign_outpost_safe` | a base or colony ship may settle a planet with another empire's outpost and takes it over, without a fight or a word (#897) | `check_target` and the planet choice refuse it. **Not recommended, off in both modes** (owner, 2026-12-25: "Make that switch default = off, because it changes the game", #1062). Computer empires settle only on planets where nothing stands (`Ai::colonise_pass`), with the switch and without: nothing of their planning counts on it | verified (live, original-bugs R133) |
| `fix.colony.settler_job_check` | the job check of colonists sent to another colony reads the fields and rows of the colony they leave | the fields and rows of the target count, with the colonists of the same order that are on their way (`check_new_job`); farmers put onto farmers are checked, too (#1147). Recommended | verified (oracle on a played save, original-bugs R115) |
| `fix.colony.garrison_limit` | buildings 22 and 2 train up to a limit by population, but above a second limit by planet size one unit a turn is disbanded: with more people than the size value the number goes up and down for ever | a unit is disbanded only above both limits (`EconomyRules`). **Not recommended, off in both modes for now:** over 24 pairs of games with 300 turns the computer players ended with about three colonies fewer (28.9 to 25.8, uncertainty 1.7) with this switch alone, almost all of it in one of the three starts (-9.4, the others +0.9 and -0.8); whether it is general and why is not measured yet | verified (oracle and recorded games, original-bugs R117) |
| `fix.ui.points_after_landing` | after a founding the empire's sums still hold the ship that was used up (they are made before it is removed, for an outpost not at all) | the sums are made again without the ship (`sums_after_landing`). Recommended: the turn itself makes them anew | verified (oracle and recorded games, original-bugs R118) |
| `fix.economy.food_from_production` | building 16 feeds the people in up to four steps, but its account of the production goes down by a quarter of a step's price, so a colony with few workers ends below zero | the account goes down by the whole price, 2 production for 1 food (`EconomyRules`). Not recommended in Classic: less food in such colonies | verified (oracle, also on a played save, original-bugs R119) |
| `opt.ui.refit_price_shown` | the second REFIT window shows the stored cost of the pointed design as for a new ship | a line above it names the price of the refit (twice the difference, at least a quarter of the hull; `RefitShip::price`), and the design screen of a refit shows that price too (`DesignEditor::view`). Remake only: it changes what the windows of the original show | verified (live and oracle, original-bugs R120) |
| `fix.colony.spy_without_room` | a finished spy beyond 63 pays 100 BC and the upkeep of one, all spies leave the queue and the item that moves up is lost | it pays half its production like trade goods (all of it to a race with the trading trait, #1149) and no upkeep, the spies leave, the next item stays (`EconomyRules`), and the turn summary says that there was no room instead of announcing a spy (#2667). Not recommended in Classic: less money | verified (oracle, original-bugs R122) |
| `fix.colony.conquered_purchase` | the change of the owner after a conquest (0xECBF7) clears the queue and the progress, but not bought production that was left over (+0x12C) | it is cleared as well (`ColonyLoss::population_owner`), also when conquered colonists rise and win; a system handed over by treaty and the colonies of an empire that joins another keep both, as before. Not recommended in Classic: less production for the conqueror. Counts for computer empires, too (#2266) | verified (oracle, original-bugs R241) |
| `fix.research.first_turn_points` | the research step adds nothing while no field is chosen; a new game asks only after its first turn | the points are collected and count for the next choice (`ResearchRules`). Not recommended in Classic: it changes every start | verified (live and oracle, original-bugs R123) |
| `fix.ui.repeat_cost_shown` | the research window adds one level to the repeatable fields while it is open, so it shows 25000, 35000, ... for levels that cost 15000, 25000, ... | the cost without that level; the numeral stays (`ResearchRules`). Recommended: display only | verified (window live, cost oracle, original-bugs R124) |
| `fix.ui.research_turns` | the estimate of the turns left counts the turn that passes the cost, but not its chance, so it is one too high while the points are not above the cost | the chance of that turn counts (`Research::expected_turns`); also in the window's turns of the Remake. Recommended: display only | verified (live and oracle, original-bugs R125) |
| `fix.research.repair_tech_offer` | the start rule takes away technologies without use from three kinds of races, but not the repair after a battle from a race that has it as a trait | it is taken away at the start of a new game (`start_technologies`), and it is not among the hidden ones of which a race without a choice gets one later (`Research::reveal_app`, #1238). Not recommended in Classic: one choice less in its field | verified (rule by oracle, a recorded game offers it; that nothing else reads the technology is static, original-bugs R126) |
| `fix.design.refit_condition` | REFIT needs the fields 22 and 23; an empire with field 22, fuel and a drive builds warships before field 23 | field 22, fuel and a drive are enough (`cmd::refit_known`, the view and the order). Recommended: nothing changes once both fields are known | verified (oracle; the state stands in recorded games, original-bugs R127) |
| `fix.diplomacy.surrender_technologies` | the hand-over of a whole empire (`Endgame::absorb_empire`) goes over 83 numbers, the count of the research fields, so the technologies above stay behind | it goes over all technologies the new master may get (`EndgameRules`). Not recommended in Classic: the heir becomes stronger | verified (oracle, also on a council turn of a recorded game, original-bugs R128) |
| `fix.economy.scrap_count` | in the deficit step the sums are made before the scrapped ship is taken out, so its upkeep is missed until the next one goes | the ship is taken out first (`EconomyRules`). Not recommended in Classic: computer empires keep a ship more now and then | verified (oracle and a recorded game, original-bugs R130) |
| `fix.ui.lone_repeat` | NO to the question about a special colonist with REPEAT BUILD on still adds the repeat marker, also as the first line (`BuildQueueEditor::decline_add`); in the original the colony screen then stands still when items follow, which neither mode copies | NO adds nothing, and an order may not put a marker where it repeats nothing (one that stands there already may stay). Recommended | verified (live, original-bugs R10) |
| `fix.invaders.tables_in_save` | the invaders' cost cut and cleared ship maxima (`InvaderPrices`) live in program memory only: a load keeps the memory of the session, a new game keeps the cut costs | the tables are written to the sidecar (key `invader-prices`) or the Remake save (GAME key of the same name) with every save and read back on load (none saved = the rule values); a new game resets them; an original-format save file is not changed (the sidecar is a separate file). Not in Classic "Recommended": after a load the invaders are stronger than in 1.31 (they keep the cut costs) | verified (oracle, original-bugs Q13; round trip tested) |
| `fix.economy.job_memory` | the turn remembers the job values per race of the last calculated colony (`JobMemory`) and so does the program between two orders (#718), so a colony recalculated right after a change of its values (a building sold by the player or in a deficit, mineral event) produces with the old ones until another colony is calculated; when another colony was calculated last, as right after loading, a sale counts at once | the memory is off; every calculation uses the current values. Not recommended in Classic: it changes colony output in the turns where the memory is stale; in Remake "Recommended" | verified (oracle, original-bugs Q12, economy.md "Job memory") |
| `fix.leaders.spy_hunter` | the leaders' hunt (0x1018A3) asks for the better skill twice, so the plain one has no chance (`Espionage::leader_pass`) | the plain skill has 2 % x (level + 1); one more draw per such leader and turn. Not recommended: it changes play | original-bugs 133 |
| `fix.leaders.mind_reader_guard` | the test before a take-over (0xC622A) asks twice for skill 0, the plain spy hunter | it asks for the plain and the better mind reader (`ColonyAttack::mind_control_refusal`); also in the choice of the human. Not recommended: it changes play | original-bugs 134 |
| `fix.leaders.mind_reader_level` | the spy values (0x100A83) take level x 2 (better: x 3) for the defence, the leader for attacks (level + 1) | level + 1 for both; the diplomacy screen shows it. Not recommended: it changes play | original-bugs 135 |
| `fix.leaders.navigator_text` | the panel works the value out like all others, (level + 2) / 2, better x 1.5; the trip planner (0xFF799) gives level / 4 + 1, better level / 3 + 1 | the panel shows the planner's number (`leader_row`). Recommended | original-bugs 136 |
| `fix.leaders.navigator_at_once` | speed (+0x6C) and freedom from nebulae (+0x6B) are written with the order only (0xFFD08) | +0x6B holds the bonus itself, and `Movement::follow_pilots` puts the difference into the speed and counts the turns left again: before every move, after every order and at the end of a turn, so the map never shows an old number (#1434). Not recommended: it changes play | original-bugs 137 |
| `fix.leaders.captured_on_the_way` | the write-back of a battle (0x4B9E1) changes the owner and leaves the ship's leader word | a leader with travel time left goes to the pool (`End::unload`). Recommended | original-bugs 138 |
| `fix.leaders.gone_stays_gone` | a leader who is let go (0x933F2) is taken off a ship only when his employer still owns it, so a ship that was captured with him on the way goes on naming him. The routines that free the officer of a lost, scrapped or refitted ship (0x944A3; the removal of a ship asks for the post of whoever has travel time left) set "idle" without asking for the employer | whoever leaves is taken off every ship, and only who serves an empire goes idle: a free, dead or merely offered leader stays what he is (`leader_service.hpp`). Not recommended in Classic: it changes play | original-bugs R137 |
| `fix.leaders.only_serving` | the dismissal for a debt (0xEDFE0) asks for employer and upkeep only; the mark of a new level (+0x38) survives release and hire | only leaders in service are dismissed (`leader_serves` in `cover_deficit`); `commit` clears the mark, so it also helps leaders who were freed before. Not recommended in Classic: it changes play | original-bugs R142 |
| `fix.leaders.no_offers_to_fallen` | the offer roll (0x97A66) runs for beaten empires, too | no roll and no draw for them; whoever waits for the answer of a beaten human is free again (`Leaders::take_offers_back`), also those who were lost before the switch counted: an original save taken over with it, or a game whose rules are changed on the way. A Remake game that keeps the rules it began with keeps the fault. A hero whom an empire found in the turn of its fall, or who serves a beaten one in an older save, goes to the free leaders, and so does one who still waits at a star whose mark is gone, where nobody can find him (`Leaders::free_heroes_of_fallen`, #1438). Who is only on offer when the empire falls is free too instead of dead (`Endgame::empire_eliminate`, #1447). Not recommended in Classic: it changes play and the random numbers | original-bugs R143 |
| `fix.leaders.traveller_survives` | event 26 (0x100618) asks for the travel time after 0x944A3 has cleared it, event 8 never asks | event 26 asks before; event 8 leaves him to the removal of the ship, which sends him to the pool, and the news do not name him. Not recommended in Classic: it changes play | original-bugs R144 |
| `fix.leaders.discovery_first` | the windows after a turn (0xFE63E) ask for the offer before the arrivals | the arrivals where a hero is found come first (`turn_prompt`), all others stay where they are (#1753). When the hero takes the last place of his kind, the leader whose offer waits goes back to the pool in the same step, so nobody pays for him (#1221). Recommended. For people only: a computer player answers its offers first, as before | original-bugs 139 |
| `fix.events.diplomatic_events` | the pick of the other empire (0x23B7D) reads a bit of the first contact byte, so only empire 0 is ever found, and a change of a human's feelings is ignored (0x4E3B5) | the entry of each empire counts; the change is counted once, with the feelings of the one who is no human, and keeps to the limits of a relation by itself; the picks draw more numbers. Not recommended: it changes play. Two people are never drawn together (#1826) | original-bugs 142 |
| `fix.events.no_research_field` | kinds 3 and 18 (0x2230A, 0x206A2) do not ask whether the victim has a research field: with field 0 the news name the start of the tree, kind 18 empties the points and gains nothing | both are thrown away like a kind without a target, and another one is drawn; an empire whose choice after a finished field waits is hit as before, for kind 18 gives it the rest of that field. Not recommended in Classic: it changes play | original-bugs R140 |
| `fix.events.pirate_loot` | the loot of kind 15 is a signed word and its product 32 bits | the slot's third value holds the high word (`loot_of`), the news name it. Recommended | original-bugs 144 |
| `fix.events.supernova_no_research` | kind 24 needs turns x research of the star, 0 without research, and 0 left counts as solved | the research counts as at least 5 (`kLeastResearch`). Not recommended: it changes play | original-bugs 145 |
| `fix.events.large_empires` | the square of an empire's lead, its weight in the draw of a victim for events and invaders, has 16 bits: a lead of 256 weighs nothing | the whole square (`sim::lead_weight`). As long as every lead is below 256 the draws are the same. Who counts less than the empire that is left out (a person on the two easiest levels, for the invaders) keeps the original's weight (that is the next switch). Not recommended in Classic: it changes play | original-bugs R180 |
| `fix.diplomacy.council_memory` | a voter of the council takes 20 off its score for every step of its memory of the candidate's answers and gifts (+0x827, 0x161E4's score): a yes costs votes, a refusal brings them | the same 20 are added (`Council::leaning_score`); the weight stays. No draw changes. Only a person moves this memory (answers and gifts), so between computer empires it is 0 and their votes for each other stay (0 in every council of 1,200 measured games). The memory has no upper end and every technology given is a step, also one that is worth nothing: from 0, ten small ones in one audience make 200, on the three easier levels a sure lean. Measured 2026-12-29 (600 pairs of games each, 300 turns): a person who gives every empire up to ten small technologies right before a council is elected in 27 ±8 percent of the councils it stands in (without the switch 1 ±2), one who gives one every ten turns in 27 ±7 (1 ±1); on the two hardest levels 14 and 15. The computer empires' size does not change (people at turn 300 +0.1 ±0.5 percent) | original-bugs R232 |
| `fix.invaders.counts_less` | a person's people count 10, 20, 100, 150 or 300 percent by the level, with the pick for luck a third; the smallest empire's number is taken as it is. Who then counts less than that one weighs the square of what he lacks | he is left out of the draw like the smallest empire; when nobody else is left, the empire that counts most is the victim. Nobody below the smallest: the same draws. Not recommended in Classic: it changes play. Recommended in the Remake (S175) although a person has it easier with it on the two easiest levels late in long games (measured, #2069: as the only repair 5 % more people at turn 200, 17 % at turn 250, 31 % at turn 300, the computer empires 14 % fewer at turn 300; beside the other recommended rules 20 % more and 7 % fewer at turn 300; no clear difference on the other levels); the details of the switch say so (#2345) | original-bugs R183 |
| `fix.invaders.waves_go_on` | a wave needs an attack fleet worth a quarter of fleets and unspent points together; once the fleet has its largest size nothing can be bought, the points pile up and no wave leaves for some thousand turns (from about turn 510 to 1,050 on; a model of the rules) | points for which nothing is left to buy are not counted (`unspent_points`), so nothing changes before that; the points stop at 32,767 instead of turning negative, which would stop the building of ships. Recommended in the Remake since batch 161 (S178), not in Classic: games beyond that turn get harder, measured in 400 pairs of whole games: no change up to turn 600, at turn 1,000 the computer empires have 3.5 ±0.9 percent fewer people (#2116) | original-bugs R211 |
| `fix.events.finished_stays_finished` | the 1-in-20 roll of kinds 2 and 16 writes "running" over "over" | only while the event runs; the draw stays. Recommended | original-bugs 146 |
| `fix.events.new_owner` | an event keeps the empire it began with in its slot; a change of owner (0xECF41, 0xED48B) does not touch it, so the news of a comet, a plague or a boom (kinds 2, 16, 17) go on naming the empire that lost the colony, and that one counts as having a bad event | both parts of the event step (the draw and the effects) first give such an event to the owner its colony has now (`Events::follow_owners`), whatever way the colony changed hands. The step runs after the battles, once more behind the risings (step 38) and behind a council (step 46), whose refused ruling hands colonies over (#2587), so the news of the same turn are right. Pirates (14) and an anomaly (25) are left alone: they belong to a star, which several empires may share, and their news name only the star in all five languages (looked up in the data, 2026-12-30). No draw of its own; who can draw the next bad event changes, so the turns after it can differ. Without the switch no byte differs. A recording that holds the switch may differ behind a refused ruling, so the turn calculation went to 19 (`kTurnCalculation`). Not recommended in Classic: it changes play then. No shift of the difficulty in 400 pairs of games ([`balance.md`](balance.md)) | original-bugs Q41 |
| `fix.events.flux_test` | kind 2 is thrown away unless slot 9 runs; kinds 19 to 23 may come before their turn while it runs (0x2230A) | both are thrown away while it runs, the monsters also before their turn. Not recommended: it changes play | original-bugs 147 |
| `fix.events.monster_news` | the slot written by the battles is ended or changed by the event step of the same turn, before the news; result 0 of a battle writes nothing | `Events::monster_slot` keeps an attack until the news told it; the last value of the slot marks it and holds the empire the story names, so the slot's subject stays empty as without the switch and that empire can still draw a bad event. Each story more draws the number of its opening line, as every story does. The end of a monster is told only when it is gone, not when a battle ran out of its 50 rounds (#2113); one that the guardian, the invaders or another monster destroys is told as gone, without an empire (#2115). One that falls in the same round as the last defence of a colony without ships is told as beaten by the colony's empire (result 0; `strategic_combat`, `tactical_end_of_combat`). Recommended | original-bugs 148 |
| `fix.events.monster_leaves_once` | the retreat pass (0xE6E52) runs after the battles and once per empire in the supply step (0xED8BF) | the monsters roll only after the battles; fewer draws. Held back in Remake | original-bugs 149 |
| `fix.events.arrival_without_zoom` | 0xA1762 works in pixels of the map as it was left, so Classic hands the turn the scale of its map (#1233) | the scale that shows the whole galaxy; the draws differ from 1.31 only for a game played zoomed in. Classic only, not recommended: it changes play | original-bugs 160 |
| `fix.events.waste_for_all` | the climate is changed inside the branch that shows the clip to a human (0xE87D2) | for every owner; the clip stays the human's. Not recommended: it changes play | original-bugs 149 |
| `fix.diplomacy.relation_overflow` | the change of the attitude is added in one byte and limited afterwards (0x4E3B5), so beyond 127 it changes its sign | added and limited first, then stored (`Diplomacy::relation_event`); the lasting mood stops at -100 after each war and refused demand, too (#1832). Not recommended: it changes play | original-bugs 143 |
| `fix.diplomacy.exchange_is_yes` | the answer to an exchange an empire asks for (0x1A5A0) takes the number of the chosen line for the answer: only the first line raises its memory of a yes or no (+0x827), every other one lowers it, though both technologies change hands | every line is a yes (`apply_empire_answer`); no draw changes. Only a person answers such requests, so nothing changes between computer empires. Measured 2026-12-29 with a person played by a program that trades (1600 pairs of games, 300 turns): computer empires +0.1 ±0.3 percent people at the end, the person -0.3 ±1.4. With `fix.diplomacy.council_memory` every such yes also wins votes in the council. Measured together on 2026-12-30, always the same games of 300 turns with that switch on: games in which the person is elected change by -0.2 ±0.5 points for a person who trades (1200 games; elected in 14.7 percent of the councils they stand in, 15.8 without this one) and by -0.5 ±0.6 for one who also gives up to ten small technologies before each council (600 games; 29.0 and 28.7 percent): no difference beyond chance, because such a request comes only about once in two games. Not recommended in Classic: it changes play | original-bugs R230 |
| `fix.diplomacy.outdated_requests` | the answer to a request (0x1A5A0) carries it out whatever has happened since | `settle_requests` looks at every waiting request after a turn, after each answer and when the next person sits down, and takes back what no longer fits (`request_fits`), also an exchange with nothing left to choose (#2280); a refused ruling of the council takes all back (`drop_requests`). No draw, no change of the memory of gifts. Not recommended in Classic: it changes play | original-bugs R173 |
| `fix.diplomacy.person_after_computer` | the change of the mood in every turn (0x4DD6B) goes through the pairs i < j and always changes that of j, which does nothing when j is a person; the end of contradictory alliances (0x25BC6) does not ask whether the third empire is a person | `Diplomacy::attitude_drift` takes the pair the other way round when a person has the higher number; `Diplomacy::ally_conflict` leaves alliances with a person alone; `ally_attacked` can still bring such an ally into the war of the other one, with a message. No effect as long as people come first, as in every new game. Not recommended in Classic: it changes play | original-bugs R252 |
| `fix.diplomacy.promised_war` | a promise to end an alliance (2) replaces a promise of war against the same ally (0) in +0x897 | the promised war stays (`demand` in `commands_diplomacy.cpp`); it ends the alliance as well. The list of demands stays the same, so nobody learns what another person has been promised. It can only happen after two demands of a person in one turn: without them every game is the same to the last number. Not recommended in Classic: it changes play | original-bugs R253 |
| `fix.diplomacy.right_names` | the cascade of alliances (0x25AD2) notes the enemy at the index of the ally, the statement 0x46 reads the note about the person who hears it; and every relation event (0x4E3B5) writes its star, or 0, over the one a refusal (0x92) names turns later | `Diplomacy::ally_attacked` also writes the person's own number at the person's index; `Diplomacy::relation_event` writes the star only for the kinds 5 and 10, whose messages name one. Only words change: no draw, and no rule reads the two fields for these messages. Not recommended in Classic: the original's words | original-bugs R250, R251 |
| `fix.diplomacy.only_own_goods` | 0x53EDB writes the offer built last into the records of every person it asks, and 0x1AEB5 hands over what the giver does not have | the offer is kept per person (`Diplomacy::ai_ask_human`), the hand-over looks at the giver and at what the taker may get (`deliver_offer`; `may_hand_over` asks for a colony at the system), and `settle_requests` cuts the money of a waiting message and drops a demand for what is gone, for a tribute no higher than the one that runs, and for a tribute from whom the empire pays (#2661; a demand for more stays, as in the original); peace with goods becomes a plain peace. The draws stay. Not recommended in Classic: it changes play | original-bugs R172, R254 |
| `fix.diplomacy.growth_after_350` | the ask of a person (0x544A1) takes the number of the turn as the place in a list of 350 that starts anew when it is full | both places are taken modulo 350 (`Diplomacy::ask_choice`); the draws stay. Not recommended in Classic: it changes play | original-bugs R171 |
| `fix.diplomacy.counter_overflow` | the protection, the opinion of others and the refusal counter are added in one byte with a sign, and 130 turns read as -126 | every place that adds to them stops at -128 and 127 (`Diplomacy::count8`), and the reputation after broken agreements too (#1832); `turn_begin` takes a protection below 0 for 127, which heals running games. Not recommended in Classic: it changes play | original-bugs R170 |
| `fix.diplomacy.demand_dear_tech` | the answer to a demand (0x539D9) cuts its score to 16 bits: the price of a technology, 100 x value / own best finished field, passes 32768 early in a game or far behind in research, and the score turns positive (on the harder levels 100 x value does not even fit 32 bits) | the product is not cut and the score stops at the limits of 16 bits (`Diplomacy::demand_answer`); the draws stay. Harmless in a running game: asked only in the moment of the demand. Not recommended in Classic: it changes play | original-bugs Q24 |
| `fix.diplomacy.exchange_demanded_tech` | the lists of the exchange (0x26D19) are not built again after an accepted demand, and the exchange (0x1CB4D) does not ask whether the player has the technology by now: he gives his and gets nothing | the demand names what it brought, also a second technology that came with it (`CommandResult::exchange_lines_gone`), and the audience takes those lines out; an order for them is refused. A line whose technology is only worth less to the player by now stays in both modes and can be agreed to, as in 1.31. The Remake refused it before there was a switch, so a running game has it on; Classic refused it without a word until 2026-12-26 and does as 1.31 now. Not recommended in Classic: it changes play | original-bugs Q25 |
| `fix.diplomacy.spy_truce_pair` | the call of the demand (kind 5) always names empire 0, whose truce counter (+0x806) starts | it names the empire that asks (`demand` in `commands_diplomacy.cpp`). Recommended | original-bugs 162 |
| `fix.diplomacy.human_exchange_list` | the list leaves out everything the computer players' value routine rates 0 | between two humans a technology of value 0 that may be learned is listed last (`Diplomacy::tech_offer_list`). Not recommended: it changes play | original-bugs P94 |
| `fix.diplomacy.joint_war_price` | with eight empires the level of the offer for a joint war is worked out with the word behind the last empire: the first one of the next field (+0x6FF, empire 0) | with the values of the third empire (`Diplomacy::ai_wish`). With fewer or with 13 empires the original finds a zero and nobody asks; that stays. Not recommended in Classic: it changes play | original-bugs R138 |
| `fix.diplomacy.treaty_end_penalty` | the penalty for the end of a pact, an alliance or a peace (0x5138E) is a negative number that is taken away, so it is a reward, and it goes into the record of whoever is named as the breaker: the breaker likes the one he left better. Whose opinion each value is: [`../re/diplomacy.md`](../re/diplomacy.md) section 4 "Whose opinion" | the empire that was **left** thinks less of whoever broke the treaty (+0x6D7 of its record): 20 for a pact, 40 for an alliance or a peace, three times that when the one who was left has character 4, never below -100. The value the attitude drifts to (+0x61F) is one for both sides, so it falls (40 or 120) only when a **person** breaks an alliance with a computer empire; after an alliance between two computer empires, or one that a computer empire breaks with a person, it stays, else the one who was left would be disliked too. "Who breaks" is who really ends it (`Diplomacy::EndedBy`): the original names the person also when a computer empire ends the treaty because of something he did (an answer to a bad deed, a refused demand or request, a statement he hears). **It never recovers:** nothing in the game raises +0x6D7 (gifts, new treaties and time do not), a third broken treaty reaches the limit; gifts raise only the mood and the value it drifts to. An offer of peace counts it twice, in the hardness and in the score, so after a broken peace the next peace is 80 points harder against a draw of 1 to 100; an offer of alliance does not feel it at all (it stands on both sides of the sum). No other random numbers in the routine. On in the Remake for new games by the owner's decision (S162). Not recommended in Classic: it changes play. **The other agreements (#1759, S165):** the ends of trade and research (0x519AC, 0x5175B) and of a tribute (0x51C02) lower the same value in the record of whoever is named, about the partner and, for trade and research, about all others. With the switch the one who was left thinks less of whoever ended it (5, a tribute 10; 15 and 20 when he has character 4), and every living empire that knows one of the two does so by 5, after a tribute as well (#2458; the original asks nobody else there, S165 does). The attitude and the value it drifts to fall only when a person leaves a computer empire, by the rule above; the numbers are drawn in any case. The opinion of others (+0x7EE, with +0x7F6 and +0x7FE) is lowered about whoever really broke a pact, an alliance or a peace. A tribute counts whichever of the two has paid it. **Nothing stays against whoever was left:** an empire that ends the agreement itself does not set its grudge (+0x727), its refusal counter (+0x71F) and the reason it names in a refusal (+0x6DF); the last one it still writes down for the statement that names the ended treaty (0x30 to 0x38) and forgets it when that has been heard or the next turn begins. After a refused ruling of the council the person counts as the one who ended everything. Measured: "Three rules of 2026-12-27" below | original-bugs R150 |
| `fix.ai.character_picks` | the draw of the characters (0x589D6) tests ship defence for 20 and 40, ship attack for 25 and food for 1 and 2; the picks have 25 and 50, 20, and 2 and 4 | it tests the real values (`real_pick_value`); the number of draws stays. Only new games. Not recommended: it changes play | original-bugs 157 |
| `fix.combat.minefield_winner` | the defenders are counted as all records less the attackers left (0x40148), so each ship the mines sank counts as one that never dies | those records are taken off (`Combat::q_rounds`); the battle ends earlier and draws less. Not recommended: it changes play | original-bugs 165 |
| `fix.design.largest_class_simple` | the build list and the planner call the tactical design routine for class 5 (0x56460) also with Tactical Combat off | the simple design (`ShipDesign::strategic_design`), for computer players and for the human's order; it draws nothing. Not recommended: it changes play | original-bugs 166 |
| `fix.combat.bombing_loads` | the bombardment (0x42781) counts the loads of all weapons but missiles down before each of its ten rounds, as if they were reload counters, and firing takes another | only reload counters count down (`TacticalBattle::bombard_planet`), also in the trial that makes the forecast. Bombs draw more numbers. Held back in Remake | original-bugs 167 |
| `fix.ui.guardian_technologies` | the prize (0x980DB) lists its own technologies, those of the officer come before without a word | they head the list (`GuardianRewardCalls::name_gifts`). Recommended | original-bugs 154 |
| `fix.ai.fighter_space` | the design step for fighters (0x616A5) fills the space with the best kind and takes only the space of weapon 31 off the budget | the space of the chosen kind is taken (`ShipDesign::add_fighters`); no other random numbers. On in the Remake for new games by the owner's decision (S123) although such ships become weaker (at equal price 512 of 3,200 battles won against those without it; rare: 0 of 7,227 designs in 20 games of 150 turns, 58 of 14,476 over 300). A running game keeps its way, the Remake had the fault too. Classic: not recommended, it changes play | original-bugs 157 |
| `fix.ai.secret_attacks` | the number of the empire a secret plan is against (+0x7CA) is never written: 0 at first, -1 after the first plan was used. Later plans send no fleet, with several people only the first is attacked, and a plan against -1 can declare war on nobody (#1256) | the three places that make a plan note the empire (`Diplomacy::ai_ask_human`, `war_counter_message`, `refuse_empire`), and `AiFleets::invasion_plan` declares no war on a number that is no empire. No other random numbers until such a plan is carried out. On in the Remake for new games by the owner's decision (S135). Measured 2026-12-26 with `[.secret-attacks]` (people played by the planners, levels 2 to 4, up to 300 turns, 120 pairs of games each), without / with the switch: secret attacks on people 63 / 66 with one person among 6 empires, 55 / 107 with two of 6, 55 / 138 with two of 8, 33 / 159 with four of 8; people out of the game 85 / 86 of 120, 116 / 131 of 240, 153 / 173 of 240, 191 / 249 of 480. The second to fourth person, who were safe before, are hit about as often as the first. Harmless in a running game: a plan under way keeps its number, the next one notes it. `fix.ai.plan_owner` and `fix.ai.revenge_plan` need that number, too, and note it by themselves (`DiplomacyRules::plans_note_victim`), so 1.31's way takes all three off (#2778); the help texts say so. Classic: not recommended, it changes play | original-bugs Q23 |
| `fix.ai.plan_owner` | a secret plan looks at the owner of the colony before the fleet leaves, but at its arrival war is declared on the former owner all the same (0xDB257) | `AiFleets::invasion_plan` drops the plan (+0x7C7 = -1) before either of the two when the colony is gone or its owner is not the one in +0x7CA. A planet lost in an earlier battle of the same turn ends the plan as well (`BattleSearch::ai_target`): the fleet then chooses its target as any other, and nobody appears to explain a secret attack. The switch also makes every plan note whom it is against (`DiplomacyRules::plans_note_victim`), without which the check would ask for the wrong owner. It holds for every secret plan, also one that is under way when the switch is set. Orders of the ships and the wait stay. On in new games of the Remake (S203, 2026-12-31, #2668). Measured in the same games: 973 of 1000 the same to the end, colonies he lost 3643 / 3639 (-0.1 ±0.3 percent), beaten 780 / 780; the computer empires at turn 300 within 0.3 percent. Classic: not recommended, it changes play | original-bugs Q43 |
| `fix.ai.revenge_plan` | the answer to a grievance (0x4F59B) makes a plan but starts no wait (+0x816), so `ai_ask_human` drops it in the next turn, before a fleet can leave | `Diplomacy::war_counter_message` sets the wait to 21, the shortest of the other plans, or leaves a longer one, so a fleet has 20 turns to leave; no draw. It also notes whom a plan is against (+0x7CA), at all three places that make one, as `fix.ai.secret_attacks` does: after the first secret attack that is nobody (-1), and a plan that lasts would declare war on nobody and break a pact on one side (#1256). On in new games of the Remake (S203, 2026-12-31, #2583). Measured 2026-12-31, one person whose spies sabotage every empire he knows. `[.secret-attacks]`, 1000 games on levels 2 to 4, each arm up to the earlier end of the pair (± = 19 of 20 cases): colonies he lost to attacks 3605 / 3639 (+0.9 ±0.8 percent), beaten 780 / 781, 958 games the same to the end; plans of revenge dropped in the next turn 55 of 78 / 2 of 68. Together with `fix.ai.plan_owner` 3600 / 3630 (+0.8 ±0.8), beaten 780 / 781. `balance.py`, 600 games on all levels with the same person: people, production, technologies and warships of the computer empires at turn 300 within 0.5 percent, beside the recommended rules and on the original's; there alone he lost 2.5 ±2.3 percent more colonies. Harmless in a running game. Classic: not recommended, it changes play | original-bugs Q42 |
| `fix.ai.strong_ships` | the needs pass, the planner and the escort of colony ships take the low word of a strength signed, so a ship above 32767 counts as below zero; the defence of a star counts a ship as 32767 at most; the score of a target cuts its products to 32 bits | the whole number (`Ai::planned_strength`, `AiFleets::escort`, `AiFleets::fleet_strength_at`, `AiFleets::idle_fleets`, `AiFleets::target_score`), also when a fleet at a star weighs the colonies there (`BattleSearch::best_colony_target`, #2586); the threat of a star (threat x value) and the sum added to the staging star stop at the top of 32 bits instead of beginning again at 0 (`AiFleets::kept_threat`, #2031). No other random numbers until such a ship exists, a colony is worth more than 32,767, or a threat passes 32 bits, which many weaker ships together can do, too. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q30 |
| `fix.ai.settlers_when_behind` | a yard orders a colony ship when `rnd(100)` exceeds the lead of the largest empire + 50: from 50 on never | the threshold ends at 95, so 5 in 100 remain. The number of draws stays until an order is given. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q31 |
| `fix.ai.ships_on_order` | ships in the yards count with a strength of 0, so an order does not lower the need | their strength is worked out from the design (`Ai::ordered_ship_strength`), for the needs of their owner only and off the need at once, never read as below zero, also without `fix.ai.strong_ships` (#2033); the tables of the fleet planners do not know them. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q32 |
| `fix.ai.spy_groups` | a second group of up to 63 spies replaces the first at the same empire; all spies of an empire are added up in a byte | an empire with 63 leaves the draw (`Espionage::ai_spies`), the rest stays home; the sum ends at 255, and so does the wish for new spies (`Ai::compute_needs`, #2032). Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q33 |
| `fix.ai.spy_targets` | the weight of an empire a computer player may send spies to is multiplied by 100 - its spy defence and cut to 32 bits without a sign: above 100 it becomes huge | whole numbers, a defence above 100 counts as 100 (`Espionage::ai_spies`); as in the original it counts only when the empire has a spy at home; weights that do not fit into the draw together are halved together, so each keeps its share. The same random numbers and the same choice as long as no defence passes 100 and no product 32 bits. Not recommended in Classic: it changes play then. Measured: "Plans of the computer players" above | original-bugs Q38 |
| `fix.ai.heavy_mount` | with two beams or more the heavy role compares weapons that take no heavy mount and sets it | only weapons with the mount; when none of them gets through the shield and another was left out, the role stays empty and its space goes to the next step. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q34 |
| `fix.ai.shortage_as_wealth` | the root of a number below zero is 65535: industry - 15 in the value of building 38, income / 64 in the building values and the planner's reserve, the treasury of an empire in debt in the choice of a roaming monster (255 instead of 0) | 0 (`aiu::isqrt_of_balance`). The building values count for a person's colony that builds automatically, too, the monsters for everybody. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q35 |
| `fix.ai.design_rival` | designs are made against the first empire that is not out, met or not | against an empire it is in contact with, the worst conflict (4 to 6) first, then the first of the list; without contact against itself (`ShipDesign::rival`). The helper for a person's own free designs already shows the routine only his own empire. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q36 |
| `fix.ai.better_shield` | 10 percent off for each level a ship's shield is better than its owner knows, nothing for an old one | the other way round (`Ai::strength_by_shield`). Changes the strength of every ship with an old shield, so also which warship an empire without money scraps first (a person's too). The invaders (no shield in the record, 7 as the best their side knows) and the monsters count in full either way. Not recommended in Classic: it changes play. Measured: "Plans of the computer players" above | original-bugs Q37 |
| `fix.turn.economy_step_first` | the turn runs the player economy step (31) after the colony calculations: a finished build that leaves trade goods earns them in the same turn; new upkeep is not paid yet (a new ship is not counted, a new building or spy gets its upkeep given back) | `run_turn` calls step 31 right before step 22 (colony step), the steps in between keep their order (1.40b23, `fixes-140b23.md` item 12); the draw order of the turn changes. The new ships of computer empires lose their mark after the colony step, so the next booking pays their command points (#1771). Only the money and the research are booked early: the worth of the known technologies (graph, ranking of the news, #2006) and the warnings of a nearly empty treasury and of missing food or freighters (#2007) go by the end of the turn, at the place step 31 has in 1.31 (`close_early_booking`). A field finished in this turn stays the target until the next choice, so no lucky event completes it once more (`EventRules::research_comes_first`, #2003); another event is drawn. The income booked is that of the start of the turn: no such trade goods, and a completed building, freighter fleet or spy pays no money back (`EconomyState::completion_pays_back`), so what is new costs and brings nothing in its first turn, as ships do in both. The same in Classic and Remake. Here the remake differs from 1.40b23 on purpose, which would pay the money out as extra (#495, decision S72). Recommended in the Remake (S179) although it makes the computer empires weaker late in long games; the details of the switch say so ([`balance.md`](balance.md)). Sold or replaced buildings and a spy without room are refunded as before | verified (item 12; played turn 2026-12-23, `fixes-140b23.md` item 12) |
| `fix.turn.order_of_people` | with several people at one computer the star of a random event is looked for by the owner marks of whoever ended the turn or was asked last, and the notice about invaders draws as often as it concerns who sits down | every empire counts that a living human knows (`Events::pick_star_owned`), and the draws of a first look at the news are taken back (`begin_seat`), so they change nothing later; the wording may still differ from person to person. No effect with one human. A running game keeps its way. Not recommended in Classic: it changes play. The proof: three people in every order, `tests/app/same_game_test.cpp` | original-bugs R145 |
| `fix.galaxy.home_planet_minimum` | a home system gets `3 - count` planet attempts, each may re-roll an occupied orbit | after those attempts (same draws) further attempts go on, at most 60, until the home system has 2 planets; galaxies where 1.31 already reaches 2 are identical. A deliberate difference from 1.40b23, which replaces the 3 attempts by "until 2": we keep the 1.31 draws and only top up | verified (1.31 side, galaxy-generator.md); the top-up is our design |
| `fix.ai.colony_worth_flags` | the AI rates a colony with the food, water and gravity picks of the colonists' empire, asks the cost of defence buildings at colony 0 and takes the danger mark of the colony whose number is the list position | the picks of the empire that rates; cost and mark of the colony that builds (`AiRules`) | verified (oracle, Q2) |
| `fix.combat.damage_quirks` | a ship's evasion special saves a stack with the ship's number; structure-breaking weapons add half the hit twice; the speed modifier of missiles does not count for their defence; in a quick battle every weapon of a ship starts at the target of the turn's start, even a wreck | special only for ships, half once, speed with the modifiers, the next weapon goes on with the target the last one ended with (`CombatRules`) | verified (oracle, Q1) |
| `fix.combat.fast_ships_without_drive` | battle by hand: a ship without a drive has combat speed 0 also with the fast-ships trait, and counts as an orbital base (its place, its turning, no retreat of the computer, the attack bonus of a base, the colony's base lost at the end, the full armour of a base in the panel and in the window of SCAN, #1047) | `counts_as_base`: a ship that an empire has built is a ship (guard monsters stay as they are, also when an empire has taken one); `Combat::drifts`: with the trait it has speed 4, which holding beams slow as usual, it may retreat, and the computer's estimates, moves and retreats use that speed. Not Classic "Recommended": it changes such battles | speed verified (oracle, DOSBox, 2026-12-24, Q21) |
| `fix.combat.out_of_range_reads` | quick battle: the four hits of the colony's big battery are lost when every attacker came worn out | they strike the living attacker the colony aims at. Such a battle goes on also without the fix (since #871; before, it stopped and was resolved at once). Recommended: nothing changes without that case | verified (oracle, 2026-12-19, U3) |
| `fix.design.own_prices` | the weapons of an AI design cost and need as much room as for the human at the computer, with several humans for the one who ended the turn last | as for the empire the design is for (`DesignRules::fix_own_prices`: the "current player" of `with_ship_design` and `Ai::sync_design`). From the first designs of a new game on. Changes AI designs, so not recommended in Classic | verified (Q22, #938) |
| `fix.design.tech_of_player_zero` | four steps of the AI ship design read empire 0's technologies | those of the empire the step asks about (the rival or the AI itself; `DesignRules`), from the first designs of a new game on (#976) | verified (oracle, Q3) |
| `fix.galaxy.generator_quirks` | one list of food-poor bodies for all homes; the planet limit tests another body than the one it removes; monster distance in pixels | a list per home, the body itself, and in the Remake Orion's planet and planets with a find stay (#2634, #2635); the number of the monsters is the original's, their distance as large as the map allows, in units (#1760, [`map-generator-options.md`](map-generator-options.md) "Space monsters") | verified (Q5) |
| `fix.galaxy.nebula_kind_repeat` | two nebulae can have the same picture | a kind that is taken is drawn again (`GalaxyOptions`) | static (U7) |
| `fix.galaxy.lone_wormhole` | a wormhole without a partner gets partner 0, the guarded star, one way | such a star has no wormhole; cleared after all wormholes are drawn, so nothing else changes (`GalaxyOptions`) | verified (original-bugs 2.8) |
| `fix.galaxy.nebula_mark` | the picture of a nebula is read 4 bytes too early: marks of the stars, nebulae of battles and the slowing of ships lie 12 units left of the cloud | see "Where a star lies in a nebula" below | verified (original-bugs 2.8) |
| `fix.galaxy.neighbour_promise` | the planet promised within 4 parsecs of each home can be guarded or gone in the finished galaxy | see "The planet near each home" below | verified (original-bugs 2.8) |
| `fix.newgame.advanced_start_lists` | stale records in the planet lists, and a round that not every empire can finish is taken back at the wrong planets, so empires start with different numbers of colonies | lists per empire, the round is taken back completely: every empire has the same number (`GalaxyOptions`) | verified (Q4) |
| `fix.research.ai_quirks` | the AI compares the weight of a tier with a rival's tier and guesses research time with empire 0's points | tier with tier, its own points (`ResearchRules`). Recommended in the Remake (S179) although it makes the computer empires weaker late in long games; the details of the switch say so ([`balance.md`](balance.md)) | verified (oracle, Q3) |
| `fix.design.refit_value` | when a refit is finished the ship's cost is worked out with the technologies of the person at the computer (`set_up_economy`), who can be somebody else when several people play | with those of the owner (`TurnSmallRules::fix_refit_value`). Not recommended in Classic: scrapping and the next refit bring and cost another sum | verified (oracle, original-bugs B22) |
| `fix.design.research_prices` | a level of a repeatable field, the second feudal government, the technologies of the star marks and a field that closes after a gain change what a ship costs; a person's six stored designs keep the old price until a technology renews them, while the design screen shows the new one | they are priced again at once (`ShipDesign::reprice_designs`; no draw, ordered ships keep their price, computer empires untouched). Not recommended in Classic: it changes what a ship costs | static (original-bugs R198) |
| `fix.events.monster_end_told` | the news never tells that the last kind of the roaming monsters was destroyed or has left: `news_variant` gives nothing for event 23 at its end (`turn-reports.md`) | the two stories of the data come (`every_end`). Not recommended in Classic (owner, 2026-12-25: Classic stays silent); a news broadcast draws one number, so the random numbers after it differ | verified (oracle, original-bugs B21) |
| `fix.ui.message_to_colony` | a click on a message about an own colony in the turn summary of the information screen closes the screen and shows the map (`info-screen.md`) | it opens the colony (`open_info_screen`); the summary that opens by itself after a turn always did. Recommended: display only | verified (original-bugs B20) |
| `fix.ui.planets_both_ships` | planets list with a colony ship and an outpost ship free: the outpost button is lit but takes no click before the first question of the list, the letters on the small map stand on each other, the line is that of the other kind (`planets-list.md`) | the button works, "oc" is written, the line is that of the chosen kind (`PlanetsListScreen::set_both_kinds_faults`). Recommended: display only | verified (original-bugs B19) |
| `fix.ui.panel_after_order` | after a move the fleet panel often shows the ships that were just sent instead of the ones that stay (a grid place used as a rank in the ship table) | it shows the ships that stay, or the ordered ones when none stays. Recommended: display only | verified (original-bugs B10) |
| `fix.ui.panel_place` | on the right side of the map the fleet panel stands at 527 less the width of the panel shown before (200 before the first): 2 pixels further right from the second opening on (`fleet-panel.md` "Opening and closing") | always the place of the first one (527 less its own width, 2 less for the small box). Recommended: display only | verified (B13, #285) |
| `fix.ui.score_icons` | score screen: an empire with fewer than 16 people shows an inhabitant of another colony in the rest of its icon row; fewer than 16 captured colonists show race 0 first (`hall-of-fame.md` "Icon rows") | the race's own inhabitants repeat, and only the races drawn are shown. Recommended: display only | verified (B14, #235) |
| `fix.ui.list_put_back` | colonies list left with colonists in hand: they work again, but the colony's and the empire's numbers stay without their work until the next calculation | the numbers are calculated at once. Recommended: a turn ended right then counts their work as missing, which nobody wants | verified (original-bugs B15, #235) |
| `fix.ui.battle_report_names` | the report of an automatic battle names monsters and invaders in English in every language | the names of the data's language; no effect with English data. Recommended: display only | verified (B12) |
| `fix.ui.queue_moves` | build screen: moving an item with a repeat marker deletes the item behind the pair; an item moved onto a repeated one takes its marker over; building 11 stays in the ship list after the last free planet is taken, a click on it then adds the next entry; an item taken out through the list leaves the pick on the item behind the picked one; YES at the question about endless items also takes the one at the end ([`../re/build-screen.md`](../re/build-screen.md) "Editing") | item and marker move as one, nothing is lost; the list follows the queue; the pick stays with its item; the endless item at the end stays. Recommended: a lost order is never wanted | verified (original-bugs B16, #235) |
| `fix.ui.load_list_month` | LOAD for several players (Classic): the dates of the list have no month | the month stands before the day, as in the main menu's list. The list stands before a game, so the choice of the last new Classic game counts (`last_rules_classic`); none yet = the original. No effect in the Remake, whose list is its own. Recommended: display only | verified (hotseat.md, #604) |
| `fix.ui.load_slot_number` | the same list: the notice for a slot that cannot be opened names the number one too low | the slot's own number; chosen as above | verified (hotseat.md, #604) |
| `fix.ui.refused_boarding_list` | battle: while the box of a refused boarding is open, weapon lines light up that bear on the ship under the corner of the pointer (`tactical-boarding.md` "The weapon list under the warning box") | the list stays as it was. Recommended: display only | verified (B18, #615) |
| `fix.ui.no_transport_text` | the fleet panel's transport button without a marked transport prints the text of another box | the text that belongs there. Recommended: display only | verified (B11) |
| `fix.newgame.mutation_choices` | race picks chosen again: the price of the owned step of a trait is read with the choice of the trait before it (the government for the first), so steps that fit stay closed | the trait's own price. Recommended: it opens only what the sheet's own prices allow, once in a game | verified (V184, #859) |
| `fix.ui.troop_numbers` | boxes of an invasion and of the garrison: the strength leaves the computer's bonus of the level out although a line lists it; no line names the governor whose skill counts, and the garrison box shows the strength without him; the box after a raid lacks the attackers' strength (V182, #857); the box after a capture leaves the bonus of the level out like the first (#1148) | the strength of the fight and all lines that make it up; a bonus below 0 has its line, too. Recommended: display only | verified (V180, V181, #855, #856) |
| `fix.ui.scrap_message` | scrapping a ship another empire built: an empty computer slot can be drawn (a message without a name), a weapon in two slots can be named twice | only new technologies, each once; no message without one. What is learned does not change. Recommended: display only | verified (V190, #863) |
| `fix.ui.fleet_scroll_bar` | fleets screen and ship officers page, another fleet: the arrows place the bar with the height of the fleet before (fleets) or keep the old first row (officers); a click on the officers' small map stops scrolling; the officers' thumb is covered by the picture of its track | first row, right place, and the thumb in the blue of the fleets screen. Recommended: display only | verified (V188, #861) |
| `fix.ui.artifact_technologies` | a find of artifacts that rolls two technologies and finds only one sends no record | the one there is moves to the first place of the record (`battle_step`); the gain, the draws and all tables stay. Display only, off in Classic | original-bugs R231 |
| `fix.ui.build_time` | the build screen's build time is `cost / industry + 1` (0xBDBB9): one turn too many when the cost divides evenly, and the industry upkeep is not taken off | the turns from nothing by the count of the colony screen and the colonies list (`sim::turns_to_build`). And at a production blackout a bought or fully paid item reads "never", as every other item there, not 1 turn (#2204). Remake recommended; in Classic's bug-fix menu, off at first (coordinator, 2026-12-27) | static (original-bugs R152), #1706 |
| `fix.ui.captured_label` | the ship window opened on the map says "captured" for every ship after a captured one was looked at in a battle | never there. Recommended: display only | verified (V192, #864) |
| `fix.ui.right_button_after_load` | several humans at one computer: a battle of the turn that runs right after loading the automatic save ignores the right button, as no map was opened yet | it turns the ship as in every battle. Classic only, the Remake always lets it work. Recommended: the turn itself follows the same rules | verified (P90, #868) |
| `fix.ui.last_race_text` | picture choice of a custom race, sentence of the race used last: half a unit less food reads 0, half a unit less money 1; the poor home is missing | -1/2 with its sign, and the poor home. Recommended: display only | verified (V173, #848); the poor home static |
| `fix.ui.no_last_race_button_multiplayer` | the picture choice of a custom race offers the race used last also to several humans | not in games of several humans at one computer (#844). Recommended: as 1.40 | static (B9) |
| `fix.ui.hidden_ship_counts` | box of a star, line and filters of the fleets screen: the number of a foreign fleet's ships comes from all ships of that empire at the place, also unseen ones | the ships the viewer sees. Recommended: display only | verified (V169, #845) |
| `fix.ui.unseen_guard` | planets list with an officer who knows the galaxy: a guarded star nobody visited is listed as free | the guard is named, also in the questions before a ship is sent and before new ships are relocated (#1511), and in the box of the star, a black hole included, and in the battle forecast (#1834). Recommended: display only | verified (V171, #846) |
| `fix.ui.values_in_sentences` | Spanish and Italian: sentences that name other things than the English ones get the values of the English ones: the ship stands for its officer, turns for settlers, the empire for the star; the smallest galaxy reads medium | every place gets what it names (`app/src/translated_sentences.*`, `ui::FleetsHooks::fix_values_in_sentences`). A number the original reads from outside is 0 without the switch, a text empty. Recommended: display only |
| `fix.ui.planet_numbers` | facts of a planet: half a unit of food is cut, in the question before a colony it is ".1" (Q18); a tolerant race reads "no extra maintenance" on the bad climates and pays it; planets list: 50 percent for a heavy gravity race on little gravity, the economy takes 25 | the numbers of the economy step; the Remake's note of a planet in the colonies list counts the viewer's race, too (#1705). Recommended: display only | verified (V172, V174, V175, #847, #849, #850) |
| `fix.ui.ship_numbers` | ship design: the engine upgrade counts twice in beam defense, the targeting device is missing in beam attack; ship window on the map: half of the race's trait in missile evasion, and the speed without the extra parsecs of a race with fast ships (#1081); Tactical Combat off: all damage off the structure ("-8 of 4"); scan of a ship in a battle: no extra parsecs either (#1833); scan of a planet: its shield plus the owner's best ship shield, although that protects only standing defenses; an officer still on the way to the ship counts in attack, defense and evasion, although no battle counts with him (#2664) | the numbers of the battle; without Tactical Combat the share of its points a ship has left there, off the armour first. Recommended: display only | verified (V176 to V179, #851 to #854) |
| `fix.ui.settlers_lost` | the record of settlers knows a blockade and a full colony only; behind a closed star (event 25) or without an own colony they are lost and told as arrived | byte 7 of the record says why (`SettlersLost`), the summary and the message log use a sentence of the program. The original and older versions of OpenMOO2 do not read that byte. Only the display: recommended in Classic, too | static (original-bugs R139), #1301 |
| `fix.ui.trip_report` | colonists sent to another star, a part of them refused: the report about those who left takes the turns and the blockade of the goal from the colonist tested last, and the test empties both before it refuses one (0xFEE4C, 0xB9E94): "0 turns", no blockade | the values of the last one who left. Recommended: display only | static (original-bugs R146), #1476 |
| `fix.ui.unexplored_star_name` | planets list: a click on an unexplored star of the small map opens the box that no planets of this star are listed, with the star's name (0x9D252 asks nothing before); the dialog of a monster that demands money names every star under the pointer (0xCC491); the planets list's question about re-routing a ship names a goal that was never visited (H 0x139) | the box says that the star is unexplored, in words of the program; the dialog shows the data's word for it; the question names no star (H 0x13a). Recommended: display only | static and verified (original-bugs R147, R149, R184), #1483, #1548, #2023 |
| `fix.ui.map_stays` | the opening of the windows of a star (0xC702E) centres the zoomed map on the star when it is in sight, with the growing boxes also when it is not; nothing moves it back | the view stays; a window whose star is out of sight does not grow (`open_at_star`). The Remake's camera never moved. Recommended | verified (live 2026-12-24, 2026-12-26 and 2026-12-29, original-bugs 141) |
| `fix.ui.race_traits_all` | race statistics: a card has room for the government and ten traits, more are cut off | closer lines, then the small letters. Recommended: display only | verified (V183, #858) |
| `fix.ui.system_question_side` | two people at one computer: the question about an offered system keeps the picture of the scene before it, so the asked one sees his own ambassador (0x1A1FD, [`../re/hotseat.md`](../re/hotseat.md)) | the question has the ambassador and the name of the one who offers (`AudienceSystem::asks`). Only the picture: the same draws, orders and words. Recommended | #1384 |
| `fix.ui.star_and_planet_icons` | small maps: a brown star has the grey mark also with a colony; system list of the colony screen: the smallest pictures of the first three climates are swapped in the file, and a planet built where an outpost stood keeps the outpost's old climate (#2256) | the owner's color; pictures in the order of the other sizes; the planet's own climate. Recommended: display only | verified (V186, V189, #860, #862) |
| `fix.ui.spy_points` | races screen and the spy skill of a leader: a percent sign behind points that are added to a roll of 1 to 100 | "+49". Recommended: display only | verified (V197, #865) |
| `fix.ui.serious_reports` | turn summary with "only serious reports": a ship, building or leader given up for want of money does not open it | it does. It also opens for a base that finds no planet to settle and is paid back: the record is the same. Recommended: display only | verified (V198, #866) |
| `fix.ui.relocate_unexplored` | fleets screen, F5, and Classic's map, F4: an unexplored star is taken as the goal of all relocations and named, with F5 a black hole, too | refused as in the normal way. In the Remake F5 is the quick save, so there it acts only when the player has moved that key. Recommended: it changes play only at such a star | verified (V199, #867) |
| `fix.ui.planets_send_choice` | planets list: after every click on a row the kind of ship is chosen anew, colony ships first; after the last one the next click sends an outpost ship without a question | the player's choice stays, also when a restriction empties and refills the list (#1830); without such a ship none is chosen and its button stays dark (#1831). Recommended: no rule changes | verified (P208, #896) |
| `fix.ui.race_selection_custom_button` | after Escape from a race sheet opened with a picture the custom button of the race selection has the label of the last race | its own label. Classic only, the Remake always has the right one (#900, #1109). Recommended: display only | verified (B9, seen 2026-12-24) |
| `fix.fleets.consumed_ship_revive`, `fix.fleets.chain_bounds`, `fix.ui.redraw_bounds_checks`, `fix.ui.no_false_vesa_message`, `fix.ui.modem_info_button_disabled` | defects of the original's code or screens (stale fleet list, unchecked walks and redraws, VESA test, modem button, race selection extras) | the remake has no such code path: move orders read the real ship state (a used ship is refused as `bad_ship`), list walks and drawing are bounds-checked, there is no VESA test, or modem play. The ids are registered as implemented (structural, no code switch) so the menu and the presets are complete; enabling them changes nothing | static (1.40b23 items 3, 6, 10) |

### Where a star lies in a nebula (`fix.galaxy.nebula_mark`, #881)

**Rule: a star is inside when at least half of the space around it is cloud on the map.** "Around it" = the 149 cells within 7 cells (21 units) of the star in the
smallest picture of the nebula, "cloud" = a cell above 5, the original's own limit, which also decides where ships are slowed down.
Why not the one pixel at the star: the star's own picture hides it, the player sees the ring around the star, and single dark pixels lie all over the bright parts. Measured with the pictures of
all 12 kinds at three map scales (47,481 places): how much of that ring is visibly brighter than the sky, for five limits of "visible" from 6 to 24 of 255. In places that are
clearly inside or outside, 1.31 is wrong in 9.3 to 11.9 %, the right pixel alone in 8.2 to 11.1 %, this rule in 4.2 to 6.6 %. **The limit of 5 is a judgement:** cells of 2 to 5 are a faint grey that can
be seen (17 to 46 of 255, the sky has 0; captures of the original, 2026-12-24). Counting them, too, gives 2.4 to 3.0 % if so faint a grey is cloud for the eye, but 9.8 to 10.9 % if it is not.
The marks are made with a new galaxy; a saved game keeps its own. Battles with the switch on go by the star's mark, so mark and battle always agree. Ships in flight are slowed down where
the cloud is (`load_movement_nebulae(..., true_place)`). A black hole that touches a nebula is still found in 1.31's way, because another result there would change all draws after it.

### The planet near each home (`fix.galaxy.neighbour_promise`, #882)

**Promise: within 4 parsecs of every home stands a star that is no home, has a planet and no guard, and no black hole lies on the way.** It is checked after the guarded star
has its place and the number of planets is limited, before the monsters are placed. If it does not hold: the nearest free star in reach that only lacks a planet gets one; else the nearest star that no other
home needs moves next to the home, to a free place on the map. Then no monster goes to the last such star of a home. Where the promise holds already, nothing is drawn and the galaxy is the same
in every byte. Advanced start: another empire may have a colony there already. Test over many seeds with a player's data: `tests/content/galaxy_seeds_test.cpp` (hidden).

**Together with `opt.galaxy.rich_neighbour_planet` (#1485):** one such star of every home has a first planet that is at least large and rich in minerals, and no monster goes to the last one. After the
promise is kept, the nearest star that can be settled is improved, unless one is strong already; nothing is drawn. Before 2026-12-27 the improved planet could lie behind a black hole or under a guard. Either switch
alone makes the galaxy it always made. Saves and recordings hold the galaxy itself and go on unchanged. The map of a campaign with a fixed seed is still made the way before
(`GalaxySettings::rich_neighbour_any`, set from `NewGameSettings::drawn_for`), so it stays the map its author saw.

`opt.view.cloaked_ships_stay_hidden` (open-decisions 0.1 item 1) is an optional Remake rule change, off by default and in
no preset: `sim::ViewOptions` (`view_options_from(ids)`, the third parameter of `galaxy_view`; the app reads it from the
sidecar). With it on, a ship with one of the three cloaking/stealth/phasing devices (bits 6, 23, 31) that works gets the
stealth value 500 for each; a destroyed device hides nothing (#1153), as `fix.combat.broken_cloak` has it in a battle. 1.31
(off) counts only the damaged bits, so there it is the other way round. Every screen that shows foreign ships takes the
view with the options of the game (map, star box, fleets, lists, forecast). `opt.tech.cloak_expires_for_all_players` (item 2, off by
default and in no preset) and `opt.combat.special_destroys_with_initiative` (item 3, in "Recommended") act only in tactical
battles with ship initiative on (`sim::TacticalOptions`, [`../re/tactical-ai.md`](../re/tactical-ai.md)
section 19): the first updates cloaks, fired weapons and the point-defence range of every player's ships after the round's turn, the second runs
the vortex step of both sides, so a held ship is destroyed two turns later as without ship initiative. Neither is
offered in Classic.

**`opt.combat.auto_may_retreat`** (#707; decision S87 of 2026-12-24: wanted, off at first; Remake only, in no preset): in a tactical battle
the ships a person leaves to AUTO give a hopeless battle up, as those of a computer player do. It is off because it takes the decision about
a lost battle out of the player's hands.

- **The rule is the computer players' own** ([`../re/tactical-ai.md`](../re/tactical-ai.md) section 6): at the start of every side's turn one volley
  of all ships is compared; when the enemy would destroy more than five times the share of hit points that the own side would, every ship of the side with a drive
  gets the order to retreat and leaves at the start of its next turn. A device of the other side that forbids a retreat
  forbids this one too, and a ship that a campaign holds fights to the end. Afterwards the ships fly home as after the RETREAT button.
- **When:** only while the side is on AUTO at the start of the turn, and only for an empire with another colony (`BattleFight::refuge`,
  the condition of 0xe7303, asked for the person's own empire). Also against monsters and invaders: the RETREAT button
  works there too, though the computer players never fight such a battle on the battle screen. Taking AUTO back does not cancel a retreat that was already ordered.
- **A ship without ammunition** (#1244): on AUTO it leaves in 1.31 already, but when the computer player it fights has another colony (section 4
  there, *static*). With the option its own side's colonies count, as in a hopeless battle; without it, and in Classic, it stays as in 1.31.
- **Not while a hyperspace flux runs** (#1246): a beaten side loses every ship that withdraws then (`BattleSearch::flux_takes`), so AUTO fights
  on. Ships of a race with the fast-ships trait and those that keep a colony at the star are not lost and may go. The computer players flee all
  the same, as in 1.31.
- **Not part of it:** a battle the game decides without the battle screen.
- Code: `TacticalBattle::may_give_up`, `TacticalOptions::auto_may_retreat`. Off, nothing is calculated and no random number is
  drawn. Tests: `tests/sim/tactical_auto_retreat_test.cpp`, `tests/sim/battles_test.cpp`.

**`opt.events.come_again`** (#1284; decision S151 of 2026-12-26; Remake only, on in new games): a kind of random event can come again 20 turns after it is over. 1.31 draws every
kind at most once in a game ([`../re/events.md`](../re/events.md) "Every kind once in a game"). Code: `Events::count_waiting`, at the end of the event step.

- **Which mark says that a kind has come:** the state of its slot. 0 = can be drawn, 3 = over. The switch empties the slot again; the draw itself is not changed (its chance, its five tries, its conditions).
- **The wait** stands in the timer byte of the closed slot (100 + the turns left; nothing reads the timer of an event that is over). End told in the news of turn T: the earliest new one is drawn in turn T + 20.

| Kinds | Over when |
|---|---|
| 0, 1, 3 to 8, 10 to 12, 15, 18, 28 | at once, in the turn they come |
| 2 comet, 24 exploding star | the countdown ends or the danger is averted |
| 9, 17, 25, 26 | by chance after 4 turns, at the latest after about 20 |
| 14 pirates, 16 plague | ships or research end them; **as long as nobody does, they run on and the kind stays closed** |
| 19 to 23 monsters | none of that kind wanders about any more (guards of a planet do not count). So two crowds of the same monster never fly at once, also with `fix.events.monster_leaves_once`. A slot that still "runs" without a monster is closed |
| 13, 27 | never drawn / without any effect: not freed |
| 29 to 35 | no random events (tally of the stars, messages): not touched |

- **The colony or star of an event is lost:** its slot closes in that moment, as in the original, and the wait begins in the next event step.
- **Running games, old saves:** they keep their rules, so the switch is off there. It may be switched on or off in a running game: a closed slot without a wait starts one, and with the switch off
  a waiting slot is an ordinary closed one. Saves need nothing new. A plague counts its turns without an end, so with the switch on
  the timer of a running event is held at 100; only one that was over with 101 to 119 before the switch came on waits less than 20 turns.
- **Recordings:** the switch stands in their list of options; without it no byte and no draw differs, so `kTurnCalculation` stays.
- **Campaigns:** a map with random events and the preset "recommended" has the switch; an author takes it away with `"-opt.events.come_again"`. No order of a campaign starts a random event yet (`game_event` in
  [`campaign.md`](campaign.md) is planned). Such an order has to ask whether the slot is free, or it overwrites a running event.
- Tests: `tests/sim/leader_event_fixes_test.cpp` ("events come again"). Whole games with and without it: `tests/app/events_again_count_test.cpp` (hidden, needs game data).
- **Measured** (2026-12-26, computer players only, 5, 8 and 13 empires, two levels, with and without a lucky race): 360 pairs over 300 turns have 6.9 events a game without and 7.1 with the switch, 0.9 of them
  second or later ones; 36 pairs over 600 turns 13.4 and 14.4, 3.8 of them again. It adds few events because the chance of one grows with the turns since the last: one in about 40 turns, whatever kinds are free, and
  28 kinds do not run out. Bad events, lost ships, colonies and money and the time of a turn do not differ measurably; over 600 turns events cost 3.8 instead of 2.4 people a game, of about 1,050.

**`opt.colony.repeat_settlement_base`** (#2282; Remake only, on in new games; Classic builds one base, as the original): a settlement base with the repeat marker stays in the queue while its star has a place for another
one. 1.31 sets the building's byte and then asks whether the colony can build it again, so the answer is always no ([`../re/economy.md`](../re/economy.md), oracle 2026-12-29).

- **A place** is what `fix.colony.base_needs_place` counts, whether that switch is on or not (`free_planets_at_star`): planets without a colony and own outposts, less the bases that are finished (the new one too) or ordered in the star's
  other own colonies or stand further back in the same queue. Nothing left: item and marker go, as in 1.31.
- **A base that finds no place ends the repeat** (`end_base_repeat`): scrapped in the turn (an enemy warship or a monster at the star, settlers of two empires there) or given back by the player (NO). Item and marker leave the
  queue, so only one base is lost, as in 1.31. A bought one stays.
- **A base that waits** because no colony record is free (250 colonies in the whole game) keeps the list as it is (#2474): the next base, repeated, listed again or bought, stays first with its production until the
  finished one has settled; what stands behind it waits, too, and the notice says so. 1.31 builds it over the waiting one, and it is lost. For computer empires it stays that way.
- **Computer empires** never set the marker, and neither does the automatic builder: their strength does not change.
- **Running games:** open. It is read when a base is finished and leaves nothing behind. **Recordings:** the switch stands in their list of options; without it no byte differs. What it does changed with #2474, so `kTurnCalculation` is 18.
- Tests: `tests/sim/colony_faults_test.cpp` ("a settlement base set to repeat"), whole turns.

**`opt.turn.beaten_at_once`** (#2004; Remake only, on in new games; Classic keeps the original's order in every case): 1.31 looks for empires without a colony once, at the end of the battles (step 25). A star that
explodes (step 28) and a rising of conquered colonists (step 38) come later, so whoever loses the last colony there stays in the game until the battles of the next turn.

- **Spared:** whoever, person or computer player, has a colony ship at a star where it can really settle: the empire holds the star, a planet there takes a colony, a record is free (`colony_ship_has_place`, for computer players
  the conditions of their own step 15). A colony ship anywhere else does not save. Who then founds nothing is out after the battles of the next turn, as in 1.31.
- With the switch the same look comes once more behind the risings, right after step 40, which says who may settle where (`eliminate_beaten` in `turn.cpp`), before contact, diplomacy and the council. If somebody falls, step 40 runs again without him. It is the original's own routine: outposts, ships, leaders, spies and treaties go as after a battle.
  An empire that gets a colony back in a rising of the same turn stays.
- **Nothing of the beaten one is left behind** (2026-12-29): the steps 32, 34 and 35 had still counted it. Its blockades are taken back (whom a monster or another enemy blocks as well stays blockaded, `lift_blockades_of_beaten`),
  colonies and incomes are worked out again and the free ship slots handed out again (#2213). Colonists who reached such a blockade in step 33 of this turn stay lost: the ships were still there. A finished base (building 11) without a place is refunded only after the look, so one whose rival falls stays and asks where to settle (#2214). If several empires fall in one look, those without a colony ship at a star with a free planet go first, so a ship whose only rival falls with them still saves its empire (#2219); two who contest one star with a colony ship each are both out. None of this draws a number.
- **Who beat it:** nobody. The mark of the last attacker is gone after the battles, so no empire gets it as a conquest.
- **What follows from it by itself**, because it asks for the mark of a beaten empire: victory and defeat, the goals of a campaign, the council, the offers of leaders, the seat of a person.
- **News:** slot 29 tells it in the same turn. Fell somebody in the battles too, the slot keeps that one and the Remake's news name the other as well (#1437).
- **Running games:** open. It is read in the turn and leaves nothing behind. The look itself draws nothing; when it finds somebody, the rest of the turn and its news draw without that empire.
- **Recordings:** the switch stands in their list of options; without it nothing differs.
- Tests: `tests/sim/same_turn_test.cpp`, `tests/app/empire_ends_test.cpp`.

**`opt.diplomacy.small_technologies_less`** (#2433; decision S181 of 2026-12-29: wanted, off at first; Remake only, in no preset): a technology an empire hardly needs counts less in diplomacy.
Without it ten worthless ones, given right before a council, make a sure vote (`fix.diplomacy.council_memory`).

- **Where diplomacy counts a technology:** (1) a gift: one step of the memory of answers and gifts whatever it is worth, and a mood that rises by its tier against the giver's best tier; (2) the council, through both;
  (3) an exchange a person proposes: the mood always rises the same; its list is made by worth and through the memory; (4) a yes to a request: one step; (5) a demand: its worth is taken off already.
- **The empire's own rating** is the one its research uses to choose (`Research::tech_value`: kind, tier, what it has of that kind, what its rivals have, its character).
- **A small technology** is worth less than a quarter of the middle one of those the empire could begin to research now, by that rating (`Diplomacy::small_technology`; of two in the middle the lower one), so the measure grows with the empire. When
  nothing is left to research there is none and everything counts whole. The first version compared with the best one; that was wrong: an empire rates its favourite about ten times above the middle one, so three in four of
  the most valuable gifts counted as small, too.
- **What it does:** as a gift it makes up for refusals but lifts the memory to 1 at most, so any number of them is worth one gift, 20 points of 200 in the council. The mood gets a quarter of its worth (gift: whole
  numbers, so mostly nothing; exchange: 3 instead of 12). What an empire asks for itself is a whole yes, and demands stay as they are. No draw changes; between computer empires nothing changes.
- **Which gifts are small,** measured 2026-12-29, before the lower one of two in the middle became the measure (until then the upper one, so with an even number to choose from a few more were small than now) (10,689 gifts of the most valuable technology a person could give, 10,643 of the least valuable one, one every ten turns to every empire):

  | The person has so many to give | most valuable: small | least valuable: small |
  |---|---|---|
  | 1 | 25 % | 18 % |
  | 2 to 5 | 22 % | 36 % |
  | 6 to 10 | 8 % | 64 % |
  | 11 to 20 | 3 % | 73 % |
  | more | 6 % | 94 % |

- **What it does to votes** (600 pairs of games each, 300 turns, recommended rules without and with the option; share of the councils the person stands in that elect them): most valuable gifts 24 ±7 and 31 ±8 percent, least
  valuable ones 27 ±7 and 25 ±8, up to ten small ones right before a council 27 ±8 and 24 ±8, all within chance. That person seldom has many technologies to give, and two in three of its smallest are of ordinary worth, so
  they count whole. Who gives truly worthless ones gets one gift's worth, however many (the tests). Without gifts all 1,200 games are the same to the last number. The computer empires' people move within chance
  (turn 300: -1.2 ±2.0 and -0.2 ±1.0 percent).
- Tests: `tests/sim/relations_fixes_test.cpp`, `tests/sim/rule_options_test.cpp`.

**`opt.council.as_early_as_usual`** (#1430; decision S160 of 2026-12-27; Remake only, on in new games): the council needs as many settled stars as in the original's galaxy of the same size.
1.31 asks for half of all stars ([`../re/council.md`](../re/council.md) section 2), and a galaxy of the Remake can have up to 254.

| Size | Stars of the original | Needs, with the rule | Needs without it, at 32:9 |
|---|---|---|---|
| small | 20 | 10 | 30 of 61 |
| medium | 36 | 18 | 55 of 110 |
| large | 54 | 27 | 82 of 165 |
| huge | 71 | 35 | 108 of 217 |

- **How:** `council_stars_needed`: half (truncated, as in the original) of the smaller of two numbers, the stars there are and those of the original's galaxy of this size (`kUsualStars`, compared with the size table by
  a test). So a galaxy with the original's number, or with fewer (a map of a campaign, or half the stars), is the same with both ways: half of the stars it has. The size is the one the game was begun with (save, header +0x104).
- **Which meetings:** the condition is asked before every meeting, as in the original, so the rule counts for the later ones as well. Else the second one would wait for half of all stars.
- **Not changed:** turn 25, the 25 turns between two meetings, three living empires (with two in the Galaxy window it names no number), that only colonies count which the person knows of, votes, answers. With several people at one computer no council meets.
- **A mod** that gives a galaxy more stars in the rule tables is one of the galaxies the rule is for: the number of the original is in the code, not taken from the table.
- **What the screens say:** the Galaxy window of a new game names the number behind the texts about the number of stars and the shape, by the rule as it is ticked at that moment (`council_note`; nothing for several people);
  the encyclopedia has a page "When the council meets" with the numbers of the running game.
- **Running games** may switch it both ways: it is asked only in the moment of the meeting, nothing is stored. **Recordings** name the switch; without it nothing differs.
- **Measured:** "Three rules of 2026-12-27" below.

**`opt.combat.computer_destroys_planets`** (#1499; decision S161 of 2026-12-27; Remake only, off at first, in no preset): the weapon that destroys planets leaves an asteroid field also when a computer player uses it on a
colony. In 1.31 only the colony goes (0xE9084; [`../re/combat.md`](../re/combat.md) section 7h).

- **When a computer player uses it** does not change: over a beaten colony without people of its own race, when it reaches two stars of the defender or this is the defender's last one, with no mind control and no surrender.
- **What happens then** is what a person's choice does (`ColonyAttack::break_up`): the planet becomes an asteroid field, a find on it is gone together with its mark at the star. No random number more or less.
- **What does not:** other colonies and outposts at the star, ships in orbit, build lists of others and relocations go on. The home world of an empire moves to its largest colony as after every lost one. An outpost is shot down in both,
  its planet stays, as when a person attacks. Monsters and invaders only bomb. The field can take an outpost, and a colony at the star can build a planet out of it.
- **What the player sees when it was his:** the film that a person sees who destroys a planet, then in the summary the lost colony with the weapon as the cause, as in 1.31, and a box that names the empire and says that
  only an asteroid field is left (`tell_destroyed_planets`). With several people the box waits for the one it concerns; the film names nobody and is shown as every film. Between computer players nobody is told, as before.
- **Running games** may switch it both ways. What is destroyed stays destroyed.
- **Measured:** "Three rules of 2026-12-27" below.

**Three rules of 2026-12-27, measured** (whole games of computer players with the recommended rules, each once without and once with the one switch, hidden test `[.rule-games]`, `tests/app/rule_games_count_test.cpp`):

| Rule | Games | Without | With |
|---|---|---|---|
| `opt.council.as_early_as_usual` | huge at 32:9 (217 stars), 8 empires, level 1, 6 games of 400 turns | no council | first in turn 186, 194, 349 and 375, twice none |
| | the same, level 3 | turns 376, 380, 387, 387 and 392, once none | turns 121, 205, 229, 234, 246 and 262 |
| | huge, original shape (71 stars), level 3, 3 games of 300 turns | turn 208, twice none | the same |
| `opt.combat.computer_destroys_planets` | large, 5 and 8 empires, level 3, 16 games of 400 turns | the weapon is never used | the same games |
| | the same over 300 turns, but every ship gets the weapon in turn 100 | 6.6 colonies a game lost to it, 47 at the end | 6.4 colonies and as many planets lost, 46 colonies at the end |
| `fix.diplomacy.treaty_end_penalty`, before it also took trade, research and tribute (#1759) | large, 8 empires, levels 1 and 3, 24 games of 300 turns, computer players only | at a time 0.67 pacts, 1.47 wars and 0.04 alliances, 42.2 colonies at the end | 0.67, 1.47, 0.04 and 42.2; the sum of all +0x6D7 63 instead of 37 below zero |
| | a person and a computer empire with a pact, war, 100 turns, then the person offers peace: accepted of 400 draws (test, all else neutral) | he broke the pact: 206; the empire broke it: 400 | 48; 287, as if there had been no treaty |

So the council comes about 150 turns earlier in the widest huge galaxy and never where nothing should change. Computer players hardly ever have the weapon, and even armed with it from turn 100 on they do not empty a galaxy.
They rarely sign alliances, and one of 24 games saw one broken, so the repaired penalty is felt in the treaties of persons.

**`opt.research.keep_surplus`** (#706; decision S87 of 2026-12-24: wanted, off at first; Remake only, in no preset): the research points beyond
the cost of a field stay after a breakthrough and count for the next field. 1.31 sets the collected points to 0
([`../re/research.md`](../re/research.md) 3.1, verified in the running original). Off at first because it makes research faster for everybody.

- **Who:** every empire, persons and computer players, in the same routine (`Research::check_breakthrough`, `ResearchRules::keep_surplus`).
- **Several breakthroughs in one turn:** never. The one draw per empire and turn stays, and the next field has to be chosen first. What is kept waits in
  the word of the collected points (+0x1EB) and counts at the next turn's end together with the new points, so a large rest can finish the next field then.
- **Repeatable fields** stay the target; the rest counts for their next completion, which costs more each time.
- **The last field:** there is none. Every branch ends in a repeatable field, so the rest always has somewhere to go.
- **Not part of it:** a target that arrives by trade, spying or conquest. Its collected points are lost as before; that is no breakthrough.
- **The lucky event that completes a research** is a breakthrough, too: the points beyond the cost stay (#1837).
- The event that steals research points can take from what is kept, as from all collected points.
- With `fix.turn.economy_step_first` the breakthrough comes before the events. The lucky event then passes by an empire that has just finished a field, so the rest stays (#2003).
- **What a computer empire chooses next** (#2585): among the fields it can finish within 15 turns at the **whole** price, one that is nearly paid weighs more, because the turns of the
  weight count what is left to pay. The limit itself does not count the kept points, on purpose: every way that did made the computer empires weaker. All ways with their numbers:
  [`balance.md`](balance.md), "Kept research points and the choice of the computer empires". A person's window shows what is left to pay, with the waiting for the chance.
- Off, nothing changes; on, no draw is added. Tests: `tests/sim/research_surplus_test.cpp`.

**`opt.research.repeat_each_tech` and `opt.research.repeat_each_tech_half`** (#1692; Remake only, off, in no preset): a field stays open until a
race has all of its technologies. They are two ways of one rule (`RuleChoice`: off, full price, half price; decision S164 of 2026-12-27), so they exclude
each other and the rules window shows one line. The first id was there before the second and means the full price. 1.31 gives a race one technology of a field and closes the field, so the others cannot be researched any more
([`../re/research.md`](../re/research.md) 3.2).

- **Who:** every race without the Free-research pick, persons and computer players, in the same routine (`Research::complete_field`,
  `ResearchRules::repeat_each_tech`). Races with the pick, the six start fields and the repeatable fields stay as they are.
- **How:** a breakthrough gives the chosen technology and leaves no target, so the empire chooses again: the same field or another one.
  The next field of the branch opens with the last technology.
- **Races that cannot choose** (decided by the dispatcher on 2026-12-27, easy to change): they get all of them, too. After each
  breakthrough the lot reveals the next one (`reveal_app`, the draws 1.31 makes there as well, only that the field is still open) until
  nothing is hidden. Left out is what the race is never offered at the start of a game: food for a race that eats nothing, cleaning for one
  without pollution, morale for a unified government (`newgame.excluded_apps`). 1.31 reveals those too.
  On a new campaign map, technologies that have just become available keep the field open at either price, even while hidden.
  Freeing another technology leaves the current draw and its points in place.
- **Costs:** the first technology of a field costs the whole price. Every further one costs the same (full price) or half of it (half price); an odd
  number is rounded up, which only a mod can bring, because all prices of 1.31 are even. A technology of the field that came by trade or spies makes
  the next one a further one, because the record does not tell where it came from.
  - One place reckons it: `next_field_cost` (`research_view.hpp`). The turn step with its chance, the points left over (`keep_surplus`), the expected turns,
    the window, the list of a branch, the tree, the encyclopedia and the computer players' choice (what can be had within 15 turns) ask there.
  - The value of a technology in trade, for spies and in the curve of the history stays the one of the whole field.
- **Where a field counts as researched** (decided by the dispatcher on 2026-12-27): from its first known technology on, as in 1.31 where it closes then,
  for the level that makes weapons smaller and cheaper (`ShipDesign::mini_level`) and for the comparison of two empires' research in talks
  (`Diplomacy::best_field_cost`); both ask `field_counts`. An open field whose first technology came by trade or spies counts there, too:
  the record does not tell where it came from. In 1.31 such a field counts only when nothing of it is left to choose.
- **New race picks in the middle of a game:** what the race has no use for any more is taken out of its open fields, and a field closes when nothing
  else is left (`Research::drop_excluded`, before the research of the turn). A target among it is given up; the points stay.
- **Events about a chosen field** pass over an empire that has none after a breakthrough, also without `fix.events.no_research_field`.
- **What is shown:** the scientist and the message log name the one new technology after every breakthrough, also after the last
  (`next_breakthrough`, `Breakthrough::one_by_one`). The scientist's sentence is ours while the field is open, because the original's calls it
  completed. The encyclopedia's page about a field's technologies follows the rule.
- **Limits:**
  - Fields finished before the rule was switched on stay closed; what they left out comes only from others, as before.
  - The fields an advanced start gives beyond the first six are closed with one technology each.
  - A chosen technology that arrives by trade, spies or conquest still costs all collected points. The field stays open for the rest.
  - The event that finishes a field gives a race that cannot choose only the one technology on offer; the field stays open. Other races get
    the whole field, as in 1.31.
  - The final score counts a field when it is closed, so a field with one technology missing does not count yet.
- Off, nothing changes: the same bytes and the same draws. Tests: `tests/sim/research_repeat_test.cpp`, `tests/sim/turn_windows_test.cpp`, with
  the player's data `tests/app/research_each_data_test.cpp`.
- **Measured** (2026-12-27, computer players only, 5 empires, 3 seeds, 300 turns, with tactical combat, so all technologies are in the game and the computer
  players design their ships; hidden test in the same file): known technologies on average, off / full price / half price. All empires count, also beaten ones
  with what they had at the end.

  | Race | Turn 100 | Turn 200 | Turn 300 |
  |---|---|---|---|
  | chooses (9) | 27 / 29 / 30 | 43 / 42 / 49 | 58 / 57 / 71 |
  | cannot choose (3) | 27 / 28 / 31 | 45 / 38 / 45 | 58 / 54 / 63 |
  | gets everything at once (3) | 38 / 37 / 38 | 67 / 63 / 65 | 98 / 90 / 91 |

  Nobody got stuck: no empire was without a target for more than two turns in a row, whatever the price. At the full price the number of technologies hardly
  changes, only which ones: races that choose have closed 12 instead of 20 fields at turn 200, so they know more of the early fields and reach the late ones
  later. At half the price they know about a fifth more at turn 300 and come nearer to the races that get everything. The same games without tactical combat
  end at 51 / 55 / 61, 42 / 53 / 53 and 86 / 86 / 84. Three seeds are few: differences of a few technologies are chance.

**`opt.research.dearer_late_fields`** (#1016; decision S139 of 2026-12-25: off at first; Remake only, in no preset): every level of a repeatable field
costs 10,000 points more, the number the original's window shows and does not ask for (`fix.ui.repeat_cost_shown`). Off at first because late games get longer.

| Level | 1.31 | with the rule |
|---|---|---|
| 1 | 15,000 | 25,000 |
| 2 | 25,000 | 35,000 |
| 3 | 35,000 | 45,000 |
| n | 5,000 + 10,000 x n | 15,000 + 10,000 x n |

- **One place:** `ResearchRules::cost_of`. The turn step with its chance, the expected turns (also those of the computer players), the window, the list of a branch, the tree and
  the curve of the history ask there. With the rule the window shows this number whether `fix.ui.repeat_cost_shown` is on or not.
- **Who:** every empire. A computer player picks a repeatable field by a draw that does not look at the cost, as in 1.31, so its choice stays the same.
- **With `opt.research.keep_surplus`** the rest counts against the dearer level.
- **Running games (#1094):** the cost is asked anew every turn and stored nowhere, so a change is harmless: collected points stay, the next level costs the new number. The curve of
  the history counts the levels already reached at the new cost from then on.
- Off, nothing changes; on, no draw is added. Tests: `tests/sim/research_dearer_test.cpp`.

`opt.combat.ship_initiative` (#940) is the original's setting of the same name as a rule of the game: both sides of a tactical battle act
in one turn, in falling initiative. Off by default as in the original, in no preset, Remake only; Classic reads the player's setting. How
older games and players take it over: [`settings.md`](settings.md) "A setting becomes a rule of the game".

Which fix is in Classic's "Recommended" says its row, and in the code the flag `recommended` (no gameplay change in a game
played without the bug). `fix.turn.economy_step_first` and `fix.galaxy.home_planet_minimum` (open-decisions 0.1 items 7 and 8)
change the results of every game, so in Classic they are only in "All". In the Remake every fix is in "Recommended" but the
ones held back (`kHeldBack`).
`opt.galaxy.no_orion` also acts through the council and score rules (#197): `CouncilRules::no_orion` makes the Orion
bonus of the vote leaning not apply, and `EndgameRules::no_orion` removes the Orion score entry. A galaxy made with the option has no such star, so only the second case shows it: an original
game taken over, whose player switches the option on, has the star, but it gives neither the bonus nor the points (#1176).

## Repairs of movement, boarding and display (#720 to #740)

What 1.31 does and how it was checked: [`../re/original-bugs.md`](../re/original-bugs.md) 2.5. Code: `src/sim/src/tactical_fixes.cpp` (options of `TacticalOptions`), six flags of
`CombatRules`, one of `TurnSmallRules`; `apply_rule_fixes`, `tactical_options_from`. Tests: `tests/sim/tactical_fixes_test.cpp`, each without and with the switch. All are on in the Remake's
"Recommended"; in Classic only `fix.combat.battle_signs` is in "Recommended", because the others change what happens in a battle or how a turn goes on. None changes the order or the
number of random draws by itself; after a repaired result a battle goes on differently, of course.

| Id | With the fix | Computer player |
|---|---|---|
| `fix.combat.sphere_reach` | the weapons 13, 36 and 44 can be aimed at exactly what their blast reaches (middle to middle, half the width of the blast's picture); the blast itself is not changed | rates and picks targets by the same test; where it thinks about other ranges, the old rule stands |
| `fix.combat.planet_range` | distance to the planet slot by its real squares, for ships, points and missiles, in both directions; so beams, bombs, boarding range and point defence of the planet are the same on all sides | the same functions |
| `fix.combat.jump_reach` | special 0x21 jumps 20 squares on each axis at most; cells farther away are legal when the ship can pay for the flight, then it flies and keeps its jump | the same move grid |
| `fix.combat.jump_breaks_beam` | after a jump, beams of and at the ship let go above range band 4, as after a flight | - |
| `fix.combat.battle_signs` | display and sound only: the word for a ship that cannot move goes by the speed now (`combat_speed`); a weapon that is switched off has the colour of "off" without ammunition, too; missiles and fighters are drawn towards their target when the stored facing is off by more than one step; the cry only with a leader on the ship. One switch, because nobody would want one sign without the others | - |
| `fix.combat.black_hole_retreat` | the speed is worked out before a retreat is carried out, which takes back the order of a ship that cannot move | the same |
| `fix.combat.captured_retreat` | a ship that is taken while it turns to its edge stays; one that is only shot to a standstill leaves (#988) | - |
| `fix.combat.fled_ship_saved` | the speed routine leaves the mark "got away" of a ship that has left alone, at the start of a round and while the end of the battle raises its drive (#1033) | the same |
| `fix.combat.system_exact_damage` | a special breaks at 0 points, not below | - |
| `fix.combat.raid_last_system` | the only part left has the weight 1 instead of 0 | - |
| `fix.combat.capture_crew` | both crews' boarding column counts in a capture, as in a raid; the box after the fight shows it | its estimate counts the crews already in 1.31 |
| `fix.combat.broken_weapon_fires` | a hit that breaks units of a weapon takes their loaded shots along | - |
| `fix.combat.ship_without_shots` | after its last step a ship waits when it has no weapon that could ever fire again, or can board somebody now. Ships that have only fired this turn end by themselves as before | - |
| `fix.combat.turn_missile_warning` | with the player's missile warning on, an ordered turn stops one step before a missile hits; a click on the warning lets the next turn go all the way | turns of the computer and of AUTO are not stopped |
| `fix.combat.captured_ship_rests` | a ship taken in this battle cannot be chosen, unless its new empire can use it at once (#1624) | - |
| `fix.combat.board_once` | a raid or capture asks as the button does whether the ship has boarded in this turn; the same message (#1625) | it asks already in 1.31 |
| `fix.combat.last_ship_ends_turn` | with ship initiative the end of a side's turn ends the round's turn when no ship of another side can act; WAIT still comes back to the last ship (#1626) | - |
| `fix.combat.modes_hold_fire` | while SCAN or BOARD is lit a stack under the pointer is passed over: pointer, target and click mean the ship below, and the order to fire at a stack is refused (#1628) | - |
| `fix.combat.fighters_own_target` | only stacks aimed at the ship itself follow it when it turns, flies or leaves, and look for a new target when it hides; the trial flight of the missile warning runs on a copy when a stack flies at another one; the rest of a volley is kept when its beams have shot the stack down (#1630, #1631) | the same; it counts only such stacks for what is already on its way to a ship |
| `fix.combat.ships_on_the_map` | only when a defender would stand outside the 81 x 68 squares: all are placed again, and a ship above the middle row asks for its own row instead of that of the next one below, so the room above the base and the planet is used (`Setup::place_ships`, #1680) | the same places |
| `fix.combat.lost_colony_retreat` | a colony that is gone after a battle of step 25 counts no more for its side at the star: its ships withdraw, or are lost in a hyperspace flux, and do not attack again (`BattleSearch::one_battle`, #1629); also a colony that a computer player or a monster bombs away after a battle (`ColonyAttack`, #1829) | the same |
| `fix.combat.guardian_must_fall` | the mark and the prize of the guardian need, besides the battle's result, that no ship of the guardian is left at the star (`BattleSearch::guardian_beaten`, #2111): a battle that ends by its 50 rounds gives nothing. An attacker who destroys it in the very last round of a computed battle (result 0) has won, as by hand, and the counts of a campaign and of the page about the wars say so, too (#2588) | the same |
| `fix.invaders.bomb_arc` | the bombs of the invaders' two largest ships get every arc; ships that a save holds keep theirs | - |
