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

## The eight settings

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

(All ids start with `opt.galaxy.`.)

Every step keeps the number of draws of the step it changes, except where more (or fewer) bodies, specials or home
planet attempts are the point. The home world itself, its colony, the planet near each home and the food world within
6 parsecs are made as before, so every empire of the computer players starts on the same footing.

Farther homes: at each spacing the generator first asks for twice the squared distance, then 3/2 of it, then the
original's. It therefore never needs more retries than the original, and the result is farther only as far as the map
has room.

## Where it is chosen and kept

A new game of the Remake: options screen, then the Rules window, which has a third button "Galaxy" (key G) for a window
with one row per setting and its two to four steps (mouse, or arrows / space / Home, Enter and Escape; right click explains).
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

Also: one new game per step through the screens, then 50 turns (`--turns 50`): every run ended without an error and the
save kept the options.

## For the owner

- The window hangs on the Rules window, not on the original's new game screen, so that screen stays as it was. A button
  of its own there would be possible.
- Star colours have no setting of their own (the galaxy age covers them).
- The step widths are a first choice; the table of counts in the issue shows what each one does.
