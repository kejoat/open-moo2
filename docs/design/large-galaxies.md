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
| Save | the original's file is always 208,000 bytes | Classic plays with that file, so **Classic and the export to the original refuse anything larger**; the Remake save format has free slot counts per table and record layout versions ([`remake-save.md`](remake-save.md)) |

## What may be raised, and to what

| Raise | Step | To | What it touches |
|---|---|---|---|
| Stars and map size | 1 (done) | 1.5, 2 or 3 times the stars of each size (up to 213) on a map 1.2, 1.4 or 1.8 times as wide and high, plain or wide; technically up to 254 stars | generator, slot counts of the star and planet tables at run time, lane marks of stars from 72 on, byte reads of star numbers, AI table strides, save layer and Remake save, map scale |
| Colonies and ships | 3 (done) | one colony slot per planet slot, 2000 ship slots, as a rule for new large games | see "More colonies and ships" below |
| More players | 4 (done, #434) | up to 13 empires, each race once (decided 2026-12-23) | record layout 2 of the star, player and ship tables (a wider bit per empire, per-empire arrays, new owner codes for the special owners), every AI loop over 8 empires, diplomacy and council, the message queue, banner colours and the screens with one row per empire, the new game screen; Remake save layout 2 with a migration from layout 1. How many each galaxy holds: [`more-empires.md`](more-empires.md), section 2.6 |
| More than 254 stars | 5 (only if wanted) | star numbers as words | layout 2 of the planet and star records, the AI caches, the ship location encoding (500 / 1000 bases) |

A raise is always a Remake option (or a Remake new game setting), never Classic. With the option off the game is the
original's: the same tables, the same draws, the same saves (the parity tests run with all options off).

## More stars (implemented)

**Options** (Remake only, in no preset, chosen before the game starts, stored like every option): the setting "Number of
stars" of the galaxy window has four steps (#435): original, 1.5 times (`opt.galaxy.half_more_stars`), twice
(`opt.galaxy.double_stars`, the first step made, so older settings and saves keep their meaning) and 3 times
(`opt.galaxy.triple_stars`). They exclude each other. The most a galaxy can have is 254 stars (`sim::kMostStars`: the
star number is a byte, 0xFF = none); every step of every size stays below it (at most 213), and the generator refuses more.

**Size** (`sim::galaxy_dimensions`, `galaxy_generator.hpp`): the size row of the rule set gives the original's
galaxy; a step multiplies the stars and the planet limit by 1.5, 2 or 3, both extents and the whole-map scale by 1.2,
1.4 or 1.8 (so the area by 1.44, 1.96 or 3.24 and every scale stays a whole number), and the grid gets the columns and
rows the stars need. Stars are placed at the row's own scale, so they keep the original's spacing
in map pixels (label distance, black hole distance); the map pixel constants of the generator (506 x 400, the nebula
shuffle of 640 x 480, the fallback area) become the larger map's. The values are code constants next to the option
(as for the other `opt.galaxy.*` options), not rule table entries: the vanilla rule set and its hash stay unchanged.

| Size | Steps | Stars | Map (units) | Whole-map scale | Wide map | Its scale | Star / planet slots (wide) |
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

## Wide shape (implemented, #432)

**Option** `opt.galaxy.wide` ("Galaxy for 16:9", setting "Shape"): Remake only, in no preset; goes with every step above, with
`star_cluster` and with the other generator settings. The map becomes 6/5 as wide and 5/6 as high: the same area, stars
and distances in the shape 1.82 : 1 (`sim::wide_galaxy`: wider than 1.5 : 1), which is that of the map area of a 16:9
window. The placement grid is the same, only its cells change their shape. What the original derives from the map's size
(the distance the homes ask for, the monsters' distance) comes from the size before widening (`GalaxyDimensions::even_x`,
`even_y`), so it does not grow. The whole-map scale is the smallest that fits 506 x 400 pixels: it is what the 640
column window and the small maps use; a wider window takes the scale that fits it (`ui::whole_scale_for`,
[`widescreen.md`](widescreen.md)). The small maps of the lists show the wide galaxy in the middle of their height
(`save::small_map_shift`).

A wide galaxy always gets at least 73 star slots, one more than the original's table, so it is a Remake game in every
size: `check_original_layout` and the export refuse it, and no original program ever gets a map shape it does not know.

### More shapes and "fits my window" (implemented, #1083)

The setting "Shape" gets five steps. All of them have the same area and number of stars; only the width and height change:

| Step | Option | Width x height, against the size before | Shape | Map area it fills |
|---|---|---|---|---|
| Original | none | 1 x 1 | 1.27 : 1 | 4:3 |
| 16:9 | `opt.galaxy.wide` (as today, byte for byte) | 6/5 x 5/6 | 1.82 : 1 | 1.80 at 1920x1080 |
| 21:9 | `opt.galaxy.wide_21_9` | 7/5 x 5/7 | 2.48 : 1 | 2.53 at 3440x1440 |
| 32:9 | `opt.galaxy.wide_32_9` | 7/4 x 4/7 | 3.87 : 1 | 3.79 at 5120x1440 with picture size 2 |
| Fits my window | `opt.galaxy.fit_window` | one of the above | | |

**Measured** with the real generator, 1000 seeds a row, every size, with 3 to 8 and with 13 empires (small: up to 8):
- A map is always found, at most 32 tries of 50 (medium as a dense cluster, 11 empires). `most_empires` holds for every shape.
- The nearest star stays, and the homes share the stars about as evenly as before. The nearest home stays within 7 % from 5 empires
  on; with 2 to 4 it can be a third farther at 32:9. A placement grid adapted to the shape gains nothing, so the grid
  stays, too.
- Fewer stars lie near a home (within 9 parsecs): in a small galaxy 17 to 25 % fewer at 32:9 and 4 to 11 % at 21:9, in the larger
  ones at most 11 % and 8 %.
- The mean way between two stars grows by 5 to 6 % (16:9), 14 to 15 % (21:9) and 33 to 36 % (32:9), the longest by 8 to 11, 21 to 27
  and 47 to 59 %.
- Homes with only one rival beside them, in percent, for 1.27 / 16:9 / 21:9 / 32:9:

| Empires | Small | Medium | Large | Huge |
|---|---|---|---|---|
| 3 | 11 / 34 / 57 / 67 | 0 / 47 / 67 / 67 | 0 / 45 / 67 / 67 | 0 / 39 / 67 / 67 |
| 4 | 12 / 20 / 29 / 46 | 3 / 8 / 26 / 50 | 1 / 7 / 24 / 50 | 0 / 2 / 21 / 50 |
| 5 | 9 / 13 / 21 / 33 | 3 / 2 / 11 / 37 | 4 / 0 / 9 / 37 | 5 / 0 / 3 / 37 |
| 6 | 9 / 10 / 16 / 26 | 4 / 3 / 6 / 22 | 3 / 1 / 3 / 21 | 2 / 0 / 1 / 20 |
| 7 | 11 / 10 / 13 / 21 | 5 / 5 / 7 / 16 | 3 / 2 / 3 / 13 | 2 / 3 / 0 / 10 |
| 8 | 12 / 12 / 12 / 18 | 5 / 5 / 6 / 12 | 3 / 2 / 2 / 9 | 2 / 2 / 1 / 4 |
| 13 | not possible | 6 / 6 / 6 / 7 | 3 / 3 / 3 / 3 | 2 / 2 / 2 / 1 |

So the number of empires decides, not the size. 16:9 plays as usual from 4 empires on, 21:9 nearly so from 5 on. 32:9 is a long strip: with
5 empires every third one or more sits at an end with one neighbour, in every size. It can be chosen in every size and with every
number, and the window says what it is: a long, narrow galaxy, longer ways, fewer neighbours.

**"Fits my window"** is decided once, when the game is started, from the map area of the window at that moment (`MapLayout::area`, not
the whole window). It takes the nearest shape by ratio (limits 1.52, 2.12 and 3.10, the geometric means), but 16:9
only from 4 empires on, 21:9 from 5, and 32:9 from 8 in a large or huge galaxy; else the next narrower one, with 2 or 3 empires the
original's. A random number of empires (#705) always gets the original's shape: the draw can give 2 or 3, and a shape that is the
same whatever is drawn tells nothing. The option itself is then replaced by the shape's own (none for 1.27), so the rules, the save and the recording name the
shape and never the window: the same seed and settings give the same map on every computer. What is remembered for the next new game
is "fits my window". The window of the settings says which shape it is now ("With your window as it is now: 21:9."). In no preset; Classic never.

**32:9 needs a map over the whole width.** The automatic picture size ends at 1280 columns ([`widescreen.md`](widescreen.md) "Size and
scale"): the map's area is 2.85 : 1 at 5120x1440 and 2.49 : 1 at 3840x1080, with the backdrop at the sides, and 21:9 is the nearest
shape. A picture size chosen by the player (#454) gives all columns: 3.79 : 1 at 5120x1440 with 2, and "Window" gives 32:9. The
menus may stand at another scale than the map, so the start asks `app::map_canvas` and not the screen that is open.

**Limits that grow**: the galaxy block accepts widths up to 4781 (huge, three times the stars, 32:9) instead of 3278, and the whole-map
scale that goes with it.

**Slots**: the star table has `max(72, stars + 1)` slots (73 at least with the wide shape), the planet table five per star slot. Colonies (250), ships
(500) and leaders (67) keep the original's tables, unless the rule of step 3 gives the first two more ("More colonies and ships" below); players too up to 8 empires ([`more-empires.md`](more-empires.md) for more).

**Simulation** (all of it behind the slot counts; with 72 slots every value is the original's):
- The slot counts are read from the tables (`RecordTable::count()`), not from constants: turn step 35's claims, the
  movement's star limit (the shell has one record more), the AI's per-star and per-planet tables (`AiData::size_for`,
  `AiFleetData::size_for` and the row strides there), the planner's per-star working arrays, the "no stop" marker of the
  stop caches (the slot count, 0x48 in the original), the retreat pick's "none" marker.
- **The rest of the turn** (#475 to #477, 2026-12-23): the battle search with its presence tables, the blockade pass, the
  repair of ships in orbit, the hold marks and the choice of a star for a computer empire's colony leader also take the
  star slots of the game. Until then they stopped at star 71, so nothing of this happened at higher stars.
- **Planet numbers above a byte**: the original keeps the planet of a colonist under way in 8 bits and that of a colony
  message in one byte. A game with more than 360 planet slots adds the rest of the number in bits 26 to 28 of the
  colonist's word, in byte 8 of the message from bit 1 on (bit 0 is the original's mark of a finished refit, #933) and in
  byte 8 of the spies' report of a sabotage (#676); with 360 slots all are written as the original does.
- **Lane marks**: the star record has room for 72 bits. Stars from 72 on have none: their lane is tested with the
  generator's own test (`sim::lane_marked`: no black hole at either end and the segment within 45 units of a black
  hole), which gives what the bit would hold, since stars and black holes do not move after the generator. The test
  `large galaxy: the geometric lane test equals the generator's lane bits` compares both for every pair that has a bit.
  Every reader in the simulation asks `mov::lane_blocked`, never the bits themselves: the movement and, since #515, the
  computer players' range table, travel times and count of rival stars, which until then read other fields of the star
  record as lane bits. The hidden test `[.turn-perf]` measures a turn in the largest galaxy.
- **The lane test asks every star**, so a search over the own stars asks for the distance first (`near_supply`, `nearest_colony_star`, the planets list, #1516). With 254 stars,
  80 own ones, an ally and 20 colony ships the planets list opens in 33 ms instead of 240 (hidden test `[.planets-perf]`).
- **Star numbers in bytes** are read unsigned with 0xFF as "none" (`econ::star_byte`): the wormhole partner, the staging
  star, the transport destinations. For the original's stars (below 72) the value equals the signed read.
- Command texts accept star numbers up to 254 and planets up to 1274 (the command checks them against the game).

**Saves**: the program's game state is a `SaveFile` in the original's layout. `SaveLayout` gives the offsets of a
`SaveFile` whose star and planet tables have more slots: every 1.31 offset from the star count on moves by the extra
planet records, from the end of the star table on also by the extra star records; the tail keeps its 1.31-relative
offsets. Such an image exists only in memory: `check_original_layout` refuses it, so Classic cannot write it and the
export to the original (`to_original_save`, `openmoo2-tool save convert`) says which table does not fit. The Remake
save stores the tables with their slot counts (`from_original_save` cuts them at the layout's offsets); loading uses
`to_game_save`, which accepts larger star and planet tables (at most 255 star slots). The galaxy block accepts
larger extents (up to 4781 x 2160) and whole-map scales up to 95 only for such a game.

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

**Only in new games that no save of the original can hold anyway:** 72 stars or more (the free map point needs a record of its own), another shape than the original's, or more than eight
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
| the sums in an empire's record: people, food, industry, ships above the command points, net income (`economy_empire.cpp`) | 16 bits each; in a game with the longer tables a sum stops at the end of the field instead of turning a debt into money |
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
leave for their gathering stars; the next turn asks again. The button of the fleet panel and the planets list say the same. Classic says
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
