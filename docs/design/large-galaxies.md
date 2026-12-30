# Larger galaxies and more players (issue #163)

Status 2026-12-27: the steps 1 (more stars, and wide shapes), 2 (fixed sizes), 3 (more colonies and ships) and 4 (up to 13 empires) are built; step 5 (more than 254 stars) is only an idea. Owner decision D3 of 2026-12-15 ([`open-decisions.md`](open-decisions.md), ADR
[0013](../decisions/0013-scope-and-phases.md)): **larger galaxies and more players than the original are Remake
(Modern) options in 1.0**; Classic keeps the original's limits. This note lists the limits of the original and of the
ported simulation, which of them a Remake option may raise and what each raise touches, and the plan in steps.

Related: ADR [0005](../decisions/0005-architecture-and-determinism.md) (records with the original's fields and
capacities), ADR [0006](../decisions/0006-rule-set-and-options.md) and [`rule-options.md`](rule-options.md) (options,
the map generator options of #169), [`remake-save.md`](remake-save.md) (the Remake save format with free slot counts),
[`../re/galaxy-generator.md`](../re/galaxy-generator.md), [`../re/formats/save.md`](../re/formats/save.md).

## The limits

The simulation is a port of the original that works on the original's record layouts (ADR 0005), so the limits of the
original are limits of the port too, unless a step lifts them. "Where" names the places a raise must change.

| Limit | Original | Where it is built in |
|---|---|---|
| Stars | 72 star slots, at most 71 stars (huge); the record after the last star is the free map point the movement code uses | star table slots; the star record's lane bits (+0x1F..+0x27: one bit per slot, 72 bits); star numbers are **bytes** in records (planet +2, wormhole partner +0x29 with 0xFF = none, the staging star of an empire at player +0x59E) and in the AI's caches (a hop byte, 0x48 = "no stop"); the AI tables with a star dimension (`AiData`, `AiFleetData`: rows of 72, 0x48, 0x90, 0x92, 0x240, 0x900 bytes); ship locations as words (star, 500 + star in transit, 1000 + star ordered), so stars must stay below 500; the movement shell's star table (slots + 1); the map's ordered-move lines (1000..1071) |
| Planets | 360 slots (5 per star slot) | planet table; per-planet AI tables (worth u16 x 8 empires, colony worth); the planets list holds one record per slot. Planet numbers are words, so the table can grow freely |
| Colonies | 250 slots; the generator removes bodies (other than gas giants) above 250 (`galaxy.planet_limit`), so every colonisable body can get a slot | colony table; AI tables per colony (`colony` info, `priority`, the attack score table); one place keeps a colony number in a byte: the bombing record (looked for in the port, #1382) |
| Ships | 500 slots | ship table; the AI tables per ship (strengths 8 x u16 per ship, `ship_turns` [ship][star], the defence lists); the ship slot cap of turn step 35 (`turn.ship_slot_cap`) |
| Leaders | 67 records (the player's leader file) | fixed by the data |
| Players | 8 empires | **bytes with one bit per empire** in star records (+0x33 explored, +0x38 colonised, +0x39, +0x3B/+0x3C, +0x41) and in the AI range masks; per-empire arrays of 8 in the player record (treaties +0x627, contacts +0x584, AI bookkeeping +0x7E4, +0x7F6, +0x837), in the star record (+0x42 eight bytes, +0x54 eight words) and in the AI tables; the ship owner byte uses 8 and up for the special owners (8 the invaders, 9 the guardian, 10..14 monsters); the message queue (100 records split between the empires); the council; the eight banner colours of the player's data (fleet icons, star name colours) and the screens that show one row per empire (races, council) |
| Map size | extent up to 1518 x 1200 galaxy units; the whole map is 506 x 400 pixels at the scales 10, 15, 20, 30; sprite steps 0..3 | galaxy block of the save (u16 fields); the generator's pixel constants (506 x 400 map, the 640 x 480 shuffles of the nebula placement, the fallback placement 393 x 341); the map screen (the remake can zoom and scroll since #164, [`widescreen.md`](widescreen.md)) |
| Save | the original's file is always 208,000 bytes | Classic plays with that file, so **Classic and the export to the original refuse anything larger, and any map that is not of one of the original's four sizes at one of its scales** (also the small and medium maps with more stars made before #1816, which kept the original's tables); the Remake save format has free slot counts per table and record layout versions ([`remake-save.md`](remake-save.md)) |

## What may be raised, and to what

| Raise | Step | To | What it touches |
|---|---|---|---|
| Stars and map size | 1 (done) | 1.25 to 3 times the stars of each size (up to 213) on a map 1.1 to 1.8 times as wide and high; wide shapes with up to 254 stars, the most there can be | generator, slot counts of the star and planet tables at run time, lane marks of stars from 72 on, byte reads of star numbers, AI table strides, save layer and Remake save, map scale |
| Colonies and ships | 3 (done) | one colony slot per planet slot, 2000 ship slots, as a rule for new large games | see "More colonies and ships" below |
| More players | 4 (done, #434) | up to 13 empires, each race once (decided 2026-12-23) | record layout 2 of the star, player and ship tables (a wider bit per empire, per-empire arrays, new owner codes for the special owners), every AI loop over 8 empires, diplomacy and council, the message queue, banner colours and the screens with one row per empire, the new game screen; Remake save record layout 2, without migration (a game keeps its layout). How many each galaxy holds: [`more-empires.md`](more-empires.md), section 2.6 |
| More than 254 stars | 5 (only if wanted) | star numbers as words | layout 2 of the planet and star records, the AI caches, the ship location encoding (500 / 1000 bases) |

A raise is always a Remake option (or a Remake new game setting), never Classic. With the option off the game is the
original's: the same tables, the same draws, the same saves (the parity tests run with all options off).

## More stars (implemented)

**Options** (Remake only, in no preset, chosen before the game starts, stored like every option): the row "Stars (factor)" of the Rules window
and the galaxy window has eight steps (#435, #1693, the owner's numbers): 0.5 (`opt.galaxy.half_stars`), 0.75 (`three_quarter_stars`), 1 (the original), 1.25
(`quarter_more_stars`), 1.5 (`half_more_stars`), 1.75 (`three_quarters_more_stars`), 2 (`double_stars`, the first step made) and 3 (`triple_stars`). The three
of before are the same maps, so older settings, saves and campaigns keep their meaning. They exclude each other. The most a galaxy can have is 254 stars (`sim::kMostStars`: the
star number is a byte, 0xFF = none); every step of every size in the original's shape stays below it (at most 213), and the generator refuses more.

**Size** (`sim::galaxy_dimensions`, `galaxy_generator.hpp`): the size row of the rule set gives the original's
galaxy; a step above 1 (`GalaxyOptions::stars_percent`) multiplies the stars and the planet limit by 1.25, 1.5, 1.75, 2 or 3, both extents and the whole-map
scale by 1.1, 1.2, 1.3, 1.4 or 1.8 (so the area by 1.21, 1.44, 1.69, 1.96 or 3.24; a scale that is no whole number is rounded up), and the grid gets the columns and
rows the stars need. Stars are placed at the row's own scale, so they keep the original's spacing
in map pixels (label distance, black hole distance); the map pixel constants of the generator (506 x 400, the nebula
shuffle of 640 x 480, the fallback area) become the larger map's. The values are code constants next to the option
(as for the other `opt.galaxy.*` options), not rule table entries: the vanilla rule set and its hash stay unchanged.

| Size | Steps | Stars | Map (units) | Whole-map scale | Wide map of before | Its scale | Star / planet slots (wide) |
|---|---|---|---|---|---|---|---|
| small | original | 20 | 506 x 400 | 10 | 607 x 333 | 12 | 72 / 360 (73 / 365) |
| small | 1.5 times | 30 | 607 x 480 | 12 | 728 x 400 | 15 | 72 / 360 (73 / 365) |
| small | twice | 40 | 708 x 560 | 14 | 849 x 466 | 17 | 72 / 360 (73 / 365) |
| small | 3 times | 60 | 910 x 720 | 18 | 1092 x 600 | 22 | 72 / 360 (73 / 365) |
| medium | original | 36 | 759 x 600 | 15 | 910 x 500 | 18 | 72 / 360 (73 / 365) |
| medium | 1.5 times | 54 | 910 x 720 | 18 | 1092 x 600 | 22 | 72 / 360 (73 / 365) |
| medium | twice | 72 | 1062 x 840 | 21 | 1274 x 700 | 26 | 73 / 365 (73 / 365) |
| medium | 3 times | 108 | 1366 x 1080 | 27 | 1639 x 900 | 33 | 109 / 545 (109 / 545) |
| large | original | 54 | 1012 x 800 | 20 | 1214 x 666 | 24 | 72 / 360 (73 / 365) |
| large | 1.5 times | 81 | 1214 x 960 | 24 | 1456 x 800 | 29 | 82 / 410 (82 / 410) |
| large | twice | 108 | 1416 x 1120 | 28 | 1699 x 933 | 34 | 109 / 545 (109 / 545) |
| large | 3 times | 162 | 1821 x 1440 | 36 | 2185 x 1200 | 44 | 163 / 815 (163 / 815) |
| huge | original | 71 | 1518 x 1200 | 30 | 1821 x 1000 | 36 | 72 / 360 (73 / 365) |
| huge | 1.5 times | 106 | 1821 x 1440 | 36 | 2185 x 1200 | 44 | 107 / 535 (107 / 535) |
| huge | twice | 142 | 2125 x 1680 | 42 | 2550 x 1400 | 51 | 143 / 715 (143 / 715) |
| huge | 3 times | 213 | 2732 x 2160 | 54 | 3278 x 1800 | 65 | 214 / 1070 (214 / 1070) |

The steps of 2026-12-27 (#1693); the grid follows the stars, the slots are the original's 72 and 360 where the map is the original's:

| Size | 0.5 | 0.75 | 1.25 | Its map, scale | 1.75 | Its map, scale |
|---|---|---|---|---|---|---|
| small | 10 | 15 | 25 | 556 x 440, 11 | 35 | 657 x 520, 13 |
| medium | 18 | 27 | 45 | 834 x 660, 17 | 63 | 986 x 780, 20 |
| large | 27 | 40 | 67 | 1113 x 880, 22 | 94 | 1315 x 1040, 26 |
| huge | 35 | 53 | 88 | 1669 x 1320, 33 | 124 | 1973 x 1560, 39 |

**Fewer stars** (0.5 and 0.75) stand on the map of the original, so the ways are longer. Measured with 500 to 2000 galaxies a row and the player's data:

| Size | Stars | Nearest star (parsecs), normal | Systems to settle within 6 parsecs of a home, normal | Most empires, normal |
|---|---|---|---|---|
| small | 10 / 15 | 3.1 / 2.7, 2.5 | 2.0 / 2.7, 3.5 | 3 / 6, 8 |
| medium | 18 / 27 | 3.6 / 3.2, 2.9 | 1.9 / 2.8, 3.8 | 7 / 10, 13 |
| large | 27 / 40 | 3.8 / 3.5, 3.1 | 1.8 / 2.7, 3.6 | 10 / 13, 13 |
| huge | 35 / 53 | 4.8 / 4.3, 4.0 | 1.2 / 1.7, 2.2 | 13 / 13, 13 |

- **Empires:** at least 2.5 stars for each, as in the original's smallest galaxy with eight; 3 instead of 4 in the smallest with half the stars, because with 4 one home of 700 had no
  neighbour it could settle. A wide shape brings more stars, and room with them. The number goes down in the windows as with every smaller galaxy.
- **Every home keeps what it needs**, whatever repairs are on ([`map-generator-options.md`](map-generator-options.md), "What a home is promised"). The original moves the nearest star next to a
  home that has none, and with few stars that one could be all another home had: it takes another one then. A home whose world with food is missing gets one (`feed_homes`).
- **The council meets earlier**, because half of all stars is a smaller number: 5 settled stars in a small galaxy with half the stars instead of 10.
- **Every star can be reached:** the original asks for ways of at most 8 parsecs and makes the map anew until that is so. Half the stars of the hugest galaxy need 24 maps on average and one
  galaxy of 500 did not end within the limit of 1000. So after every hundred maps in vain a way may be one parsec longer, only with fewer stars.
- **With a wide shape** on top (#1683's form) every galaxy was made and every home had its neighbour and its world with food: 2000 of each small, medium and large one, 1000 of each huge one. The hugest at 32:9
  with half the stars (107) takes the longest, 0.1 s on average and 0.5 s at most.
- A game with fewer stars in the original's shape fits the tables of the original, so a save can be given back to it.

## Wide shapes (implemented, #432, #1083, #1430, #1683)

The setting "Shape" of a new Remake game has four steps (S155): Original, 16:9, 21:9 and 32:9. A wide map has **more stars on as much
more room**, so the ways between neighbours stay and the game is larger, **and the form of the window it is made for** (#1683). In no preset; Classic never. "Fits my window"
(#1083) is gone: a window of any size gave a map of any shape.

| Step | Option | Stars, room, planet limit | Shape | Stars: small, medium, large, huge | Map of the huge one |
|---|---|---|---|---|---|
| Original | none | 1 | 1.27 : 1 | 20, 36, 54, 71 | 1518 x 1200 |
| 16:9 | `opt.galaxy.shape_16_9` | 36/25 = 1.44 | 1.80 : 1 | 29, 52, 78, 102 | 2160 x 1200 |
| 21:9 | `opt.galaxy.shape_21_9` | 49/25 = 1.96 | 2.54 : 1 | 39, 71, 106, 139 | 3042 x 1200 |
| 32:9 | `opt.galaxy.shape_32_9` | 49/16 = 3.06 | 2.87 : 1 | 61, 110, 165, 217 | 4011 x 1400 |

`sim::galaxy_dimensions` widens after every other option (`widen`): room, stars, columns of the placement grid and planet limit times the factor.
Then `fit_window` gives the map its form.
The grid has to grow with the width: with the old one no map is found for a medium 32:9 galaxy. The distances the homes and monsters ask for come
from the original's shape of the same area (`even_x`, `even_y`), as with "more stars", so the homes spread over the whole map.

### As far from the frame on all four sides (#1683)

The owner saw much empty space above and below a 32:9 galaxy. Where it came from: until 2026-12-27 a wide map was as high as the original's and only wider, at 32:9 3.87 : 1.
The map area of the automatic picture size is 2.87 : 1 there, because it ends at 1280 columns. So the width decided the scale, and the height was not filled. The
rest was small: the scale is a whole number, so a map that is a few units too wide for one is shown a step smaller (all 16:9 maps), and the generator keeps more room at the
right (names) than above.

- **The form** is that of the map area of a window with 480 rows and 854, 1148 or 1280 columns: 720, 1014 or 1146 x 400 pixels (`sim::kShapeColumns`, `kShapeLines`; a
  test compares them with `ui::MapLayout`). `fit_window` takes the closest whole scale at which 20 pixels or more stay free outside the outermost stars, and
  makes the map exactly as large as the window at that scale.
- **The edge** (`GalaxyDimensions::edge`) is what then lies outside the stars, the same on all four sides. Stars are placed inside it, and at the end all are moved
  a little apart until the outermost ones stand on it (`fill_map`). Distances only grow by that, by a few percent at most.
- **The frame** beside a 32:9 picture stays: that the automatic picture size ends at 1280 columns is on purpose ([`widescreen.md`](widescreen.md) "Size and scale").

Free pixels between frame and outermost star in the window of the shape, mean of 1000 galaxies each, 5 empires, with the player's data:

| Size | Shape | Before: left, right, above, below | Now, all four |
|---|---|---|---|
| small | 16:9 / 21:9 / 32:9 | 60 72 42 46 / 48 60 25 29 / 43 54 74 77 | 23 to 24 / 27 to 28 / 29 to 30 |
| medium | 16:9 / 21:9 / 32:9 | 46 51 34 37 / 41 45 23 26 / 40 44 72 75 | 23 / 27 to 28 / 29 to 30 |
| large | 16:9 / 21:9 / 32:9 | 38 43 31 32 / 38 43 22 24 / 38 42 72 74 | 23 / 27 to 28 / 29 to 30 |
| huge | 16:9 / 21:9 / 32:9 | 33 33 28 28 / 38 37 22 22 / 25 25 70 69 | 23 / 28 / 22 |

"Before" is the mean of 300. With "more stars" on top the four sides are alike, too, 20 to 37 pixels. In a window of another form or with more rows the map is
centred, and what is left over lies at two of the sides: with a picture size of the player's own at 32:9 (3.79 : 1) left and right; at 1920x1080 with "crisp" (960x540) about 12 pixels
more left and right in a medium 16:9 galaxy, 23 in a small one, which is never shown closer than the original's closest scale; at 3840x1080 with "crisp" more above and below. Now and then
a star at the edge is moved closer to a home afterwards; then that side has a few pixels more.

**The most is 254 stars** (a star's number is a byte). Thirteen combinations with "more stars" ask for more: with 1.25 and 1.5 times huge at 32:9; with 1.75 times large and huge at 32:9; with twice
large at 32:9, huge at 21:9 and 32:9; with three times medium at 32:9, large at 21:9 and 32:9, huge at every wide shape. Such a galaxy has 254
stars, and both sides of its map are shorter by the same factor: shape and distances stay, only the galaxy is smaller than chosen. The Galaxy window says so
("254 of 331 stars", `GalaxyDimensions::stars_wanted`).

**The Galaxy window** shows the number of stars with every change, from the function that also makes the galaxy; opened from the settings, where no size
is chosen, those of all four sizes. It also says how many settled stars the council waits for.

**The council** (S160): half of 217 stars are 108, which takes most of a game. The rule `opt.council.as_early_as_usual`, on in new games, keeps the number of the original's galaxy of the same size, 35 in a huge one
([`rule-options.md`](rule-options.md)).

**Measured** with the real generator and the player's data, 1000 seeds a row, 2 to 8 and 13 empires. Here with 5; 8 give the same picture:

| Size | Shape | Stars | Nearest star (parsecs) | Stars within 6 parsecs of a home | Nearest rival (parsecs) | Homes with one rival beside them |
|---|---|---|---|---|---|---|
| small | original | 20 | 2.46 | 6.3 | 5.6 | 9 % |
| small | 16:9 / 21:9 / 32:9 | 29 / 39 / 61 | 2.56 / 2.55 / 2.52 | 6.2 / 6.4 / 6.8 | 6.7 / 7.8 / 9.7 | 12 / 19 / 21 % |
| medium | original | 36 | 2.94 | 5.2 | 10.6 | 3 % |
| medium | 16:9 / 21:9 / 32:9 | 52 / 71 / 110 | 2.98 / 2.97 / 2.96 | 5.4 / 5.5 / 5.7 | 12.8 / 14.8 / 18.6 | 2 / 11 / 15 % |
| large | original | 54 | 3.14 | 4.5 | 15.4 | 4 % |
| large | 16:9 / 21:9 / 32:9 | 78 / 106 / 165 | 3.17 / 3.18 / 3.18 | 4.6 / 4.6 / 4.6 | 20.0 / 22.9 / 28.6 | 0 / 7 / 13 % |
| huge | original | 71 | 3.97 | 2.6 | 24.8 | 5 % |
| huge | 16:9 / 21:9 / 32:9 | 102 / 139 / 217 | 4.00 / 4.02 / 4.03 | 2.9 / 2.8 / 2.6 | 30.6 / 35.4 / 44.1 | 0 / 4 / 10 % |

- **The nearest star** stays within 4 %, for every number of empires.
- **Around a home** there are as many stars as before or a few more, because a long map has less edge for its area: with 3 or more empires 3 % fewer to a fifth more, with 2
  in a medium galaxy half more (the original puts two homes into the corners). Fewer stars would mend that and spoil the nearest star (measured with
  96, 92 and 88 %), so the plain factor stays.
- **Homes** share the stars about as evenly as in the original's shape. With the distance of the smaller map (tried) they crowd at some places: at 32:9
  the best and the worst way to a rival of a galaxy then differ by up to 11 parsecs, now by 2 to 6.
- **The nearest rival is farther** with the same number of empires: about 1.2, 1.4 and 1.8 times. With more empires it is as near as usual: medium at
  32:9 with 8 empires 11.2 parsecs, the original's shape with 5 empires 10.6.
- **32:9 is still a long galaxy**: with 5 empires every tenth to every fifth home has one rival beside it (every fourth before #1683), with 3 two of three. The window says so.
- **A map is always found**, up to 8 empires at the first try, else after 16 of 50 at most (small 16:9 with 13): 30 ms on
  average in the slowest, 0.3 s at most; with 1.5 times the stars or more on top, rarely up to 3 s.
- **Specials:** wormholes grow with the stars, guarded systems a little less. The number of nebulae hangs on the size alone (at most 4), as with "more
  stars", so a wide galaxy has as many as the original's shape.

**Time of the turns** in the real program with the player's data and the recommended rules: huge, 8 empires (7 played by the computer), one seed, in seconds:

| Shape | Stars | Turns 1 to 100 | 101 to 200 | 201 to 300 | Colonies, ships after 300 turns (of 250, 500) |
|---|---|---|---|---|---|
| Original | 71 | 2.1 | 2.9 | 4.0 | 68, 143 |
| 16:9 | 102 | 2.0 | 5.6 | 9.8 | 87, 225 |
| 21:9 | 139 | 2.7 | 4.1 | 7.5 | 102, 198 |
| 32:9 | 217 | 3.8 | 7.1 | 15.0 | 96, 235 |
| Original, 3 times the stars | 213 | 4.3 | 6.1 | 12.6 | 92, 197 |

So a 32:9 galaxy costs what three times the stars already cost: 0.15 s a turn late in the game, against 0.04 s. Other programs ran beside it. The tables of
colonies and ships were less than half full here; with 13 empires and more turns they can get full (#1382).

The same with 13 empires (12 played by the computer), measured on 2026-12-27:

| Shape | Stars | Turns 1 to 100 | 101 to 200 | 201 to 300 | Colonies, ships after 300 turns (of 250, 500) |
|---|---|---|---|---|---|
| 32:9 | 217 | 10 | 20 | 36 | 136, 350 |
| 32:9, 3 times the stars | 254 | 15 | 18 | 50 | 138, 290 |

These numbers are rough: other programs ran beside it, and the same 100 turns took between 27 and 41 s in three runs. So the largest galaxy with 13 empires costs about half a second a
turn late in the game. The mended mark of the route table (below, "Numbers and marks in one byte") saves no time that shows (55 and 69 s before it, 50 s after it). The game with 217
stars is the same with and without it, the one with 254 stars goes another way between turn 200 and 300.

**Where the time of a late turn goes** (2026-12-28, #2096, 13 computer empires, 254 stars, kept games): most of it is the data step of the computer players,
above all the flight times between all pairs of stars for every empire and the values of the stars made from them. Empires as fast, with the same zone or
none at the goal, now share each count (#2120); the results are the same, byte for byte. In the worst game measured (turn 400) a turn fell from about 730
to 340 ms; in others the difference was within the noise of the computer. From half a second on a small
sign says that the turn is being worked out ([`turn-moments.md`](turn-moments.md), #2121).

**What holds for every wide galaxy:** it has at least 73 star slots, one more than the original's table, so it is a Remake game in every size:
`check_original_layout` and the export refuse it. The whole-map scale is the smallest that fits 506 x 400 pixels: the 640 column window and the small
maps use it; a wider window takes the scale that fits it (`ui::whole_scale_for`). The small maps of the lists show the galaxy in the middle of their height
(`save::small_map_shift`). `sim::wide_galaxy`: wider than 1.5 : 1.

### The wide shapes of before

Until 2026-12-26 a wide map had the same stars and area, wider and as much lower: `opt.galaxy.wide` (6/5 x 5/6), `opt.galaxy.wide_21_9` (7/5 x
5/7), `opt.galaxy.wide_32_9` (7/4 x 4/7). The new shapes have ids of their own, so an old id still means the old map
(`GalaxyOptions::shape_same_stars`):

- **Saves and recordings** hold the galaxy itself; their rules keep the old id, and the rules window of such a game shows it.
- **Campaigns** hold seed and options and make the map anew: one that names an old id gets the same map (a test compares it with numbers taken from
  the program before).
- **Nobody can choose them any more** (`sim::earlier_shape`): they are in no list and not in the settings file.
- **A choice kept for the next new game** is renewed when it is read (`sim::renew_shapes`): each old shape becomes the new one of the same name,
  "Fits my window" becomes 16:9. That player asked for a wide galaxy; 16:9 is the narrowest one and plays nearly as usual, and the
  window shows the choice before the game starts.

**As high as the original's map** (2026-12-26 to 27, #1430): the same options, stars and room, but only wider: 2185, 2975 and 4648 x 1200 for the huge ones.
`GalaxySettings::shape_as_high` still makes them (a test compares them with numbers of the program before). Saves and recordings hold the galaxy itself and go on. A campaign's map with
a fixed seed always gets this one, so that it stays the map its author saw; a map with a random seed gets the new form.

**Limits that grow**: the galaxy block accepts maps up to 5800 x 2320 and whole-map scales up to 115 (`sim::kLargerWidth` and its neighbours, one place for generator, rules and
saves). Without a mod the largest are 4584 x 1600 and 3672 x 2040 at scale 91; until 2026-12-27 the widest was 5220 x 1347 at 104. The rest is for mods with few stars on a large map. The limits were
5400 x 2160 and 107 until then: a save above them has the section `SIZE`, so that a program of before says that it was saved by a newer version ([`remake-save.md`](remake-save.md)).

**Slots**: the star table has `max(72, stars + 1)` slots (73 at least with the wide shape, and when a mod gives a map or a scale the original does not have: `sim::fits_original_tables`), the planet table five per star slot. Colonies (250), ships
(500) and leaders (67) keep the original's tables, unless the rule of step 3 gives the first two more ("More colonies and ships" below); players too up to 8 empires ([`more-empires.md`](more-empires.md) for more). With the original's
table a large map can fill it late in a game (the original's refusal applies: no new colony when no slot is free; natives who would join wait for one, #1474).

**Simulation** (all of it behind the slot counts; with 72 slots every value is the original's):
- The slot counts are read from the tables (`RecordTable::count()`), not from constants: turn step 35's claims, the
  movement's star limit (the shell has one record more), the AI's per-star and per-planet tables (`AiData::size_for`,
  `AiFleetData::size_for` and the row strides there), the planner's per-star working arrays, the "no stop" marker of the
  stop caches (the slot count, 0x48 in the original; 254 with 254 stars, see "Numbers and marks in one byte"), the
  retreat pick's "none" marker.
- **The rest of the turn** (#475 to #477, 2026-12-23): the battle search with its presence tables, the blockade pass, the
  repair of ships in orbit, the hold marks and the choice of a star for a computer empire's colony leader also take the
  star slots of the game. Until then they stopped at star 71, so nothing of this happened at higher stars.
- **Planet numbers above a byte**: the original keeps the planet of a colonist under way in 8 bits and that of a colony
  message in one byte. A game with more than 360 planet slots adds the rest of the number in bits 26 to 28 of the
  colonist's word, in byte 8 of the message from bit 1 on (bit 0 is the original's mark of a finished refit, #933) and in
  byte 8 of the spies' report of a sabotage (#676); with 360 slots all are written as the original does. **A galaxy in the original's shape can
  have more than 256 planets, too** (#1789): the limit of 250 leaves out the gas giants, and the homes' further planets come on top. Until 2026-12-27 it had 360 slots, and colonists
  for planet 256 flew to planet 0. A game of the Remake with more than 256 planets now has 73 star and 365 planet slots (`save::with_room_for_planets`), a new one from the start, a saved one from
  its next load on (`save::give_planets_room`; one that waits in the middle of a turn from the load after). What was written before keeps its meaning. Such a game is no save of the original any more, so
  the export refuses it, and a new one has the longer tables of colonies and ships as well. A game of Classic and every galaxy with fewer planets are as before; a game of the Remake gets them in Classic, too.
- **Lane marks**: the star record has room for 72 bits. Stars from 72 on have none: their lane is tested with the
  generator's own test (`sim::lane_marked`: no black hole at either end and the segment within 45 units of a black
  hole), which gives what the bit would hold, since stars and black holes do not move after the generator. The test
  `large galaxy: the geometric lane test equals the generator's lane bits` compares both for every pair that has a bit.
  Every reader in the simulation asks `mov::lane_blocked`, never the bits themselves: the movement and, since #515, the
  computer players' range table, travel times and count of rival stars, which until then read other fields of the star
  record as lane bits. The hidden test `[.turn-perf]` measures a turn in the largest galaxy.
- **The lane test asks every star**, so a search over the own stars asks for the distance first (`near_supply`, `nearest_colony_star`, the planets list, #1516). With 254 stars,
  80 own ones, an ally and 20 colony ships the planets list opens in 33 ms instead of 240 (hidden test `[.planets-perf]`).
  Each trip is planned once (`sim::plan_moves`), and not at all where only a guard or a free ship is asked for (#1957). With 100 such
  ships it opens in 89 ms instead of 155 (2026-12-28, `windows-checked` build, other programs ran beside it).
- **Star numbers in bytes** are read unsigned with 0xFF as "none" (`econ::star_byte`): the wormhole partner, the staging
  star, the transport destinations. For the original's stars (below 72) the value equals the signed read.
- Command texts accept star numbers up to 254 and planets up to 1274 (the command checks them against the game).

### Numbers and marks in one byte

A galaxy with 254 stars has the stars 0 to 253, the free map point 254 and 255 star slots, so the slot count itself is 0xFF. Every byte that holds a
number of a star, planet, colony, ship or place together with a mark was looked at on 2026-12-27 by reading the code of the simulation, the saves, the
recordings, the program and the screens, for 254 stars, 1275 planet slots, 250 colonies, 500 ships and 13 empires. **One clash was found and is mended:** the
"no stop" mark of the computer players' route table.

| Where | Byte holds | Marks | With 254 stars |
|---|---|---|---|
| Route table of the computer players (`stop_cache`, `ship_turns2`; three routines) | first stop on the way | 0xFF not worked out yet; "no stop" = slot count | **clash until 2026-12-27:** both were 255, so "no way" was worked out again and could become an order to a star outside the supply range. "No stop" is 254 now, the free map point, never a stop; with fewer stars it is the slot count as before |
| The same tables, `turns`, `ship_turns`, the turns left of a ship | turns | 0xFF no way | free: the longest way is 180 parsecs and a ship flies at least one parsec a turn |
| Defence and idle ships (`StarIndex`, `index_of`) | number in a list of stars | 0xFF none | free: at most 254 entries, the last is 253 |
| Defence (`rec_star`, `via`), transports (`dst_row`) | star | 0xFF none | free |
| Star record: wormhole partner; empire record: staging star | star | 0xFF none | free, read unsigned (`econ::star_byte`); where only "none or not" is asked, a signed read gives the same |
| Planet record: its star | star | none | free |
| Battle search (list of stars with a battle) | star, also the free point and one more | none | free: at most 255 |
| Message of a ship lost in flight, of retreats, anomalies, monsters | star | none | free, read unsigned |
| Colony message, colonists under way, spies' report | low 8 bits of a planet | none in the byte | free: three more bits hold the rest, up to 2047 (above); with the original's 360 slots only the byte, so the Remake never has these slots with more than 256 planets (#1789) |
| Damage request, colony attack | colony | none | free with 250 colony slots; in a game with more a second byte holds the rest (#1382, `bomb_record.hpp`) |
| Leader in a star or empire record | leader (67) | 0xFF none, 0xFE dead (state) | does not grow |
| Battle: who holds a ship (three bytes) | ship of this battle | 0xFF none | free: a battle has at most 210 ship records |
| Offers and gifts of a star, events, orders of ships (star, 500 + star, 1000 + star), home and target planets, rally stars | words | -1 none | free |
| Orders as text (journal, recordings) | star 0 to 254, planet to 1274, ship to 499, or 1999 with room for more (#1382) | -1 for "no planet" and "no rally star" | free, the game checks the number |
| Recording (head) | star and planet slots | none | up to 255 and 1275 |
| Remake save, sidecar (notes on stars, scouts, build lists) | slot counts, star numbers to 999 | none | free; a save with more than 255 star slots is refused |
| Screens (map, lists, trip planner) | star, colony | 0xFFFF none, in words | free; the time of a trip is cut at 254, 255 means "cannot fly there" |
| Campaign: place on a map | star 0 to 253 | none | free |

The test `fleet planner: with 254 stars no way stays no way` holds the mended place with 72, 252, 253 and 254 stars.

**Saves**: the program's game state is a `SaveFile` in the original's layout. `SaveLayout` gives the offsets of a
`SaveFile` whose star and planet tables have more slots: every 1.31 offset from the star count on moves by the extra
planet records, from the end of the star table on also by the extra star records; the tail keeps its 1.31-relative
offsets. Such an image exists only in memory: `check_original_layout` refuses it, so Classic cannot write it and the
export to the original (`to_original_save`, `openmoo2-tool save convert`) says which table does not fit. The Remake
save stores the tables with their slot counts (`from_original_save` cuts them at the layout's offsets); loading uses
`to_game_save`, which accepts larger star and planet tables (at most 255 star slots). The galaxy block accepts
larger extents (up to 5800 x 2320) and whole-map scales up to 115 only for such a game.

**Map**: the map shows the whole galaxy at the larger scale with the smallest sprites, star names at scales from 25 on in the
smallest font. Nebulae exist as pictures for the original's four scales only; at any other scale the next larger
picture is made smaller (`render::make_resized_sprite`), so the cloud covers exactly the stars that lie in it. Star names can come closer than in
the original (placed for the row's scale, drawn at up to 1.8 times that scale): zooming in ([`widescreen.md`](widescreen.md)) separates them.

**Tests** (`tests/save/large_galaxy_test.cpp`, no game data): the option and its registry entry; the dimensions with and
without the option; every size with two seeds (star count, extent, distinct positions, homes, the same seed without the
option gives the original's count); the lane test against the generator's bits; a new game of 8 empires in a huge
galaxy with the option (143 star and 715 planet slots), 20 turns, the Remake save round trip, the export refusal and one
more turn after loading; every step of every size, plain and wide, the largest (213 stars, wide) with 20 turns and the
save round trip; `SaveLayout` offsets and a round trip of a larger image. The galaxy parity tests (1.31 draws
and tables, data-gated) and the turn parity test run unchanged.

## More colonies and ships (step 3, #1382)

Built 2026-12-26 as the rule `opt.newgame.room_for_ships` ("Room for more ships in large games", decision S152): Remake only, on in new
games, in the registry like every rule. Such a game has **2000 ship records, a colony record for every planet record** (360 to 1275), and
**the last free ship records go to all living empires in turn**. Off, a game has the original's 500 and 250 in the original's order.

### Where the rule counts, and why there

**Only in new games that no save of the original can hold anyway:** 72 stars or more (the free map point needs a record of its own), the steps with 25, 35, 45 or 67 stars (their map scales are not among those a save with the original's tables takes, so they have a star record more, #1823), another shape than the original's, more than 256 planets (#1789), or more than eight
empires (`!SaveLayout::original()`). In every other game the switch does nothing.

- **It costs nothing there.** A game of the original's size can be given back to the original (`openmoo2-tool save convert`), and longer tables would
  take that away from every new game of the Remake, for a limit that such a game hardly reaches (377 ships at most in the one measured).
- **It is the smallest risk.** Games of that size are what is compared with the original; their tables, orders and saves stay byte for byte.
- **The tables say it, not the switch.** It is read once, when the tables of a new game are made. From then on everybody asks the tables: how many
  records there are, and whether the last ones go round (more than 500 ship records). So a running game never changes, an old save plays as it
  did, and nothing can come apart. In the rules of a running game the switch means nothing.

Classic never has it: the rule is refused there, and a save with longer tables too, in English and German.

### What was measured before

Fourteen whole games of computer players, one seed each: the Remake with its recommended rules and the player's data, 400 turns, without a
window (hidden test `[.full-tables]` in `tests/app/full_tables_count_test.cpp`), with 500 ship records. Bodies are planets, giants and belts. Two
ship records always stay free for the invaders, so 498 ships are all there can be.

| Empires, galaxy, difficulty (0 to 4) | Bodies | Most colonies | Most ships | All empires but one without a free ship record |
|---|---|---|---|---|
| 13, huge, 3 times the stars, wide, 4 | 523 | 215 | 498 | from turn 336 |
| 13, huge, 3 times, 2, slowest start | 488 | 116 | 203 | never |
| 13, huge, 3 times, 4, advanced start, more and milder planets, no monsters | 708 | 231 | 498 | from turn 114 |
| 13, huge, 3 times, 3 | 544 | 192 | 496 | from turn 395 |
| 13, huge, 3 times, wide, 4, slowest start | 535 | 226 | 483 | from turn 352 |
| 13, huge, 3 times, wide, 4, battles fought ship by ship | 518 | 195 | 477 | from turn 382 |
| 13, large, 3 times, 4 | 400 | 184 | 498 | from turn 325 |
| 13, medium, 3 times, 4 | 284 | 146 | 496 | from turn 337 |
| 13, huge, twice, 3 | 349 | 141 | 408 | never |
| 13, huge, twice, 4, advanced start (300 turns) | 348 | 195 | 498 | from turn 171 |
| 13, huge, the original's stars, 4 | 179 | 113 | 498 | from turn 366 |
| 8, huge, 3 times, wide, 4 | 512 | 158 | 471 | turn 388 only |
| 8, huge, the original's stars, 4 | 191 | 95 | 377 | never |
| 5, huge, 3 times, 4 | 533 | 112 | 243 | never |

The original hands the free records out every turn (`ship_slots_reserve`): two to the invaders, up to 20 to the player at the computer, and only
the rest goes round the empires. In a full game the others got nothing: in the crowded game (third row) the empire in the player's place, played
by the computer like all others, went from 87 ships in turn 150 to 256 in turn 275, and every other one had fewer by then. With several people at
one computer nobody goes first.

### With the rule

The same two seeds with 500, 1000 and 2000 ship records (the hidden test takes `ships=N`):

| Seed of | Ship records | Most ships | Most colonies | All empires but one without a free ship record | Mean turn in ms per hundred turns, before the shortcuts below | With them |
|---|---|---|---|---|---|---|
| the third row, 300 turns | 500 | 498 | 223 | from turn 114, in 161 turns | 403, 1217, 1143 | 406, 762, 773 |
| the third row, 300 turns | 1000 | 998 | 274 | from turn 156, in 66 turns | 565, 1562, 1511 | 476, 774, 1085 |
| the third row, 300 turns | 2000 | 1998 | 262 | from turn 253, in 33 turns | 582, 1432, 1704 | 416, 530, 689 |
| the first row, 400 turns | 500 | 498 | 215 | from turn 336, in 23 turns | 84, 226, 786, 1184 | 74, 139, 537, 742 |
| the first row, 400 turns | 1000 | 998 | 217 | from turn 379, in 11 turns | 107, 246, 827, 1485 | 53, 134, 356, 549 |
| the first row, 400 turns | 2000 | 1215 | 217 | never | 87, 222, 792, 1498 | 102, 208, 525, 720 |

- **2000 is not enough for every game** (the crowded one was full again). That is why the last records go round: nobody comes first, and empires that
  are out of the game are not asked, so each living one gets as many (test `turn small: in a table with more room ...`).
- A save of the crowded game has about 0.8 MB instead of 0.3.

**The time of a turn.** Nearly all of it was step 5, the tables of the computer players, and most of that did not depend on the ships: the trips
between all stars for every empire, walked parsec by parsec, and the trips of ships under way, planned one by one although fleets fly together. Now a
trip over free space (no nebula in the rectangle between both ends, no held star at the end) is calculated at once, a fleet is planned
once, and its strength is added once (`Movement::step_position`, `AiFleets::ship_turns_table`, `reach_table`, `Ai::strength_pass`). Every result is
the same: a test compares 60,000 trips with the walk, the kept games below end with the same bytes, and all comparison groups are equal.

| Kept game, five turns, six rounds each | Before | Now |
|---|---|---|
| crowded, 500 records, turn 200 | 1.2 to 1.7 s | 0.64 to 0.81 s |
| crowded, 2000 records, turn 200 (1580 ships) | 1.6 to 1.8 s | 0.82 to 1.10 s |
| crowded, 2000 records, turn 300 (1998 ships) | 1.9 to 2.3 s | 0.76 to 0.88 s |
| first row above, 2000 records, turn 400 (1200 ships) | 1.4 to 2.0 s | 0.71 to 1.08 s |

Other programs ran on the PC at the same time, so these times only serve to compare. This helps every game, also in Classic; no result changes.

### What knew the two numbers

| Place | What it does now |
|---|---|
| `src/sim`: loops over all records; the computer players' tables per ship and colony; the tables of a calculated battle | asks the table (`RecordTable::count()`) |
| the bombing record (`openmoo2/sim/bomb_record.hpp`) | the original keeps the colony in one byte; a byte of ours behind its 0x49 holds the rest of a number above 255 |
| the journey of an officer (`Leaders::ship_travel`) | in a longer table a post is a ship number as it stands; the original takes one from 500 on for a star |
| text of the orders, `--colony` | allows the most there can be (`kMostShipSlots` 2000, `kMostColonySlots` 1275); the order asks the game. A text has at most 16384 characters: a move of 2000 ships has 10,000. In the journal of a save it goes on in further lines (`save::journal_lines`, #1332) |
| money for scrapped ships (`scrap_facts`) | the original keeps 16 bits of the sum, enough for its fleets; in a longer table the whole sum is paid |
| the sums in an empire's record: people, food, industry, building, ship and tribute upkeep, net income, strength of the ships (`economy_empire.cpp`), freighters and their shortfall, citizens and values of the treaties, the room of the colonies for the diplomacy (#1770); the score is counted in full in every game of the Remake (#2179) | 16 bits each; in a game with the longer tables a sum stops at the end of the field instead of turning a debt into money, and food shipping compares whole numbers. A fleet of freighters built beyond 32,767 is lost. The table of all of them: `tests/sim/large_sums_test.cpp` |
| `SaveLayout` | `colony_slots`, `ship_slots`; every offset behind the two tables moves |
| the Remake's save | the section `ROOM` ([`remake-save.md`](remake-save.md)): a program from before the rule refuses the file with "was saved by a newer version of OpenMOO2" (tried with one) |
| recordings | the mark `RPL3` with both numbers ([`replay.md`](replay.md)) |
| campaigns | ships of a group up to number 1999, and a map's lines in a save have room for all of them (`kMostMapLines`). A map gets the longer tables by the same rule as every new game |
| access to single fields of a save (`fields.cpp`) | as many colony and ship records as the save has |
| build lists (a ship is -100 minus its number), 500 + star and 1000 + star in a ship's place, messages (name planets), events (16 bits) | room enough, or no ship number at all: unchanged |

### A full colony table is said

With the rule every planet has a colony record. A large game without it, or one from before, can still run out of them. YES to the question of a
ship or base that wants to settle did nothing then, and the windows behind it did not come. Now the player reads that the galaxy holds at most 250
colonies and outposts and that the ship waits; the order `ReadReport` "no room" keeps the star quiet for this turn, so the windows go on and new ships
leave for their gathering stars; the next turn asks again. A second base in the list of that colony waits behind the first (#2474,
[`rule-options.md`](rule-options.md) `opt.colony.repeat_settlement_base`). The button of the fleet panel and the planets list say the same. Classic says
nothing, as before.

### Checked

- Without the rule: all comparison groups with the original; the games of `tests/app/turn_calculation.txt` are the same.
- The same game in longer tables, with the original's order of the free records, is equal record for record over 60 turns, with 8 and 13 empires.
- With the rule (`tests/save/room_for_ships_test.cpp`, `tests/app/same_game_test.cpp`): which new games get it; turns straight through and with a save after each;
  recorded and played again; sections and tables that do not agree are refused; Classic and the export refuse.
- Three games of 13 computer players, 400 turns, with saving and loading after every 25th turn, equal after every turn (hidden test `[.long-game]`); 13 empires always
  have the longer tables now.
- One order for all 2000 ships (sent off, scrapped, unloaded, through a portal): taken back, saved, saved by itself, loaded, played on and watched again
  (`tests/app/many_ships_test.cpp`, once through the fleet panel); every kind of order that lists something in the journal of both kinds of saves (`tests/save/save_limits_test.cpp`).
- The map, the fleets, the colonies list and the planets list opened in a game with 1998 ships; the first three looked at.

## Decided by the owner (2026-12-23, Remake only)

- Step 2 (S44): fixed steps instead of the one switch, for example 1x, 1.5x, 2x and 3x, no free number. Built (#435).
- Step 4 (S43): up to 13 empires, as many as there are races, each race only once; a custom race takes the place of the
  race whose picture it uses. Built (#434): the five further empires have colours made from those of the player's data (#616), and the screens
  with one row per empire show 13 (#631, #632; S88, S89, S92): [`more-empires.md`](more-empires.md).
