# Map generator options of the Remake (#169)

Status 2026-12-22. Owner decision of 2026-12-15 (ADR [0013](../decisions/0013-scope-and-phases.md)). Base: the
generator of 1.31 ([`../re/galaxy-generator.md`](../re/galaxy-generator.md)). Code: `sim/galaxy_settings.*` (the list),
`sim/galaxy_generator.cpp` (the effects), `ui/galaxy_settings_screen.*` (the window). The on/off switches of the same
generator are in [`rule-options.md`](rule-options.md). Classic and every "Original" step are the 1.31 generator with the
same random draws.

## What the generator has as numbers

| Part of the generator | Numbers it works with | Setting |
|---|---|---|
| star colours | weights per galaxy age | none: the age on the new game screen already chooses them |
| bodies per star | a 10-row table per colour | Planets per star |
| planet size | a d10 against fixed limits | Planet size |
| minerals (and gravity from them) | a 10-row table per colour | Minerals |
| climate | weights per orbit zone | Climates |
| special systems | a d100 against a limit (64), then weights | Special finds |
| space monsters | a percentage per difficulty, at most 20 | Space monsters |
| home system | at least 3 attempts for planets | Home systems |
| distance of the homes | a minimum squared distance from the number of players | Home distance |

## The settings

| Setting | Steps (rule option id) | Effect of a step |
|---|---|---|
| Planets per star | fewer (`fewer_planets`), original, more (`more_planets`) | the row of the body table moves 3 rows down or up |
| Planet size | smaller (`smaller_planets`), original, larger (`larger_planets`) | the size roll moves 2 down or up |
| Minerals | poorer (`poorer_minerals`), original, richer (`richer_minerals`) | the row of the mineral table moves 3 down or up |
| Climates | harsher (`harsher_climates`), original, friendlier (`friendlier_climates`) | weights of climates without (with) food count twice |
| Special finds | fewer (`fewer_specials`), original, more (`more_specials`) | the limit is 82, 64 or 40 of 100 |
| Space monsters | none (`no_space_monsters`), original, more (`more_space_monsters`) | no monsters / three times the chance |
| Home systems | original, 4 planets (`richer_home_systems`), 5 planets (`five_planet_homes`) | attempts go on until the home star has that many |
| Home distance | closer (`closer_homes`), original, farther (`farther_homes`) | half the squared distance / up to twice it (mean nearest home: 12.7 / 14.5 / 15.2 parsecs) |

(All ids start with `opt.galaxy.`.) Two more rows of the window: **Number of stars** (original, 1.5 times, twice,
3 times) and **Shape** (original, 16:9, 21:9, 32:9, the window's), see [`large-galaxies.md`](large-galaxies.md).

Every step keeps the number of draws of the step it changes, except where more (or fewer) bodies, specials or home
planet attempts are the point. The home world itself, its colony, the planet near each home and the food world within
6 parsecs are made as before, so every empire of the computer players starts on the same footing.

Farther homes: at each spacing the generator first asks for twice the squared distance, then 3/2 of it, then the
original's. It therefore never needs more retries than the original, and the result is farther only as far as the map
has room.

## Where it is chosen and kept

A new game of the Remake: options screen, then the Rules window, whose button "Galaxy" (key G) leads to a window
with one row per setting and its two to five steps (mouse, or arrows / space / Home, Enter and Escape; right click explains).
The button "Rules" (key R) leads back; both windows are two views of one choice with one Accept and one Cancel (#1690, [`rule-options.md`](rule-options.md)). The settings page
"Gameplay" has a row "Galaxy changes..." that opens it directly (#1691).
As long as Recommended is chosen, a note at the left of the Rules window says that nothing has to be changed (#1526).
The last row of the window "Galaxy" is the number of empires, whose end follows the settings (#647, [`more-empires.md`](more-empires.md), section 4.6).
The choice is the ordinary rule option ids: it is listed on the "Rule changes" page of the Rules window (where the steps
of one setting exclude each other), remembered for the next game, stored in the save and makes the game show as
"modified rules". No preset contains any of them. The original's screens are unchanged.

## Checks

Unit tests with synthetic inputs (`tests/sim/galaxy_generator_test.cpp`, `tests/ui/galaxy_settings_screen_test.cpp`).
Counts over 200 galaxies per step with a player's data: `tests/content/galaxy_counts_test.cpp` (hidden test
`[.galaxy-counts]`, see its head comment).

Counts of 2026-12-22 (English 1.31 data; 200 galaxies per row: all sizes, ages and start levels, 2 to 8 players,
difficulty Impossible; means per galaxy; size 0..4, minerals 0..4; "Monster ships" counts the Orion guardian):

| Step | Made | Without home | Bodies (max) | Planets | Mean size | Mean minerals | With food | Specials | Monster ships | Planets at a home | Nearest home (parsecs) |
|---|---|---|---|---|---|---|---|---|---|---|---|
| original | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 2.01 | 31.6 | 20.5 | 5.31 | 2.82 | 14.47 |
| Planets per star: Fewer | 200 | 0 | 74.4 (max 137) | 50.9 | 2.16 | 2.04 | 24.4 | 16.9 | 4.63 | 2.62 | 14.46 |
| Planets per star: More | 200 | 0 | 157.2 (max 269) | 96.9 | 2.11 | 1.98 | 38.0 | 21.4 | 5.76 | 3.09 | 14.42 |
| Planet size: Smaller | 200 | 0 | 115.7 (max 200) | 73.3 | 1.53 | 2.00 | 31.5 | 20.4 | 5.22 | 2.84 | 14.44 |
| Planet size: Larger | 200 | 0 | 116.0 (max 198) | 73.5 | 2.74 | 2.00 | 31.8 | 20.3 | 5.27 | 2.84 | 14.47 |
| Minerals: Poorer | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 1.47 | 31.6 | 20.4 | 5.34 | 2.82 | 14.47 |
| Minerals: Richer | 200 | 0 | 115.7 (max 198) | 73.3 | 2.14 | 2.60 | 31.8 | 20.4 | 5.32 | 2.82 | 14.47 |
| Climates: Harsher | 200 | 0 | 116.5 (max 202) | 73.9 | 2.14 | 2.00 | 25.8 | 20.6 | 5.36 | 2.84 | 14.46 |
| Climates: Friendlier | 200 | 0 | 115.4 (max 201) | 72.9 | 2.13 | 2.01 | 37.8 | 19.9 | 5.41 | 2.84 | 14.47 |
| Special finds: Fewer | 200 | 0 | 116.6 (max 207) | 74.1 | 2.15 | 2.00 | 31.8 | 13.3 | 5.36 | 2.81 | 14.46 |
| Special finds: More | 200 | 0 | 116.2 (max 211) | 73.3 | 2.12 | 2.01 | 31.6 | 30.1 | 5.24 | 2.81 | 14.47 |
| Space monsters: None | 200 | 0 | 115.7 (max 198) | 71.4 | 2.06 | 1.91 | 28.8 | 17.1 | 1.00 | 2.82 | 14.47 |
| Space monsters: More | 200 | 0 | 115.7 (max 198) | 76.2 | 2.25 | 2.15 | 35.7 | 25.2 | 11.65 | 2.82 | 14.47 |
| Home systems: 4 planets | 200 | 0 | 120.6 (max 201) | 79.5 | 2.13 | 2.00 | 33.5 | 20.5 | 5.34 | 4.07 | 14.47 |
| Home systems: 5 planets | 200 | 0 | 123.8 (max 203) | 84.1 | 2.12 | 1.98 | 35.0 | 20.5 | 5.39 | 5.00 | 14.47 |
| Home distance: Closer | 200 | 0 | 116.1 (max 201) | 73.5 | 2.14 | 2.01 | 31.7 | 20.6 | 5.36 | 2.80 | 12.70 |
| Home distance: Farther | 200 | 0 | 115.8 (max 198) | 73.3 | 2.14 | 2.01 | 31.7 | 20.5 | 5.29 | 2.82 | 15.16 |
| all first steps | 200 | 0 | 74.5 (max 142) | 49.0 | 1.45 | 1.34 | 18.7 | 7.7 | 1.00 | 2.61 | 12.73 |
| all last steps | 200 | 0 | 162.4 (max 273) | 109.1 | 2.77 | 2.64 | 54.8 | 33.8 | 12.18 | 5.00 | 15.15 |
| all last steps, twice the stars | 200 | 0 | 314.8 (max 526) | 199.9 | 2.75 | 2.61 | 96.4 | 64.1 | 15.19 | 5.00 | 22.32 |

**Shape and number of stars per size** (#432, #435, #1430), counts of 2026-12-26: 200 galaxies per row (every age, start level
and 2 to 8 players), with the two generator fixes a new Remake game has. Distances in parsecs. "Home apart" is the
distance from a home to the nearest other home, "near stars" the stars within 6 parsecs of a home; "best - worst" is the
mean difference between the best and the worst place of a galaxy, so how unequal the starting places are.

| Size | Shape | Stars | Made | Without home | Planets | Nearest star | Home apart | Best - worst | Near stars | Best - worst | Stars in nebulae | Stars with a wormhole |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| small | normal | 20 | 200 | 0 | 35.9 | 2.46 | 5.97 | 1.47 | 6.06 | 5.05 | 0.83 | 2.84 |
| small | 16:9 | 29 | 200 | 0 | 49.2 | 2.48 | 6.83 | 2.03 | 6.67 | 5.17 | 0.80 | 4.34 |
| small | 21:9 | 39 | 200 | 0 | 63.6 | 2.49 | 7.96 | 2.77 | 7.01 | 5.15 | 0.78 | 5.76 |
| small | 32:9 | 61 | 200 | 0 | 94.2 | 2.49 | 10.21 | 4.35 | 6.72 | 4.89 | 0.76 | 7.11 |
| small | 1.5x | 30 | 200 | 0 | 49.5 | 2.44 | 6.72 | 1.91 | 6.99 | 5.38 | 0.71 | 4.38 |
| small | 1.5x 16:9 | 43 | 200 | 0 | 68.7 | 2.43 | 8.02 | 2.95 | 7.26 | 5.79 | 0.76 | 5.58 |
| small | 1.5x 21:9 | 59 | 200 | 0 | 91.9 | 2.44 | 9.29 | 3.42 | 7.42 | 5.12 | 0.82 | 7.01 |
| small | 1.5x 32:9 | 92 | 200 | 0 | 138.6 | 2.45 | 12.34 | 6.52 | 7.56 | 5.00 | 0.93 | 7.85 |
| small | 2x | 40 | 200 | 0 | 64.0 | 2.45 | 7.68 | 2.40 | 7.21 | 4.95 | 0.74 | 5.62 |
| small | 2x 16:9 | 58 | 200 | 0 | 90.2 | 2.45 | 9.26 | 3.37 | 7.43 | 5.36 | 0.80 | 7.05 |
| small | 2x 21:9 | 78 | 200 | 0 | 119.4 | 2.45 | 10.84 | 4.39 | 7.69 | 4.99 | 0.76 | 7.61 |
| small | 2x 32:9 | 123 | 200 | 0 | 182.3 | 2.44 | 14.17 | 7.25 | 8.00 | 5.08 | 0.89 | 7.99 |
| small | 3x | 60 | 200 | 0 | 93.1 | 2.55 | 9.84 | 3.60 | 6.70 | 4.68 | 0.71 | 7.24 |
| small | 3x 16:9 | 86 | 200 | 0 | 127.8 | 2.54 | 11.86 | 4.79 | 6.64 | 4.71 | 0.78 | 7.83 |
| small | 3x 21:9 | 118 | 200 | 0 | 173.5 | 2.54 | 14.10 | 6.24 | 6.85 | 4.49 | 0.73 | 7.94 |
| small | 3x 32:9 | 184 | 200 | 0 | 265.7 | 2.54 | 18.22 | 9.30 | 7.04 | 4.50 | 0.74 | 8.00 |
| medium | normal | 36 | 200 | 0 | 59.8 | 2.94 | 10.41 | 1.41 | 5.29 | 3.98 | 1.85 | 5.05 |
| medium | 16:9 | 52 | 200 | 0 | 81.2 | 2.94 | 12.46 | 1.70 | 5.55 | 3.88 | 1.77 | 8.01 |
| medium | 21:9 | 71 | 200 | 0 | 109.3 | 2.94 | 14.57 | 2.32 | 5.71 | 3.85 | 1.77 | 10.78 |
| medium | 32:9 | 110 | 200 | 0 | 163.7 | 2.95 | 18.88 | 3.57 | 5.47 | 3.77 | 1.85 | 15.02 |
| medium | 1.5x | 54 | 200 | 0 | 84.6 | 2.90 | 12.42 | 1.76 | 5.79 | 4.05 | 2.02 | 8.17 |
| medium | 1.5x 16:9 | 78 | 200 | 0 | 118.4 | 2.90 | 14.93 | 1.86 | 6.00 | 4.08 | 1.95 | 11.94 |
| medium | 1.5x 21:9 | 106 | 200 | 0 | 157.1 | 2.90 | 17.47 | 2.81 | 6.10 | 3.98 | 1.87 | 14.34 |
| medium | 1.5x 32:9 | 165 | 200 | 0 | 240.4 | 2.91 | 22.22 | 4.17 | 6.19 | 3.60 | 1.80 | 15.91 |
| medium | 2x | 72 | 200 | 0 | 111.4 | 2.94 | 14.40 | 1.70 | 5.97 | 3.84 | 1.75 | 11.01 |
| medium | 2x 16:9 | 104 | 200 | 0 | 154.9 | 2.93 | 17.30 | 2.44 | 6.11 | 3.79 | 1.92 | 14.27 |
| medium | 2x 21:9 | 141 | 200 | 0 | 206.5 | 2.93 | 20.24 | 3.32 | 6.15 | 3.81 | 1.76 | 15.71 |
| medium | 2x 32:9 | 221 | 200 | 0 | 321.4 | 2.92 | 26.20 | 5.54 | 6.38 | 3.82 | 1.84 | 15.99 |
| medium | 3x | 108 | 200 | 0 | 160.7 | 3.05 | 18.51 | 2.84 | 5.44 | 3.60 | 1.83 | 14.67 |
| medium | 3x 16:9 | 156 | 200 | 0 | 227.7 | 3.06 | 22.18 | 3.60 | 5.55 | 3.62 | 1.65 | 15.80 |
| medium | 3x 21:9 | 212 | 200 | 0 | 306.9 | 3.05 | 26.19 | 4.80 | 5.58 | 3.44 | 1.73 | 15.99 |
| medium | 3x 32:9 | 254 | 200 | 0 | 365.4 | 3.05 | 29.19 | 6.70 | 5.65 | 3.42 | 1.52 | 16.00 |
| large | normal | 54 | 200 | 0 | 85.5 | 3.14 | 14.77 | 1.64 | 4.75 | 3.54 | 2.08 | 8.30 |
| large | 16:9 | 78 | 200 | 0 | 118.7 | 3.16 | 17.85 | 1.68 | 4.94 | 3.53 | 1.86 | 12.57 |
| large | 21:9 | 106 | 200 | 0 | 157.8 | 3.17 | 22.17 | 1.91 | 5.05 | 3.39 | 2.15 | 16.62 |
| large | 32:9 | 165 | 200 | 0 | 242.2 | 3.18 | 28.57 | 2.64 | 5.00 | 3.28 | 2.33 | 22.77 |
| large | 1.5x | 81 | 200 | 0 | 123.7 | 3.11 | 18.02 | 1.51 | 5.02 | 3.66 | 2.19 | 13.00 |
| large | 1.5x 16:9 | 117 | 200 | 0 | 174.9 | 3.13 | 22.00 | 1.76 | 5.24 | 3.46 | 2.12 | 18.61 |
| large | 1.5x 21:9 | 159 | 200 | 0 | 234.0 | 3.13 | 26.71 | 2.11 | 5.22 | 3.29 | 2.13 | 22.39 |
| large | 1.5x 32:9 | 248 | 200 | 0 | 358.4 | 3.15 | 35.06 | 2.77 | 5.21 | 3.46 | 2.06 | 23.99 |
| large | 2x | 108 | 200 | 0 | 160.4 | 3.16 | 21.53 | 1.76 | 4.87 | 3.65 | 2.13 | 17.17 |
| large | 2x 16:9 | 156 | 200 | 0 | 227.8 | 3.17 | 26.09 | 2.31 | 5.03 | 3.29 | 2.02 | 22.32 |
| large | 2x 21:9 | 212 | 200 | 0 | 304.3 | 3.18 | 31.31 | 2.54 | 5.04 | 3.22 | 2.20 | 23.65 |
| large | 2x 32:9 | 254 | 200 | 0 | 366.6 | 3.18 | 36.07 | 2.86 | 4.89 | 3.36 | 2.04 | 23.92 |
| large | 3x | 162 | 200 | 0 | 236.4 | 3.27 | 28.41 | 2.48 | 4.38 | 3.44 | 1.97 | 22.40 |
| large | 3x 16:9 | 233 | 200 | 0 | 335.2 | 3.28 | 34.77 | 3.46 | 4.51 | 3.19 | 1.99 | 23.89 |
| large | 3x 21:9 | 254 | 200 | 0 | 366.9 | 3.27 | 36.53 | 3.55 | 4.50 | 3.27 | 1.86 | 23.99 |
| large | 3x 32:9 | 254 | 200 | 0 | 366.5 | 3.28 | 38.05 | 3.59 | 4.35 | 3.08 | 1.95 | 24.00 |
| huge | normal | 71 | 200 | 0 | 108.8 | 3.98 | 24.36 | 1.49 | 2.66 | 2.17 | 1.93 | 11.21 |
| huge | 16:9 | 102 | 200 | 0 | 152.6 | 4.00 | 29.55 | 1.82 | 2.80 | 2.35 | 2.02 | 16.17 |
| huge | 21:9 | 139 | 200 | 0 | 203.5 | 4.02 | 36.95 | 1.75 | 2.77 | 2.33 | 1.98 | 22.23 |
| huge | 32:9 | 217 | 200 | 0 | 312.9 | 4.05 | 46.67 | 2.59 | 2.81 | 2.42 | 2.00 | 30.61 |
| huge | 1.5x | 106 | 200 | 0 | 159.2 | 3.97 | 30.28 | 1.74 | 2.81 | 2.42 | 1.88 | 17.33 |
| huge | 1.5x 16:9 | 153 | 200 | 0 | 226.2 | 3.98 | 37.50 | 1.74 | 2.90 | 2.35 | 1.94 | 24.18 |
| huge | 1.5x 21:9 | 208 | 200 | 0 | 297.8 | 4.00 | 45.35 | 2.22 | 2.95 | 2.42 | 2.06 | 29.82 |
| huge | 1.5x 32:9 | 254 | 200 | 0 | 366.0 | 4.01 | 49.63 | 2.48 | 3.05 | 2.38 | 2.04 | 31.46 |
| huge | 2x | 142 | 200 | 0 | 209.2 | 4.01 | 36.16 | 1.87 | 2.78 | 2.40 | 1.99 | 22.76 |
| huge | 2x 16:9 | 204 | 200 | 0 | 295.7 | 4.03 | 44.80 | 1.86 | 2.72 | 2.27 | 1.94 | 29.40 |
| huge | 2x 21:9 | 254 | 200 | 0 | 366.0 | 4.02 | 51.06 | 2.18 | 2.64 | 2.40 | 1.96 | 31.46 |
| huge | 2x 32:9 | 254 | 200 | 0 | 366.6 | 4.03 | 49.89 | 2.72 | 2.75 | 2.37 | 1.86 | 31.41 |
| huge | 3x | 213 | 200 | 0 | 308.0 | 4.15 | 47.17 | 2.29 | 2.42 | 2.17 | 1.76 | 30.01 |
| huge | 3x 16:9 | 254 | 200 | 0 | 362.4 | 4.16 | 53.14 | 1.95 | 2.48 | 2.12 | 1.65 | 31.64 |
| huge | 3x 21:9 | 254 | 200 | 0 | 363.6 | 4.16 | 53.47 | 2.24 | 2.53 | 2.17 | 1.75 | 31.38 |
| huge | 3x 32:9 | 254 | 200 | 0 | 366.3 | 4.16 | 52.63 | 2.58 | 2.40 | 2.09 | 1.85 | 31.54 |

The shapes have more stars since #1430 ([`large-galaxies.md`](large-galaxies.md), with the comparison over 1000 galaxies a row and every number of
empires). The distance to the nearest star stays within 3 % of the original's shape; homes are farther apart on the larger map. 254 stars are the most, so
the widest shapes with more stars have fewer than their factor asks for.

Also: one new game per step through the screens, then 50 turns (`--turns 50`): every run ended without an error and the
save kept the options.

## For the owner

- The window hangs on the Rules window, not on the original's new game screen, so that screen stays as it was. A button
  of its own there would be possible.
- Star colours have no setting of their own (the galaxy age covers them).
- The step widths are a first choice; the table of counts in the issue shows what each one does.
