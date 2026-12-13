# Rule tables of Master of Orion II: where they are and what differs between the builds

Status 2026-12-13 (issue #25). Method: own LE parser plus Ghidra 12.1.4 headless (static), one live memory check in the
running 1.31 (DOSBox Staging, headless). By project rule a field meaning counts as *verified* only when seen in the
running game; this file says per item which it is. No game text, graphics or full tables are in this file: only
layouts, offsets, counts and the values of the entries that **differ** between builds (a rule-value exception for
the remake's own tables, see CLAUDE.md).

Reproduce: `py -3 -I original/tools/ruletables.py --root <folder with local/ and original/> locate|diff|live PORT`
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
| `weapons` | 0xd19b / 0x76ff / 0x7803 | 0x177803 | 46 x 28 (1.1: x 24) | +0/+4 two pointer slots (filled at run time: seen in memory), +8 u16 id (0..45), +10 u16 text index, +12 u8 kind (0..5), +13 u8, +14 u16 **space**, +16 u16 **cost**, +18 u16, +20 u16 **min damage**, +22 u16 **max damage**, +24/+25 u8 (copies of min/max or per-size values), +26 u8 **flags**, +27 u8 | 1.1 to 1.30 changes match the community values of three named weapons exactly (section 4); code indexes with `imul 0x1c` (0x3bd40) |
| `hulls` | 0xd916 / 0x7f32 / 0x8036 | 0x178036 | 9 x 36 (1.1: x 43, name inline) | +0 s16 **class defence modifier**, +2 u16 (4, 15, 25, 40, 80, 300, 100, 200, 500: hull cost or similar), +4..+11 two pointer slots (1.1: name text), then 12 u16/s16 stats (70, 60, 8, 10, 10, 2, 5, ... for the Frigate): record 0..5 = Frigate, Destroyer, Cruiser, Battleship, Titan, Doom Star; 6..8 = Star Base, Battle Station, Star Fortress (no stat block in record 8) | names read from the 1.1 inline strings; field meaning of the stats: open |
| `ai_ship_design` | 0xebd0 / 0x91bc / 0x92b0 | 0x1792b0 | 48 x 24 | 8 design tables x 6 hull rows (Frigate..Doom Star), each row 12 s16 columns (-1 = not used, else a percentage-like weight, e.g. 15, 0, 5, 10, 15) | one code user (0x616a5, builds the AI's ship from the row); matches the "AI ship design tables, 8 designs x 6 hull rows" of the community reference (`community-patches.md` section 7) |

Verified live (2026-12-13): in a running 1.31 (`1.31-en` install, headless instance, main menu) **all six tables are in
memory at `VA + 0x21e000` (linear) with every non-zero file byte unchanged** (0 of 459 / 970 / 225 / 455 / 129 / 831
non-zero bytes differ; `ruletables.py live`). The two pointer slots of each weapon record contain run-time pointers
(name and description strings), so the weapon text is not in the EXE. This proves location and that the game does not
modify the values at start; the field meanings are static hypotheses (xrefs plus the community numbers).

### 2.2 In `.LBX` files (data files that carry rule values)

| File / entry | Content | Layout |
|---|---|---|
| `RACESTUF.LBX` entry with 57 bytes (1.1: entry 3, 1.30+: entry 6) | **race pick costs** (signed bytes) | bytes 0..26: 9 stats x 3 levels (Population Growth, Food, Industrial, Scientific Research, Tax, Ship Defense, Ship Offense, Ground Combat, Espionage); 27..30: 4 government options; 31..52: 22 picks in the order Low Gravity, High Gravity, Aquatic, Subterranean, Large HW, Rich HW, **Poor HW (-1)**, Artifacts HW, Cybernetic, Lithovore, Repulsive, Charismatic, Uncreative, Creative, Tolerant, Expert Traders, Telepathic, Lucky, Omniscient, Stealth Ships, Trans Dimensional, Warlord; 53..56: 0. Order anchored by the changed Creative byte (index 44) and by the Poor HW byte that the 56-byte older copy lacks (below) |
| `RACESTUF.LBX` entry with 407 bytes (1.1: entry 4, 1.30+: entry 7) | **stock races**: header u16 13, u16 31, then 13 records x 31 bytes (government, 9 stat levels, 21 on/off picks in the label order) | record 9 is the one that changed (the Psilon, section 4) |
| `RACESTUF.LBX` text entries | pick labels (31 names) and per-language text | not rule data |
| `HERODATA.LBX` entry 0 | **leaders**: header u16 67, u16 59, then 67 records x 59 bytes: +0 name (15 bytes), +15 title, +35 u8 **flag**, +36 u16 **start experience** (60 / 150 / 300 in 1.30+), +40.. | static; the XP meaning matches the community statement (section 4) |
| `PLAYSPEC.LBX` entry 0 (407 B), `CUSTMSTR.LBX` entry 3 (56 B) | **older copies** of the stock-race table (still with the pre-1.3 Psilon) and of the pick-cost table (without the Poor HW slot, with the pre-1.1 food cost -5 instead of -3). Identical in all builds; probably leftovers, **hypothesis**: the game reads `RACESTUF` | compared byte for byte |
| `NDATA.LBX` (1336 B), `FIREPTS.LBX` (7060 B) | binary record tables, not decoded here | identical in every build 1.1 to 1.40b23 |

### 2.3 Not located in this pass

Planet type/size tables (production, maximum population), monsters, random events, difficulty/AI personality
parameters, ship components other than weapons (shields, armour, drives, computers, specials), spy/diplomacy
constants, and the many rule numbers that Watcom compiled into code as immediates (for example the research
clamp, combat order). The data object holds more numeric tables than the six above (the numeric area is 0x4d00 to
0x12c00; unnamed record blocks are around 0x6ee0, 0x7200 and 0x8740); every **difference** in them between builds is
listed in section 5 even where the table is not named, so the comparison of the data object is complete.
Rule differences that live in code immediates are outside this comparison.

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

### 4.3 Hulls (`hulls`, EXE), 1.1 to 1.30: class defence modifier (first field)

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
- 1.1 and 1.30 were not run.

## 8. Open questions

1. Which tech belongs to which `tech_tier_cost` slot and what `tech_flags` +11 means (the flag that 1.3 cleared for 5 ids).
2. Which weapon name belongs to which `weapons` id; the meaning of kinds 0..5 and bytes +13, +18, +24..+27.
3. Meaning of the hull second field and of the 12 hull stats; the evasion meaning of the class defence modifier.
4. The HERODATA flag at +35 (and why 1.31 FR/EN restored it while the official German 1.31 did not).
5. Where planets, monsters, events, difficulty and the other component tables are; which rule values sit in code.
6. The German 1.31 build is a separate compile with identical data; whether its code carries other rule differences
   is open (1.6 MB of code differs, not analysed).
7. Whether the game reads `PLAYSPEC` entry 0 / `CUSTMSTR` entry 3 (older copies) anywhere.

## 9. Findings for README / skill (do not edit them from this task; the main thread merges)

- `original/README.md` / skill `moo2`: rule tables of 1.31 (data object offsets; VA = 0x170000 + offset, 1.40b23 +0x8000):
  tech tier cost 0x5904 (83 x 23, cost u32 at +18, tier u8 at +22), tech flags 0x6079 (212 x 13), buildings 0x6b3d (49 x 19:
  id +4, cost u32 +8, upkeep u16 +12), weapons 0x7803 (46 x 28: id +8, space +14, cost +16, damage +20/+22, flags +26; two
  pointer slots filled at run time), hulls 0x8036 (9 x 36), AI ship design 0x92b0 (8 x 6 rows x 12 words); live memory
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
- Tool: `original/tools/ruletables.py` (`locate`, `diff`, `live`), `original/tools/ghidra/ExportDataRefs.java`.
