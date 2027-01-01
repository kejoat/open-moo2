# Ship design rules (issue #131)

Space, cost and speed of a design, miniaturization, weapon modifiers, the government discount, the automatic refresh of
the six design slots (strategic designs in the default game, equipment refresh with Tactical Combat on), structure
points. Own names; no component names (weapons are `weapon id N`, ship specials `special bit N`, technologies `tech #N`,
hull classes 0..5). The Python model is [`original/tools/ship_design.py`](../../original/tools/ship_design.py), the rule
values are [`data/rules/classic-1.31/design.rules`](../../data/rules/classic-1.31/design.rules) (written by
`original/tools/ship_design_gen.py`, numbers only), the check against the original is
[`original/tools/oracle/check_ship_design.py`](../../original/tools/oracle/check_ship_design.py) (routine oracle,
[`routine-oracle.md`](routine-oracle.md)). Addresses and own names: [`labels.csv`](labels.csv) (`design_*`).

Status: **oracle-verified** = the model equals the original's routine on random worlds (whole template / player / ship
blocks, globals and results compared, 2026-12-15, 1.31 EN; every check also fails with a planted model error);
**live** = seen in the running original (the design screen values of [`rule-tables.md`](rule-tables.md) 2.1e, which the
model reproduces); **static** = read from the code only.

| Area | State |
|---|---|
| Miniaturization level, category, cost / space percent, weapon cost and space, mods, arcs, ammunition | oracle-verified |
| Template: costs, space, totals, hull space, government discount, damper rule, combat speed | oracle-verified, live (5 hull classes) |
| Initial template of a design slot, storing a template into a slot | oracle-verified |
| Strategic designs (default game): build, weapons, specials, update, ships | oracle-verified |
| Equipment refresh (human designs, ships being built), structure points | oracle-verified |
| AI design class choice, availability tests, special exclusion test | oracle-verified |
| The AI's design routine (Tactical Combat on): weights split, wish lists, fighters, missiles, bombs, beams, the per-technology refresh of an AI empire | oracle-verified, live (section 10) |
| Design screen modifier masks per weapon kind, refit price | oracle-verified (section 11) |
| The design screen with every box, the preview of the weapon box, over-full designs | verified live, byte by byte ([`ship-design-screen.md`](ship-design-screen.md) "Editing", #246) |
| The AI's late-game refit cheat | oracle-verified (section 11); live check open, see section 13 |

## 1. Records

**Design record** (99 bytes, six per player at player +0x326, [`formats/save.md`](formats/save.md) part 2): hull class +0x10,
**+0x12 shield type**, +0x13 drive, **+0x14 parsecs per turn**, +0x15 computer, +0x16 armour, +0x17..+0x1B special bits (bit n =
special n, 39 bits), 8 weapon slots of 8 bytes from +0x1C (weapon id s16, count, count again, arc u8, **mods u16**, ammunition u8),
picture +0x5C, owner copy +0x5D, cost u16 +0x5E, combat speed +0x60, stardate x 10 u16 +0x61. (The older notes called +0x12 the
range level and +0x14 the shield; the store routine writes the shield to +0x12 and the parsecs to +0x14.)

**Template** (0x125 bytes): the working copy of the design screen and of the cost routine. Fields (s16 unless noted):
+0x11 shield type, +0x13 shield cost, +0x15 shield space, +0x1B drive, +0x1D parsecs, +0x1F drive cost, +0x21 drive space, +0x25
combat speed, +0x29 armour space (0), +0x2B computer, +0x2D computer cost, +0x2F fuel cell, +0x31 armour, +0x33 armour cost, per weapon
slot (8): id +0x35, count +0x45, arc u8 +0x55, mods +0x5D, cost s32 +0x6D, space s32 +0x8D, ammunition u8 +0xAD; per special
system (8): id +0xB5, cost +0xC5, space +0xD5; hull class +0xE5, picture +0xE7, **hull space s32 +0xE9**, **space used s32 +0xED**,
**total cost s32 +0xF1**, +0xF6 number of weapon slots, +0xF8 number of special systems.

## 2. Miniaturization

The cost of a component is multiplied by a percent that falls with the **miniaturization level of its technology**; the space of a
component by a percent that depends on the level and on the component's **category**.

- **Level** (`tech_level`): 0 for tech 0, for a technology the player may still select (app state 1) and for a bad player number;
  otherwise the number of **successor research fields** of the technology's field that the player has finished: follow the
  `next field` chain of [`research.md`](research.md) from the technology's field; a successor below 0x4B counts when its field state
  is 3 (done) and the walk goes on, otherwise it stops; a repeatable successor (0x4B and above) adds its completion counter and
  ends the walk. A technology without a field (-1) walks a successor that lies before the field table (a value above 0x4B, so the
  level adds a byte 0xFD1 bytes past the start of the player record; stored as table `design.unmapped_next`).
- **Cost percent** by level 0, 1, 2, 3, 4, 5 and up: 100, 75, 55, 40, 30, 25; a positive cost never drops below 1.
- **Space percent** by level 0, 1, 2, 3, 4, 5 and up: category 0 (beams, missiles and bombs) 100, 80, 65, 50, 35, 25; category 1
  (everything else) 100, 80, 70, 60, 50, 40; category 2 never. Rounded to the nearest (`(pct x v + 500) / 1000`, truncating), a
  positive space never drops below 1.
- **Category** (0x6f11c) is decided by the technology's **type byte**, which the program assigns to every technology when a game starts
  (0x5e1e3; the byte is zero in the program file, which is why the first version of this page, checked only against the file
  image, got it wrong): 9 special system, 7 armour, 2 shield, 3 weapon, 8 computer, 5 drive, 4 fuel cell, 1 building; the tables are
  written in this order, so a technology that two tables name keeps the last code (`tech_types` derives the bytes from the rule
  tables; all 212 equal a running game, 2026-12-15). A weapon-type technology is category 2 when it is the technology of
  weapon 28, 29, 30 or 31, otherwise 0 when the first weapon with that technology is a beam, missile or bomb and 1 for the
  others; a special-system technology is category 2 for special bits 2, 11, 14, 27 and 36, otherwise 1; everything else 1.
- The shield space uses category 0 and the **current player's** level (the player whose screen is open); drives, specials and
  weapon costs follow the same player the routine was called for (weapon costs and spaces use the current player).

## 3. Weapons

**Cost** of one slot: base cost of the weapon (+ ammunition for missiles) x special-mod percent / 100, x (100 + arc percent +
ordinary-mod percent) / 100, x count, then the cost percent of the technology's level. **Space** the same with the space columns
and the *space* percents of the mod table, rounded as above, times count, at least 1.

- **Ammunition** (missiles, weapon kind 1): 2 / 5 / 10 / 15 / 20 shots add 10 / 20 / 30 / 35 / 40 to both the base cost and the base
  space (the missile weapons themselves have base 0).
- **Special mods** (one of mod bit 1 and bit 2, bit 1 wins): the table row's percent is added to 100 (heavy mount +100, point
  defence -50). **Ordinary mods** (bits 3..13 and 14): the sum of their percents is added.
- **Arc** (beams only): 25 percent for the extended arcs (arc bits 2 and 4), 50 percent for 360 degrees (bit 0x10), none for forward
  or back.
- The mod table (`design.weapon_mod`) has one cost and one space percent per mod bit; they are equal in 1.31.

## 4. Totals

- **Cost** = hull cost + shield + drive + armour + computer + sum of weapon slots + sum of special systems, then the
  **government discount**: government 0 pays (2 x v + 2) / 3, government 1 pays (v + 2) / 3, others the full price (the current player's government).
  Drive and armour cost 0 in 1.31; a zero computer or shield cost of an installed type is 1; special bit 4's cost and space are fixed (never miniaturized).
- **Space used** = shield + drive (0) + weapons + specials (computers and armour need none). **Hull space** = the hull table value,
  x 125 / 100 when the current player knows tech #89. The cost record routine (`design_cost_of_record`) builds a template without
  the shield (it is only used for the stored cost of a refreshed design).
- A design with special 7 loses its shield. Special systems: the first 8 set bits.
- **Combat speed** = the empty-hull speed minus (used x 100 / hull space) x (empty - full) / 100, not below the full-hull speed; +5 with
  special bit 2 when the global speed flag is set. The stored combat speed of a design is computed with the flag off.

Live check (the design screen of the running original, [`rule-tables.md`](rule-tables.md) 2.1e): one 360 degree beam (weapon id 3) on hull classes
0 / 1 / 2 / 3 / 5 shows cost 35 / 97 / 317 / 757 / 4907 and free space 5 / 35 / 85 / 185 / 985; `tests/test_ship_design.py` reproduces
exactly these numbers from the model and the rule file.

## 5. Design slots

- **Initial template** (opening the design screen for a slot): the slot's hull, weapons and specials with the **best known** drive,
  computer, armour (player), fuel cell (player) and shield (the current player). Missiles and torpedoes with no arc bits get 360 degrees.
- **Store** (BUILD): name trimmed (an empty name keeps the slot's old one), hull, shield (+0x12), drive, computer, armour, special bits,
  weapons (count twice), picture, cost, stardate, combat speed (flag off), parsecs.
- The computer players' design routine fills eight slots of 99 when it knows only a very small weapon; the rest of the hull stays empty (*static*).
- **Parsecs per turn** = the drive table value, +2 with the player's faster-drive flag (player +0x8BC); an owner from number 8 on (no empire): 1 with any drive, 0 without (0x575D6).

Starting designs hold a number of shots for every weapon (5, bombs 10). For weapons other than missiles and bombs it means nothing: a battle sets the shots itself (*read* in our port, 2027-01-01).

## 6. Automatic refresh

The routine behind most technology gains (called from the research gain routine and two other places; not for 0x63, 0xAA, 0xB0, 0xB4 and
the government technologies) refreshes the player's designs:

- **Tactical Combat off (the default game):** the six designs are rebuilt as **strategic designs** (section 7); the picture of each design
  advances by one inside its hull class (8 pictures per class, back to the first; class 5 always 0x2B).
- **Tactical Combat on, human:** the six designs take the best armour and drive (a new drive changes the combat speed by the difference of
  the full-hull speeds, and the parsecs) and their cost is recomputed; ships being built (mode 4 or 6) of an ordinary empire take the same
  drive and armour.
- **Tactical Combat on, AI:** ships being built as above, then the AI designs its five warship classes (hull class k into design slot k, section 10).

Neither does a level of a repeatable field, and a field that closes right after a gain closes after this refresh. Each can change
what a ship costs (original-bugs R198; Remake `fix.design.research_prices`: persons' designs are priced again).

**A new game** starts with its own routine (0x54FBF): the strategic designs, or with Tactical Combat on a scout and four warships of
the AI's design routine, also for the human; see [`new-game-state.md`](new-game-state.md) "Designs".

## 7. Strategic designs (default game)

Design `k` (hull class k) is rebuilt from nothing: hull name, best drive / shield / computer / armour, cost = 3 x hull cost / 2 after the
government discount, **weapons**: the best beam, missile, special weapon and bomb (in that order, each only when the player knows one
and the hull table's count is positive) in consecutive slots, 360 degrees, ammunition 5 (bombs 10), counts from the hull table
(beams x 3 / 2 with tech #89 for players); **special systems**: the best known system of effect kind 1 (to hit), kinds 2 / 7 (damage),
kinds 5 / 7 (missile damage; bit 34 counts as none), bit 13 with tech #81, kinds 3 / 6 (beam defence), kinds 4 / 6 (missile defence) - the largest
effect value wins, the first of equal ones stays. Ships of a player (not monsters) are brought up the same way (drive, parsecs, shield, computer,
armour, weapons) by the ship refresh.

## 8. Structure points

Hull hit points x (100 + armour percent) / 100 + hull hit points, three times with a special bit (27 in a design record, 14 in a ship
record); **Tactical Combat off:** the hull's flat auto-resolve value. For a player the best known armour is used by the hull routine.

## 9. The AI's design routine (Tactical Combat on): class choice

With Tactical Combat on the AI redesigns its five warship classes (hull class = slot) whenever a technology arrives. The first step
(`ai_design_class`) picks the **kind of ship** by one or two rnd(20) rolls; the result 0..6 selects a row of the weights table, 7 means
"no design" (global -1000). The inputs are the empire's **theme byte** (player +0x205: 0, 1, 2, 3 or 100) and four facts:
fighters known (tech #66, #31 or #83), special weapons known (tech #80, #60, #30, #174 or #140), a device of the 12-entry list known
(`design.ai_devices`: a special bit or a weapon) and tech #100 known. The branches are in `ship_design.py`
(`ai_design_class`), checked against the original for every outcome and the random state (the *meaning* of the kinds, e.g. that 1 / 4 are the fighter classes, is a hypothesis from the conditions); in short: themes 0 and 100 roll once
(the plain classes 0 / 3 mostly, 1 or 4 with fighters, 6 with special weapons, 5 with devices, 2 for a roll of 17), theme 1 rolls once
with more weight on 4 / 1 / 2, themes 2 and 3 roll once more at the end (theme 3 only that roll). A **special system may be added**
(`special_legal`) when no special bit already on the design excludes it (every special has an exclusion list of 5 words plus one more
word the test also reads) and, for special bits 13, 20 and 30, when the design has a shield.

## 10. The AI's design routine (Tactical Combat on)

`ship_design_ai.py`; oracle check `check_ship_design_ai.py` (18 checks, 3 seeds x 2,500 worlds, 0 mismatches, `--control` fails) and a
live turn (section 12). The routine builds one design record for a hull class (`ai_design_ship`, 0x616a5):

1. **Kind of ship** 0..7 from section 9. Then two extra rolls: with hull class 5 and tech #174 known, and again with a hull class
   above 3 and tech #30 known, `rnd(4) < 4` (three in four) turns the kind into 6.
2. The 99 bytes are cleared. Picture = `rnd(8) + 8 x hull - 1` (hull class 5: always 0x2B); the name comes from the text archives
   (not modelled; no random numbers are drawn for it, which the live check confirms). Hull class, shield, drive, parsecs, computer
   and armour are the best the empire knows.
3. **Space to spend** = the hull table's space (+ half again with tech #25, which also sets special bit 4), minus the shield's
   space ([`labels.csv`](labels.csv) `design_shield_space`). Kind 7 ("no design") is kind 0 with, when tech #63 is known, special bit 11
   added and its hull-class-0 space subtracted.
4. **Steps.** The row `6 x kind + hull class` of `design.ai_weights` has 12 weights in percent (-1 = skip the step). Each step
   adds `weight x space / 100` (beam steps of columns 9 and 10 add 50 first, i.e. round) to the 16-bit carry, calls its helper with
   the carry as budget and subtracts what the helper used. The carry therefore passes the leftovers on to the next step. The
   bomb step is last and its result is not subtracted.

| Kind | Steps in order (weight column) |
|---|---|
| 0 and 7 | theme list (0), wish list (3), list 7 (1), missiles with ammunition 2 (7), beam variant 2 (8), beam variant 1 (9), bombs (11) |
| 1 | theme list (0), wish list (3), fighters (6), beam variant 2 (8), beam variant 1 (9), bombs (11) |
| 2 | theme list (0), wish list (3), missiles with ammunition 5 (7), beam variant 2 (8), beam variant 1 (9), bombs (11) |
| 3 | theme list (0), wish list (3), list 8 (2), missiles with ammunition 10 (7), beam variant 1 (9), beam variant 0 (10), bombs (11) |
| 4 | theme list (0), wish list (3), fighters (6), beam variant 1 (9), beam variant 0 (10), bombs (11) |
| 5 | theme list (0), the 12-entry device list (5), wish list (3), beam variant 2 (8), beam variant 1 (9), bombs (11) |
| 6 | theme list (0), wish list (3), list 9 (4), beam variant 1 (9), beam variant 2 (8), beam variant 0 (10), bombs (11) |

Helpers (all in `labels.csv`, `ai_design_*`):

- **Wish lists** (0x5fe14; the lists are `design.ai_wish`, 12 lists of (id, kind 0 special system / 1 weapon)): a special system is
  added when its technology is known, no special bit already on the design excludes it ([`section 9`](#9-the-ais-design-routine-tactical-combat-on-class-choice)),
  it is not special 31 for an empire whose byte +0x8BB is set, and its space (miniaturized by the empire's level and the technology's
  category) is less than the budget. A weapon entry adds as many as fit (at most `hull class x 10` of weapon id 0x21, which is
  also never added twice), stacks of 99, arc 0x10, no mods, ammunition byte 1. **Theme list** (0x600bf): the list picked by the
  empire's byte +0x206 (research.md calls +0x205 / +0x206 the research selectors): 0 list 3, 1 list 1, 2 list 0, 3 and 100 list 4, 4 list 2, 5
  list 5, 6 list 6, anything else none. The **wish list** step takes list 11 when the tier of technology kind 0x1A is at least the tier
  of kind 0x15, else list 10.
- **Tier of a technology kind** (0x5f8d1): the highest research tier among the known technologies of that kind; **it always reads
  empire 0's technologies, whatever player it is given** (a quirk kept in the model). The **rival** every step compares with is
  the first empire whose byte +0x24 is 0 (the human in normal games, met or not, or the designer itself: original-bugs Q36); its shield level (0x5f871) and drive enter the beam choice.
- **Fighters** (0x601ac): the first of weapon ids 29, 30 whose technology (tech #83, #31) is known and of which at least one fits, else
  weapon id 31; stacks of 20. The returned space is always priced with weapon id 31, so designs with 29 or 30 can hold more than fits: with 29
  89 of 110 were too full, 117 % on average (*verified (oracle)*, #1032; in 1,550 designs of recorded games neither kind occurs).
  So (without `fix.ai.fighter_space`) ids 29 and 30 (base space 80 and 60) are charged with the 30 of id 31, and the rest is spent a second time on other weapons.
  **Measured in OpenMOO2** (#1032, 2026-12-25, with and without the switch, which charges the real space; designs of kinds 1 and 4 with these
  weapons, equal prices, sides swapped, 800 battles per row, AUTO on both sides, technologies up to the tier):

  | Weapon, tier | Space used: as is / charged right / kinds without fighters | Battles won with the right space | Against a third fleet: as is / charged right |
  |---|---|---|---|
  | 30, 10 | 111 % / 88 % / 88 % | 166 of 800 | 473 / 374 |
  | 29, 14 | 103 % / 78 % / 78 % | 113 of 800 | 584 / 372 |
  | 29, 22 | 101 % / 77 % / 77 % | 127 of 800 | 628 / 469 |

  The number of fighters is the same both ways; the other weapons get 26 to 30 % less space. The ships are not only overfull ones: many
  just fill space that other designs leave empty. How often: in 20 games of 150 turns 0 of 7,227 designs (none of the computer empires knew
  tech #31 or #83), in the same games over 300 turns 58 of 14,476 designs and 32 of 1,534 ships, in three games, first in turn 202.
- **Bombs** (0x608af / 0x60a5d): bomb weapons (kind 3, not flagged 0x80) sorted by tier; the first whose tier plus
  miniaturization level (at most 5) reaches `(2 x tier of kind 0x21 + 2) / 3 + tier of kind 10` is taken, else the highest. Stacks of 99, ammunition byte 10.
- **Missiles** (0x60362 / 0x60779): missile and torpedo weapons known, sorted by tier. Those whose top damage is below the rival's
  shield level + 4 are dropped. Each gets a modifier word from its level (+0x5820 from level 1, +0x400 from level 1 when empire 0 knows a
  technology of kind 0x1C, +0x300 from level 2, +0x2000 from level 2 with tech #59), masked by the weapon's allowed-mod mask
  (`design.weapon_flags` column 3). Difficulty below 2: the highest tier, no mods. Otherwise the best (top damage minus the rival's
  shield) x 10 / space with ammunition 5; then, if fewer than `design.ai_hull_min[hull class]` fit, ammunition is capped at 5 and,
  if still too few, mod bits 0x800 and 0x1000 are dropped one after the other. Stacks of 20.
- **Beams** (0x60b59 / 0x6147f): beam weapons known, sorted by tier; per weapon the modifier words A, B, C are built from the level
  (thresholds are the group column of `design.weapon_mod`) and the expected to-hit figure of the empire against the rival
  (computer attack + a signed byte of the empire - the rival's drive speed x 5 + a signed byte of the rival, or a fixed value for a
  human empire). Three variants come out: variant 0 (the "favourite" beam of 0x56a78, mods with bit 2), variant 1 (best figure per space
  with no mod, its modifier word B; doubled for weapons flagged 0x10 when the empire's byte +0x206 is 1) and variant 2 (best figure with
  mods 2 and 1.5 x damage). The third variant does not ask whether the weapon takes the mount (original-bugs Q34). Difficulty below 2 simply takes the highest tier for variants 1 and the highest with the allowed-mod
  bits for 0 and 2. Then three `rnd(100)` draws decide the arcs from the number of arc-like mod bits and `(20 - tier of kind 0x12) x
  hull class`: arc 1 by default, 0x10 or 2 for variant 0, 2 for variants 1 and 2. Stacks of 99. The helper's return value has stack
  leftovers in its upper 16 bits, which the 16-bit carry discards.
- **Flag bytes of the weapon table** (`design.weapon_flags` columns 1 and 2) enter the figures as multipliers (A bit 0x20: x 3/2,
  bit 4: x 5/4, bit 0x10: x 2 for theme 1; B bit 4: x 5/4, bit 2: x 2; B bit 1: no shield deduction); which weapon has which bit follows from the table, a name for them is not known.

**Per-technology refresh of an AI empire** (0x57112 with Tactical Combat on, an empire that is not human): the ships being built
take the best drive and armour (section 6), then the five classes are designed anew (hull class k into design slot k).

## 11. Design screen rules and refit

- **Modifier bits** (0x6678c): the screen lets a bit be toggled only when it belongs to the selected weapon's kind: beams bits
  1..8, missiles bits 9..13, torpedoes bits 5, 8, 10, 13 and 14, other kinds none; with no weapon slot selected nothing.
- **Previews** (0x66810, 0x66870; oracle-verified, 1,500+ cases per seed, `--control` fails): both return the space of ONE weapon
  (count 1) of the selected list entry, used by the tooltip of a modifier button. 0x66810 takes the screen's current modifier word
  and ammunition and replaces the arc by the single arc bit `1 << bit`; 0x66870 takes the screen's arc and ammunition and the 15
  modifier flags (a flag counts as set only when its word is exactly 1) plus the bit. With no weapon selected both return 0. The
  tooltip text of a button whose status byte is "preview" shows `space used + preview - hull space` (the design's space after the
  change counted against the hull). Other status bytes of a modifier button (set by 0x6908a, one byte per bit 1..14) select
  other tooltip texts: not applicable to the weapon (bit not in the weapon's own mask), technology count too low (compared with a
  per-bit table byte), bit 13 only when a table byte of the weapon is 1 and the empire knows the technology that unlocks it.
- **Over-full design** (verified live 2026-12-15, 1.31 EN, headless): nothing clamps a template. The screen shows the signed
  space available (a negative number such as -15 is displayed) and **creates its BUILD button only when hull space >= space
  used** (0x69e62; the button greys out; exactly full = 0 available keeps it). Weapon count increases (0x6be83, repeat variant
  0x6ac72) first test `space of one more weapon + space used <= hull space` and silently do nothing otherwise, so counts
  never make a design over-full. It can start over-full (the initial template takes the best known parts of a slot's old design,
  section 5) and become so through a smaller hull, a shield, a computer or a special system: those boxes do not refuse for space (#246). The combat speed shown follows the used share (section 4): the empty-hull value falls with the
  share and stops at the full-hull value, so an over-full or exactly full design shows the full-hull speed (live: 14 at 15 of 25
  used, 10 at 25 and at 40; the beam defense line shown changed from +70 to +50 with it, i.e. 5 x combat speed, two points).
  `ship_design_ai.build_button_exists` and `count_increment_fits` restate the two tests.
- **Refit** (the REFIT button of the build list, 0xb2190; the button exists only with Tactical Combat on): the ship takes the owner's
  design in design slot 5 (mode 4, built), and its cost field becomes the price: the larger of a quarter of the hull's cost (truncated,
  no government discount) and twice (cost of the new design - cost field of the old one). Oracle-verified by running the middle of the
  routine, and live (#246: 5 and 34). The design screen itself shows another number, with half the hull's cost after the discount as the
  minimum ([`ship-design-screen.md`](ship-design-screen.md) "Refits").
- **The AI's late-game refit cheat** (0xd5e19, called once per AI empire in the colony planner, issue #122; oracle-verified, 3 seeds x
  2,500 worlds, whole queue block, ship table, player table and random state equal; `--control` fails):
  `ship_design_ai.ai_ship_upgrade_cheat` (the one model; `ai_planner.upgrade_cheat` only wraps it and supplies the class 5 design). It acts only when the stardate (x10) is above 0x88DB and the empire's waiting-ship queue
  (block of 0xBBA bytes per empire: s16 count, then 6-byte entries: ship index and two words) is not empty. Random numbers in order:
  `rnd(900)` against `2 x (table[difficulty] + the last entry's 32-bit value from its second word)` (table `design.ai_refit_chance`,
  difficulty 0..4 = 2, 10, 35, 50, 115); then, only when the empire has at least two colonies, `rnd(total population)` must exceed 8.
  When both pass, **one** ship is handled: the entries are walked from the last one; an entry is skipped when a human ship arrives
  at the ship's destination star within 3 turns (the en-route table) or when any other empire is present at that star (star byte +0x38
  with the own bit cleared). The first ship that qualifies takes the empire's current design of its hull class (hull class 0..4: the
  99-byte design record is copied over the ship's first bytes; class 5 and above: a new class 5 design from the AI routine of section 10,
  then the hull's name copied again), its entry is removed from the queue and the walk ends. It costs nothing and takes no time.

## 12. Live check (2026-12-15, 1.31 EN, headless, instance 4)

`original/tools/turncmp/design_live.py` patches the three call sites of the refresh routine in the running game with stubs that
copy the player table and the globals before and after the call, sets Tactical Combat on (the start save has it off), pokes
one AI's research counter so that it gains a technology at the turn end, and ends the turn. `compare` runs the model on the "before" copy.
Results: AI empire 1 (few technologies, difficulty 0) and AI empire 2 (most technologies, difficulty 3): all five new design records
(bytes 0x10..0x62; the names come from the text archives) and the random state **equal**, so drawing the names takes no random numbers.
The live run found a real error of the first version of this page: the technology **type bytes** (section 2) exist only in a running
game; with the file image's zeros the oracle had a wrong miniaturization category (the fighter of weapon id 31 was priced at 80
percent of its space). Fixed and the whole check rerun with the types poked.

## 13. Open (stays in #131)

The meaning of the weapon flag bytes and of the research selector bytes (+0x205, +0x206) for a player, the exact use of the
waiting-ship queue's second and third words by the code that fills it (the cheat only reads them), a live turn check of the refit
cheat, and the names the original builds (text archives). The preview and over-full rules above are verified; the tooltip texts
themselves are not recorded (game text).

## C++ port (issue #148)

`sim/ship_design.hpp` (`ShipDesign`; sources `ship_design.cpp`, `ship_design_ai.cpp`) ports both models (`ship_design.py`, `ship_design_ai.py`):
miniaturization, weapon cost and space, the template, the six design slots, strategic designs, structure points, the automatic
refresh, the AI's class choice and design routine, the screen previews, the BUILD button test, the count limit, the refit price and
the AI's late-game refit. Pure integer code on the original's record layout as bytes (players, ships, one design record, one
0x125-byte template, the refit queue, stars and human arrivals); the numbers are `design.rules` and the research chain of
`research.rules` (`sim/design_rules.hpp`, loaded into `content::GameRules::design`). Hull names are passed in by the caller (the
player's own texts). Parity: `original/tools/ship_design_unit_cases.py` writes `tests/sim/ship_design_cases.inc` (100 invented worlds,
4500 operations with the model's result, list, changed bytes and random state), replayed by `tests/sim/ship_design_test.cpp` with
negative controls on the rule values; a read outside a table is counted as a fault and fails the case. Data-gated:
`original/tools/ship_design_save_cases.py` + `tests/sim/ship_design_save_parity_test.cpp` run six stages (strategic designs, ship
refresh, equipment refresh, the AI routine, templates of every slot, structure points) on real saves; *verified 2026-12-15*: 124 saves,
744 stages equal. The refit queue is not in a save, so the AI refit is only covered by the generated cases.
