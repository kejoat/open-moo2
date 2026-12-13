# Rule tables of Master of Orion II: where they are and what differs between the builds

Status 2026-12-13 (issues #25 and #27). Method: own LE parser plus Ghidra 12.1.4 headless (static), one live memory check in the
running 1.31 (DOSBox Staging, headless). By project rule a field meaning counts as *verified* only when seen in the
running game; this file says per item which it is. No game text, graphics or full tables are in this file: only
layouts, offsets, counts and the values of the entries that **differ** between builds (a rule-value exception for
the remake's own tables, see CLAUDE.md).

Reproduce: `py -3 -I original/tools/ruletables.py --root <folder with local/ and original/> locate|diff|dump NAME|live PORT` (`--json` for locate, diff, dump)
(own tool; table anchors are found per build, so no address is hard-coded for the old builds). Data references of the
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

| Table (own name) | Offset 1.1 / 1.30 / 1.31 (=EN=DE) | VA 1.31 | Records x stride | Layout (record offsets; hypothesis unless stated) | Evidence |
|---|---|---|---|---|---|
| `tech_tier_cost` | 0xb29c / 0x5800 / 0x5904 | 0x175904 | 83 x 23 | +0 pointer slot (zero in file), +4 u16 id (0..82), +6 u16, +8 u16, +18 u32 **research cost**, +22 u8 **tier** | the costs form a clean ladder of 17 values (50, 80, 150, 250, 400, 650, 900, 1150, 1500, 2000, 2750, 3500, 4500, 6000, 7500, 10000, 15000) keyed by tier; code reads +0/+8/+10/+14/+18/+22 (xrefs 0x175904..0x17591a). Which techs use which slot: open |
| `tech_flags` | 0xba11 / 0x5f75 / 0x6079 | 0x176079 | 212 x 13 | +0 pointer slot, +4 u16 id, +6 u16, +8 u8, +9 u16, +11 u8 **flag**, +12 u8 | ids run 0..211 in order; code reads +6/+9/+11/+12 (xrefs 0x176079..0x176085). Meaning of the flag: unknown |
| `buildings` | 0xc4d5 / 0x6a39 / 0x6b3d | 0x176b3d | 49 x 19 | +0 pointer slot, +4 u16 id (1..48), +6 u16 (tech/name index), +8 u32 **cost** (BC), +12 u16 **upkeep** (BC), +14 u16 | id 1 = cost 60 / upkeep 1, id 2 = 150 / 2 as expected for the two barracks; xrefs 0x176b3d..0x176b4b |
| `weapons` | 0xd19b / 0x76ff / 0x7803 | 0x177803 | 46 x 28 (1.1: x 24) | +0/+4 two pointer slots (filled at run time: seen in memory), +8 u16 id (0..45), +10 u16 text index, +12 u8 **kind** (0 beam, 1 missile, 2 torpedo, 3 bomb, 4 fighter/shuttle, 5 special), +13 u8, +14 u16 **space** (base), +16 u16 **cost** (base; a 360 degree arc on a design adds 50 %: Laser 10 / 5 shows 15 / 7), +18 u16, +20 u16 **min damage**, +22 u16 **max damage**, +24/+25 u8 (copies of min/max or per-size values), +26 u8 **flags**, +27 u8 | 1.1 to 1.30 changes match the community values of three named weapons exactly (section 4); code indexes with `imul 0x1c` (0x3bd40) |
| `hulls` | 0xd8fe / 0x7f1a / 0x801e (=EN=DE) | 0x17801e | 9 x 36 (1.1: x 43, name inline) | +0 s16 **hull cost** (BC), +2 u16 **total space**, +6 s16 and +8 s16 **hit points** (two equal copies), +4 and +10..+22 s16 more hull stats (open), +24 s16 **class defence modifier**, +26 u16 (open), +28/+32 two pointer slots (1.1: name inline). Record 0..5 = Frigate, Destroyer, Cruiser, Battleship, Titan, Doom Star; 6..8 = Star Base, Battle Station, Star Fortress | **re-based in #41** (before: base 24 bytes later, which attributed the Destroyer's stat block to the Frigate). Verified on the ship design screen 2026-12-13: Frigate cost 20 / space 25 / hit points 4, Destroyer 70 / 60 / 10, Cruiser 250 / 120 / 30, Battleship 600 / 250 / 50, Doom Star 4000 / 1200 / 150 (section 2.1e) |
| `ai_ship_design` | 0xebd0 / 0x91bc / 0x92b0 | 0x1792b0 | 48 x 24 | 8 design tables x 6 hull rows (Frigate..Doom Star), each row 12 s16 columns (-1 = not used, else a percentage-like weight, e.g. 15, 0, 5, 10, 15) | one code user (0x616a5, builds the AI's ship from the row); matches the "AI ship design tables, 8 designs x 6 hull rows" of the community reference (`community-patches.md` section 7) |

Verified live (2026-12-13): in a running 1.31 (`1.31-en` install, headless instance, main menu) **all six tables are in
memory at `VA + 0x21e000` (linear) with every non-zero file byte unchanged** (0 of 459 / 970 / 225 / 455 / 129 / 831
non-zero bytes differ; `ruletables.py live`). The two pointer slots of each weapon record contain run-time pointers
(name and description strings), so the weapon text is not in the EXE. This proves location and that the game does not
modify the values at start; the field meanings are static hypotheses (xrefs plus the community numbers).

### 2.1b Ship components (issue #27; data object, 1.31 layout, found by the static method and live-checked)

All tables sit in one run after the weapons (VA = 0x170000 + offset). **Record order = name order in `TECHNAME.LBX`
with record 0 = "none"** (specials from name index 345, armor 384, shields 391, weapons 397, computers 443, drives 449,
ground units 456, fuel cells 460; verified by the `tech` field below). **`tech` fields hold the tech id = TECHNAME index
- 83** (id 0 = "No Tech" at index 83); with that rule every `tech` field of the tables below names exactly the component
of its record (Class III Shield, Nuclear Drive, Thorium Fuel Cells, ...). Array fields are indexed by hull class 0..5
(Frigate..Doom Star). Unless noted the 1.1 layout is the same (no change 1.1 to 1.40b23 except section 4.8).

| Table (own name) | Offset | Records x stride | Layout (record offsets) | What it is (hypothesis unless noted) |
|---|---|---|---|---|
| `ship_specials` | 0x6ee0 | 40 x 47 (ids 0..39) | +0 pointer slot, +4 u16 id, +6 u16 tech, +8 s16[6] **space** per hull class, +20 s16[6] **cost** per hull class, +32 u16[5] exclusion group (own id first, then ids that cannot be mounted together, 0 = unused), +44 u8 effect kind, +45 u8 **effect value** | the 39 ship specials in alphabetical order (Achilles Targeting Unit .. Regeneration; Regeneration reuses the tech of Automated Repair Unit). Space/cost: Battle Pods carry negative space (it *adds* room) and a high cost, which fixes the order space, then cost. Effect kind/value: 1 = 100/25/50 for Achilles/Battle Scanner/Rangemaster, 2 = 25/50/75 (High Energy Focus, Hyper-X, Structural Analyzer), 3 = 50/25 (Inertial Nullifier/Stabilizer), 4 = 50/70/100 for ECM/Multi-Wave/Wide Area Jammer and 90 for Lightning Field, 5 = 25 Fast Missile Racks, 6 = 30 Displacement Device (equals the community 30% miss chance), 7 = 100 Time Warp Facilitator. The ECM group lists 9, 21, 38 (the three jammers exclude each other) and 6/23 (cloak types), 22/33, 17/18 are exclusive pairs |
| `armor` | 0x7638 | 7 x 15 | +4 u16 id (0 none, 1..6 Titanium, Tritanium, Zortrium, Neutronium, Adamantium, Xentronium), +6 u16 tech, +8 u8 tier, +9 u8 rating (5,10,15,20,25,30), +10 s16 **hit point bonus percent** (-100 none, 0, 100, 300, 500, 700, 900), +12 s16 **cost percent of the hull cost** (0 for all: armour is free in 1.31), +14 u8 (0,0,50,100,150,200,250: open) | structure of a design = hull hit points x (100 + bonus percent) / 100 (section 2.1e); verified: Frigate (hull hit points 4) shows 4 with Titanium (0 %) and 40 with Xentronium (+900 %); Destroyer 10 -> 100 |
| `shields` | 0x76a1 | 6 x 59 | +4 u16 id, +6 u16 tech (Class I, III, V, VII, X), +8 s16[6] **space per hull class** (5,10,20,50,100,200), +20 s16[6] **cost per hull class** (3,5,10,25,50,100), +32 u16 **level** (1,3,5,7,10), +58 u8 (50,100,150,200,250: open) | verified 2026-12-13: Class X costs 3 and takes 5 space on a Frigate, 10 / 20 on a Cruiser, 25 / 50 on a Battleship, 100 / 200 on a Doom Star; strength shown = (hull class + 1, +2 for the Doom Star) x level x 5; "damage points blocked" = the level |
| `weapon_mods` | 0x7d13 | 15 x 15 (id 0..14) | +0 u8 id, +1 u8 group, +2 s16 percent A, +4 s16 percent B (always equal), +6 u8 flag, rest 0 | the 14 weapon modifiers (Heavy Mount, Point Defense, Armor Piercing, Continuous, No Range Dissipation, Shield Piercing, Auto Fire, Enveloping, MIRV, ECCM, Heavily Armored, Fast, Emissions Guidance, Overloaded): Heavy Mount +100, Point Defense -50, 25/50/100 for the others, Emissions Guidance +300; group 0..2 (mount / ability / ordnance). The last record's trailing zero bytes overlap the next table (packed), so its true size is smaller than 15 |
| `computers` | 0x7dec | 6 x 22 | +0 pointer slot, +4 u16 id, +6 u16 tech (Electronic .. Moleculartronic), +8 s16[6] **cost per hull class** (5,15,50,125,300,800; the same for every computer type, no space), +20 u16 **attack bonus percent** (25,50,75,100,125) | verified: computer cost 5 on a Frigate, 15 Destroyer, 50 Cruiser, 125 Battleship, 800 Doom Star (ship totals add up exactly); Moleculartronic shows "125 beam attack" |
| `engines` | 0x7e70 | 7 x 46 | +0 pointer slot, +4 u16 id, +6 u16 tech (Nuclear .. Interphased Drive), +8 s16[6] and +20 s16[6] cost/space per hull class (**zero in memory at run time too: drives cost nothing and take no space**), +32 u8[6] **combat speed of a full hull** per hull class (e.g. 10,8,6,5,4,3), +38 u8[6] **combat speed of an empty hull** (= +32 plus 10), +44 u8 **parsecs per turn** (2..7) | verified: Nuclear Frigate with 15 of 25 space used shows combat speed 14 = 20 - 60 % x (20 - 10); Interphased Frigate 22; map speed 2 and 7 parsecs per turn |
| `ground_units` | 0x7fb2 | 4 x 12 | +0 pointer slot, +4 u16 id (1 Marines, 2 Armor, 3 Spy), +6 u16 **cost in BC** (40, 100, 100), +8 u16 (1,2,2), +10 u16 (1,2,2) | verified: the Spy build item shows "Cost Here: 100"; +8/+10 open (hypothesis: strength or hit points) |
| `fuel_cells` | 0x7fe2 | 6 x 10 | +0 pointer slot, +4 u16 id, +6 u16 tech (Standard .. Thorium Fuel Cells), +8 u16 **range in parsecs** (4, 6, 9, 12, 255) | 255 is unlimited range (Thorium); the best known cell is the one with the largest range (code 0x5709f) |

Weapons (`weapons`, 46 records) follow the same name rule: record id `i` = TECHNAME index 397 + `i` (checked: ids 6, 12, 34 are
Ion Pulse Cannon, Plasma Cannon, Gyro Destabilizer, as found in section 4.2 by value; id 3 is the Laser Cannon).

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
| `subterranean_pop` | code 0xdd4e1 | 2, 4, 6, 8, 10 | by size; hypothesis: the extra max population of the Subterranean pick (equals the community number; the user routine was not traced) |
| code 0xdd4ba (not a catalogued block, 10 x s8) | code | 50, 25, 0, 25, 0, 0, 0, 0, 0, 0 | by planet type; the first value is the **maintenance penalty percent** shown for a toxic planet (+50%), the rest is hypothesis |
| `planet_size_arrays` (+0..+14) | data 0x57f7 | [1,3,7,9,10], [2,4,5,7,10], [2,4,6,9,12] | three more u8 x5 arrays by planet size read by the generator and map code; meaning open (not the bombard planet sizes of the community) |
| `galaxy_gen_weights` | data 0x5832 | 64, 5, 3, 2, 3, 2, 9, 4, 3, 0, 5, 0 | 12 weights of the galaxy generator, equal to the community list; the neighbouring byte blocks at 0x5680..0x57fa (mostly 0..5 ramps and three 40-byte rows at 0x577f/0x57a7/0x57cf) are the generator's other tables, not decoded |
| `setting_table` | code 0xdd4d7 | -10, 0, 10, 20, 40 | first five of 15 s8 values indexed by the **difficulty byte** (data 0x191cb0: Tutor..Impossible): a flat production bonus added once per job group of every AI colony (section 2.1g); the other ten values (5, 8, 10, 15, 20, 2, 4, 6, 8, 10) have no traced user; 1.1 had -5 as the first value |

Verified in the running 1.31 (2026-12-13, headless, own start of a game with the Human premade race, Tutor, medium
galaxy): the home system's planet info windows show **Medium Terran, max population 12** (15 x 80%), **Medium Ocean:
food per farmer 2, industry per worker 3 (abundant), max population 4** (15 x 25% = 3.75, rounded to nearest), **Medium
Toxic, rich: food 0, industry 5, maintenance penalty +50%, max population 4**. The numbers equal table entries
`size_base[2]`, `climate_pop_percent[8/5/0]`, `climate_food[5/0]`, `mineral_output[2/3]` and the first value of the
0xdd4ba block; so these entries are *verified*, the other entries of the arrays are static (code, community numbers).

### 2.1d Monsters (issue #41): designs and hit points

Found with the Watcom debug names of the code (function level; own descriptions below) and checked live. **Not a data table:**
the five monsters and the Orion guardian are built by six code routines (0x57a02 .. 0x57f2c) that fill a ship design header
(ship record 0x81 bytes, owner byte at +0x63); five of them have two variants. Offsets used: +0x10 hull class (0 Frigate ..
5 Doom Star), +0x13 drive index (0 = no drive), +0x14 shield, +0x15 computer, +0x16 armor, then eight weapon slots at
+0x1c + 8 k: u16 weapon id, +2 count (copy at +3), +4 firing arc bits (0x0f = all), +5/+6 modification bits, +7 ammo.

| Owner id (+0x63) | Monster | Guard variant (no drive, sits at its star) | Roaming variant (has a drive, arrives by event) |
|---|---|---|---|
| 9 | Orion guardian | hull 4 (Titan), armor 6, computer 5, no shield, weapons: id 11 x 2, id 4 x 10, id 20 x 1, id 20 x 1, id 13 x 2, plus 8 special systems | - (one variant) |
| 10 | Amoeba | hull 2, computer 2, armor 0, weapon 45 x 1 | hull 3, drive = best known, shield 1, computer 2, weapons 45 x 2 and 23 x 5 |
| 11 | Crystal | hull 2, computer 5, weapons 42 x 1 and 25 x 5 | hull 4, drive, shield 1, computer 5, weapons 42 x 1 and 26 x 5 |
| 12 | Dragon | hull 2, computer 5, weapons 41 x 8 and 40 x 1 | hull 4, drive, shield 1, computer 5, weapons 41 x 20 and 40 x 1 |
| 13 | Eel | hull 2, computer 4, weapon 44 x 1 | hull 3, drive, shield 1, computer 4, weapon 44 x 2 |
| 14 | Hydra | hull 2, computer 2, armor = best known, weapon 43 x 3 | hull 4, drive, shield 1, computer 2, weapon 43 x 5 |

The monster weapon ids 40..45 in `weapons` are Dragon Breath (kind 2, 300 damage), Phasor Eye (beam 5-10), Crystal Ray (beam
40-80), Plasma Breath (beam 60), Plasma Flux (special 10-40) and Caustic Slime (special 25-50); ids 11 / 4 / 20 / 13 are Death
Ray / Particle Beam / Plasma Torpedo / Spatial Compressor; 23, 25, 26 are Anti-Matter Bomb, Death Spore, Bio-Terminator.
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

These are code immediates (static); the routine that section 2.1d of the first version called a "rating" is this hit point
routine. Placement at game start (static): the monster placement routine (code 0x7cdc5) puts the guard monsters on random stars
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
mode queues the ship instead). The ship design screen shows size buttons Frigate..Doom Star, the weapon list, the special
systems, `Cost` and `Space Available`; clicking an armour/shield/drive/computer name opens a replacement box when the player
knows more than one.

Verified formulas (Human; Frigate / Destroyer / Cruiser / Battleship / Doom Star with one 360 degree Laser, Class X shield,
Moleculartronic computer, Xentronium armor, Interphased drive, all techs set in memory; and the start design):

- **Cost** = hull cost (`hulls` +0) + computer cost[class] (`computers` +8) + shield cost[class] (`shields` +20) + weapons
  (+ specials); armour cost (hull cost x armor +12 %) and drive cost are 0 in 1.31. Checked: Frigate 20 + 5 + 3 + 7 = 35,
  Destroyer 70 + 15 + 5 + 7 = 97, Cruiser 250 + 50 + 10 + 7 = 317, Battleship 600 + 125 + 25 + 7 = 757, Doom Star 4000 + 800
  + 100 + 7 = 4907; start Frigate 20 + 5 + 5 = 30 (build list "Cost Here 30"; the design screen shows 35 with the Extended Fuel
  Tanks special of the premade scout).
- **Space available** = hull space (`hulls` +2: 25, 60, 120, 250, 500, 1200) - shield space[class] (`shields` +8) - weapons -
  specials; computers, armour and drives take no space. Checked: 25 - 15 - 5 = 5, 60 - 15 - 10 = 35, 120 - 15 - 20 = 85,
  250 - 15 - 50 = 185, 1200 - 15 - 200 = 985.
- **Weapon on a design** = base space/cost x (100 + arc/mount modifier) / 100: a 360 degree arc adds 50 %, a forward arc 0
  (Laser 10 / 5 base shows 15 / 7 with 360 degrees (7.5 rounds down) and 10 / 5 forward); routine 0x6d1b4. Static: two other
  arc bit groups add 25 %.
- **Structure points** = hull hit points (`hulls` +8) x (100 + armor +10 %) / 100 (x3 with a special system flag);
  **armor points** shown = the same with the design's own armour: Frigate with Titanium 4, with Xentronium 40; Destroyer
  10 / 100, Cruiser 30 / 300, Battleship 50 / 500, Doom Star 150 / 1500. When the player knows a better armour than the
  design uses, the structure line follows the best known armour (seen: 40 next to 4 after the known techs were raised in memory).
- **Shield strength shown** = (hull class + 1; +2 for the Doom Star) x level x 5: Class X (level 10) shows 50 / 100 / 150 / 200 / 350 on
  Frigate / Destroyer / Cruiser / Battleship / Doom Star; "damage points blocked" = the level (Class X 10).
- **Computer** "attack" shown = `computers` +20 (Electronic 25 .. Moleculartronic 125).
- **Combat speed** = empty value - used space x 100 / total space x (empty - full value) / 100 (integer), not below the full-hull
  value: `engines` +38 [class] is the speed of an empty hull and +32 [class] of a full one. Checked: Nuclear Frigate 14 with 15 of
  25 space used (20 - 60 % of 10), 12 with 10 used; Destroyer 16; Interphased Frigate 22, Cruiser 24, Battleship 23, Doom Star
  22. **Beam Defense shown = 5 x combat speed** (+60, +70, +80, +110, +115, +120 seen). The map speed is `engines` +44
  (2 parsecs per turn for Nuclear, 7 for Interphased, seen on screen).
- **Miniaturization** (static, routines 0x6e60e / 0x6b519): the cost of a component is multiplied by 100 / 75 / 55 / 40 / 30 /
  25 percent and its space (normal category) by 100 / 80 / 65 / 50 / 35 / 25 percent for miniaturization level 0..5 (a second
  category uses 100 / 80 / 70 / 60 / 50 / 40, a third none); the level counts the successor techs of the component that the
  player knows (chain through `tech_flags` +6 and `tech_tier_cost` +8; the exact chain is a hypothesis). Only level 0 was seen.
- **Fuel:** the best known cell is the one with the largest `fuel_cells` +8 whose tech state is 3 (researched); armour is
  chosen the same way from the armour table's tech ids (state byte 3 = known, at player record +0x117 + tech id).

### 2.1f Random events (issue #41; static from the event routines, mapping partly hypothesis)

One decision per turn in the per-turn event routine (code 0x2230a). The 29 event types have a 9-byte state slot each (BSS at
0x192ba4 + 9 k: owner/victim byte, state byte (0 idle, 1 announced, 2/4/6 running), timers and two parameters). The random
rolls use the ranges 512, 29 and 1000 (below). `turn` = stardate - 35000 (the start value 35000 read live).

- **Gate:** no event before turn 50 (lucky races excepted); after an event the next 5 evaluations count as 0 turns.
- **Chance per turn:** `T` = turns since the last event, scaled by the difficulty byte (data 0x191cb0 = 0 Tutor, 1 Easy, 2 Average,
  3 Hard, 4 Impossible; read 2 for Average, 0 for Tutor): T x 1/2, 2/3, 3/4, 4/5, 5/6; an event happens when `Random(512) <= T`.
- **Which event:** `Random(29) - 1` (0..28, uniform), up to 5 tries. A try is dropped when the type is already running; at
  Tutor when the type is not "good" (`event_good_array`: types 0, 1, 5, 6, 12, 17, 18, 28 are good; file = live); when no valid
  victim exists (a colony, star, ship or player in contact, depending on the type); or by the conditions below. A lucky-race
  victim only gets good types.
- **Type table (own names; role guessed from the routines, hypothesis):** 0 ancient derelict (needs a derelict application),
  1 climate change on a colony, 2 comet (colony, countdown (Random + 10 + difficulty) x 10 turns-like units), 3 event needing a
  victim stat >= 10, 4 and 5 two events with another player in contact (relation level <= 3), 6 event with the amount
  `(turn / 20) x 100 + 100`, 7 colony event, 8 ship event, 9 hyperspace flux, 10 industrial accident (needs a colony),
  11 mineral depletion, 12 mineral deposit, 13 ship event, 14 pirate activity (needs 4+ colonies), 15 treasury theft (reserve
  >= 100 BC; amount = reserve x (29 + Random(21)) / 100), 16 plague on a colony (research loss), 17 population boom (colony
  below its maximum), 18 -, 19 Amoeba, 20 Crystal, 21 Dragon, 22 Eel, 23 Hydra (types 19..23 = monster owner 10..14), 24 star event
  with a research sum, 25 space anomaly at a star, 26 warp beast, 27 ship event, 28 wormhole.
- **Turn gates of the monster events:** Amoeba (19) from turn 100, Eel (22) 150, Crystal (20) 200, Hydra (23) 250, Dragon (21)
  300; before that only while the type-9 (hyperspace flux) slot is running; types 2 and 24 from turn 200 (the code also
  asks for the type-9 state for type 2: hypothesis that the decompiled test is inverted).
- **Pirate strength** (0x2448f): the sum of the owner stat (player +0x3c) of the players present at the star, scaled by the
  difficulty: x 1/5, 2/5, 3/5, 5/5 (Hard), 4/5 (Impossible; the order looks odd but is what the code does); below 5 the
  event is cancelled.
- **Lucky races** (the Lucky pick, player byte +0x8b9): a counter (player +0xe73) rises every turn; `Random(1000) <= counter / D`
  triggers an event for that player (counter reset, victim fixed, only good types): D = 6 with random events on, 8 with events
  on and the option byte at data 0x191caf set, 10 / 12 with events off; lucky events also ignore the 50-turn gate.
- **Status messages:** `Random(40) == 1` (after turn 50, no council running) posts a general status message variant
  `Random(4) - 1`; a separate check warns when a player holds a growing share of the stars (levels 0..2).

### 2.1g Difficulty and AI personality (issue #41)

- The **difficulty byte** (data 0x191cb0: 0 Tutor, 1 Easy, 2 Average, 3 Hard, 4 Impossible) feeds the event chance and
  pirate strength (above), the AI production bonus and the AI personality rolls.
- `setting_table` (code 0xdd4d7, s8: -10, 0, 10, 20, 40; 1.1: -5 first): added **once per job group** of **every colony of an
  AI player** (test: player byte +0x28 != 100, 100 marks the human) in the colony production routine (0xde280) before the
  per-job sum is divided by 20 (industry, research) or 40 (food). It is therefore a small flat production bonus per colony
  and job group (about -0.5 .. +2), not a percentage of the output. Static reading.
- **AI player bytes** (player record: +0x24 eliminated flag, +0x25 race index 0..12 alphabetical, Human 5, Bulrathi 1;
  +0x27 a rolled value; +0x28 the AI "objective" 0..5, 100 = human; read live for 5 players): the AI personality initialisation (0x589d6) rolls three things per player from weights: an objective (6 weights, base 1, 2, 1, 2, 2, 1),
  a 4-way value (base 2, 1, 2, 1, stored at +0x205) and a 7-way personality (base 2, 2, 1, 2, 1, 2, 3). Picks of the race add
  +3 / +10 / +100 / +1000 to single weights (a pick can force a choice); Hard adds +3 and Impossible +10 to weights 2, 3, 4 of
  the objective roll. Names of the values: hypothesis (the classic order).
- `ai_race_roll` (data 0x9090, 14 rows x 10 u8, catalogued in `ruletables.py`): per race index the AI value (+0x27) is
  `row[clamp(Random(10) + 1 - difficulty, 0, 9)]`; rows hold 0..5 (Alkari 3,4,4,4,4,4,4,4,5,5; Bulrathi 1,2,2,2,2,2,2,2,3,3;
  Humans row 5 = Alkari's; row 13 all 0). Use of the value: open. Verified live: Human (row 5) rolled 4, Bulrathi 2.
- Tutor mode is **not** what disables the DESIGN button (section 2.1e); Tutor only changes the event rules above.

### 2.1h Race pick screen (issue #41)

Compared on the custom race screen (headless, Human picture, 2026-12-13) with the `RACESTUF` pick cost entry (57 signed
bytes): **all values match** (Population -4/3/6, Farming -3/4/7, Industry -3/3/6, Science -3/3/6, Money -4/5/8, Ship Defense
-2/3/7, Ship Attack -2/2/4, Ground Combat -2/2/4, Spying -3/3/6, governments -4/0/7/6, picks Low-G -5, High-G 6, Aquatic 5,
Subterranean 6, Large HW 1, Rich HW 2, Poor HW -1, Artifacts 3, Cybernetic 4, Lithovore 10, Repulsive -6, Charismatic 3,
Uncreative -4, Creative 8, Tolerant 10, Traders 4, Telepathic 6, Lucky 3, Omniscient 3, Stealth 4, Trans Dimensional 5,
Warlord 4; a few small digits of the dimmed rows were hard to read at 640x480, the rest was unambiguous); the label order
of section 2.2 is confirmed, and the screen starts at "Picks 0 / Score 100%" for the stock Humans. Code (static):
the pick calculation routine (0x59053): picks = 10 - sum of the nine chosen stat level costs (`cost[3 s + level - 1]`) - the government
cost (`cost[27 + g]`) - the sum of the toggled pick costs (`cost[31 + i]`); negative costs add to a "negative picks" counter.
the pick cost routine (0x5af69) adds refunds for conflicting pairs: Low-G/High-G, Rich HW/Poor HW, Cybernetic/Lithovore,
Repulsive/Charismatic, Creative/Uncreative (taking the second cancels the cost of the first), and the Lithovore cost is
reduced by the cost of the chosen Food level. the score modifier routine (0x58f4a): score percent = 100, or 100 + 10 x picks left
when picks are left (4 picks are added first when player byte +0x155 = 3).

### 2.2 In `.LBX` files (data files that carry rule values)

| File / entry | Content | Layout |
|---|---|---|
| `RACESTUF.LBX` entry with 57 bytes (1.1: entry 3, 1.30+: entry 6) | **race pick costs** (signed bytes) | bytes 0..26: 9 stats x 3 levels (Population Growth, Food, Industrial, Scientific Research, Tax, Ship Defense, Ship Offense, Ground Combat, Espionage); 27..30: 4 government options; 31..52: 22 picks in the order Low Gravity, High Gravity, Aquatic, Subterranean, Large HW, Rich HW, **Poor HW (-1)**, Artifacts HW, Cybernetic, Lithovore, Repulsive, Charismatic, Uncreative, Creative, Tolerant, Expert Traders, Telepathic, Lucky, Omniscient, Stealth Ships, Trans Dimensional, Warlord; 53..56: 0. Order anchored by the changed Creative byte (index 44) and by the Poor HW byte that the 56-byte older copy lacks (below) |
| `RACESTUF.LBX` entry with 407 bytes (1.1: entry 4, 1.30+: entry 7) | **stock races**: header u16 13, u16 31, then 13 records x 31 bytes (government, 9 stat levels, 21 on/off picks in the label order) | record 9 is the one that changed (the Psilon, section 4) |
| `RACESTUF.LBX` text entries | pick labels (31 names) and per-language text | not rule data |
| `HERODATA.LBX` entry 0 | **leaders**: header u16 67, u16 59, then 67 records x 59 bytes: +0 name (15 bytes), +15 title, +35 u8 **flag**, +36 u16 **start experience** (60 / 150 / 300 in 1.30+), +40.. | static; the XP meaning matches the community statement (section 4) |
| `PLAYSPEC.LBX` entry 0 (407 B), `CUSTMSTR.LBX` entry 3 (56 B) | **older copies** of the stock-race table (still with the pre-1.3 Psilon) and of the pick-cost table (without the Poor HW slot, with the pre-1.1 food cost -5 instead of -3). Identical in all builds; probably leftovers, **hypothesis**: the game reads `RACESTUF` | compared byte for byte |
| `NDATA.LBX` (1336 B), `FIREPTS.LBX` (7060 B) | binary record tables, not decoded here | identical in every build 1.1 to 1.40b23 |

### 2.3 Not located

Spy/diplomacy constants, AI use of the `ai_race_roll` value, the open hull stat columns (2.1), the armour +14 and shield +58
columns, the Antaran attack parameters (`ANTARANS.C` routines), and the many rule numbers that Watcom compiled into code as
immediates (for example the research clamp, combat order). Monsters, events, difficulty and the pick screen are covered
in sections 2.1d to 2.1h. The data object holds more numeric tables than the ones above (the numeric area is 0x4d00 to
0x12c00; unnamed record blocks are around 0x7200 and 0x8740); every **difference** in them between builds is listed in
section 5 even where the table is not named, so the comparison of the data object is complete. Rule differences that live in
code immediates are outside this comparison.

## 3. Result in one table: which build step changes which rule data

| Step | EXE data object (tables above) | LBX rule tables | Everything else in the data object |
|---|---|---|---|
| 1.1 to 1.30 | 6 tables changed: tech tier 1 field, tech flags 5, building 1, weapons 4 records, hulls 6, AI design 9 fields; plus 7 unnamed bytes (section 5) | pick cost 1 (Creative), stock race 1 (Psilon), leaders (all 67 touched) | strings, pointer layout of weapons/hulls (4 bytes more per weapon, names removed from the EXE) |
| 1.30 to 1.31 (FR) | **none** (all six tables identical) | leaders: flag +35 of 10 leaders 0 to 1, one typo fixed | sprite/frame index tables shifted by one entry (new graphics), ship type name strings |
| 1.31 FR to 1.31 EN | none (data object byte-identical); the EXE differs in exactly **2 bytes** (language selector) | identical | - |
| 1.31 FR to 1.31 DE (separate compile) | none (data object byte-identical, 1.6 MB of code differs, not analysed) | official DE `HERODATA` equals the **1.30** file: the 10 flags stay 0 and the typo stays | - |
| 1.31 to 1.40b23 | none (confirmed again by the table comparison; see `exe-diff-131-140b23.md` for the code) | identical | the known 286 bytes |

The 1.31 FR/EN/DE builds also have identical `RACESTUF`, `PLAYSPEC`, `NDATA`, `FIREPTS`, `CUSTMSTR`.

## 4. Differences, entry by entry (old to new; only differing entries)

### 4.1 Race picks (`RACESTUF`, LBX), 1.1 to 1.30

| Entry | 1.1 | 1.30 = 1.31 = 1.40b23 | Game meaning |
|---|---|---|---|
| pick cost "Creative" | 6 | **8** | the Creative pick costs 8 instead of 6 picks |
| stock race 9 (the Psilon): "Large Home World" | 0 | 1 | the premade Psilon gets a Large home world |
| stock race 9: "Artifacts Home World" | 1 | 0 | and loses the Artifacts home world |

(Record 9 is the Psilon by the community statement; the record order was not matched to race names in the game.)

### 4.2 Weapons (`weapons`, EXE), 1.1 to 1.30 (1.30 = 1.31 = 1.40b23)

| Record id | Field | 1.1 | 1.30+ | Game meaning (community reading) |
|---|---|---|---|---|
| 34 | space / cost / damage min-max | 50 / 35 / 3-7 | **75 / 50 / 1-4** | Gyro-Destabilizer: space 75, cost 50 BC, damage 1-4 |
| 6 | space | 20 | **30** | Ion Pulse Cannon: space 30 |
| 6 | damage min-max (+24/+25 copies) | 2-14 (1, 14) | **2-10** (2, 10) | damage 2-10 |
| 6 | flags | 0x92 | **0x90** | bit 0x02 cleared; hypothesis: this is "Heavy mount allowed" (community: no Heavy mount) |
| 12 | space | 10 | **25** | Plasma Cannon: space 25 |
| 18 | space | 30 | **20** | **unlisted** in the community history; record 18 is the first of three kind-2 records (space 20/30/40 in 1.30, fighter-bay like, hypothesis) |

The record ids were matched to weapon names by value (the three community numbers hit exactly these records), not by a
name table.

### 4.3 Hulls (`hulls`, EXE), 1.1 to 1.30: class defence modifier (field +24)

| Hull | Frigate | Destroyer | Cruiser | Battleship | Titan | Doom Star |
|---|---|---|---|---|---|---|
| 1.1 | 30 | 20 | 10 | 0 | -10 | -20 |
| 1.30+ | **50** | **40** | **30** | **25** | **20** | **15** |

The three bases (Star Base, Battle Station, Star Fortress) keep -10. This is **not in the community patch history**
(hypothesis for the meaning: the evasion/defence bonus by ship class, so small ships are harder to hit; the field is
read by the combat/design code at 0x3fdb4 and 0x416cf, untested).

### 4.4 Buildings (`buildings`, EXE), 1.1 to 1.30

| Record id | Field | 1.1 | 1.30+ |
|---|---|---|---|
| 11 (cost 200 BC) | upkeep | 5 | **0** |

Consistent with the community entry "colony base upkeep 5 BC becomes 0"; the mapping of id 11 to "Colony Base" is
**not verified** (no name table matched).

### 4.5 Leaders (`HERODATA`, LBX)

| Field | 1.1 | 1.30 | 1.31 FR/EN, 1.40b23 | 1.31 DE (official) |
|---|---|---|---|---|
| start experience, 26 leaders (ids 11, 19, 21-28, 30-42, 44-46) | 50 | **60** | 60 | 60 |
| start experience, 13 leaders (ids 29, 43, 47-57) | 100 | **150** | 150 | 150 |
| start experience, 7 leaders (ids 58-64) | 250 | **300** | 300 | 300 |
| flag at +35, 10 leaders (ids 10, 20, 25, 30, 35, 43, 45, 50, 55, 60) | 1 | **0** | **1** | **0** |
| record 35 name | "Zog" | **"Grogg"** | "Grogg" | "Grogg" |
| record 35 title | "...Capilatist" | same typo | **fixed** ("Capitalist") | typo kept |

The flag at +35 goes 1, 0, 1 again in 1.31 FR/EN/1.40 and stays 0 in the official German 1.31; its meaning is open
(it marks exactly the 10 special leaders; the community 1.3 entry "special leaders hireable and give their tech even
later" is the only candidate, but does not explain the return to 1 in 1.31).

### 4.6 Research (`tech_tier_cost`, `tech_flags`, EXE), 1.1 to 1.30

| Table / record | Field | 1.1 | 1.30+ |
|---|---|---|---|
| `tech_tier_cost` id 68 | tier (+22) | 7 | **17** (cost 15000 unchanged; the 1.1 value 7 does not fit the other 15000 entries, which carry tiers 17, 18 and 22) |
| `tech_flags` ids 25, 112, 161, 188, 192 | flag (+11) | 1 | **0** |

Name guesses via the `TECHNAME.LBX` order (index = id, hypothesis): 25 Cybertronics, 112 Biomorphic Fungi, 161 Gauss
Cannon, 188 Mauler Device, 192 Outpost Ship; 68 Temporal Fields. No community entry matches; **unlisted**.

### 4.7 AI ship design (`ai_ship_design`, EXE), 1.1 to 1.30

Design table 6 (rows 36 to 41 = hulls Frigate to Doom Star): column 10 changes -1 to 0 in all six rows; in the Doom
Star row also column 4 30 to 60 and columns 8 and 9 15 to 0 (old to new). **Unlisted** in the community history;
meaning: the AI's Doom Star design of that design type changes.

### 4.8 Components and planet constants, 1.1 to 1.30 (issue #27)

| Item | 1.1 | 1.30+ | Remark |
|---|---|---|---|
| `ship_specials` id 17 (Inertial Nullifier) effect value (+45) | 0 | **50** | unlisted: the evasion effect of the Nullifier exists only from 1.30 (community statements for 1.31 list +50) |
| `ship_specials` id 18 (Inertial Stabilizer) effect value (+45) | 0 | **25** | same, Stabilizer +25 |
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
| Creative costs 8 picks (1.3) | **confirmed** (6 to 8; stays 8 in 1.31 and 1.40b23) |
| Base Psilon loses Artifacts home world, gains Large home world (1.3) | **confirmed** (stock race 9) |
| Gyro-Destabilizer 75 space, 50 BC, damage 1-4 (1.3) | **confirmed** (record 34) |
| Ion Pulse Cannon 30 space, damage 2-10 (1.3) | **confirmed** (record 6); "no Heavy mount": the flag bit that clears is consistent, meaning unverified |
| Plasma Cannon 25 space (1.3) | **confirmed** (record 12) |
| Colony base upkeep 5 BC becomes 0 (1.3, unlisted) | **consistent** (building 11, name mapping unverified) |
| Leaders start at their level threshold 60/150/300 (1.3, unlisted) | **confirmed** (HERODATA +36: 50/100/250 to 60/150/300) |
| Grogg renamed (1.3) | **confirmed** (Zog to Grogg in HERODATA) |
| Special leaders hireable, give their tech even later (1.3) | **not explained**: only the 10-leader flag changes, and it reverts in 1.31 (FR/EN) |
| Fighters 50% to survive explosions, assault shuttles one-shot, attacker moves first, 32,767 clamp, tactical initiative (1.3/1.31) | **not testable here**: logic in code, no table |
| Evolutionary Mutation exactly 4 points, Warlord pickable (1.2) | not testable: the 1.2 EXE is truncated; no pick-cost change between 1.1 and 1.30 other than Creative |
| Custom race food penalty -0.5 at cost -3, ship defence +25/+50 (1.1) | not testable (needs a 1.0 build); the older copy `CUSTMSTR` entry 3 still has food cost -5, consistent with the claim |
| Unlisted changes found here | hull class defence modifiers, AI design table 6, tech tier 68 and 5 tech flags, weapon 18 space, leader flag, several unnamed bytes (section 5) |

## 7. Verification status

- Static: all differences come from `ruletables.py diff` (anchors found per build, unique matches) and the aligned
  data-object diff `1.1 to 1.30` (every non-text region classified; the residual list is section 5).
- Live: tables in memory equal the file (section 2.1), 2026-12-13, headless instance 77 (started and stopped by this
  task, no sound, no window). **Not done:** the race pick screen cost display and a ship-design check of weapon space
  (menus in the running game need mouse automation; the REST memory check covers location only). The field meanings
  in section 2.1 stay hypothesis until a screen check.
- 2026-12-13 (issue #27): the new tables and constant blocks equal the file in the running 1.31 as well
  (`ruletables.py live`, headless instance 9, also from inside a started game: 0 non-zero bytes differ; the code
  object sits 0x224000 above the VA, the data object 0x21e000). Planet numbers verified on screen, see 2.1c. The ship
  design screen was reached in issue #41, see below.
- 2026-12-13 (issue #41, headless instances 9 and 10, 1.31 EN, stopped afterwards): **ship design screen reached** (the
  DESIGN button needs Tactical Combat switched on in the New Game dialog, section 2.1e) and the component columns checked
  against ship totals for five hull classes (cost, space, structure, shield strength, combat speed, beam defence);
  tech states set in memory to show all components (a debugging aid, not a game rule); monster ship records checked live
  (guard Amoeba and Guardian, section 2.1d); difficulty byte 0 / 2 and the event good-array read live; custom race screen
  compared with `RACESTUF` (all 38 costs match, section 2.1h). Everything else in 2.1d to 2.1g is static (code reading
  with the Watcom debug names, decompiler output cross-checked against disassembly where the argument registers were lost).
- 1.1 and 1.30 were not run.

## 8. Open questions

1. Which tech belongs to which `tech_tier_cost` slot and what `tech_flags` +11 means (the flag that 1.3 cleared for 5 ids).
2. Which weapon name belongs to which `weapons` id; the meaning of kinds 0..5 and bytes +13, +18, +24..+27.
3. Meaning of the hull +4 and +10..+26 stats; the evasion meaning of the class defence modifier.
4. The HERODATA flag at +35 (and why 1.31 FR/EN restored it while the official German 1.31 did not).
5. Event type names (the table in 2.1f is hypothesis from routine roles), the monster/event turn gates' use of the type-9
   slot, the use of the `ai_race_roll` value, the open hull stat columns, armour +14, shield +58, ground unit +8/+10, and the
   AI objective/personality names; the Antaran attack routines were not analysed.
6. The German 1.31 build is a separate compile with identical data; whether its code carries other rule differences
   is open (1.6 MB of code differs, not analysed).
7. Whether the game reads `PLAYSPEC` entry 0 / `CUSTMSTR` entry 3 (older copies) anywhere.

## 9. Findings for README / skill (do not edit them from this task; the main thread merges)

- `original/README.md` / skill `moo2`: rule tables of 1.31 (data object offsets; VA = 0x170000 + offset, 1.40b23 +0x8000):
  tech tier cost 0x5904 (83 x 23, cost u32 at +18, tier u8 at +22), tech flags 0x6079 (212 x 13), buildings 0x6b3d (49 x 19:
  id +4, cost u32 +8, upkeep u16 +12), weapons 0x7803 (46 x 28: id +8, space +14, cost +16, damage +20/+22, flags +26; two
  pointer slots filled at run time), hulls 0x801e (9 x 36: cost +0, space +2, hit points +8, defence +24), AI ship design 0x92b0 (8 x 6 rows x 12 words); live memory
  address = VA + 0x21e000 in DOSBox 0.83.1 with this install (verified, all six tables).
- Skill `moo2`: LBX rule data: `RACESTUF` pick-cost entry (57 B signed: 9x3 stat levels, 4 government, 22 picks), stock races
  (13 x 31), `HERODATA` (67 x 59, start XP at +36, flag +35); `PLAYSPEC` entry 0 and `CUSTMSTR` entry 3 are older copies.
- Skill `moo2`, differences: 1.1 to 1.30 is the only step that changes tables (Creative 6 to 8, Psilon home world,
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
