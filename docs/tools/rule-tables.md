# Rule tables: the format for modders (issue #85)

The numeric rules of the game (weights, shapes, limits) are plain text files in `data/rules/`, shipped with the game.
They hold **numbers only**, with our own names; no texts, pictures or code. Design and reasons:
[`../design/rule-tables.md`](../design/rule-tables.md), ADR [0006](../decisions/0006-rule-set-and-options.md).

## Where the files are

```
data/rules/classic-1.31/galaxy.rules     base set: the official 1.31 values (Classic mode uses only this)
data/rules/<overlay>/galaxy.rules        an overlay set: only the entries it changes (for mods, later: the program loads none yet)
```

A rule set is a folder; every `*.rules` file in it is read (sorted by name). Classic mode loads `classic-1.31` and
nothing else. The program loads nothing else in either mode today: Remake options are switches in the code, and a save
that names an overlay is refused. The loader can lay overlays over the base set, a later one wins.

## File format

Text, one statement per line; `#` starts a comment; blank lines are ignored; numbers are 32-bit integers.

```
openmoo2-rules 1                  # first line: format version (1)
ruleset classic-1.31              # id of this set (base files)
extends classic-1.31              # overlay files: the set they change (checked)
value galaxy.planet_limit 250     # a single number
table galaxy.farms 1 5            # a table: name, rows, columns ...
  2 4 5 7 10                      # ... then exactly one line per row with exactly `columns` numbers
```

- Names: lower case letters, digits, `_`, `.`, `-`; our own names in the form `<area>.<name>` (never names of the
  original program). The comment above every table says what rows and columns mean.
- A name may be defined once per set. An **overlay** may only replace names that the base defines, with the same number
  of rows and columns (it replaces the whole table).
- Version differences between releases of the original (1.1, 1.30, 1.31, 1.40b, 1.50) are written as comments at the
  table and in `docs/re/rule-tables.md`; a differing version is an overlay set, the base file is never edited.

## Errors

The loader never guesses. Every problem is an error naming file, line and value, for example
`galaxy.rules:74: table 'galaxy.food' row 1 has 9 values, expected 10`, `galaxy.rules:102: 'galaxy.size_limits.4': the last limit must be 10`,
`rule table 'galaxy.zone' is missing`, `overlay changes 'x' which the base set does not define`. Values are also
range-checked (for example a climate weight column that sums to 0 would make a weighted pick find nothing). A single number has the name a mod gives
it: table, row and column from 0, a table of one row only the column, `N` = every row.

## Galaxy tables (area `galaxy`)

All values of the galaxy generator ([`../re/galaxy-generator.md`](../re/galaxy-generator.md)): sizes and placement,
star class and orbit weights by galaxy age, body counts, body kinds, minerals, gravity, zones, climate weights,
special weights, monster chance by difficulty, and the geometric limits (lane radius, home distances, planet limit).
The draw order and the quirks stay in the code; changing a table changes the galaxy a seed produces, so a modified
rule set is "modified rules" (ADR 0006).

## Economy tables (area `economy`)

The numbers of the colony and empire economy by class, size, government and difficulty, and what each building, technology, government, people and planet special gives
([`../re/economy.md`](../re/economy.md)), each a single row (`1 x N`) or value; the comment above every table names the columns:
`mineral_industry`, `climate_food`, `ai_production_bonus`, `ai_tax_bonus`, `deep_mining_bonus`, `pollution_tolerance`,
`government_morale`, `no_capital_morale`, `barracks_morale`, `maintenance_percent`, `building_upkeep` and
`building_cost` (per building id 0..48), `size_pop_base`, `size_farms` (farm slots of a planet built by building id 48,
by size), `climate_pop_percent`, `integration_rate`,
`ground_force_base`, `buy_rate` (BC per missing point in the three bands of buying the first queue item, used by the
player's BUY and the AI's buying alike). What a colony gets (#2943): `building_*` by building id, `tech_*`, `government_*` by government, `scientist_research`, `android_work`, `native_food`,
`mixed_races_morale`, `head_tax`, `special_money`, `special_research`, `pollution_loss_percent`, `trade_goods_percent`; a list with their meaning is in
[`../modding/rules.md`](../modding/rules.md) "What a colony gets". `government_ship_price` is read by the ship design, too. Which technology gives a thing and when a building counts is structure
and stays in the code.

## AI tables (area `ai`)

The numbers of the classic AI's colony planning ([`../re/ai-colonies.md`](../re/ai-colonies.md)): `ai.building_tech` (the
enabling technology per building id 0..48),
`ai.hull_weight` (fleet weight per hull class), `ai.strength_bias` (by difficulty), `ai.drive_defence` (defence term per drive type) and `ai.monster_structure` (structure of the monster sides in the strength rating), `ai.queue_tech` (19 x 6: building,
technology, constant weight, minimum population, population term and group of the new-tech queue draw),
`ai.queue_gravity` (the technology and the three weights of the gravity building), `ai.queue_nothing` and `ai.base_hits`
(hit points of the orbital base kinds 0..3 in the fleet planner's planet defence strength, [`../re/ai-fleet-planner.md`](../re/ai-fleet-planner.md)). The weight
formulas of the colony building choice depend on the colony, the empire and the data pass and stay in the code.

## Combat tables (areas `combat` and `ground`)

The numbers of the combat rules ([`../re/combat.md`](../re/combat.md)): `combat.range_to_hit` and `combat.range_damage`
(by range band 0..8), `combat.crew` (5 x 4: experience, attack, defence and boarding column by crew level),
`combat.weapons` (46 x 5: kind, reload, combat flags, minimum and maximum damage by weapon id), `combat.shield_level`,
`combat.computer_attack`, `combat.armour_bonus`, `combat.hull` (9 x 6: beams, missiles, specials, bombs, beam defence and hit
points by hull class for the auto-resolve battle), `combat.component` (39 x 2: kind and value by ship component) and the ground
fight tables `ground.armour` (7 x 3), `ground.rifle` (6 x 3), `ground.shield` (2 x 3: technology number and two stat bytes by
level) and `ground.no_player`. The tactical battle ([`../re/tactical-ai.md`](../re/tactical-ai.md), `sim/tactical.hpp`
`TacticalRules::from_rule_file`, which also reads `leaders.level_start` and `leaders.no_famous_leader`) adds
`combat.hull_tactical` (9 x 2: structure points and explosion value by hull class), `combat.range_tail` (the four words after
the range damage table, which the computer player's estimate at range 12 reads), `combat.hit_radius` (by hull class),
`combat.explosion_front` (5 x 25: blast front radius by explosion kind and frame) and `combat.shield_tech`,
`combat.drive_tech`, `combat.computer_tech` (technology numbers by level); the set-up of a battle
(`sim/tactical_rules.hpp` `TacticalSetupRules`, section 13 there) adds `combat.hull_internal` (9 x 3: computer, drive and
shield hit points by hull class), `combat.net_chance` (by hull class) `combat.planet_shield` (the three planetary
shield buildings) and `combat.planet_shield_level` (the level the computer player's estimates read for them,
[`../re/original-bugs.md`](../re/original-bugs.md) Q15), and for the extra star's defenders `combat.home_ship`,
`combat.home_special`, `combat.home_jammer` and `combat.home_weapon` (section 17 there). Weapons are addressed by id, specials by bit,
technologies by number: which weapon or special does what stays in the code. `original/tools/combat_rules_gen.py` writes the
file from the official 1.31 program (numbers only).

The battle behaviour rows in `battle-numbers.rules` formerly had implicit defaults:

| Table | Shape | Values |
|---|---|---|
| `combat.missile_speed` | 1 × 4 | Missile speed, the two torpedo speed groups and the fast modification bonus |
| `combat.missile_defence` | 1 × 4 | Defence added by missile type |
| `combat.missile_hp` | 1 × 4 | Hit points by missile type |
| `combat.fighter_speed` | 1 × 4 | Speed by flyer type |
| `combat.fighter_hp` | 1 × 4 | Hit points before armour scaling by flyer type |
| `combat.fighter_shots` | 1 × 4 | Attacks by flyer type, with one boarding attempt in the first column |
| `combat.flyer_defence` | 1 × 2 | Stack speed multiplier for defence and fighter beam attack bonus |
| `combat.torpedo_hp` | 1 × 1 | Hit points of a torpedo |
| `combat.torpedo_loss` | 1 × 2 | Damage lost per cell by dissipating torpedo type |
| `combat.tractors_to_hold` | 1 × 9 | Tractors needed to stop each hull class |
| `combat.weapon_reach` | 1 × 2 | Range bands for beams and torpedo 19, then for torpedo 40 |
| `combat.tractor_reach` | 1 × 1 | Range bands for catching and holding with a tractor |
| `combat.blast_ships` | 1 × 5 | Radius in pixels against ships by effect kind |
| `combat.blast_stacks` | 1 × 5 | Radius in pixels against stacks by effect kind |
| `combat.speed_bonus` | 1 × 4 | Speed added by the drive, the fast flyer trait, the engine device and the fast ship trait |
| `combat.minimum_speed` | 1 × 1 | Speed floor for a mobile ship |

## Research tables (area `research`)

The numbers of the research system ([`../re/research.md`](../re/research.md)): `research.field` (one row per field id
0..82: cost, next field of the chain, tier), `research.app` (one row per app id 0..211: its field, the Tactical Combat flag,
the kind), `research.kind` (per technology kind: base weight of the AI and the stacking flag), `research.tier_factor`
(weight per tier), `research.column_chain_start` and `research.column_order` (the eight branches of the choice dialog) and
the value `research.hyper_step` (extra cost per completion of a repeatable field). Ids only, no texts. The file is written
by `original/tools/research_rules.py`; 1.30 and 1.31 have the same numbers, 1.1 differs in a few entries.

## Ship design tables (area `design`)

The numbers of the ship design rules ([`../re/ship-design.md`](../re/ship-design.md)): `design.hull` (9 x 9: cost, space, hit
points, combat scale, strategic beam / missile / special weapon / bomb counts, auto-resolve hit points by hull class),
`design.weapon` (46 x 6: technology, kind, base space, base cost, rank, top damage by weapon id), `design.special` (40 x 21:
technology, space and cost by hull class, exclusion list, effect kind and value by special bit), `design.shield` (6 x 14),
`design.computer` (6 x 8), `design.drive` (7 x 26: technology, space and cost by hull class, combat speed of a full and of an
empty hull by hull class, parsecs per turn), `design.armour` (7 x 3), `design.weapon_mod` (15 x 3: group, cost and space percent
by mod bit), `design.fuel` (6 x 2), `design.ai_weights` (48 x 12: the AI's design weights, 8 tables x 6 hull classes),
`design.ai_devices` (12 x 2), `design.ai_refit_chance` (5 x 1: base chance in 900 of the AI's late-game refit by difficulty) and the single value `design.unmapped_next`. Ids only, no texts. The file is written by
`original/tools/ship_design_gen.py`; 1.30 and 1.31 have the same numbers.

The design rows in `battle-numbers.rules` use the five stored rack identifiers and two firing arcs:

| Table | Shape | Values |
|---|---|---|
| `design.rack_shots` | 1 × 5 | Launches by rack choice |
| `design.rack_cost` | 1 × 5 | Added cost by rack choice |
| `design.rack_space` | 1 × 5 | Added space by rack choice |
| `design.arc_cost` | 1 × 2 | Percent added to cost for a side or all-round arc |
| `design.arc_space` | 1 × 2 | Percent added to space for a side or all-round arc |

Classic ignores these 21 rows, also in tables of your own (`--rules`): its battles go by the original's values, while it takes the colony tables and `movement.fast_ships_bonus` as they stand. A save then says "other rules" all the same.

## Diplomacy and espionage tables (areas `diplomacy` and `espionage`)

The numbers of diplomacy ([`../re/diplomacy.md`](../re/diplomacy.md)): `diplomacy.personality` (8 x 8: one row per
personality value 0..7, 6 = the value used instead of 4 while a pair is provoked, 7 unused; columns relation bias, threat
bias, tracked threats, offer chance percent, chance percent to ask a person in spite of a bond, ask bias, treaty protection unit in turns, chance
percent to answer the end of a treaty with war or with the end of the pact),
`diplomacy.race_attitude` (14 x 14: start attitude by the races of the holder and the other empire) and
`diplomacy.wish_start` (start value of the wish pressure factor by personality 0..5). The espionage tables
([`../re/espionage.md`](../re/espionage.md)): `espionage.tech_bonus` (5 x 2: technology id and the value it adds to both skill
values) and `espionage.gov_defence` (defence bonus by government 0..7). Ids and numbers only, no texts. The files are written
by `original/tools/diplomacy_rules.py`; 1.30 and 1.31 have the same numbers.

## Leader tables (area `leaders`)

The amounts of the leader system ([`../re/leaders.md`](../re/leaders.md)), all in `leaders.rules`: `leaders.start_stardate`,
`leaders.level_start` (experience at which level 0..5 starts), `leaders.max_experience`, `leaders.offer_lifetime`,
`leaders.max_per_kind`, `leaders.max_total`, the offer roll (`first_offer_turn`, `chance_*`, `offer_roll`, `pick_tries`,
`range_*`, `never_offered`), the hire cost (`cost_scale`, `hero_value_a/b`, `hero_divisor`), the gift of one special leader
record (`gov_gift_leader`, `gov_gift_tech` by government class), `ai_hire_margin` and the new-game shuffles (`shuffle_*`,
`offers_per_empire`), and the 54-row skill table `leaders.skill` (kind, mask, value, divisor, the number of the E string with the
name, the print format of the value; used by the leaders screen, [`../re/leaders-screen.md`](../re/leaders-screen.md), 2026-12-15, #151).
Which skill bit does what stays in the code. Typed by `sim/leader_rules.hpp`.

## Race tables (area `race`)

`race.rules` ([`../re/new-game.md`](../re/new-game.md) "Race picks"): `race.stat_amount` (9 x 4: per stat group a tenths flag and the amounts of
pick value 1, 2, 3, as the race description prints them), `race.stat_cost` (9 x 3), `race.government_cost` (1 x 4) and
`race.ability_cost` (1 x 22): the cost in picks of every option of the custom race screen. Numbers only; 1.30 and 1.31 are the same.
Typed by `sim/race_rules.hpp`.

## Event, council and end-of-game tables (areas `events`, `council`, `endgame`)

`events.rules`: the good / bad table of the 36 event kinds, planet food, the event-luck-pick divisors, the chance scale by difficulty, turn
thresholds, tries and every amount of the event effects (`events.*`). `council.rules`: first turn, interval, vote roll, vote scores and
attitude events, election threshold (`council.*`). `endgame.rules`: the parts of the final score, the race-builder percent and the nine
pick codes (`endgame.*`). Typed by `sim/event_rules.hpp` and `sim/council_rules.hpp`. Numbers only; the race-pick cost record comes from
the player's own data at run time.

## Small turn steps (area `turn`)

`turn.rules`: the crew experience thresholds and cap, the building and the two colony leader skills of the crew training, the cash of the star specials 2 and 3 and the 
markers a claimed special becomes (`turn.*`). Typed by `sim/turn_small.hpp`, used by steps 25 (end), 27 and 40 of the turn loop ([`../re/turn-sequence.md`](../re/turn-sequence.md) section 8).
`turn.invader_*` (step 3, typed by `sim/invaders.hpp`): the invaders' ship costs and maxima per size, income (delay, period, percent by
difficulty), the turns up to which the two small sizes are built, the cost cut, the attack roll, the wave size, their crew level and the
weights of the victim pick ([`../re/rule-tables.md`](../re/rule-tables.md) 2.1i).

## Movement tables (area `movement`)

The numbers of fleet movement ([`../re/fleet-movement.md`](../re/fleet-movement.md)), all in `movement.rules`: `movement.drive` (one row per
drive 1..6: technology number, parsecs per turn), `movement.fuel_cell` (one row per fuel cell 1..5: technology number, supply range in
parsecs, 255 = unlimited), `movement.fast_ships_bonus` (extra parsecs per turn of the fast-ships trait), `movement.zone_radius_sq` (squared
map units of the zone around a rival's flagged star that slows a ship), `movement.nebula_solid` (a nebula picture cell above this value is
nebula) and `movement.black_hole_radius` (map units within which a path counts as passing a black hole). The geometry (30 map units = 1
parsec, cells of 3 units) stays in the code. The tables are the values of the 1.31 build; 1.30 and 1.31 are equal. Typed by
`sim/movement_rules.hpp`.
## New-game set-up tables (area `newgame`)

The numbers of the new-game set-up ([`../re/new-game-sim.md`](../re/new-game-sim.md)): counts (races, banner colours, ruler
names per race), the leader skill roll tables (`skill_mask`, `skill_kind`, one entry per skill), the pick re-map of the
computer players (`pick_remap`), the race customisation of the hard levels (`race_custom`, `race_extra`: per race, level and
variant a count and pairs "pick index, value"), the start fleet (`fleet_average` design slots, the advanced start's class caps
and technology, the treasury formula numbers) the build date of the start ships and the AI personality of a computer player by race row and roll (`ai_race_roll`, 14 rows of
10). For the technologies of a new empire at every start level (#283, #282): `start_fields`, `start_field_counts` (by start level), `government_apps` (the next
form by government) and `excluded_apps` (technologies an empire never gets, by government 6 / pollution-proof / no food). For the
colonies of a new game: `colony_building_cap` (by start level), `colony_buildings` (the ids in order), `colony_pop_*` (pops of an advanced
start) and `freighter_base` / `freighter_step`; sources: the tables of the 1.31 program for the two building tables and the start fields, constants
of its routines for the rest ([`../re/advanced-start.md`](../re/advanced-start.md) sections 6 to 8). The draw order and the budget rule stay in
the code. Changing a table changes the opponents a seed produces ("modified rules").

## Where the program looks

`openmoo2` reads the base set once at start: `--rules DIR` (a folder that holds `classic-1.31/`), else the variable
`OPENMOO2_RULES_DIR`, else `data/rules` next to the program or in one of its parent folders (a build inside the source
tree, or an installed package). A missing or damaged file stops the start with the folder, file, line and value in the
message (exit code 1); the message of a missing folder lists every place that was searched.

**Your own tables** (another folder, or changed files beside the program): the program sees that they are not those it was built with; line ends do not count, a
changed comment does. A game saved with them carries a mark, and loading it with other tables tells you so ([`../design/remake-save.md`](../design/remake-save.md)
"Other rules"). Numbers that never lead to a galaxy (stars out of each other's reach, no orbit for a body, no food anywhere) end the start of a game with a message; the log
names the tables to look at ([`../re/galaxy-generator.md`](../re/galaxy-generator.md) "Loops and their limits"). The branches of `research.field` must come to an end, each in a repeatable field (75 to 82), and every
field from 1 on needs a price of at least 1.

Limits narrowed since #1983 (16-bit prices and sizes, numbers kept in a byte, at most so many leaders, technologies that exist, each research branch once, a price for every
research field) are
limited: the program opens, the log and a box name file, line, value and what is allowed, and sums stop in 16 bits as with mods. A research branch that stops before a repeatable field is named the same way and ends there. A number outside a table's
first range still stops the start with a message.

## For programmers

- `core/rule_file.hpp`: `RuleFile::parse`, `add_base`, `apply_overlay` (text in, no I/O).
- `sim/galaxy_rules.hpp`, `sim/economy_rules.hpp`, `sim/combat_rules.hpp`, `sim/research_rules.hpp`, `sim/leader_rules.hpp`, `sim/event_rules.hpp`, `sim/council_rules.hpp`, `sim/diplomacy_rules.hpp`, `sim/espionage_rules.hpp`, `sim/movement_rules.hpp` (`MovementRules::from_rule_file`), `sim/design_rules.hpp` (`DesignRules::from_rule_file`, also copies the research chain of `research.rules`): `GalaxyRules::from_rule_file`, `EconomyRules::from_rule_file`, `CombatRules::from_rule_file`, `ResearchRules::from_rule_file`, `DiplomacyRules::from_rule_file`, `EspionageRules::from_rule_file` (typed,
  validated); the simulation only ever sees these structs.
- `content/rule_set.hpp`: `load_rule_set`, `load_galaxy_rules`, `load_game_rules(root, base, overlays)` (all typed rules
  at once) read the folders; `find_rule_root` is the search above.
- `sim/galaxy_generator.hpp`: `generate_galaxy(rules, inputs, settings)`; `inputs` (star names, label font, nebula
  pictures) come from the player's own data files via `content/galaxy_inputs.hpp`, never from the repo.

## Galaxy parity cases (local test data)

`original/tools/galaxygen_cases.py --install DIR --runs RECORDED_RUNS --out cases.txt` writes the results of the Python
model (equal to the original for the recorded new games) as a text file: `case <tag> seed .. size .. age .. players ..
difficulty ..`, `race ..` per player, optional `leaders ..`, `draws N`, then `nebula`, `star`, `planet` and `homes`
lines and `end`. The case file contains values derived from the player's data: keep it under `local/`, never commit it.
The test `tests/sim/galaxy_parity_test.cpp` runs with `OPENMOO2_GALAXY_CASES=<file>` and `MOO2_LBX_DIR=<data folder>`
(skipped otherwise) and compares draw count and every star and planet field, and runs on the owner's PC only.
