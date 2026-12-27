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
