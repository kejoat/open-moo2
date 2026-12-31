# Map generator options of the Remake (#169)

Status 2026-12-27. Owner decision of 2026-12-15 (ADR [0013](../decisions/0013-scope-and-phases.md)). Base: the
generator of 1.31 ([`../re/galaxy-generator.md`](../re/galaxy-generator.md)). Code: `sim/galaxy_settings.*` (the list),
`sim/galaxy_generator.cpp` (the effects), `ui/galaxy_settings_screen.*` (the window). The on/off switches of the same
generator are in [`rule-options.md`](rule-options.md). Classic and every "Original" step are the 1.31 generator with the
same random draws.

## What the generator has as numbers

| Part of the generator | Numbers it works with | Setting |
|---|---|---|
| star colours | weights per galaxy age | none: the age on the new game screen already chooses them |
| bodies per star | a 10-row table per colour | Planets |
| planet size | a d10 against fixed limits | Planet size |
| minerals (and gravity from them) | a 10-row table per colour | Minerals |
| climate | weights per orbit zone | Climates |
| special systems | a d100 against a limit (64), then weights | Special finds |
| space monsters | a percentage per difficulty, at most 20, and a distance between them | Space monsters, No space monsters |
| home system | at least 3 attempts for planets | Home systems |
| distance of the homes | a minimum squared distance from the number of players | Home distance |

## The settings

| Setting | Steps (rule option id) | Effect of a step |
|---|---|---|
| Planets | very rare, rare, fewer, normal, more, lots, abundant (`very_rare_`, `rare_`, `fewer_`, none, `more_`, `lots_of_`, `abundant_planets`) | the row of the body table moves by -8, -5, -3, 0, +3, +6, +9; "abundant" adds one body on top (at most 5) |
| Planet size | smaller (`smaller_planets`), original, larger (`larger_planets`) | the size roll moves 2 down or up |
| Minerals | poorer (`poorer_minerals`), original, richer (`richer_minerals`) | the row of the mineral table moves 3 down or up |
| Climates | harsher (`harsher_climates`), original, friendlier (`friendlier_climates`) | weights of climates without (with) food count twice |
| Special finds | the same seven words (`very_rare_specials` ... `abundant_specials`) | the limit is 97, 89, 82, 64, 40, 26 or 10 of 100 |
| No space monsters | off, on (`no_space_monsters`) | no monsters; the rolls stay |
| Space monsters | the same seven words (`very_rare_space_monsters` ... `abundant_space_monsters`) | see "Space monsters" below |
| Home systems | original, 4 planets (`richer_home_systems`), 5 planets (`five_planet_homes`) | attempts go on until the home star has that many |
| Home distance | closer (`closer_homes`), original, farther (`farther_homes`) | half the squared distance / up to twice it (mean nearest home: 12.7 / 14.5 / 15.2 parsecs) |
| Stars (factor) | 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 3 (`half_stars`, `three_quarter_stars`, none, `quarter_more_stars`, `half_more_stars`, `three_quarters_more_stars`, `double_stars`, `triple_stars`) | [`large-galaxies.md`](large-galaxies.md) |
| Galaxy shape | original, 16:9, 21:9, 32:9 (`shape_16_9`, `shape_21_9`, `shape_32_9`) | [`large-galaxies.md`](large-galaxies.md) |

(All ids start with `opt.galaxy.`.) The words and the numbers of stars are the owner's (2026-12-27, #1693 to #1698), the factors behind the words were chosen by counting, below.
The ids that existed before keep their step: `fewer_` and `more_` for planets and special finds with the same numbers, the three numbers of stars, the shapes.

**Space monsters** (#1696, #1760, decision S166). The original rolls a chance for each system and then places the monsters one by one, each at a star that is far enough from
the others; whoever finds none is left out. The distance is worked out in pixels of the map. The repair `fix.galaxy.generator_quirks` took galaxy units until 2026-12-27, and then only one
or two monsters had room, whatever was rolled. Now **the number comes first** (`monster_number`), then each monster gets a place (`spread_monsters`), with the repair and with every step but
"normal":

- **The number** is the original's: it is rolled and counted by the original's own way of placing (`place_as_original`), without keeping the places. So it has the original's mean and
  spread for each size and difficulty.
- **More or fewer stars, wide shapes:** the number grows and falls with the stars. Each hundred percent is a number of its own, rolled for as many stars as the size has in the original.
- **The steps** are 15, 35, 60, 100, 175, 250 and 400 % of that number, in every size and on every difficulty; "abundant" is three to four times as many in the end, because no more than half of the systems a
  monster could guard get one.
- **The places:** as far apart as the map allows. It begins with the distance two monsters should have, in galaxy units, and lowers it by 8 % of its length each time until all have found a star;
  three shuffled orders of the stars are tried each time. The last neighbour a home is promised, its strong neighbour and its world with food are never taken.
- **Without the repair** and with "normal" (rules "None", Classic) nothing of this happens: the original to the byte. A campaign's map with a fixed seed gets its monsters as until
  2026-12-27 (`GalaxySettings::monsters_as_before`), also with "more", so it stays the map it was.

Mean number of monsters without Orion's guardian, 1000 galaxies each, 2 to 8 players, lowest and highest difficulty:

| | small | medium | large | huge |
|---|---|---|---|---|
| original (without the repair) | 0.6, 1.0 | 1.6, 3.4 | 2.4, 5.6 | 3.1, 7.5 |
| with the repair until 2026-12-27 | 0.6, 1.0 | 0.9, 1.3 | 1.2, 1.4 | 1.3, 1.5 |
| with the repair now | 0.6, 1.0 | 1.6, 3.4 | 2.3, 5.6 | 3.1, 7.5 |
| their mean distance (parsecs): original, now, on the highest difficulty | 15.7, 14.8 | 12.8, 14.4 | 11.6, 14.6 | 12.4, 17.5 |
| more | 1.1, 1.7 | 2.8, 5.9 | 4.1, 9.8 | 5.5, 12.9 |
| lots | 1.6, 2.4 | 3.9, 7.9 | 5.9, 13.2 | 7.9, 17.6 |
| abundant | 2.4, 3.4 | 6.0, 9.8 | 9.4, 16.5 | 12.4, 22.8 |
| half the stars | 0.3, 0.4 | 0.6, 1.0 | 1.2, 2.6 | 1.6, 3.7 |
| 3 times the stars | 2.1, 3.7 | 4.8, 11.6 | 7.3, 17.5 | 9.4, 22.8 |
| 32:9 | 2.4, 4.7 | 4.9, 11.7 | 7.4, 17.6 | 9.5, 23.1 |

- With `no_space_monsters` the other row is **idle** (`sim::galaxy_setting_idle`, #1697): dimmed, shows "normal", cannot be changed. The chosen step stays in the list of the
  enabled ids beside the switch and counts again when the switch is off. Until 2026-12-27 "none" was a step of the monsters.

Every step keeps the number of draws of the step it changes, except where more (or fewer) bodies, specials, monsters or
home planet attempts are the point. The home world itself, its colony, the planet near each home and the food world within
6 parsecs are made as before, so every empire of the computer players starts on the same footing.

Farther homes: at each spacing the generator first asks for twice the squared distance, then 3/2 of it, then the
original's. It therefore never needs more retries than the original, and the result is farther only as far as the map
has room.

## Where it is chosen and kept

A new game of the Remake: options screen, then the Rules window, whose button "Galaxy" (key G) leads to a window of its own for them.
The button "Rules" (key R) leads back; both windows are two views of one choice with one Accept and one Cancel (#1690, [`rule-options.md`](rule-options.md)). The settings page
"Gameplay" has a row "Galaxy changes..." that opens it directly (#1691). Both show a
setting as **one row with its value at the right** (`sim::GalaxySetting`; #1693 to #1698):

| | Rules window, page "Rule changes" | Window "Galaxy" |
|---|---|---|
| Row | box, name, dots, value; the settings stand first under the heading Galaxy | name, dots, value between two arrows |
| Click | next step, after the last the first | arrow: one step back or on; name or value: next step, after the last the first |
| Wheel | scrolls the list | over a row: one step on or back |
| Keys | Space: next step | left and right: one step; Space: next step; Home: all as in the original |
| Right click | the setting and what the chosen step does | the setting |

An arrow is missing where there is no further step. "No space monsters" is an ordinary switch in the Rules window. In a running game the rows are grey and still show their
value. As long as Recommended is chosen, a note at the left of the Rules window says that nothing has to be changed (#1526).
The last row of the window "Galaxy" is the number of empires, whose end follows the settings (#647, [`more-empires.md`](more-empires.md), section 4.6).
The choice is the ordinary rule option ids (the steps of one setting exclude each other), remembered for the next game, stored in the save and makes the game show as
"modified rules". No preset contains any of them.
In a **campaign** each step in "open" opens its whole setting, and one of the two settings of the monsters opens the other. Only the two steps with fewer stars are not opened by
another step or by "ask", because fewer empires have room then: the campaign has to name one of them (`campaign::rule_is_open`). The original's screens are unchanged.

## Checks

**The seven words** (2026-12-27): 4000 galaxies per row, every size, age, start and difficulty, 2 to 8 players, with the repairs a new game of the Remake has; means per
galaxy. "Finds" are systems with something special besides wormholes, "guarded" is the part of the systems with planets that has a guard, Orion's included. "Open near a
home" are the systems within 6 parsecs that can be settled at once.

| Step | Planets: bodies | planets | open near a home | Finds | systems with a wormhole | Monster ships | guarded | open near a home |
|---|---|---|---|---|---|---|---|---|
| very rare | 44 | 34 | 2.1 | 4.3 | 0.6 | 1.4 | 4.4 % | 3.4 |
| rare | 58 | 41 | 2.4 | 6.4 | 2.1 | 1.9 | 5.7 % | 3.3 |
| fewer | 75 | 51 | 2.7 | 8.0 | 3.5 | 2.6 | 7.3 % | 3.3 |
| normal | 116 | 73 | 3.2 | 12.1 | 6.9 | 3.6 | 9.8 % | 3.2 |
| more | 157 | 96 | 3.6 | 17.4 | 11.4 | 5.6 | 14.6 % | 3.1 |
| lots | 184 | 111 | 3.7 | 20.6 | 12.2 | 7.4 | 18.9 % | 3.0 |
| abundant | 212 | 126 | 3.8 | 24.4 | 9.6 | 10.3 | 25.7 % | 2.8 |

- **What a home is promised** holds with these steps whatever repairs are on, also with none ("scarce" steps: fewer stars, planets rare or very rare, more monsters;
  `scarce()` in `galaxy_generator.cpp`): a neighbour within 4 parsecs that nobody guards and no black hole cuts off, a planet with food within 6 parsecs, with "Stronger neighbour
  planet" a strong one, and with rare or very rare planets at least two planets at home. Counted: 520,000 homes with the repairs and as many without, none without its
  promises. Before 2026-12-27, evening, that was so with the repairs only; without them up to one home of five had no open neighbour with monsters in abundance. In a corner of the map the
  neighbour may stand a little closer to another star than usual.
- "Normal" and all other steps leave these things to the original's steps and the repairs, as before.
- On the highest difficulty "abundant" guards 18 % (small) to 35 % (huge) of the systems, with three times the stars 39 %: the most there is.
- Wormholes end at 4, 8, 12 or 16 systems by size, as in the original, and need a system without another find: so "abundant" has a few less than "lots".
- Even with planets in abundance the limit of 250 bodies besides gas giants, which is what the table of the colonies holds, is reached in the hugest galaxies only. Then
  bodies are taken away by lot, but never those of a home, the planet of Orion or a planet with a find of its own (#2634, #2635); until 2026-12-30 these two could go, and the star went on telling of them.
  Under a rule table of the player's own with a very small limit finds go once nothing else is left to take, and their stars then report none; the planet of Orion goes last.
  Which galaxies reach the limit has not changed, and all others are the same for the same start number. The original's way of choosing stays where neither the repair `fix.galaxy.generator_quirks` nor a step of
  "Planets" is chosen. Classic keeps its lot with the repair, too: its text says that the limit looks at the planet it is about, not that finds are spared. A campaign's map with a fixed seed is the one its author saw (`GalaxySettings::limit_as_before`). A game begun before keeps its galaxy: Orion without a planet stays so.

Unit tests with synthetic inputs (`tests/sim/galaxy_generator_test.cpp`, `tests/ui/galaxy_settings_screen_test.cpp`).
Counts over 200 galaxies per step with a player's data: `tests/content/galaxy_counts_test.cpp` (hidden test
`[.galaxy-counts]`, see its head comment).

Counts of 2026-12-22, without the repairs and with the three steps of that day (the last step of planets and special finds is the "more" of today; English 1.31 data; 200 galaxies per row: all sizes, ages and start levels, 2 to 8 players,
difficulty Impossible; means per galaxy; size 0..4, minerals 0..4; "Monster ships" counts the Orion guardian):

| Step | Made | Without home | Bodies (max) | Planets | Mean size | Mean minerals | With food | Specials | Monster ships | Planets at a home | Nearest home (parsecs) |
|---|---|---|---|---|---|---|---|---|---|---|---|
| original | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 2.01 | 31.6 | 20.5 | 5.31 | 2.82 | 14.47 |
| Planets: Fewer | 200 | 0 | 74.4 (max 137) | 50.9 | 2.16 | 2.04 | 24.4 | 16.9 | 4.63 | 2.62 | 14.46 |
| Planets: More | 200 | 0 | 157.2 (max 269) | 96.9 | 2.11 | 1.98 | 38.0 | 21.4 | 5.76 | 3.09 | 14.42 |
| Planet size: Smaller | 200 | 0 | 115.7 (max 200) | 73.3 | 1.53 | 2.00 | 31.5 | 20.4 | 5.22 | 2.84 | 14.44 |
| Planet size: Larger | 200 | 0 | 116.0 (max 198) | 73.5 | 2.74 | 2.00 | 31.8 | 20.3 | 5.27 | 2.84 | 14.47 |
| Minerals: Poorer | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 1.47 | 31.6 | 20.4 | 5.34 | 2.82 | 14.47 |
| Minerals: Richer | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 2.60 | 31.8 | 20.4 | 5.32 | 2.82 | 14.47 |
| Climates: Harsher | 200 | 0 | 116.5 (max 202) | 73.9 | 2.14 | 2.00 | 25.8 | 20.6 | 5.36 | 2.84 | 14.46 |
| Climates: Friendlier | 200 | 0 | 115.4 (max 201) | 72.9 | 2.13 | 2.01 | 37.8 | 19.9 | 5.41 | 2.84 | 14.47 |
| Special finds: Fewer | 200 | 0 | 116.6 (max 207) | 74.1 | 2.15 | 2.00 | 31.8 | 13.3 | 5.36 | 2.81 | 14.46 |
| Special finds: More | 200 | 0 | 116.2 (max 211) | 73.3 | 2.12 | 2.01 | 31.6 | 30.1 | 5.24 | 2.81 | 14.47 |
| No space monsters | 200 | 0 | 115.7 (max 198) | 71.4 | 2.06 | 1.91 | 28.8 | 17.1 | 1.00 | 2.82 | 14.47 |
| Home systems: 4 planets | 200 | 0 | 120.6 (max 201) | 79.5 | 2.13 | 2.00 | 33.5 | 20.5 | 5.34 | 4.07 | 14.47 |
| Home systems: 5 planets | 200 | 0 | 123.8 (max 203) | 84.1 | 2.12 | 1.98 | 35.0 | 20.5 | 5.39 | 5.00 | 14.47 |
| Home distance: Closer | 200 | 0 | 116.1 (max 201) | 73.5 | 2.14 | 2.01 | 31.7 | 20.6 | 5.36 | 2.80 | 12.70 |
| Home distance: Farther | 200 | 0 | 115.8 (max 198) | 73.3 | 2.14 | 2.01 | 31.7 | 20.5 | 5.29 | 2.82 | 15.16 |
| all first steps | 200 | 0 | 74.5 (max 142) | 49.0 | 1.45 | 1.34 | 18.7 | 7.7 | 1.00 | 2.61 | 12.73 |

**Shape and number of stars per size** (#432, #435, #1430, #1683), counts of 2026-12-27: 200 galaxies per row (every age, start level
and 2 to 8 players), with the two generator fixes a new Remake game has. Distances in parsecs. "Home apart" is the
distance from a home to the nearest other home, "near stars" the stars within 6 parsecs of a home; "best - worst" is the
mean difference between the best and the worst place of a galaxy, so how unequal the starting places are.

| Size | Shape | Stars | Made | Without home | Planets | Nearest star | Home apart | Best - worst | Near stars | Best - worst | Stars in nebulae | Stars with a wormhole |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| small | normal | 20 | 200 | 0 | 35.9 | 2.46 | 5.97 | 1.47 | 6.06 | 5.05 | 0.83 | 2.84 |
| small | 16:9 | 29 | 200 | 0 | 48.8 | 2.56 | 6.99 | 2.29 | 6.24 | 4.82 | 0.76 | 4.35 |
| small | 21:9 | 39 | 200 | 0 | 63.0 | 2.56 | 8.09 | 2.80 | 6.73 | 4.92 | 0.69 | 5.73 |
| small | 32:9 | 61 | 200 | 0 | 94.2 | 2.52 | 9.89 | 4.26 | 6.82 | 4.70 | 0.72 | 7.19 |
| small | 1.5x | 30 | 200 | 0 | 49.5 | 2.44 | 6.72 | 1.91 | 6.99 | 5.38 | 0.71 | 4.38 |
| small | 1.5x 16:9 | 43 | 200 | 0 | 68.6 | 2.49 | 8.07 | 2.77 | 7.06 | 4.72 | 0.77 | 6.03 |
| small | 1.5x 21:9 | 59 | 200 | 0 | 91.4 | 2.49 | 9.48 | 3.83 | 7.07 | 5.08 | 0.72 | 7.25 |
| small | 1.5x 32:9 | 92 | 200 | 0 | 138.5 | 2.45 | 11.90 | 5.21 | 7.54 | 4.41 | 0.71 | 7.84 |
| small | 2x | 40 | 200 | 0 | 64.0 | 2.45 | 7.68 | 2.40 | 7.21 | 4.95 | 0.74 | 5.62 |
| small | 2x 16:9 | 58 | 200 | 0 | 90.9 | 2.48 | 9.50 | 3.62 | 6.80 | 4.88 | 0.69 | 7.01 |
| small | 2x 21:9 | 78 | 200 | 0 | 117.1 | 2.48 | 10.91 | 3.95 | 7.55 | 4.72 | 0.72 | 7.69 |
| small | 2x 32:9 | 123 | 200 | 0 | 181.6 | 2.46 | 14.12 | 6.27 | 7.45 | 4.68 | 0.61 | 7.93 |
| small | 3x | 60 | 200 | 0 | 93.1 | 2.55 | 9.84 | 3.60 | 6.70 | 4.68 | 0.71 | 7.24 |
| small | 3x 16:9 | 86 | 200 | 0 | 128.8 | 2.57 | 12.43 | 5.45 | 6.20 | 4.97 | 0.67 | 7.91 |
| small | 3x 21:9 | 118 | 200 | 0 | 175.1 | 2.54 | 14.55 | 6.86 | 6.15 | 4.84 | 0.73 | 7.95 |
| small | 3x 32:9 | 184 | 200 | 0 | 267.1 | 2.54 | 18.16 | 9.57 | 6.48 | 4.68 | 0.62 | 8.00 |
| medium | normal | 36 | 200 | 0 | 59.8 | 2.94 | 10.41 | 1.41 | 5.29 | 3.98 | 1.85 | 5.05 |
| medium | 16:9 | 52 | 200 | 0 | 82.7 | 2.98 | 12.52 | 1.92 | 5.40 | 3.88 | 1.79 | 7.94 |
| medium | 21:9 | 71 | 200 | 0 | 108.3 | 2.97 | 14.64 | 2.28 | 5.70 | 3.79 | 1.90 | 11.34 |
| medium | 32:9 | 110 | 200 | 0 | 163.8 | 2.96 | 18.36 | 3.34 | 5.79 | 3.71 | 1.71 | 14.83 |
| medium | 1.5x | 54 | 200 | 0 | 84.6 | 2.90 | 12.42 | 1.76 | 5.79 | 4.05 | 2.02 | 8.17 |
| medium | 1.5x 16:9 | 78 | 200 | 0 | 119.1 | 2.91 | 14.96 | 2.40 | 6.05 | 3.81 | 1.92 | 11.82 |
| medium | 1.5x 21:9 | 106 | 200 | 0 | 157.9 | 2.92 | 17.59 | 2.95 | 5.95 | 3.87 | 1.83 | 14.28 |
| medium | 1.5x 32:9 | 165 | 200 | 0 | 241.3 | 2.91 | 22.15 | 4.00 | 6.02 | 4.09 | 1.81 | 15.85 |
| medium | 2x | 72 | 200 | 0 | 111.4 | 2.94 | 14.40 | 1.70 | 5.97 | 3.84 | 1.75 | 11.01 |
| medium | 2x 16:9 | 104 | 200 | 0 | 155.1 | 2.94 | 17.36 | 2.39 | 5.98 | 3.81 | 1.85 | 14.42 |
| medium | 2x 21:9 | 141 | 200 | 0 | 206.5 | 2.94 | 20.46 | 3.40 | 5.99 | 3.73 | 1.91 | 15.74 |
| medium | 2x 32:9 | 221 | 200 | 0 | 320.7 | 2.92 | 25.66 | 4.46 | 6.23 | 3.66 | 1.90 | 15.97 |
| medium | 3x | 108 | 200 | 0 | 160.7 | 3.05 | 18.51 | 2.84 | 5.44 | 3.60 | 1.83 | 14.67 |
| medium | 3x 16:9 | 156 | 200 | 0 | 227.0 | 3.06 | 22.39 | 3.70 | 5.48 | 3.33 | 1.64 | 15.86 |
| medium | 3x 21:9 | 212 | 200 | 0 | 308.0 | 3.05 | 26.62 | 5.70 | 5.31 | 3.71 | 1.68 | 16.00 |
| medium | 3x 32:9 | 254 | 200 | 0 | 366.8 | 3.04 | 28.95 | 6.47 | 5.46 | 3.42 | 1.64 | 16.00 |
| large | normal | 54 | 200 | 0 | 85.5 | 3.14 | 14.77 | 1.64 | 4.75 | 3.54 | 2.08 | 8.30 |
| large | 16:9 | 78 | 200 | 0 | 118.6 | 3.17 | 17.98 | 1.41 | 4.95 | 3.31 | 2.13 | 12.49 |
| large | 21:9 | 106 | 200 | 0 | 157.4 | 3.18 | 22.11 | 1.97 | 4.94 | 3.33 | 2.10 | 16.95 |
| large | 32:9 | 165 | 200 | 0 | 241.7 | 3.19 | 27.71 | 2.75 | 4.98 | 3.12 | 2.16 | 22.19 |
| large | 1.5x | 81 | 200 | 0 | 123.7 | 3.11 | 18.02 | 1.51 | 5.02 | 3.66 | 2.19 | 13.00 |
| large | 1.5x 16:9 | 117 | 200 | 0 | 173.6 | 3.13 | 22.26 | 1.83 | 5.01 | 3.42 | 2.21 | 18.38 |
| large | 1.5x 21:9 | 159 | 200 | 0 | 231.9 | 3.14 | 26.79 | 2.18 | 5.15 | 3.27 | 2.15 | 22.26 |
| large | 1.5x 32:9 | 248 | 200 | 0 | 360.9 | 3.13 | 34.48 | 2.98 | 5.15 | 3.10 | 2.15 | 23.96 |
| large | 2x | 108 | 200 | 0 | 160.4 | 3.16 | 21.53 | 1.76 | 4.87 | 3.65 | 2.13 | 17.17 |
| large | 2x 16:9 | 156 | 200 | 0 | 227.6 | 3.16 | 26.54 | 2.26 | 4.96 | 3.47 | 2.06 | 22.09 |
| large | 2x 21:9 | 212 | 200 | 0 | 305.7 | 3.17 | 31.32 | 2.63 | 4.99 | 3.38 | 2.12 | 23.83 |
| large | 2x 32:9 | 254 | 200 | 0 | 367.5 | 3.17 | 34.79 | 3.22 | 4.85 | 3.19 | 2.02 | 23.98 |
| large | 3x | 162 | 200 | 0 | 236.4 | 3.27 | 28.41 | 2.48 | 4.38 | 3.44 | 1.97 | 22.40 |
| large | 3x 16:9 | 233 | 200 | 0 | 334.9 | 3.27 | 35.23 | 2.85 | 4.59 | 2.96 | 1.86 | 23.99 |
| large | 3x 21:9 | 254 | 200 | 0 | 365.9 | 3.27 | 36.40 | 3.47 | 4.45 | 3.35 | 1.91 | 23.97 |
| large | 3x 32:9 | 254 | 200 | 0 | 364.7 | 3.27 | 36.88 | 2.94 | 4.30 | 3.20 | 2.04 | 24.00 |
| huge | normal | 71 | 200 | 0 | 108.8 | 3.98 | 24.36 | 1.49 | 2.66 | 2.17 | 1.93 | 11.21 |
| huge | 16:9 | 102 | 200 | 0 | 152.5 | 4.00 | 29.51 | 1.68 | 2.79 | 2.37 | 1.93 | 16.29 |
| huge | 21:9 | 139 | 200 | 0 | 203.7 | 4.01 | 37.05 | 1.74 | 2.85 | 2.35 | 2.06 | 21.71 |
| huge | 32:9 | 217 | 200 | 0 | 313.4 | 4.04 | 46.70 | 2.37 | 2.74 | 2.50 | 2.02 | 30.10 |
| huge | 1.5x | 106 | 200 | 0 | 159.2 | 3.97 | 30.28 | 1.74 | 2.81 | 2.42 | 1.88 | 17.33 |
| huge | 1.5x 16:9 | 153 | 200 | 0 | 224.3 | 3.97 | 37.36 | 1.74 | 2.91 | 2.20 | 1.96 | 24.01 |
| huge | 1.5x 21:9 | 208 | 200 | 0 | 299.6 | 3.99 | 44.94 | 2.10 | 2.94 | 2.42 | 1.92 | 29.74 |
| huge | 1.5x 32:9 | 254 | 200 | 0 | 363.8 | 3.99 | 49.52 | 2.23 | 2.96 | 2.44 | 1.83 | 31.39 |
| huge | 2x | 142 | 200 | 0 | 209.2 | 4.01 | 36.16 | 1.87 | 2.78 | 2.40 | 1.99 | 22.76 |
| huge | 2x 16:9 | 204 | 200 | 0 | 295.8 | 4.02 | 44.67 | 1.67 | 2.83 | 2.30 | 1.82 | 29.68 |
| huge | 2x 21:9 | 254 | 200 | 0 | 363.7 | 4.01 | 50.76 | 2.18 | 2.82 | 2.42 | 1.88 | 31.45 |
| huge | 2x 32:9 | 254 | 200 | 0 | 365.5 | 4.02 | 50.00 | 2.33 | 3.00 | 2.28 | 1.80 | 31.23 |
| huge | 3x | 213 | 200 | 0 | 308.0 | 4.15 | 47.17 | 2.29 | 2.42 | 2.17 | 1.76 | 30.01 |
| huge | 3x 16:9 | 254 | 200 | 0 | 365.7 | 4.13 | 53.57 | 2.15 | 2.43 | 2.38 | 1.74 | 31.31 |
| huge | 3x 21:9 | 254 | 200 | 0 | 365.6 | 4.16 | 53.70 | 2.56 | 2.49 | 2.17 | 1.61 | 31.38 |
| huge | 3x 32:9 | 254 | 200 | 0 | 365.6 | 4.14 | 52.65 | 2.46 | 2.69 | 2.23 | 1.68 | 31.59 |

The shapes have more stars since #1430 ([`large-galaxies.md`](large-galaxies.md), with the comparison over 1000 galaxies a row and every number of
empires). The distance to the nearest star stays within 4 % of the original's shape; homes are farther apart on the larger map. 254 stars are the most, so
the widest shapes with more stars have fewer than their factor asks for.

Also: one new game per step through the screens, then 50 turns (`--turns 50`): every run ended without an error and the
save kept the options.

## For the owner

- The window hangs on the Rules window, not on the original's new game screen, so that screen stays as it was. A button
  of its own there would be possible.
- Star colours have no setting of their own (the galaxy age covers them).
- The step widths are a first choice; the table of counts in the issue shows what each one does.
