# The galaxy generator of 1.31 (issue #70)

Status 2026-12-15. How the 1.31 original builds the galaxy of a new game from the galaxy seed, in own words with own
names ([`labels.csv`](labels.csv)); no listings, no game texts (star names come from the player's data, only their
order is described). Model: [`original/tools/galaxygen.py`](../../original/tools/galaxygen.py) (tests
`original/tools/tests/test_galaxygen.py`, synthetic data). RNG: [`rng.md`](rng.md). Record layouts:
[`formats/save.md`](formats/save.md). Sources: static reading of the English 1.31 EXE in a private Ghidra copy, and
recordings of every `rnd` call (with its caller) of new games in the running original.

**Verified (2026-12-15, headless DOSBox Staging 0.83.1, English 1.31 install, test config):** for 12 new games with a
fixed galaxy seed (data 0x18B27C written at the main menu, [`rng.md`](rng.md)) the model makes **exactly the same
random draws** (every `n` and every state, 850 to 17,000 draws per game; the long shuffles of 829, 640 and 480 not
recorded but covered by the states after them) and the **same star and planet tables** (every field the generator
writes, see "Fields" below) as the original at the home star name prompt. Settings covered: all four galaxy sizes,
all three ages, 2 to 8 players, difficulties Tutor to Impossible, pre-warp and average starts, races with the water-dweller,
big home, rock-eater and other home traits (table at the end). Everything not marked otherwise below is
covered by these runs; *static* = read only, not met in the runs.

## Order of the random draws

The new-game routine (`new_game_init`) runs, after the race, ruler name and banner screens:

1. `galaxy seed = current state`; the start-up seeding routine reseeds (with the fixed-seed option if set), the
   galaxy seed is taken again. Leaders, players, AI personalities and start techs draw from this stream (not part of
   the galaxy; the race picks of the AI players happen here).
2. **Reseed with the galaxy seed.** The galaxy builder (`galaxy_build`) shuffles the star name list: 829 entries
   (the name records of the player's `STARNAME.LBX` entry 1), 829 times two draws `rnd(829) - 1`, swapped when
   different.
3. **Reseed with the galaxy seed again** (first pass only), then one galaxy pass (below). A pass that fails starts
   over at step 2 without reseeding (names shuffled again, continuing the stream).
4. Home worlds and Orion (`home_worlds_generate`); if no home group can be found, back to step 2 (without reseed).
5. Planet limit, black hole marks; for advanced starts the colony step (reseeds with the galaxy seed;
   [`advanced-start.md`](advanced-start.md)); monsters, monster ships, wormholes, stranded leaders, lane marks, nebula flags; **reseed with the
   galaxy seed** at the end. The galaxy of a game therefore depends only on the seed, the settings, the race traits
   of the players, the leader states and the player's data files named below.

## Galaxy pass

**Size** (setting 0..3) gives the star count, a placement grid, the extent (galaxy units) and the whole-galaxy map
scale: small 20 stars, 5 x 4 cells, 506 x 400, scale 10; medium 36, 6 x 6, 759 x 600, 15; large 54, 9 x 6, 1012 x 800,
20; huge **71**, 9 x 8, 1518 x 1200, 30. "Pixels" below are map pixels at the whole-galaxy scale
(`p = g * 10 / scale`, truncated).

1. **Nebula count:** small `rnd(2) - 1`, medium `rnd(2)`, large `rnd(3)`, huge `rnd(3) + 1`.
2. **Nebulae** (if any): one kind per nebula `rnd(12) - 1` (kinds may repeat; a check for repeats reads an
   uninitialised array and in practice never rejects). The first nebula's top-left corner is `rnd(506 - w)`,
   `rnd(400 - h)` pixels, with w, h = the size of the **first** nebula picture (`STARBG.LBX` entry 6, player's data)
   whatever the kinds. With two or more nebulae: a list of candidate points (pixel grid from 10 to `506 - p(165)` /
   `400 - p(130)`, both axes shuffled with the pair-swap shuffle of 1.5 x length swaps of `rnd(640)`/`rnd(480)` over
   the whole 640/480 slots, every point at least `d` from the first corner, up to 30,000 points), then a greedy list
   of points pairwise at least `d` apart (starting with the first corner), and every nebula takes a weighted pick
   (weight 1 each, taken points weight 0) from that list - so also the first nebula moves. `d^2 = (20 + p(165) + m)^2
   + (20 + p(130) + m)^2`, margin `m` starts at 20 and drops by 10 when too few points are found (and every 20th
   failed attempt); after 100 attempts only one nebula is kept. Corners are stored in galaxy units. The four records are not cleared when a pass
   starts over, so a record of a failed pass can stay behind those in use (`GeneratedGalaxy::nebula_slots`, seen in recorded saves, #282).
3. The star and planet tables are cleared; counters (wormholes, stranded leaders, monsters, specials) reset.
4. **Stars** (`stars_place`), for star i = 0..n-1:
   - class (colour) by weights per age: blue 20/10/5, white 25/15/5, yellow 10/16/30, orange 10/16/21, red 32/37/30,
     brown 1/2/3, black hole 2/4/6 (mineral rich / average / organic rich);
   - name = the i-th entry of the shuffled list; its **label width** in pixels = text width of `"(" name ")"` plus
     a `w` when the name has fewer than 7 letters, in the map label font (font 3, 2, 2, 1 of the player's `FONTS.LBX`
     for scale 10/15/20/30; width = sum of glyph width + horizontal spacing). From the third failed pass on the width
     is `32 + rnd(8) + rnd(8) + rnd(8)` instead. **So star positions depend on the player's star names and font**;
     the five languages of 1.31 give the same galaxy (below, "Language data").
   - position: cell column `i mod cols`, row offset `cell_h * i / cols`; x = `(col * cell_w + rnd(2 cell_w)) mod
     extent_x`, drawn again until the pixel lies in 24 .. `p(extent_x) - 18`; y likewise with `rnd(2 cell_h)` and
     22 .. `p(extent_y) - 18 - m` (m = 8, 8, 6, 4 by scale).
   - the spot is rejected if, for any earlier star j: one of the two is a black hole and they are less than 5
     parsecs apart; or (no black hole) the pixel distance^2 is at most 800, or |dy| < D and |dx| < label width (D =
     50, 50, 36, 30 by scale), or |dy| < 15 and |dx| < p(60), or the label would pass the right map edge
     (`2 * width / 3 + px > p(extent_x)`; only tested when there is an earlier star).
   - after 151 rejections: up to 151 tries anywhere (`rnd(393) + 20`, `rnd(341) + 20` pixels); if those fail too the
     whole pass starts over.
5. **Star contents**, per star: size `rnd(10)`: 1-3 large (0), 4-7 medium (1), 8-10 small (2); picture variant
   `rnd(3) - 1`; then for non-black holes the body count `T[rnd(10) - 1][class]` (table below) and that many body
   attempts; then, for star index > 0 with at least one body attempt and not a black hole, the special roll.
6. **Body attempt:** orbit = weighted pick by age (orbits 1..5: mineral rich 25/18/17/15/25, average 20 each, organic
   rich 10/22/30/33/5), repeated until free; kind `T[rnd(10) - 1][orbit]` (1 asteroids, 2 gas giant, 3 planet; gas
   giants are re-rolled in orbit 1); the value 4 (only row 2, orbit 1) draws `rnd(100)`: up to 10 makes a
   **companion star** (no body, the orbit stays empty, and the zones of the star's later bodies move two orbits
   inwards), else asteroids. A body gets, in this order: size `rnd(10)` against limits 1/3/7/9/10 (tiny..huge),
   minerals `T[rnd(10) - 1][class]`, gravity from minerals and size, zone from class and orbit, climate by weights of
   the zone (organic rich galaxies have their own weights), picture `rnd(3) - 1`, farms by size (2, 4, 5, 7, 10), food
   by climate (0,0,0,1,1,2,2,1,2,3). Asteroids and gas giants get all of these too (stored, unused).
7. **Special roll** (`star_special_roll`): `rnd(100)`; above 64 a special is picked: weights 1 wormhole 5, 2 and 3
   (star specials) 3 and 2, 4 gold 3, 5 gems 2, 6 natives 9, 7 splinter colony 4 (both need a planet of size >= 2 with
   a livable climate), 8 stranded leader 3 (only while fewer than `size + 3` exist: the original compares with the map
   zoom step, which equals the size class at this time), 10 artifacts 5 (needs a livable planet); planet specials go to
   a weighted (equal) pick among the eligible planets. A wormhole pick only counts (up to `size * 4 + 4`) and stores
   nothing at the star. Up to 101 picks, else none (a special found by the 101st is put there, but the routine answers "none"; practically never). Then `rnd(100) - 1` below 5 (Tutor..Average), 8 (Hard), 12
   (Impossible) counts one more **space monster**.
8. **Black holes in nebulae** (when there are nebulae): a black hole whose 24 x 24 unit square (corners, edge
   middles) touches a nebula becomes a star (class rolled again until not a black hole, red after 201 rolls) with exactly
   one body attempt. "Touches" = a pixel value above 5 at `((x - nx) / 3, (y - ny) / 3)` of the smallest picture of
   that nebula kind (`STARBG.LBX` 9 + 4k), read as the raw entry from byte 16 on (the first 4 bytes read are the end
   of the frame table: a quirk; so the test looks 4 pixels = 12 units left of the point, also for the "in a nebula" byte, #654; repair: `fix.galaxy.nebula_mark`).
9. **Lanes:** for each pair of non-black-hole stars, the lane is marked blocked (star bytes +0x1F..+0x27, bit = other
   star) when it passes within 45 units of a black hole (integer line test, values halved while products would
   overflow). The map must be connected: union-find over all unblocked pairs at most 8 parsecs apart, **each join of
   two different sets draws `rnd(2)`** to pick the new root. If not connected, all stars are placed again (no class or
   name changes, random label widths, black hole step and test repeated).

Parsecs between two points = the smallest q with `900 q^2 >= dx^2 + dy^2` (30 units per parsec, rounded up).

## Home worlds (`home_worlds_generate`)

1. Spacing `k` = players (plus the size class with more than 6 players); minimum squared distance
   `(extent_x * scale / (10 k))^2 + (extent_y * scale / (10 k))^2`, at least 15,000.
2. For every star s = 1..n-1 (star 0 never) a greedy group: s, then every other star (index order, star 0 never)
   far enough from all members (up to 20). One group with at least `players` members is chosen by a running pick: for each such group
   `rnd(c) == 1` takes it and only then `c` grows (not uniform: later groups are favoured). Its members are shuffled
   with 4 swaps of `rnd(count)` pairs and the first `players` are the homes. Without a group k grows by one (up to
   k + 4), then the whole galaxy is made again.
3. The home order is shuffled (100 swaps of `rnd(players)` pairs); player p gets the p-th star.
4. Per home star in star order: at least 3 planets (`home_planet_minimum`: `3 - count` attempts, each `rnd(5)` orbit;
   an empty orbit gets a new planet, an occupied one is rolled again as a planet - a quirk tests the unused record
   after the last body, so occupied orbits are always taken; black holes become stars first); the home planet = the
   first body with the race climate (terran, ocean for water-dweller races), else a random body made so (the star class is
   re-rolled until its zones allow the climate; zone picked from the allowed ones); star and planet specials removed;
   size medium (large for the large-home trait, without updating farms), kind planet, minerals abundant (rich/poor
   races: the star class is re-rolled until it can have that class), artifacts trait, gravity by race (low/normal/
   high); the home colony is created. Then a **neighbour planet within 4 parsecs**: if no star with a planet lies that
   close, the nearest non-home star (C library sort, equal distances in its order) gets 2 new planets if it has none
   (it becomes red, size/picture rolled, its old bodies stay orphaned in the table) and is moved in steps of 10 units
   toward the home until it is within 4 parsecs. Later steps can undo this (guarded star, monsters, later homes, planet limit; repair: `fix.galaxy.neighbour_promise`).
   The planet for an occupied orbit is made in the first free record, copied over the old body and the count lowered again
   (0x7C3C4), so **its copy stays behind the last planet** of the table and in the save until a later planet overwrites
   it (`GeneratedGalaxy::planet_leftovers`; seen in 1 of 30 recorded new games, 2026-12-23).
5. A **food world within 6 parsecs** per player (not for rock-eater races): if none of the near stars with planets has
   a body with food, an empty near star gets a new food planet (its class is re-rolled to 0..4 when brown or black),
   else a random entry of the non-food body list is re-rolled as a food planet. Quirk: that list is shared by all
   players and never cleared. The star found is remembered per player (Orion and monsters avoid it).
6. Home stars are renamed with the home name of the player's race (`STARNAME.LBX` entry 0, player data; a race used
   twice renames only its first home, the other star keeps its drawn name: *verified* with the original's routine
   0x7AC71 on 12 saved games with changed races, 2026-12-26, #1281).

## Orion

Target star = among stars not home and not a remembered food world, those closer than 4 parsecs (the limit grows by
one up to 7 until at least 4 are found) to the point `(scale * 253 / 10 + 21, scale * 200 / 10 + 21)` units (the map centre plus the screen offset
of 21, a quirk), sorted by distance with the C library sort, distance 0 dropped; `rnd(count)` picks one, with fewer
than two candidates any non-home, non-food-world star by `rnd(n)`. **Orion is always star 0**: star 0 keeps its
bodies but gets the Orion planet in orbit 2..5 (0-based o: an occupied orbit 3 or 4 is taken when `rnd(o - 1) == 1`,
otherwise `rnd(3) + 1`; a new body if the orbit was empty), every other body of star 0 becomes asteroids, special Orion, class re-rolled
`rnd(6) - 1` if it was a black hole, then **star 0 and the target swap positions**. The Orion planet: huge, gaia,
ultra rich, normal gravity, zone 2.

## After the home worlds

- **Planet limit** (static, never met): more than 250 bodies other than gas giants: random bodies away from homes are
  removed (a quirk uses the body index as an orbit slot) and the table is packed.
- Black holes get the "visited by all" byte (+0x33 = 0xFF).
- **Monsters** (`fn_place_space_monsters`): up to 20 (the count from the special rolls); each picks a star by a
  weighted pick over eligible stars (not Orion, home, colonised, food world, empty or black hole), again while it is
  closer than `(p(extent_x)^2 + p(extent_y)^2) / (2 x placed)` (squared units against squared pixels, a quirk) to
  an earlier one, at most 251 times. The star's special is kept aside and replaced by the monster mark.
- **Monster ships**, stars from last to first: kind `rnd(5) + 9` (10..14), a random body (weighted over its bodies),
  the ship placement draws `rnd(5)`; the special comes back, then the guarded body is upgraded: it becomes a planet,
  size, minerals and (depending on kind) climate are raised by weighted picks, and the star gets a new special when
  it had none on a planet (kinds 12 and 13 exclude some specials). The Orion guardian ship draws `rnd(5)`.
- **Wormholes:** for each counted wormhole a star `rnd(n - 1)` (up to 201 tries) without special, home, wormhole or
  black hole, not empty; partner candidates: up to 19 stars more than `size + 3` parsecs away with the same
  conditions; they are shuffled with `5 * count / 3` swaps of `rnd(count)` pairs (1-based values used as 0-based
  indices: the first never moves, a quirk) and picked with the same running pick as the home group. Without a partner
  the star's wormhole byte becomes 0, which is star 0: a one-way wormhole to the guarded star (*verified* in a save of the original, 2026-12-24, #654; repair: `fix.galaxy.lone_wormhole`).
- **Stranded leaders:** each star with special 8 takes a free leader `rnd(38) - 1` (up to 100 tries, leader state
  becomes 5 with the star as location); without one the special is removed.
- Lane marks again (radius 45), "in a nebula" byte (+0x6F) per star, and the final reseed with the galaxy seed.
- At the home star name prompt the star owner byte (+0x14) is 0xFF except 0 at the first player's home (observed,
  written by code after the generator; the generator itself uses the byte to mark the homes).

## Remake options (issue #169)

The remake's generator has optional switches (`opt.galaxy.*`, [`../design/rule-options.md`](../design/rule-options.md)):
no black holes, nebulae, Orion, space monsters, splinter worlds, wormholes, a stronger neighbour planet, richer home
systems and twice the stars (#163, [`../design/large-galaxies.md`](../design/large-galaxies.md)), later also 1.5 and 3 times the stars and a wide map (#435, #432). With all off the draw
order is the one described here (parity unchanged); an option that is on changes the draws of the steps it touches
(class pick, nebula count, special pick, Orion step, home planet attempts, all placement steps with twice the stars),
so the galaxy of a seed differs by design. The stepped settings
([`../design/map-generator-options.md`](../design/map-generator-options.md)) shift the body, size and mineral rolls,
change climate weights, the special and monster chances, the home planet target and the home distance. Twice the stars generalises the constants this page lists for the original's
map: the 506 x 400 map pixels (nebula corners, the 393 x 341 fallback area = map - 113 / - 59), the 640 x 480 shuffles
of the nebula points (the larger map's width and height when larger), the Orion target point (the whole-map scale), the
72 star and 360 planet slots, and the lane bits (stars from 72 on keep their marks outside the record).

## Rule tables (1.31 values; own table names)

| Table | Values |
|---|---|
| bodies by `rnd(10)` row x class | `0 0 1 2 0 0 / 1 1 2 2 1 0 / 1 1 2 2 1 0 / 2 1 2 3 1 0 / 3 2 3 3 2 0 / 3 2 3 4 2 0 / 4 3 4 4 2 0 / 4 3 4 5 3 1 / 5 4 5 5 3 1 / 5 4 5 5 4 1` |
| body kind by row x orbit | `1 1 1 1 1 / 4 1 1 1 2 / 3 2 1 2 2 / 3 3 2 2 2 / 3 3 2 2 2 / 3 3 3 3 2 / 3 3 3 3 3` (rows 7-10 as row 7) |
| minerals by row x class | `2 1 1 0 0 1 / 2 1 1 1 0 2 / 2 2 1 1 1 2 / 2 2 2 1 1 2 / 3 2 2 1 1 2 / 3 2 2 2 1 2 / 3 3 2 2 2 3 / 3 3 3 2 2 3 / 4 3 3 2 2 3 / 4 4 4 3 2 4` |
| gravity by minerals x size | `0 0 0 1 1 / 0 0 1 1 1 / 0 1 1 1 2 / 1 1 1 2 2 / 1 1 2 2 2` (0 low, 1 normal, 2 high) |
| zone by class x orbit | `0 0 0 0 1 / 0 0 1 2 3 / 0 1 2 2 3 / 1 2 2 2 3 / 1 2 3 3 3 / 0 0 1 2 3` |
| climate weights by climate x zone (mineral rich, average) | `15 15 10 20 / 55 50 15 0 / 25 25 10 70 / 5 10 10 0 / 0 5 10 8 / 0 0 10 2 / 0 0 11 0 / 0 0 11 0 / 0 0 11 0 / 0 0 2 0` |
| climate weights (organic rich) | `15 5 5 20 / 40 30 8 0 / 20 20 8 50 / 25 25 13 0 / 0 20 13 30 / 0 0 13 0 / 0 0 13 0 / 0 0 13 0 / 0 0 10 0 / 0 0 4 0` |

Climates: 0 toxic, 1 radiated, 2 barren, 3 desert, 4 tundra, 5 ocean, 6 swamp, 7 arid, 8 terran, 9 gaia. The three
40-byte rows next to `tbl_galaxy_gen_weights` ([`rule-tables.md`](rule-tables.md)) are the two climate tables plus a
copy of the first that only the home-climate step reads. Data addresses: `labels.csv` (`tbl_gen_*`).

## Data from the player's files

The generator reads, besides the rules: the 829 star name records (`STARNAME.LBX` entry 1; their order after the
shuffle is the star order; home stars get the race's home name from entry 0), the advance widths and spacing of the
map label font (`FONTS.LBX` entry 0), the size of the first nebula picture and the raw smallest picture of each nebula
kind (`STARBG.LBX` 6 and 9 + 4k). The model loads them from the player's install (`PlayerData.load`); nothing of
them is in the repo.

**Language data (checked 2026-12-18, #224):** the generator reads the label widths from `FONTS.LBX` also with German,
French, Spanish and Italian data, and that cannot change a galaxy: the star names (`STARNAME.LBX` entry 1) are the same
table in every language install and use only the letters A-Z, a-z and the space, and the language font files
(`FONTSG`, `FONTSF`, `FONTSS`, `FONTSI`) differ from `FONTS.LBX` only in the advance widths of symbol codes (35, 36, 38,
60-62, 91, 93, 96, 123-125, the codes the language letters sit on) and keep the letter spacings; the advance widths of
every code a star name uses are equal in all five files, in all six fonts. So the label widths, and with them the
placement, are the same with every language's data. *Verified* 2026-12-24: the English, German, French, Italian and Spanish
program made the same 36 stars (names, places, colours, sizes) and the same planet table, byte for byte, from the fixed seed 0x13572468; other seeds gave other galaxies. Our model gives the same galaxy with the widths of each of the five files for 80 other seeds.

## Fields written (star / planet, compared in the verification)

Star: name (index only), x/y, size +0x13, owner +0x14, picture +0x15, class +0x16, lane bits +0x1F..+0x27, special
+0x28, wormhole partner +0x29 (0xFF none), black-hole byte +0x33, eight 0xFF bytes +0x42, orbits +0x4A, eight 0xFFFF
words +0x54, saved special +0x64 (0xFF at the prompt, set elsewhere), in-nebula +0x6F. Planet: colony +0, star +2,
orbit +3, kind +4, size +5, gravity +6, zone +7, climate +8, picture +9, minerals +0xA, food per farmer +0xB, max farms
+0xD, special +0xF (+0xC, +0xE, +0x10 not written: 0).

## Verification runs (2026-12-15)

| Seed | Size | Age | Players | Difficulty | Start | Player 0 race trait | Draws | Result |
|---|---|---|---|---|---|---|---|---|
| 0x11111111 | medium | average | 5 | Tutor | average | plain | 3,450 | equal |
| 0x2222 | small | mineral rich | 2 | Tutor | average | plain | 1,867 | equal |
| 0x33333333 | large | organic rich | 8 | Tutor | average | plain | 15,440 | equal |
| 0x44444444 | huge | average | 6 | Impossible | average | plain | 4,091 | equal (5 monsters) |
| 0x55555555 | medium | average | 5 | Hard | average | water-dweller | 2,987 | equal |
| 0x66666666 | medium | average | 4 | Tutor | average | rock-eater | 3,322 | equal |
| 0x77777777 | small | average | 5 | Tutor | average | big home | 1,738 | equal |
| 0x99999999 | medium | average | 5 | Tutor | pre-warp | plain | 6,378 | equal |
| 0x88888888 | huge | organic rich | 8 | Tutor | average | plain | 6,096 | equal |
| 0x0BADF00D | medium | mineral rich | 2 | Tutor | average | other race | 3,049 | equal |
| 0x0ABCDEF1 | small | average | 3 | Average | average | other race | 848 | equal |
| 0x13572468 | large | average | 7 | Easy | average | other race | 17,038 | equal |

(Draws = recorded draws without the long shuffles; the AI races, picked by the game, add further traits.) Method:
`newgame` harness (local, instance 9/10): fixed seed poked at the main menu, a 60-byte hook on `rng_rnd` and
`rng_srand` records n, caller and state of every call into free conventional memory, new game through the screens,
then the star/planet/player/leader tables are read from memory at the home star name prompt and compared with the
model (`galaxygen.Generator` with the settings, the players' race bytes and the leader states).

## Loops and their limits (#937)

The original draws again until something fits, without a limit. With the shipped tables each of these loops ends after a few rounds. A player's own tables can ask for
what cannot be, so every loop whose end depends on a table has a limit; reaching it is an error that names the tables (`TableLoop` in `galaxy_generator.cpp`), not a
program that stands still. No limit draws a number. A loop that
needs a hundredth of its limit says so in the log (DEBUG).

**Counted on 2026-12-24** in 1,924 galaxies of our model (`original/tools/galaxygen.py`, 1.31 English data, all sizes, 2 to 8 empires): the most were 5 maps for the homes, 12 for the
stars, 5 rounds until all stars were in reach, and in one call 165 draws for free orbits, 53 for a climate, 18 for a home star, 9 for its minerals, 6 for its climate. More
stars and 13 empires: `tests/sim/table_loops_test.cpp` checks that a tenth of the limits is enough.

| Loop | Ends when | Tables | Limit |
|---|---|---|---|
| maps until every home has room (up to 8 empires; from 9 on 50 maps, a refusal of its own) | a group of stars far enough apart | `home_min_distance_sq`, `size` | 1,000 a galaxy |
| maps until all stars have a place | no star fails 302 times | `size`, `placement`, `star_box` | 1,000 for one map of the homes |
| star places until all are in reach | one connected group | `lane_join_parsecs`, `lane_block_radius`, `star_class_weights` | 1,000 for one map of the homes |
| column and row of a star | inside the map's edge | `size`, `placement`, `star_box` | 1,000,000 a star |
| a free orbit | the orbit drawn has no body | `orbit_weights`, `body_count` | 1,000,000 |
| kind of a body | no gas giant in the innermost orbit | `body_kind` | 1,000,000 |
| climate of a food planet | a climate with food | `climate_weights`, `food` | 1,000,000 |
| class of a home star | no black hole | `star_class_weights` | 1,000,000 |
| class of a home star for its climate, for its minerals | the zones or minerals of the class fit | `climate_weights_home`, `zone`, `minerals` | 1,000,000 each |
| the star the guarded system changes places with | neither home nor food world | `size` | 1,000,000 |
| planets taken away until the table is small enough | below the limit | `planet_limit` | 5,000,000 |
| the special of a guarded star | one was found | `special_weights` | 1,000 |

Two of them drew **no** number when nothing was left to draw (all specials with weight 0; only black holes together with the switch that forbids them), so the older
general limit of 50 million draws never stopped them. For all others that limit was there, but
it is reached only after a long time in which the program stands still. Loops with a limit in the
original itself (151 places of a star and 151 anywhere, 101 specials, 201 wormhole ends, 251 monster stars) are not listed. (The original counts first and stops when
the count is **above** 150, 100, 200 and 250: *read* in 0x8D37B, 0x8D3FB, 0x8CB76, 0x8CCC8, 0x7CFD1, 2026-12-27, #1564; until then each number here was one too low.)

The rest of the start of a game: races and banners are drawn until one is free (`newgame.races`, `newgame.banners`; checked before, `player_count_error`); a technology until the
empire may know it (only when there is one); the research chains (`research.field`; the reader refuses a branch that turns back on itself or stops before a repeatable field, and an offered field without a price); all other loops there are bounded by
fixed sizes of the records or by a number of rounds in the table itself.

## Not covered / open

- Advanced-civilisation starts: the colony step is modelled ([`advanced-start.md`](advanced-start.md)): 8 recorded
  advanced-start games (2 to 8 players, all sizes and ages) equal in every random draw, star, planet and colony (2026-12-16;
  the star bytes of the visited bit, the food +1 of some colony buildings and the star specials 2 and 3 of visited stars come
  from later steps, not the generator).
- The planet limit step (static only; needs more than 250 non-gas-giant bodies).
- 1.40b23 home minimum differs ([`fixes-140b23.md`](fixes-140b23.md) item 13); 1.50 not checked.
