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
| The AI's own design routine (Tactical Combat on), validity rules of the screen, refits | open, see section 9 |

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
- **Category**: the technology kind 3 (a weapon) is category 2 when it is the technology of weapon 28, 29, 30 or 31, otherwise 0 when the
  first weapon with that technology is a beam, missile or bomb and 1 for the others; kind 9 (a special system) is category 2 for
  special bits 2, 11, 14, 27 and 36, otherwise 1; everything else 1.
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
- **Parsecs per turn** = the drive table value, +2 with the player's faster-drive flag (player +0x8BC).

## 6. Automatic refresh

The routine behind every technology gain (called from the research gain routine and two other places) refreshes the player's designs:

- **Tactical Combat off (the default game):** the six designs are rebuilt as **strategic designs** (section 7); the picture of each design
  advances by one inside its hull class (8 pictures per class, back to the first; class 5 always 0x2B).
- **Tactical Combat on, human:** the six designs take the best armour and drive (a new drive changes the combat speed by the difference of
  the full-hull speeds, and the parsecs) and their cost is recomputed; ships being built (mode 4 or 6) of an ordinary empire take the same
  drive and armour.
- **Tactical Combat on, AI:** ships being built as above, then the AI designs its five warship classes (open).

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

## 9. Open (stays in #131)

The AI's own design routine (class choice, weights table `design.ai_weights`, beam / missile / bomb / special choices, names), the
design screen's validity rules (which mods fit which weapon kind, special exclusion groups, the size error), refit rules and costs,
the AI's late-game upgrade cheat. Their rule values are already in `design.rules` (`design.ai_weights`, `design.ai_devices`,
the `exclusion` columns of `design.special`).
