# Rule tables of Master of Orion II: where they are and what differs between the builds

Status 2026-12-13 (issues #25 and #27). Method: own LE parser plus Ghidra 12.1.4 headless (static), one live memory check in the
running 1.31 (DOSBox Staging, headless). By project rule a field meaning counts as *verified* only when seen in the
running game; this file says per item which it is. No game text, graphics or full tables are in this file: only
layouts, offsets, counts and the values of the entries that **differ** between builds (a rule-value exception for
the remake's own tables, see CLAUDE.md).

Reproduce: `py -3 -I original/tools/ruletables.py --root <folder with local/ and original/> locate|diff|dump NAME|live PORT` (`--json` for locate, diff, dump)
(own tool; table anchors are found per build, so no address is hard-coded for the old builds; `live PORT --build B
[--also B2]` takes the object bases from the build's LE header, finds the objects in DOSBox memory by a probe and, with
`--also`, says for every byte where two files differ which one the running game holds). The community 1.50
configuration mirrors these tables column by column and writes them at every start: `patch-150.md` 8.4 and 8.10.
Data references of the
code: `original/tools/ghidra/ExportDataRefs.java` (every code reference into the data object, to find table bases).

## 1. Builds compared

| Name | File | Size | SHA-256 (start) | Data object base |
|---|---|---|---|---|
| 1.1 | `local/editions/v1.1/ORION2.EXE` (equals the 1.1 disc EXE) | 2,593,723 | 88015c27 | 0x160000 (26 pages) |
| 1.2 | **not compared**: the EXE is truncated (2,096,845 B, no data object) | 2,096,845 | 2c37b770 | - |
| 1.30 | `local/editions/v1.30-de/ORION2.EXE` (German box) | 2,606,616 | cd74a426 | 0x170000 (19 pages) |
| 1.31 FR | French-box CD `ORION2.EXE` (Ghidra project `moo2_v131`) | 2,612,010 | f9006a4e | 0x170000 |
| 1.31 EN | install `1.31-en`: the FR EXE with the two language bytes set | 2,612,010 | 4e11be14 | 0x170000 |
| 1.31 DE | official German install `Orion2.exe`, a separate compile | 2,612,010 | e38efc27 | 0x170000 |
| 1.40b23 | digital install `Orion2.exe` (Ghidra project `moo2_v140b23`) | 2,644,842 | 7ae2ac2e | 0x178000 |

Data addresses below are **VA = data object base + offset**; offsets are the data-object offsets that `ruletables.py
locate` prints. The 1.31 VA is `0x170000 + offset`, the 1.40b23 VA is `0x178000 + offset`.

## 2. Table catalogue

### 2.1 In the data object of `ORION2.EXE` (6 tables located and verified live; layouts per 1.31)

| Table (own name) | Offset 1.1 / 1.30 / 1.31 (=EN=DE) | VA 1.31 | Records x stride | Layout (record offsets) | Evidence |
|---|---|---|---|---|---|
| `tech_tier_cost` | 0xb29c / 0x5800 / 0x5904 | 0x175904 | 83 x 23 | +0 pointer slot (zero in file), +4 u16 id (0..82), +6 u16 (read by no instruction), +8 u16 **next field of the chain**, +10 u16[4] **its applications** (filled at the start), +18 u32 **research cost**, +22 u8 **tier** | the costs form a clean ladder of 17 values (50, 80, 150, 250, 400, 650, 900, 1150, 1500, 2000, 2750, 3500, 4500, 6000, 7500, 10000, 15000) keyed by tier; a record is one research field. Which technology belongs to which field says `tech_flags` +6. *Verified (oracle)*: [`research.md`](research.md) |
| `tech_flags` | 0xba11 / 0x5f75 / 0x6079 | 0x176079 | 212 x 13 | +0 pointer slot, +4 u16 id, +6 u16 **its research field**, +9 u16 **kind** (0..41, the value of a technology for a computer empire), +11 u8 **flag: 1 = also there with Tactical Combat off**, +12 u8 **what it is for** (written at the start from the other tables: 1 building, 2 shield, 3 weapon, 4 fuel cell, 5 drive, 7 armour, 8 computer, 9 special) | ids run 0..211 in order. *Verified (oracle)*: field and flag 2026-12-24 (all 212 technologies, [`research.md`](research.md) 5), kind with the choice of the computer empires |
| `buildings` | 0xc4d5 / 0x6a39 / 0x6b3d | 0x176b3d | 49 x 19 | +0 pointer slot, +4 u16 id (1..48), +6 u16 **the technology it needs**, +8 u32 **cost** (BC), +12 u16 **upkeep** (BC), +14 u16 **group** (order of the pictures on the colony's ground; 7 = in orbit, [`colony-screen.md`](colony-screen.md)) | id 1 = cost 60 / upkeep 1, id 2 = 150 / 2 as expected for the two barracks; xrefs 0x176b3d..0x176b4b |
| `weapons` | 0xd19b / 0x76ff / 0x7803 | 0x177803 | 46 x 28 (1.1: x 24) | +0/+4 two pointer slots (filled at run time: seen in memory), +8 u16 id (0..45), +10 u16 text index, +12 u8 **kind** (0 beam, 1 missile, 2 torpedo, 3 bomb, 4 fighter/shuttle, 5 special), +13 u8 **turns until a torpedo slot is ready again**, +14 u16 **space** (base), +16 u16 **cost** (base; a 360 degree arc on a design adds 50 %: Laser 10 / 5 shows 15 / 7), +18 u16 **the modifications it always has**, +20 u16 **min damage**, +22 u16 **max damage**, +24/+25 u8 (copies of min/max; only +25 is read, for the best special weapon of simple battles), +26 u16 **the modifications a design may give it** (bit k = record k of `weapon_mods`) | 1.1 to 1.30 changes match the community values of three named weapons exactly (section 4); code indexes with `imul 0x1c` (0x3bd40) |
| `hulls` | 0xd8fe / 0x7f1a / 0x801e (=EN=DE) | 0x17801e | 9 x 36 (1.1: x 43, name inline) | +0 s16 **hull cost** (BC), +2 u16 **total space**, +6 s16 and +8 s16 **hit points** (two equal copies), +4 s16 **combat scale**, +10 s16 **hit zones**, +12 s16 **drive zone**, +14 s16 **armour zone**, +16 / +18 / +20 / +22 s16 **strategic weapon counts** (beam, missile, special, bomb), +24 s16 **class defence modifier**, +26 u16 **auto-resolve hit points** (columns named in #48, section 2.1i), +28/+32 two pointer slots (1.1: name inline). Record 0..5 = hull class 0, hull class 1, hull class 2, hull class 3, hull class 4, hull class 5; 6..8 = hull class 6, Battle Station, hull class 8 | **re-based in #41** (before: base 24 bytes later, which attributed the hull class 1's stat block to the hull class 0). Verified on the ship design screen 2026-12-13: hull class 0 cost 20 / space 25 / hit points 4, hull class 1 70 / 60 / 10, hull class 2 250 / 120 / 30, hull class 3 600 / 250 / 50, hull class 5 4000 / 1200 / 150 (section 2.1e) |
| `ai_ship_design` | 0xebd0 / 0x91bc / 0x92b0 | 0x1792b0 | 48 x 24 | 8 design tables x 6 hull rows (hull class 0..hull class 5), each row 12 s16 columns (-1 = not used, else a percentage-like weight, e.g. 15, 0, 5, 10, 15) | one code user (0x616a5, builds the AI's ship from the row); matches the "AI ship design tables, 8 designs x 6 hull rows" of the community reference (`community-patches.md` section 7) |

Verified live (2026-12-13): in a running 1.31 (`1.31-en` install, headless instance, main menu) **all six tables are in
memory at `VA + 0x21e000` (linear) with every non-zero file byte unchanged** (0 of 459 / 970 / 225 / 455 / 129 / 831
non-zero bytes differ; `ruletables.py live`). The two pointer slots of each weapon record contain run-time pointers
(name and description strings), so the weapon text is not in the EXE. This proves location and that the game does not
modify the values at start. The field meanings are confirmed by the models built on them, which equal the original's routines: research
([`research.md`](research.md)), economy ([`economy.md`](economy.md)), ship design ([`ship-design.md`](ship-design.md)), battles ([`combat.md`](combat.md));
which instruction reads which column was searched again on 2026-12-24 (#920).

### 2.1b Ship components (issue #27; data object, 1.31 layout, found by the static method and live-checked)

All tables sit in one run after the weapons (VA = 0x170000 + offset). **Record order = name order in `TECHNAME.LBX`
with record 0 = "none"** (specials from name index 345, armor 384, shields 391, weapons 397, computers 443, drives 449,
ground units 456, fuel cells 460; verified by the `tech` field below). **`tech` fields hold the tech id = TECHNAME index
- 83** (id 0 = "No Tech" at index 83); with that rule every `tech` field of the tables below names exactly the component
of its record (tech #117, tech #203, tech #267, ...). Array fields are indexed by hull class 0..5
(hull class 0..hull class 5). Unless noted the 1.1 layout is the same (no change 1.1 to 1.40b23 except section 4.8).

| Table (own name) | Offset | Records x stride | Layout (record offsets) | What it is |
|---|---|---|---|---|
| `ship_specials` | 0x6ee0 | 40 x 47 (ids 0..39) | +0 pointer slot, +4 u16 id, +6 u16 tech, +8 s16[6] **space** per hull class, +20 s16[6] **cost** per hull class, +32 u16[5] exclusion group (own id first, then ids that cannot be mounted together, 0 = unused), +44 u8 effect kind, +45 u8 **effect value** | the 39 ship specials in alphabetical order (tech #84 .. Regeneration; Regeneration reuses the tech of tech #106). Space/cost: tech #108 carry negative space (it *adds* room) and a high cost, which fixes the order space, then cost. Effect kind/value: 1 = 100/25/50 for Achilles/tech #109/Rangemaster, 2 = 25/50/75 (tech #168, Hyper-X, tech #258), 3 = 50/25 (tech #176/Stabilizer), 4 = 50/70/100 for ECM/Multi-Wave/tech #282 and 90 for tech #185, 5 = 25 tech #147, 6 = 30 tech #136 (equals the community 30% miss chance), 7 = 100 tech #268. The ECM group lists 9, 21, 38 (the three jammers exclude each other) and 6/23 (cloak types), 22/33, 17/18 are exclusive pairs |
| `armor` | 0x7638 | 7 x 15 | +4 u16 id (0 none, 1..6 = armour tiers in ascending order), +6 u16 tech, +8 u8 tier, +9 u8 rating (5,10,15,20,25,30), +10 s16 **hit point bonus percent** (-100 none, 0, 100, 300, 500, 700, 900), +12 s16 **cost percent of the hull cost** (0 for all: armour is free in 1.31), +14 u8 (0,0,50,100,150,200,250: read only by a routine that nothing calls, unused leftover; #48, #920) | structure of a design = hull hit points x (100 + bonus percent) / 100 (section 2.1e); verified: hull class 0 (hull hit points 4) shows 4 with Titanium (0 %) and 40 with Xentronium (+900 %); hull class 1 10 -> 100 |
| `shields` | 0x76a1 | 6 x 59 | +4 u16 id, +6 u16 tech (Class I, III, V, VII, X), +8 s16[6] **space per hull class** (5,10,20,50,100,200), +20 s16[6] **cost per hull class** (3,5,10,25,50,100), +32 u16 **level** (1,3,5,7,10), +58 u8 (50,100,150,200,250: **no code reference**, unused leftover; #48) | verified 2026-12-13: Class X costs 3 and takes 5 space on a hull class 0, 10 / 20 on a hull class 2, 25 / 50 on a hull class 3, 100 / 200 on a hull class 5; strength shown = (hull class + 1, +2 for the hull class 5) x level x 5; "damage points blocked" = the level |
| `weapon_mods` | 0x7d0b | 15 x 15 (record 0 = none) | +0/+4 two pointer slots, +8 u8 number (1..14 = the bit in a design's modification word), +9 u8 **miniaturization level the weapon needs before it is offered** (0 to 2), +10 s16 and +12 s16 **percent on cost and space** (always equal), +14 u8 1 for the two mounts | the 14 weapon modifiers (1 heavy mount, 2 point defence, 3 armour piercing, 4 continuous, 5 no range dissipation, 6 shield piercing, 7 auto fire, 8 enveloping, 9 tech #475, 10 tech #476, 11 tech #477, 12 fast, 13 a drive-targeting mod, 14 overloaded): 1 +100, 2 -50, 13 +300, 25 / 50 / 100 for the others. Corrected 2026-12-24 (#920; before: base 8 bytes later, numbers one too low, +9 taken for a group): the design screen's own test (0x6908A) reads the table this way |
| `computers` | 0x7dec | 6 x 22 | +0 pointer slot, +4 u16 id, +6 u16 tech (Electronic .. Moleculartronic), +8 s16[6] **cost per hull class** (5,15,50,125,300,800; the same for every computer type, no space), +20 u16 **attack bonus percent** (25,50,75,100,125) | verified: computer cost 5 on a hull class 0, 15 hull class 1, 50 hull class 2, 125 hull class 3, 800 hull class 5 (ship totals add up exactly); Moleculartronic shows "125 beam attack" |
| `engines` | 0x7e70 | 7 x 46 | +0 pointer slot, +4 u16 id, +6 u16 tech (Nuclear .. tech #178), +8 s16[6] and +20 s16[6] cost/space per hull class (**zero in memory at run time too: drives cost nothing and take no space**), +32 u8[6] **combat speed of a full hull** per hull class (e.g. 10,8,6,5,4,3), +38 u8[6] **combat speed of an empty hull** (= +32 plus 10), +44 u8 **parsecs per turn** (2..7) | verified: Nuclear hull class 0 with 15 of 25 space used shows combat speed 14 = 20 - 60 % x (20 - 10); Interphased hull class 0 22; map speed 2 and 7 parsecs per turn |
| `ground_units` | 0x7fb2 | 4 x 12 | +0 pointer slot, +4 u16 id (1 Marines, 2 Armor, 3 Spy), +6 u16 **cost in BC** (40, 100, 100), +8 u16 (1,2,2), +10 u16 (1,2,2): **no code reference** (unused; #48) | verified: the Spy build item shows "Cost Here: 100"; the build code only reads id and cost |
| `fuel_cells` | 0x7fe2 | 6 x 10 | +0 pointer slot, +4 u16 id, +6 u16 tech (Standard .. tech #267), +8 u16 **range in parsecs** (4, 6, 9, 12, 255) | 255 is unlimited range (Thorium); the best known cell is the one with the largest range (code 0x5709f) |

Weapons (`weapons`, 46 records) follow the same name rule: record id `i` = TECHNAME index 397 + `i` (checked: ids 6, 12, 34 are
tech #180, tech #220, tech #163, as found in section 4.2 by value; id 3 is the tech #183).

### 2.1c Planet constants (issue #27)

The planet rule values are **not** a record table: Watcom put them as constant tables between the functions of the code
object and as small byte arrays in the data object. Found by the code references of the data object
(`ExportDataRefs.java`, also for the code range) and by matching the community numbers, then read in the max-population,
production and planet-info code; located per build by a unique byte pattern (`ruletables.py` blocks `... (code)` /
`... (data)`; code object offset + 0x10000 = VA). Planet type index 0..9 = toxic, radiated, barren, desert, tundra, ocean,
swamp, arid, terran, gaia (as in `formats/save.md`); size index 0..4 = tiny..huge; mineral class 0..4 = ultra poor, poor,
abundant, rich, ultra rich.

| Block (own name) | Where, 1.31 | Values | Meaning |
|---|---|---|---|
| `planet_size_arrays` (+15..+19) | data 0x5806 | 5, 10, 15, 20, 25 | **max population base** by size; the routine at 0xe0a18 returns (min(100, climate percent + 25 x bonus level) x base + 50) / 100 |
| `climate_pop_percent` | code 0xdd4eb (VA) | 25, 25, 25, 25, 25, 25, 40, 60, 80, 100 | max population **percent** by planet type (toxic..ocean 25, swamp 40, arid 60, terran 80, gaia 100) |
| `mineral_output` | code 0xdd4b5 | 1, 2, 3, 5, 8 | **industry per worker** by mineral class (read at 0xd2810; the planet record byte +0xa is the class) |
| `climate_food` | data 0x581c | 0, 0, 0, 1, 1, 2, 2, 1, 2, 3 | **food per farmer** by planet type (toxic/radiated/barren 0, desert/tundra/arid 1, ocean/swamp/terran 2, gaia 3) |
| `pollution_tolerance` | code 0xdd4e1 | 2, 4, 6, 8, 10 | by size: the industry a colony may produce before pollution (doubled by one technology); **verified 2026-12-14** with the routine oracle ([`economy.md`](economy.md), #68). Formerly guessed as the underground max population bonus: that bonus is computed in code as (size + 1) x 2 (same numbers), not read from this table |
| code 0xdd4ba (not a catalogued block, 10 x s8) | code | 50, 25, 0, 25, 0, 0, 0, 0, 0, 0 | **percent on the upkeep of the buildings** by planet type: toxic +50, radiated and desert +25 (*verified (oracle)* 2026-12-24: one colony with an upkeep of 3 on all ten types pays 5, 4, 3, 4, 3, 3, 3, 3, 3, 3) |
| `planet_size_arrays` (+0..+14) | data 0x57f7 | [1,3,7,9,10], [2,4,5,7,10], [2,4,6,9,12] | +0: **limits of the size draw** `rnd(10)` of the generator (tiny 10 %, small 20, medium 40, large 20, huge 10); +5: **most farms** by size (planet byte +0xD); +10: **read by nothing** (all *verified* 2026-12-24: 20,000 draws of the original's routine gave 2002, 3998, 7999, 4000 and 2001; the farm routine gave 2, 4, 5, 7, 10; every instruction searched) |
| `galaxy_gen_weights` | data 0x5832 | 64, 5, 3, 2, 3, 2, 9, 4, 3, 0, 5, 0 | 12 weights of the galaxy generator, equal to the community list; the neighbouring byte blocks at 0x5680..0x57fa are the generator's other tables (bodies per star, body kind, minerals, gravity, zone, three climate weight rows at 0x577f/0x57a7/0x57cf, size limits, farms), decoded in [`galaxy-generator.md`](galaxy-generator.md) (#70) |
| `setting_table` | code 0xdd4d7 | -10, 0, 10, 20, 40 | first five of 15 s8 values indexed by the **difficulty byte** (data 0x191cb0: Tutor..Impossible): a production bonus added **per pop** of every AI colony, in 1/20 units (section 2.1g); the next ten values are two other tables: 5, 8, 10, 15, 20 = flat industry of one building by mineral class (0xdd4dc), 2, 4, 6, 8, 10 = `pollution_tolerance` (0xdd4e1); then 0, 0, 1, 2, 3 = AI tax rate bonus by difficulty (0xdd4e6). Verified 2026-12-14 ([`economy.md`](economy.md)); 1.1 had -5 as the first value |

Verified in the running 1.31 (2026-12-13, headless, own start of a game with the Human premade race, Tutor, medium
galaxy): the home system's planet info windows show **Medium Terran, max population 12** (15 x 80%), **Medium Ocean:
food per farmer 2, industry per worker 3 (abundant), max population 4** (15 x 25% = 3.75, rounded to nearest), **Medium
Toxic, rich: food 0, industry 5, maintenance penalty +50%, max population 4**. The numbers equal table entries
`size_base[2]`, `climate_pop_percent[8/5/0]`, `climate_food[5/0]`, `mineral_output[2/3]` and the first value of the
0xdd4ba block. The other entries are *verified (oracle)*: the economy checks run every planet type, size and mineral class ([`economy.md`](economy.md)).

### 2.1d Monsters (issue #41): designs and hit points

Found with the Watcom debug names of the code (function level; own descriptions below) and checked live. **Not a data table:**
the five monsters and the Orion guardian are built by six code routines (0x57a02 .. 0x57f2c) that fill a ship design header
(ship record 0x81 bytes, owner byte at +0x63); five of them have two variants. Offsets used: +0x10 hull class (0 hull class 0 ..
5 hull class 5), +0x12 shield, +0x13 drive index (0 = no drive), +0x14 parsecs a turn, +0x15 computer, +0x16 armor, then eight weapon slots at
+0x1c + 8 k: u16 weapon id, +2 count (copy at +3), +4 firing arc bits (0x0f = all), +5/+6 modification bits, +7 ammo.

| Owner id (+0x63) | Monster | Guard variant (no drive, sits at its star) | Roaming variant (has a drive, arrives by event) |
|---|---|---|---|
| 9 | Orion guardian | hull 4 (hull class 4), armor 6, computer 5, shield 3, weapons: id 11 x 2, id 4 x 10, id 20 x 1, id 20 x 1, id 13 x 2, plus 8 special systems | - (one variant) |
| 10 | Amoeba | hull 2, computer 2, armor 0, weapon 45 x 1 | hull 3, drive = best known, no shield, 1 parsec a turn, computer 2, weapons 45 x 2 and 23 x 5 |
| 11 | Crystal | hull 2, computer 5, weapons 42 x 1 and 25 x 5 | hull 4, drive, no shield, 1 parsec a turn, computer 5, weapons 42 x 1 and 26 x 5 |
| 12 | Dragon | hull 2, computer 5, weapons 41 x 8 and 40 x 1 | hull 4, drive, no shield, 1 parsec a turn, computer 5, weapons 41 x 20 and 40 x 1 |
| 13 | Eel | hull 2, computer 4, weapon 44 x 1 | hull 3, drive, no shield, 1 parsec a turn, computer 4, weapon 44 x 2 |
| 14 | Hydra | hull 2, computer 2, armor = best known, weapon 43 x 3 | hull 4, drive, no shield, 1 parsec a turn, computer 2, weapon 43 x 5 |

The monster weapon ids 40..45 in `weapons` are the names of tech #437 (kind 2, 300 damage), #438 (beam 5-10), #439 (beam
40-80), #440 (beam 60), #441 (special 10-40) and #442 (special 25-50); ids 11 / 4 / 20 / 13 are the names of tech #130 / #206 / #417 / #248; 23, 25, 26 are the names of tech #93, #422, #111.
The owner id to name mapping comes from the routine that writes each name (Amoeba 10, Crystal 11, Dragon 12, Eel 13, Hydra 14,
Guardian 9) and from the event table (event types 19..23 update ships of owner 10..14, section 2.1f). **Verified live**
for the guard Amoeba and the Guardian (a medium galaxy game with two space monsters: ship records 15 and 16 match the table
field for field, 2026-12-13).

**Hit points** (routine 0x58387, called for ships with owner id 10..14; other owners use the normal design hit points; the
selector is "drive index is not 0" = roaming variant):

| Monster | Guard (drive 0) | Roaming |
|---|---|---|
| Amoeba (10) | 400 | 750 |
| Crystal (11) | 500 | 2500 |
| Dragon (12) | 500 | 2500 |
| Eel (13) | 300 | 1000 |
| Hydra (14) | 500 | 1500 |

These are code immediates (*verified (oracle)*: `check_callees.py`, 3,000 cases); the routine that section 2.1d of the first version called a "rating" is this hit point
routine. Placement at game start (*verified* with the recorded new games, [`galaxy-generator.md`](galaxy-generator.md)): the monster placement routine (code 0x7cdc5) puts the guard monsters on random stars
that are not home, colony, Orion, added-food-world or empty systems, as many as the "space monsters" setting (live: 2 in the
default medium galaxy), spread by a minimum squared distance (scaled galaxy size / (2 x monsters placed), at most 250 tries
each), marks the star special 9 and keeps the old special in the star record +100; the guarded-planet upgrade routine
(0x7c9ee) then raises the star's planets (size/mineral/special rolls by monster type); the Orion star (special 0xb) gets
the Guardian as a ship of owner 8 first.

### 2.1e Ship design arithmetic (issue #41; verified on the design screen unless marked)

How to reach the screen: the DESIGN and REFIT buttons of the build list exist only when the global byte at data 0x191cb4
is 0; that byte is **1 when "Tactical Combat" is off in the New Game dialog (the default)** and 0 when it is on (checked: the
byte reads 0 after switching the option on, and the buttons then work without any memory change; with the option off the
two button fields are not created, so the earlier automation clicks hit nothing; difficulty does not matter). Then:
Colonies -> colony -> CHANGE -> DESIGN (field mode 1) -> click a ship class in the right list (a click without the DESIGN
mode queues the ship instead). The ship design screen shows size buttons hull class 0..hull class 5, the weapon list, the special
systems, `Cost` and `Space Available`; clicking an armour/shield/drive/computer name opens a replacement box when the player
knows more than one.

Verified formulas (Human; hull class 0 / hull class 1 / hull class 2 / hull class 3 / hull class 5 with one 360 degree Laser, tech #120,
tech #193, tech #284, tech #178, all techs set in memory; and the start design):

- **Cost** = hull cost (`hulls` +0) + computer cost[class] (`computers` +8) + shield cost[class] (`shields` +20) + weapons
  (+ specials); armour cost (hull cost x armor +12 %) and drive cost are 0 in 1.31. Checked: hull class 0 20 + 5 + 3 + 7 = 35,
  hull class 1 70 + 15 + 5 + 7 = 97, hull class 2 250 + 50 + 10 + 7 = 317, hull class 3 600 + 125 + 25 + 7 = 757, hull class 5 4000 + 800
  + 100 + 7 = 4907; start hull class 0 20 + 5 + 5 = 30 (build list "Cost Here 30"; the design screen shows 35 with the Extended Fuel
  Tanks special of the premade scout).
- **Space available** = hull space (`hulls` +2: 25, 60, 120, 250, 500, 1200) - shield space[class] (`shields` +8) - weapons -
  specials; computers, armour and drives take no space. Checked: 25 - 15 - 5 = 5, 60 - 15 - 10 = 35, 120 - 15 - 20 = 85,
  250 - 15 - 50 = 185, 1200 - 15 - 200 = 985.
- **Weapon on a design** = base space/cost x (100 + arc/mount modifier) / 100: a 360 degree arc adds 50 %, a forward arc 0
  (Laser 10 / 5 base shows 15 / 7 with 360 degrees (7.5 rounds down) and 10 / 5 forward); routine 0x6d1b4. The two
  other arc groups add 25 % (*verified (oracle)*, [`ship-design.md`](ship-design.md)).
- **Structure points** = hull hit points (`hulls` +8) x (100 + armor +10 %) / 100 (x3 with a special system flag);
  **armor points** shown = the same with the design's own armour: hull class 0 with Titanium 4, with Xentronium 40; hull class 1
  10 / 100, hull class 2 30 / 300, hull class 3 50 / 500, hull class 5 150 / 1500. When the player knows a better armour than the
  design uses, the structure line follows the best known armour (seen: 40 next to 4 after the known techs were raised in memory).
- **Shield strength shown** = (hull class + 1; +2 for the hull class 5) x level x 5: Class X (level 10) shows 50 / 100 / 150 / 200 / 350 on
  hull class 0 / hull class 1 / hull class 2 / hull class 3 / hull class 5; "damage points blocked" = the level (Class X 10).
- **Computer** "attack" shown = `computers` +20 (Electronic 25 .. Moleculartronic 125).
- **Combat speed** = empty value - used space x 100 / total space x (empty - full value) / 100 (integer), not below the full-hull
  value: `engines` +38 [class] is the speed of an empty hull and +32 [class] of a full one. Checked: Nuclear hull class 0 14 with 15 of
  25 space used (20 - 60 % of 10), 12 with 10 used; hull class 1 16; Interphased hull class 0 22, hull class 2 24, hull class 3 23, hull class 5
  22. **Beam Defense shown = 5 x combat speed** (+60, +70, +80, +110, +115, +120 seen). The map speed is `engines` +44
  (2 parsecs per turn for Nuclear, 7 for Interphased, seen on screen).
- **Miniaturization** (*verified (oracle)*, [`ship-design.md`](ship-design.md); routines 0x6e60e / 0x6b519): the cost of a component is multiplied by 100 / 75 / 55 / 40 / 30 /
  25 percent and its space (normal category) by 100 / 80 / 65 / 50 / 35 / 25 percent for miniaturization level 0..5 (a second
  category uses 100 / 80 / 70 / 60 / 50 / 40, a third none); the level counts the successor techs of the component that the
  player knows (chain through `tech_flags` +6 and `tech_tier_cost` +8).
- **Fuel:** the best known cell is the one with the largest `fuel_cells` +8 whose tech state is 3 (researched); armour is
  chosen the same way from the armour table's tech ids (state byte 3 = known, at player record +0x117 + tech id).

### 2.1f Random events (issue #41; the rules are *verified (oracle)*, see [`events.md`](events.md))

One decision per turn in the per-turn event routine (code 0x2230a). The 29 event types have a 9-byte state slot each (BSS at
0x192ba4 + 9 k: owner/victim byte, state byte (0 idle, 1 announced, 2/4/6 running), timers and two parameters). The random
rolls use the ranges 512, 29 and 1000 (below). `turn` = stardate - 35000 (the start value 35000 read live).

- **Gate:** no event before turn 50; after an event the next 5 evaluations count as 0 turns.
- **Chance per turn:** `T` = turns since the last event, scaled by the difficulty byte (data 0x191cb0 = 0 Tutor, 1 Easy, 2 Average,
  3 Hard, 4 Impossible; read 2 for Average, 0 for Tutor): T x 1/2, 2/3, 3/4, 4/5, 5/6; an event happens when `rnd(512) <= T`.
- **Which event:** `rnd(29) - 1` (0..28, uniform), up to 5 tries. A try is dropped when the type is already running; at
  Tutor when the type is not "good" (`event_type_good`: types 0, 1, 5, 6, 12, 17, 18, 28 are good; file = live); when no valid
  victim exists (a colony, star, ship or player in contact, depending on the type); or by the conditions below. A event-luck-race
  victim only gets good types.
- **Type table (own names; what each type does: [`events.md`](events.md)):** 0 ancient derelict (needs a derelict application),
  1 climate change on a colony, 2 comet (colony, countdown (Random + 10 + difficulty) x 10 turns-like units), 3 event needing a
  victim stat >= 10, 4 and 5 two events with another player in contact (relation level <= 3), 6 event with the amount
  `(turn / 20) x 100 + 100`, 7 colony event, 8 ship event, 9 hyperspace flux, 10 industrial accident (needs a colony),
  11 mineral depletion, 12 mineral deposit, 13 ship event, 14 pirate activity (needs 4+ freighters), 15 treasury theft (reserve
  >= 100 BC; amount = reserve x (29 + rnd(21)) / 100), 16 plague on a colony (research loss), 17 population boom (colony
  below its maximum), 18 -, 19 Amoeba, 20 Crystal, 21 Dragon, 22 Eel, 23 Hydra (types 19..23 = monster owner 10..14), 24 star event
  with a research sum, 25 space anomaly at a star, 26 warp beast, 27 ship event, 28 wormhole.
- **Turn gates of the monster events:** Amoeba (19) from turn 100, Eel (22) 150, Crystal (20) 200, Hydra (23) 250, Dragon (21)
  300; before that only while the type-9 (hyperspace flux) slot has state 2, 4 or 6 (the test is "state is not running -> drop the try");
  types 2 and 24 are dropped before turn 200, and **type 2 (comet) is dropped unless the type-9 slot is running, at any turn**
  (#48: the disassembly of the five tests confirms the decompiler, so a comet can only follow a hyperspace flux
  event; that is a fault of the original, the test is the wrong way round, #652, [`original-bugs.md`](original-bugs.md)). **Type 13 is always dropped (it never occurs)**.
- **Confirmed roles (#48):** each running-state test names its type by its slot address (slot k at 0x192ba4 + 9 k): comet 2, hyperspace
  flux 9, pirate activity 14 (star bit test), plague 16, population boom 17, space anomaly 25, warp beast 26 (a running slot has state 2, 4
  or 6); the monster update routine maps owners 10..14 to types 19..23 (Amoeba, Crystal, Dragon, Eel, Hydra); the colony pickers belong to
  1 climate change, 10 industrial accident, 11 mineral depletion, 12 mineral deposit; type 15 needs the victim's reserve (player +0x32) >= 100;
  type 14 needs 4 or more freighters (player +0x36); types 4 and 5 need a contact with relation level <= 3; types 8, 26, 27 need a ship; 28
  needs a wormhole target. Slots 29..35 are message-only events (race eliminated 29, Orion discovered 32, race 13 defeated 33, surrender 34,
  rebel assimilation 35). Live (2026-12-13, 1.31 EN, headless): with the last-event stardate poked to 0 and the stardate to 35300 a turn started
  type 11 (mineral depletion, the news screen named a colony whose mineral class was lowered); events are shown as a news screen that
  needs a click before the turn ends. Repeated forced turns at stardate 35300 to 35316 (slots cleared before each turn): with the type-9
  slot idle the started types were 11, 12 and 8 (7 turns, 3 events); with the type-9 slot set to state 2 they were 0, 8 and **2 (comet)**, the
  comet slot showing state 6 (6 turns, 3 events). So the comet does start while the flux slot runs; its absence with the slot idle is
  consistent with the gate but only 7 turns were sampled, so the "never without flux" half stays a disassembly result.
- **Pirate strength** (0x2448f): the sum of the owner stat (player +0x3c) of the players present at the star, scaled by the
  difficulty: x 1/5, 2/5, 3/5, 5/5 (Hard), 4/5 (Impossible; the order looks odd but is what the code does); below 5 the
  event is cancelled.
- **Event-luck races** (the Event-luck pick, player byte +0x8b9): a counter (player +0xe73) rises every turn; `rnd(1000) <= counter / D`
  triggers an event for that player (counter reset, victim fixed, only good types): D = 6 with random events on, 8 with events
  on and the option byte at data 0x191caf set, 10 / 12 with events off; the 50-turn gate holds for them, too ([`events.md`](events.md) "Order in a turn").
- **Status messages:** `rnd(40) == 1` (after turn 50, no council running) posts a general status message variant
  `rnd(4) - 1`; a separate check warns when a player holds a growing share of the stars (levels 0..2).

### 2.1g Difficulty and AI personality (issue #41)

- The **difficulty byte** (data 0x191cb0: 0 Tutor, 1 Easy, 2 Average, 3 Hard, 4 Impossible) feeds the event chance and
  pirate strength (above), the AI production bonus and the AI personality rolls.
- `setting_table` (code 0xdd4d7, s8: -10, 0, 10, 20, 40; 1.1: -5 first): added **for every pop** working a job in a
  colony of an AI player (test: player byte +0x28 != 100, 100 marks the human) in the colony production routine (0xde280),
  inside the per-pop sum (base x 20) before the total is divided by 20 (industry, research) or 40 (food). So an AI pop
  gets -0.5 .. +2 industry or research (-0.25 .. +1 food) on top of its base, depending on difficulty. **Corrected and
  verified 2026-12-14** with the routine oracle (#68, [`economy.md`](economy.md)); the earlier "once per job group" was a
  misreading. AI empires also get +0, 0, 1, 2, 3 on the tax rate (0xdd4e6), +difficulty growth percent, a cheaper
  overflow rate for ships over the command points (12 - difficulty BC instead of 10) and a production byte +0xFB.
- **AI player bytes** (player record: +0x24 eliminated flag, +0x25 race index 0..12 alphabetical, Human 5, race 1 1;
  +0x27 the personality (below); +0x28 the AI objective 0..5, 100 = human; read live for 5 players): the AI initialisation (0x589d6, the personality / objective / theme routine) sets
  the personality from the race row and rolls three more things per player from weights: an objective (6 weights, base 1, 2, 1, 2, 2, 1, stored at +0x28),
  a 4-way **ship class mix** style (base 2, 1, 2, 1, stored at +0x205, read by the ship class picker 0x5fa87 with 100 = human) and a 7-way **special-system theme**
  (base 2, 2, 1, 2, 1, 2, 3, stored at +0x206, read by the AI design routine 0x600bf, which adds specials only for themes 0..2 and the human value 100). Picks of the race add
  +3 / +10 / +100 / +1000 to single weights (a pick can force a choice); Hard adds +3 and Impossible +10 to weights 2, 3, 4 of
  the objective roll. Their role names are in section 2.1j.
- `ai_race_roll` (data 0x9090, 14 rows x 10 u8, catalogued in `ruletables.py`): per race index the AI value (+0x27) is
  `row[clamp(rnd(10) + 1 - difficulty, 0, 9)]`; rows hold 0..5 (race 0 3,4,4,4,4,4,4,4,5,5; race 1 1,2,2,2,2,2,2,2,3,3;
  Humans row 5 = race 0's; row 13 all 0). Verified live: Human (row 5) rolled 4, race 1 2. **Use (issue #48; *verified (oracle)* with the diplomacy routines, [`diplomacy.md`](diplomacy.md)):** the value is the AI
  **personality** and indexes the diplomacy "temper" tables of section 2.1j.
- Tutor mode is **not** what disables the DESIGN button (section 2.1e); Tutor only changes the event rules above.

### 2.1j AI objective, personality and theme (issue #48; read, the effects confirmed by the models of the single areas)

**Objective (player +0x28, 0..5).** The routines that compare the byte with a small number (the byte 100 = human is tested in about 100 places):
objective 0 raises the AI's chance to put spies on a rival (spy allocation, Average and higher difficulty); objective 1 lets the
transport mover pick invasion targets at Easy (difficulty above 1 does it for everyone); objective 2 is read by the empire
building assignment (a flag that changes the build choice), by the new-colony-ship destination routine (sends colony ships to stars that
are only in extended range, at any difficulty above Tutor), by the sneak attack evaluation (a threshold when the opponent is weak) and by the
hostility check; objective 3 raises the weight of industry against research from 10 to 12, objective 4 that of research from 18 to 20. The **choice of a
colony's building** gives other weights for the objectives 1 (14 buildings: troops, bases, shields and the like), 3 (three factories), 4 (seven, research) and 5 (thirteen, growth
and mood), none for 0 and 2 (*verified (oracle)*: 16 colonies, all 47 buildings), and the **value of a technology** has a list of favoured kinds for each of the
six ([`research.md`](research.md) 4.2). So 4 and 5 do have effects of their own (corrected 2026-12-24, #920). Own names (labels only; the pick-weight boosts agree: Mind-reader and Spying
raise 0, ground combat picks raise 3 and 4, growth and food picks raise 5): 0 infiltrator, 1 invader, 2 settler, 3 developer,
4 researcher, 5 builder. Pick boosts add +3 / +10 / +100 / +1000 to single weights (a pick can force a choice), Hard and Impossible add +3 / +10
to weights 2, 3, 4.

**Personality (player +0x27, 0..5, from the race row `ai_race_roll`; 6 = the value the AI uses instead of 4 while a treaty flag
(+0x727 + other player) is set).** It indexes ten small tables (catalogued in `ruletables.py`, 1.31 values, all s16, own
names `temper_*`), used by the AI diplomacy routines (attitude sums, threat, sneak attack, demands, treaty durations):

| Value | 0 | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|---|
| relation bias (`temper_relation`, data 0x8ccc) | -50 | -20 | -20 | 0 | 20 | 30 | -70 |
| threat bias (0x8cdc) | 40 | 30 | 20 | 5 | 0 | -10 | 50 |
| tracked threats (0x8cf0) | 1 | 2 | 3 | 3 | 4 | 5 | 2 |
| sneak attack bias (0x8d04) | -10 | -50 | -30 | -20 | 0 | 20 | 0 |
| demand bias (0x8d68) | 10 | 50 | 30 | 0 | -50 | -20 | -40 |
| expansion chance percent (0x8d7c) | 80 | 100 | 80 | 70 | 90 | 30 | 90 |
| losing-ground chance percent (0x8d90) | 60 | 100 | 70 | 50 | 30 | 0 | 100 |
| peace treaty length in turns (0x905c) | 5 | 10 | 20 | 5 | 50 | 40 | 5 |
| chance percent to ask a person for something in spite of a bond (0x9070) | 7 | 10 | 1 | 1 | 0 | 0 | 5 |
| chance percent to answer the end of a treaty with war (0x8db8, by the personality byte; [`diplomacy-actions.md`](diplomacy-actions.md) "Ending a treaty", *verified (oracle)* 2026-12-25) | 100 | 50 | 50 | 100 | 50 | 20 | - |

The neighbouring blocks in the same data run (0x8d18, 0x8d2c, 0x8da4, 0x9080) are further per-personality columns of the
same kind (sneak attack restriction, peace modifiers, reward chance, sneak modifier) and are not catalogued separately.
Special cases in the code: personality 0 amplifies a negative relation change by 3/2 and damps a positive one to 3/4; personality 4
doubles a negative change; personality 3 gets an extra spy roll; personality 5 is excluded from a per-turn penalty in the treaty code (0x277cf; *verified (oracle)*, [`diplomacy.md`](diplomacy.md)).
Own labels by the relation order (labels only): 0 and 1 hostile, 2 wary, 3 neutral, 4 amiable, 5 peaceful, 6 provoked.

**Theme bytes:** +0x205 (4-way, 0..3 or 100) selects among the role mixes of the AI ship class picker (the picker rolls a number and
maps ranges to ship roles, such as a plain beam ship, a fighter ship, a missile ship, a bomber, a special-weapon ship or a special-device ship,
depending on the researched weapon kinds); +0x206 (7-way) decides whether the design gets extra special systems (only values 0..2).

### 2.1h Race pick screen (issue #41)

Compared on the custom race screen (headless, Human picture, 2026-12-13) with the `RACESTUF` pick cost entry (57 signed
bytes): **all values match** (Population -4/3/6, Farming -3/4/7, Industry -3/3/6, Science -3/3/6, Money -4/5/8, Ship Defense
-2/3/7, Ship Attack -2/2/4, Ground Combat -2/2/4, Spying -3/3/6, governments -4/0/7/6, picks light-G -5, heavy-G 6, Water-dweller 5,
Underground 6, Big home 1, Rich home 2, Poor home -1, Artifacts 3, Machine-body 4, Rock-eater 10, Diplomacy-malus -6, Diplomacy-bonus 3,
Random-research -4, Free-research 8, Pollution-proof 10, Trade-master 4, Mind-reader 6, Event-luck 3, All-seeing 3, Ship-cloak 4, Dimension-shift 5,
War-leader 4; a few small digits of the dimmed rows were hard to read at 640x480, the rest was unambiguous); the label order
of section 2.2 is confirmed, and the screen starts at "Picks 0 / Score 100%" for the stock Humans. Code (*verified (oracle)* for the two routines 0x59053 and 0x58f4a with the final score, #123):
the pick calculation routine (0x59053): picks = 10 - sum of the nine chosen stat level costs (`cost[3 s + level - 1]`) - the government
cost (`cost[27 + g]`) - the sum of the toggled pick costs (`cost[31 + i]`); negative costs add to a "negative picks" counter.
the pick cost routine (0x5af69) adds refunds for conflicting pairs: light-G/heavy-G, Rich home/Poor home, Machine-body/Rock-eater,
Diplomacy-malus/Diplomacy-bonus, Free-research/Random-research (taking the second cancels the cost of the first), and the Rock-eater cost is
reduced by the cost of the chosen Food level. the score modifier routine (0x58f4a): score percent = 100, or 100 + 10 x picks left
when picks are left (4 picks are added first when player byte +0x155 = 3).

### 2.1i Race 13 and the remaining columns (issue #48)

Function-level reading of the race 13 routines (code 0x63d92 .. 0x64883, designs 0x55161 .. 0x562d6, home defence 0x4d141) with the
Watcom debug names; the resource, building and attack-trigger rules were **checked in the running game** (headless, 2026-12-13,
average civilization, Tutor, turn counter poked to the check points; see `original/tools/invaders.py`, whose tests restate the
observed values). `turn` = stardate - 35000 (stardate 35125 shows as 3512.5).

**Options (New Game dialog, copied by the routine that moves the dialog variables into globals, code 0xcd361):** data 0x191cb0
difficulty, 0x191cb1 opponents + 2, 0x191cb2 galaxy size, 0x191cb3 galaxy age, 0x191cb4 Tactical Combat **off** flag, **0x191cb5
civilization level (0 pre-warp, 1 average, 2 advanced)**, 0x191bde random events, **0x191caf race 13 attacks** (also feeds the event-luck
race event divisor, 2.1f). Live: the sample game read diff 0, civ 1, 0x191caf 1.

**Per turn** (from the end-of-turn calculation, only when 0x191caf is set and the byte 0x1911b0 is 0. **Nothing in 1.31 sets that byte**: one instruction reads it and none writes it by name, it only
travels with the invader block of 0x42 bytes into the save and back, and it is 0 in all 836 recorded saves (2026-12-24, #920), so the invaders never stop): at turn 0 the "titan built" flag (0x19389a) is cleared; then in this order resource increment, buy offensive
ships, buy defensive ships, attack test, deployment. State block (data object): 0x191174 s16 **attack counter**, 0x191176 s16 **offensive
resource pool**, 0x191178 s16 **defensive resource pool**, 0x19117a s16[9] **defensive ships by size**, 0x19118c s16[9] **offensive ships
built**, 0x19119e s16[9] **offensive ships deployed**, 0x1911b0 u8 flag, 0x1911b1 u32 stardate of the last deployment. Sizes 0..4 =
hull class 0, hull class 1, hull class 2, hull class 3, hull class 4 hulls (slots 5..8 unused). Table `invader_fleet` (data 0x9734, 3 x 9 u8): ship cost in
resource points **2, 5, 12, 30, 75**; maximum offensive ships **4, 4, 3, 2, 2** (1.1: 6 for the first); maximum defensive ships
**0, 0, 3, 2, 7**.

- **Delay and increments (verified live):** `delay` = 200 turns for pre-warp, 100 average, 0 advanced. With `t` = turn - delay, every
  25 turns (`t` a positive multiple of 25), k = t / 25: each of two increments adds ceil(bonus x k / 100) with bonus 100 percent
  (150 Hard, 200 Impossible; both bonus routines are equal). The first goes to the offensive pool, the second to the defensive pool unless
  every defensive size is at its maximum (then to the offensive pool). Live: turn 125 gave 1 and 1; turn 150 added 2 and 2.
- **Buying (verified live):** a pass takes the smallest allowed size that is affordable and below its maximum (advanced civilization starts
  at size 1), subtracts the cost, repeats. Small ships are no longer bought when `t` > 100 (Easy/Average/Tutor), 83 (Hard), 62 (Impossible; 12500
  / bonus); medium ships when `t` > 199 / 133 / 100 (20000 / bonus). Whenever a size below 3 reaches its maximum the code clears that maximum entry of the **offensive** table
  (also after a defensive purchase: looks like a bug; *verified (oracle)* 2026-12-24: buying three defenders of size 2 clears the maximum 3 of size 2 in the attack table). The first titan bought on Hard or Impossible cuts all costs to 90 percent (integer
  division: 1, 4, 10, 27, 67). Live: pool 3 bought one small ship (cost 2) and left 1.
- **Attack test (live):** force = sum of cost x ships; the test fails when 4 x offensive force < defensive force + offensive force + both pools.
  Otherwise the counter rises by 1 each turn while built offensive ships are undeployed, and the attack starts when
  `rnd(200) <= counter + 1` (counter > 0). Live: counter 1 after the first purchase; with the counter poked to 199 and ships 2 small + 1 medium the
  next turn deployed them, the counter returned to 0, the deployed counts equalled the built counts and 0x1911b1 held the stardate.
  Because unspent points count, the waves stop once the attack fleet has its largest size: at about turn 510 to 1,050 by level and
  start. They stay away for some 2,700 to 3,800 turns, until the points pass 32,767 and count as below zero (*hypothesis*, model of the rules, 2026-12-28; [`original-bugs.md`](original-bugs.md) R211).
- **Target:** the victim is a weighted pick over the living players: weight = the player value at +0xa6, divided by 10 / 5 for a human at
  Tutor / Easy, x 1.5 / x 3 at Hard / Impossible, divided by 3 for a Event-luck race (byte +0x8b9); the weakest candidate is removed and the
  rest weigh (value - weakest)^2. The target star is a uniformly picked star where the victim has a colony.
- **Deployment (live):** largest undeployed size first, up to 6 ships per wave, created for owner 8 at a random point at the galaxy
  edge (seen at the lower edge) with the destination field +0x65 = 500 + target star, status byte +100 = 1 and +0x71 = 2.
- **All of the above is ported** (`src/sim/src/invaders.cpp`, values in `turn.rules`) and **verified** with the routine oracle (#192,
  2026-12-18: 546 random invader states over all levels and civilization settings, every byte, draw and counter equal).
  The smallest population is looked up without the human's factor, so a scaled-down human can weigh more than his size (the
  difference is squared). With one living empire left it is always the victim. A wave for which no ship slot is free is dropped and
  the counter starts again.
- **Home defence:** the defensive counts (sizes 0..4) become the combat fleet at the race 13 home star, with at least one titan, plus a
  fortress record (hit points and attack x 3).

Fleet designs (the five loaders write a design header; offsets as in 2.1d; drive 5 = best drive, shield index 1, computer 5 = best, armour 6 =
the 900 percent hull bonus armour; weapon slot = id, count, arc bits, modification bits, ammo; ids are `weapons` record ids):

| Size (hull) | Weapon slots (id x count, arc 1 = forward, 15 = all; bits in brackets) | Special system bits (ship_specials ids) |
|---|---|---|
| 0 hull class 0 | 4 x 2 (fwd); 24 x 1 (all) | 7, 24; difficulty 3 and 4: 9 |
| 1 hull class 1 | 4 x 3; 4 x 1 [mod 2]; 24 x 1 (all, ammo 10) | 7, 24; difficulty 3: 9, 4: 21 |
| 2 hull class 2 | 4 x 4; 4 x 2 [2]; 24 x 5 (all, ammo 10); 13 x 2; 31 x 3 | 7, 24; difficulty 2: 9, 3: 21, 4: 38 |
| 3 hull class 3 | 4 x 10; 4 x 4 [2]; 24 x 15 (fwd, ammo 10); 13 x 2; 4 x 10 [4]; 11 x 4 | 7, 24, 33, 26; difficulty 1: 9, 2: 21, 3 and 4: 38 |
| 4 hull class 4 | 4 x 20; 4 x 5 [2]; 24 x 30 (fwd, ammo 10); 13 x 3; 4 x 20 [4]; 11 x 5 [2]; 37 x 1; 37 x 12 | 7, 24, 33, 26; difficulty 0: 9, 1: 21, 2 to 4: 38 |

Weapon ids: 4 beam (space 15, damage 10-30), 11 beam (space 30, 50-100), 24 bomb (10-60), 13 and 37 specials (space 50 / 150),
31 fighter-type. The special bits are ship_specials ids (the bit field of every design, [`ship-design.md`](ship-design.md); they are the known race 13
set of tech #128, tech #233, tech #236 and tech #260). The same designs exist a second time in the combat
loader (code 0x4d10e). Tactical combat hit points of the designs follow the normal design formula with armour 6.

**Remaining hull columns (own names; every reader searched again 2026-12-24; the columns +10 to +26 are *verified* by the models of the battles, [`combat.md`](combat.md)):**

| Column | Name | Evidence |
|---|---|---|
| +4 (5, 8, 12, 20, 30, 50; bases 20, 40, 80) | `combat_scale` in our reader | the **marines aboard**: the loaders of a battle copy it into the marine count of the ship (record +0xAF), special 0x24 doubles it. The older note "picture scale" was wrong (2026-12-24, #920) |
| +10 (1, 2, 5, 7, 10, 20) | `hit_zones` | combat internal-space setup: the number of damage zones of a ship (always) |
| +12 (2, 5, 10, 15, 20, 40; bases 0) | `drive_zone` | the same setup: zone size used only when the ship has a drive (x 3 with the special-system flag); also x 5 = damage of the ship exploding |
| +14 (1, 2, 6, 7, 10, 20; bases 15, 20, 30) | `armor_zone` | the same setup: used only when the ship has armour |
| +16 (1, 2, 2, 4, 6, 10) | `strat_beams` | the strategic (AI / auto-design) design: beam weapon count, x 1.5 with one researched tech (player +0x170 = 3) |
| +18 (0, 0, 1, 2, 4, 10) | `strat_missiles` | the same design routine: missile slots |
| +20 (0, 0, 0, 1, 3, 5) | `strat_specials` | special weapon slots |
| +22 (0, 0, 2, 5, 10, 25) | `strat_bombs` | bomb slots |
| +26 (4, 15, 25, 40, 80, 300; bases 100, 200, 500) | `auto_hits` | the hit points of a design **when Tactical Combat is off** (auto-resolve); with tactical combat the design uses +8 and armour instead (design structure routine 0x582bf) |

**Armour +14, shield +58, ground units +8 / +10** are unused leftovers (all column addresses searched, again on 2026-12-24): only armour +14 is named by one
instruction, in a routine nothing calls (0x41E22, a hit point bonus for the automatic battle). The ground combat bonus routine (0xec15c) reads the armour record at +6 and +9, the tech #207 and rifle
tables with a stride of 3, and player bytes +0x8a7 (ground combat level), +0x8a9 / +0x8aa / +0x8ac (picks). It hands over **two** numbers for the armour, the rifle and
tech #207: the technology (for its name in the battle's list) and the bonus. *Verified (oracle)* 2026-12-24: the six armours gave the technologies 187, 191, 203, 117, 2 and 201
with the bonuses 5, 10, 15, 20, 25 and 30.

### 2.2 In `.LBX` files (data files that carry rule values)

| File / entry | Content | Layout |
|---|---|---|
| `RACESTUF.LBX` entry with 57 bytes (1.1: entry 3, 1.30+: entry 6) | **race pick costs** (signed bytes) | bytes 0..26: 9 stats x 3 levels (Population Growth, Food, Industrial, Scientific Research, Tax, Ship Defense, Ship Offense, Ground Combat, Espionage); 27..30: 4 government options; 31..52: 22 picks in the order Light gravity, Heavy gravity, Water-dweller, Underground, Big home, Rich home, **Poor home (-1)**, Relic home, Machine-body, Rock-eater, Diplomacy-malus, Diplomacy-bonus, Random-research, Free-research, Pollution-proof, Trade-master, Mind-reader, Event-luck, All-seeing, Ship-cloak, Dimension-shift, War-leader; 53..56: 0. Order anchored by the changed Free-research byte (index 44) and by the Poor home byte that the 56-byte older copy lacks (below) |
| `RACESTUF.LBX` entry with 407 bytes (1.1: entry 4, 1.30+: entry 7) | **stock races**: header u16 13, u16 31, then 13 records x 31 bytes (government, 9 stat levels, 21 on/off picks in the label order) | record 9 is the one that changed (the race 9, section 4) |
| `RACESTUF.LBX` text entries | pick labels (31 names) and per-language text | not rule data |
| `HERODATA.LBX` entry 0 | **leaders**: header u16 67, u16 59, then 67 records x 59 bytes: +0 name (15 bytes), +15 title, +35 u8 **kind** (section 4.5), +36 u16 **start experience** (60 / 150 / 300 in 1.30+), +40.. | static; the XP meaning matches the community statement (section 4) |
| `PLAYSPEC.LBX` entry 0 (407 B), `CUSTMSTR.LBX` entry 3 (56 B) | **older copies** of the stock-race table (still with the pre-1.3 race 9) and of the pick-cost table (without the Poor home slot, with the pre-1.1 food cost -5 instead of -3). Identical in all builds; leftovers: the program holds neither file name (searched 2026-12-24), it reads `RACESTUF` | compared byte for byte |
| `NDATA.LBX` (1336 B), `FIREPTS.LBX` (7060 B) | binary record tables, not decoded here | identical in every build 1.1 to 1.40b23 |

**Own names for the 22 custom-race picks (owner decision, #179: the game's pick names are game texts and stay out of public files).** One scheme: a pick gets a short name that says what it does, `snake_case` in code and rule tables (`rock_eater`), the same words with hyphens in prose and tables (`rock-eater`), `CamelCase` in constants (`kRockEater`). The index is the pick number 0..21 (cost byte `31 + index`, pick byte `10 + index`, one byte more for the poor home):

| # | Own name | Effect | # | Own name | Effect |
|---|---|---|---|---|---|
| 0 | `light_gravity` | home gravity class light | 11 | `diplomacy_bonus` | better attitudes of all other empires |
| 1 | `heavy_gravity` | home gravity class heavy | 12 | `random_research` | no free choice among the apps of a field |
| 2 | `water_dweller` | climate shift for food and growth | 13 | `free_research` | free choice of any app in a field |
| 3 | `underground` | extra population room | 14 | `pollution_proof` | no pollution, +25 percent population room |
| 4 | `big_home` | larger home planet | 15 | `trade_master` | extra trade income |
| 5 | `rich_home` | minerals of the home planet +1 | 16 | `mind_reader` | espionage and diplomacy bonuses |
| 6 | `poor_home` | minerals of the home planet -1 | 17 | `event_luck` | good random events (counter, see events.md) |
| 7 | `relic_home` | home planet with an ancient artifact | 18 | `all_seeing` | sees every star and fleet |
| 8 | `machine_body` | machine-body pop bonuses | 19 | `ship_cloak` | racial stealth value of the ships |
| 9 | `rock_eater` | needs no food world, no food upkeep | 20 | `dimension_shift` | faster ships, better combat speed |
| 10 | `diplomacy_malus` | worse attitudes of all other empires | 21 | `war_leader` | command and ground-combat bonus |

The governments keep their order 0..3 (cost byte `27 + index`). The checker `original/tools/check_game_texts.py` reads the pick names from the player's own `RACESTUF` / `CUSTMSTR` text entries at run time and reports them, also in lower case and inside identifiers (words of its ignore file marked `exact:` only in the capitalised table spelling).

### 2.3 Not located

Spy constants beyond the personality tables, the role of objectives 4 and 5 (2.1j), the writer of the race 13 stop flag at data 0x1911b0 (2.1i), and
the many rule numbers that Watcom compiled into code as
immediates (for example the research clamp, combat order). Monsters, events, difficulty and the pick screen are covered
in sections 2.1d to 2.1h. The data object holds more numeric tables than the ones above (the numeric area is 0x4d00 to
0x12c00; unnamed record blocks are around 0x7200 and 0x8740); every **difference** in them between builds is listed in
section 5 even where the table is not named, so the comparison of the data object is complete. Rule differences that live in
code immediates are outside this comparison.

## 3. Result in one table: which build step changes which rule data

| Step | EXE data object (tables above) | LBX rule tables | Everything else in the data object |
|---|---|---|---|
| 1.1 to 1.30 | 6 tables changed: tech tier 1 field, tech flags 5, building 1, weapons 4 records, hulls 6, AI design 9 fields; plus 7 unnamed bytes (section 5) | pick cost 1 (Free-research), stock race 1 (race 9), leaders (all 67 touched) | strings, pointer layout of weapons/hulls (4 bytes more per weapon, names removed from the EXE) |
| 1.30 to 1.31 (FR) | **none** (all six tables identical) | leaders: flag +35 of 10 leaders 0 to 1, one typo fixed | sprite/frame index tables shifted by one entry (new graphics), ship type name strings |
| 1.31 FR to 1.31 EN | none (data object byte-identical); the EXE differs in exactly **2 bytes** (language selector) | identical | - |
| 1.31 FR to 1.31 DE (separate compile) | none (data object byte-identical, 1.6 MB of code differs, not analysed) | official DE `HERODATA` equals the **1.30** file: the 10 flags stay 0 and the typo stays | - |
| 1.31 to 1.40b23 | none (confirmed again by the table comparison; see `exe-diff-131-140b23.md` for the code) | identical | the known 286 bytes |

The 1.31 FR/EN/DE builds also have identical `RACESTUF`, `PLAYSPEC`, `NDATA`, `FIREPTS`, `CUSTMSTR`.

## 4. Differences, entry by entry (old to new; only differing entries)

### 4.1 Race picks (`RACESTUF`, LBX), 1.1 to 1.30

| Entry | 1.1 | 1.30 = 1.31 = 1.40b23 | Game meaning |
|---|---|---|---|
| pick cost "Free-research" | 6 | **8** | the Free-research pick costs 8 instead of 6 picks |
| stock race 9 (the race 9): "Big home" | 0 | 1 | the premade race 9 gets a Big home |
| stock race 9: "Relic home" | 1 | 0 | and loses the Relic home |

(Record 9 is the race 9 by the community statement; the record order was not matched to race names in the game.)

### 4.2 Weapons (`weapons`, EXE), 1.1 to 1.30 (1.30 = 1.31 = 1.40b23)

| Record id | Field | 1.1 | 1.30+ | Game meaning (community reading) |
|---|---|---|---|---|
| 34 | space / cost / damage min-max | 50 / 35 / 3-7 | **75 / 50 / 1-4** | tech #163: space 75, cost 50 BC, damage 1-4 |
| 6 | space | 20 | **30** | tech #180: space 30 |
| 6 | damage min-max (+24/+25 copies) | 2-14 (1, 14) | **2-10** (2, 10) | damage 2-10 |
| 6 | flags | 0x92 | **0x90** | bit 0x02 cleared = **heavy mount no longer allowed** (bit 1 of the word at +26, `weapon_mods` record 1; the design screen's test 0x6908A reads it so, 2026-12-24) |
| 12 | space | 10 | **25** | tech #220: space 25 |
| 18 | space | 30 | **20** | **unlisted** in the community history; record 18 is the first of the three torpedoes (kind 2, space 20/30/40 in 1.30) |

The record ids were matched to weapon names by value (the three community numbers hit exactly these records), not by a
name table.

### 4.3 Hulls (`hulls`, EXE), 1.1 to 1.30: class defence modifier (field +24)

| Hull | hull class 0 | hull class 1 | hull class 2 | hull class 3 | hull class 4 | hull class 5 |
|---|---|---|---|---|---|---|
| 1.1 | 30 | 20 | 10 | 0 | -10 | -20 |
| 1.30+ | **50** | **40** | **30** | **25** | **20** | **15** |

The three bases (hull classes 6, 7 and 8) keep -10. This is **not in the community patch history**
It is the **beam defence of a ship class in the automatic battle** (Tactical Combat off): added to the drive's and the other bonuses by the two loaders 0x3fdb4 and
0x416cf, so small ships are harder to hit there (*verified (oracle)*, [`combat.md`](combat.md) section 9; nothing else reads it).

### 4.4 Buildings (`buildings`, EXE), 1.1 to 1.30

| Record id | Field | 1.1 | 1.30+ |
|---|---|---|---|
| 11 (cost 200 BC) | upkeep | 5 | **0** |

That is the community entry "tech #123 upkeep 5 BC becomes 0": the record's technology (+6) is 40, name index 83 + 40 = 123.

### 4.5 Leaders (`HERODATA`, LBX)

| Field | 1.1 | 1.30 | 1.31 FR/EN, 1.40b23 | 1.31 DE (official) |
|---|---|---|---|---|
| start experience, 26 leaders (ids 11, 19, 21-28, 30-42, 44-46) | 50 | **60** | 60 | 60 |
| start experience, 13 leaders (ids 29, 43, 47-57) | 100 | **150** | 150 | 150 |
| start experience, 7 leaders (ids 58-64) | 250 | **300** | 300 | 300 |
| flag at +35, 10 leaders (ids 10, 20, 25, 30, 35, 43, 45, 50, 55, 60) | 1 | **0** | **1** | **0** |
| record 35 name | an earlier name | **the current name (see the community entry)** | same | same |
| record 35 title | "...Capilatist" | same typo | **fixed** ("Capitalist") | typo kept |

The byte at +35 is the leader's **kind** (0 ship officer, 1 colony leader, [`formats/lbx-text.md`](formats/lbx-text.md)): 1.30 made these ten
colony leaders ship officers, 1.31 took that back. **The German 1.31 plays with 1 as well:** a new game copies the file of the game's language
(0x1307F; *verified (oracle)* 2026-12-24: the name routine ends in A for English, G German, F French, S Spanish, I Italian), and `HERODATG` holds the values of 1.31; only its unused `HERODATA` is the one of 1.30. The remake read `HERODATA`
in every language until #269 and gave a German new game the ten kinds of 1.30.

### 4.6 Research (`tech_tier_cost`, `tech_flags`, EXE), 1.1 to 1.30

| Table / record | Field | 1.1 | 1.30+ |
|---|---|---|---|
| `tech_tier_cost` id 68 | tier (+22) | 7 | **17** (cost 15000 unchanged; the 1.1 value 7 does not fit the other 15000 entries, which carry tiers 17, 18 and 22) |
| `tech_flags` ids 25, 112, 161, 188, 192 | flag (+11) | 1 | **0** |

Names via the `TECHNAME.LBX` order (index = id for the fields, id + 83 for the technologies, section 2.1b): 25 tech #25, 112 tech #112, 161 Gauss
Cannon, 188 tech #188, 192 Outpost Ship; 68 tech #68. No community entry matches; **unlisted**.

### 4.7 AI ship design (`ai_ship_design`, EXE), 1.1 to 1.30

Design table 6 (rows 36 to 41 = hulls hull class 0 to hull class 5): column 10 changes -1 to 0 in all six rows; in the Doom
Star row also column 4 30 to 60 and columns 8 and 9 15 to 0 (old to new). **Unlisted** in the community history;
meaning: the AI's hull class 5 design of that design type changes.

### 4.8 Components and planet constants, 1.1 to 1.30 (issue #27)

| Item | 1.1 | 1.30+ | Remark |
|---|---|---|---|
| `ship_specials` id 17 (tech #176) effect value (+45) | 0 | **50** | unlisted: the evasion effect of the Nullifier exists only from 1.30 (community statements for 1.31 list +50) |
| `ship_specials` id 18 (tech #177) effect value (+45) | 0 | **25** | same, Stabilizer +25 |
| `setting_table` first value (code) | -5 | **-10** | the value for Tutor (difficulty byte 0; AI colony production bonus, section 2.1g) |
| code block of ten per-planet-type values 10, 10, 10, 20, 40, 80, 80, 90, 100, 100 right after the 0xdd4ba block | present (1.1, 1.30) | **removed in 1.31** (no such block in 1.31FR/EN/DE or 1.40b23) | the 1.1 to 1.30 code layout is otherwise equal; unnamed |

No other component table differs between 1.1, 1.30, 1.31 (FR/EN/DE) and 1.40b23 (armor, shields, weapon mods, computers,
engines, ground units, fuel cells, the rest of the specials, planet blocks: byte-identical; `ruletables.py diff`).

## 5. Other numeric differences in the data object (tables not identified)

Offsets are 1.31 data offsets (VA 0x170000 + offset), old (1.1) to new (1.30); 1.30 to 1.31 and later builds are
identical in all of these.

| Offset | Change | Remark |
|---|---|---|
| 0x51d6 | 0x0a to 0x32 (one word of a table of 16-bit pairs at 0x51a0..0x51ee) | unnamed |
| 0x722c, 0x725b | 0x00 to 0x32 and 0x00 to 0x19 (two byte values in the unnamed record block around 0x7200 whose records carry value ramps such as 15, 25, 40, 75, 150) | unnamed |
| 0x877e, 0x87e4 | three entries of a list table (0x8740..0x8800) lose the pair (0x0e, 0x01), one also (0x10, 0x01); the counts drop by one (2 to 1, 3 to 2, 3 to 1) | possibly start-technology lists; unnamed |
| 0x973d | 0x06 to 0x04 (in a row of five small values 6/4/3/2/2) | unnamed |
| 0xbec9 | 0x0a to 0x0d | unnamed |
| 0xac3f | two bytes 0xfe 0xfd to 0x85 0x84 | frame indices into an image file, not a rule |

1.30 to 1.31 changes in the data object: all are frame-index shifts of one entry (tables at 0x8de4, 0x9ad6, 0x9e66,
0xa953, 0xb1f0, 0xb7cc), one new pointer slot pair, and ship type name strings: no rule value.

## 6. Community claims (section 3a of `community-patches.md`), checked statically

| Claim (version) | Result |
|---|---|
| Free-research costs 8 picks (1.3) | **confirmed** (6 to 8; stays 8 in 1.31 and 1.40b23) |
| Base race 9 loses Relic home, gains Big home (1.3) | **confirmed** (stock race 9) |
| tech #163 75 space, 50 BC, damage 1-4 (1.3) | **confirmed** (record 34) |
| tech #180 30 space, damage 2-10 (1.3) | **confirmed** (record 6), "no Heavy mount" too: the bit that clears is the one for it |
| tech #220 25 space (1.3) | **confirmed** (record 12) |
| tech #123 upkeep 5 BC becomes 0 (1.3, unlisted) | **confirmed** (building 11 needs that technology) |
| Leaders start at their level threshold 60/150/300 (1.3, unlisted) | **confirmed** (HERODATA +36: 50/100/250 to 60/150/300) |
| leader record 35 renamed (1.3) | **confirmed** (Zog to leader record 35 in HERODATA) |
| Special leaders hireable, give their tech even later (1.3) | **not explained**: only the 10-leader flag changes, and it reverts in 1.31 (FR/EN) |
| Fighters 50% to survive explosions, tech #100 one-shot, attacker moves first, 32,767 clamp, tactical initiative (1.3/1.31) | **not testable here**: logic in code, no table |
| tech #145 exactly 4 points, War-leader pickable (1.2) | not testable: the 1.2 EXE is truncated; no pick-cost change between 1.1 and 1.30 other than Free-research |
| Custom race food penalty -0.5 at cost -3, ship defence +25/+50 (1.1) | not testable (needs a 1.0 build); the older copy `CUSTMSTR` entry 3 still has food cost -5, consistent with the claim |
| Unlisted changes found here | hull class defence modifiers, AI design table 6, tech tier 68 and 5 tech flags, weapon 18 space, leader flag, several unnamed bytes (section 5) |

## 7. Verification status

- Static: all differences come from `ruletables.py diff` (anchors found per build, unique matches) and the aligned
  data-object diff `1.1 to 1.30` (every non-text region classified; the residual list is section 5).
- Live: tables in memory equal the file (section 2.1), 2026-12-13, headless instance 77 (started and stopped by this
  task, no sound, no window).
- 2026-12-13 (issue #27): the new tables and constant blocks equal the file in the running 1.31 as well
  (`ruletables.py live`, headless instance 9, also from inside a started game: 0 non-zero bytes differ; the code
  object sits 0x224000 above the VA, the data object 0x21e000). Planet numbers verified on screen, see 2.1c. The ship
  design screen was reached in issue #41, see below.
- 2026-12-13 (issue #41, headless instances 9 and 10, 1.31 EN, stopped afterwards): **ship design screen reached** (the
  DESIGN button needs Tactical Combat switched on in the New Game dialog, section 2.1e) and the component columns checked
  against ship totals for five hull classes (cost, space, structure, shield strength, combat speed, beam defence);
  tech states set in memory to show all components (a debugging aid, not a game rule); monster ship records checked live
  (guard Amoeba and Guardian, section 2.1d); difficulty byte 0 / 2 and the event good-array read live; custom race screen
  compared with `RACESTUF` (all 38 costs match, section 2.1h).
- 2026-12-13 (issue #48, headless instance 9, 1.31 EN, stopped afterwards): Race 13 resource increments, ship buying, attack test and deployment
  checked by poking the stardate / attack counter / ship counts of a running game (section 2.1i); a forced random event (last-event stardate 0)
  fired types 11, 12, 8, 0 and 2 at turns 300 to 316 (section 2.1f).
- Later, with the routine oracle: the events (#109, #652), the invaders (#192), the battles (#71 to #119), ship design (#131), and on 2026-12-24 (#920) the
  columns that were still open.
- 1.1 and 1.30 were not run.

## 8. Open questions

- The tables of section 5 that no reader was looked for.
- The German 1.31 build is a separate compile with identical data. Its code was compared routine by routine on 2026-12-24 (#920): no rule differs
  ([`economy.md`](economy.md) "Version differences"); 147 of the 5,542 routines use other registers and were compared by their calls and numbers only.

## 9. Findings for README / skill (do not edit them from this task; the main thread merges)

- `original/README.md` / skill `moo2`: rule tables of 1.31 (data object offsets; VA = 0x170000 + offset, 1.40b23 +0x8000):
  tech tier cost 0x5904 (83 x 23, cost u32 at +18, tier u8 at +22), tech flags 0x6079 (212 x 13), buildings 0x6b3d (49 x 19:
  id +4, cost u32 +8, upkeep u16 +12), weapons 0x7803 (46 x 28: id +8, space +14, cost +16, damage +20/+22, flags +26; two
  pointer slots filled at run time), hulls 0x801e (9 x 36: cost +0, space +2, hit points +8, defence +24), AI ship design 0x92b0 (8 x 6 rows x 12 words); live memory
  address = VA + 0x21e000 in DOSBox 0.83.1 with this install (verified, all six tables).
- Skill `moo2`: LBX rule data: `RACESTUF` pick-cost entry (57 B signed: 9x3 stat levels, 4 government, 22 picks), stock races
  (13 x 31), `HERODATA` (67 x 59, start XP at +36, flag +35); `PLAYSPEC` entry 0 and `CUSTMSTR` entry 3 are older copies.
- Skill `moo2`, differences: 1.1 to 1.30 is the only step that changes tables (Free-research 6 to 8, race 9 home world,
  weapons 6/12/18/34, hull class defence 30..-20 to 50..15, building 11 upkeep, leaders XP 50/100/250 to 60/150/300);
  1.30 to 1.31, EN, DE and 1.40b23 change no EXE table; the official German 1.31 keeps the 1.30 `HERODATA`.
- Correction to `exe-diff-131-140b23.md` item 9: the two edits at 0x10ca0 and 0x7a9cb are the **language selector**
  (2 in the French 1.31 CD EXE, 0 in the English install and in 1.40b23; DE compile has 1); they are not rule logic.
- Skill `dos-game-re`: (1) find a table in another build by an anchor pattern of 20+ bytes from an unchanged record
  and the fixup sites zeroed; record strides can change (pointer slots added, inline names removed). (2) The
  data-object diff of two builds, aligned by unique anchors, lists every changed table without naming any; classify
  regions as text, index shifts or rule values. (3) A running-game memory read at a known linear offset proves table
  location cheaply; zero bytes in the file are run-time slots. (4) Community changelogs name values (75 space, 50 BC): search
  the table for the value tuple to identify a record without a name table.
- Skill `dos-game-re`: Watcom keeps rule constant tables **in the code object between functions**: the data-object reference
  export misses them; export the references of the code range (same script, other range), then read the code that
  indexes them. Tech ids = name index - 83 turned every component table's `tech` field into a checkable name.
- Tool: `original/tools/ruletables.py` (`locate`, `diff`, `dump`, `live`, `--json`), `original/tools/ghidra/ExportDataRefs.java`,
  `FindImm.java` (instructions with given immediates, to find rule numbers compiled into code).
