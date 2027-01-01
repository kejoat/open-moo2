# Combat rules of MOO2 1.31 (issue #71)

Reverse engineered 2026-12-14 from the 1.31 `ORION2.EXE` (Ghidra project `moo2_v131`; English install `1.31-en`).
Every rule below is written in own words from the code; component names are left out on purpose (the game takes them
from the player's data): weapons are named by their **weapon id** (record of the weapon table, `rule-tables.md` 2.1),
ship specials by their **special bit** (bit n of a ship's special bit field = record n of the specials table),
weapon modifiers by their **modifier bit** (bit n = record n of the weapon modifier table). Addresses and own names:
[`labels.csv`](labels.csv) (`combat_*`, `autocombat_*`).

**Model and verification.** [`original/tools/combat.py`](../../original/tools/combat.py) ports each routine;
[`original/tools/oracle/check_combat.py`](../../original/tools/oracle/check_combat.py) runs the original routine in the
routine oracle ([`routine-oracle.md`](routine-oracle.md)) on random states and compares the return value, **every byte**
of the ship, missile, player, leader and auto-resolve blocks and the random number state. Routines outside a check
(grid geometry, tech and leader lookups, animations, the colony tables) are replaced by the same small stand-in in both;
the second batch of #82 (the last six rows below) also checks the planet slot's damage with the colony reaction replaced.
Status of each section: **oracle-verified** (bit-exact against the original routine; a model of the code, not yet seen in
a played battle) or **static** (read from the code only, hypothesis).

| Check (`--only`) | Original routines | Cases (2026-12-14, `-n 10000`) | Mismatches |
|---|---|---|---|
| `tables` | range to-hit, range damage, crew tables | 3 tables | 0 |
| `distance`, `facing` | 0x134637 grid distance, 0x39de0 facing | 10,000 + 410 | 0 |
| `range_to_hit`, `beam_modifiers` | 0x39406, 0x39434 | 10,000 each | 0 |
| `shield_strength`, `speed` | 0x494a8, 0x4528f | 10,000 each | 0 |
| `ship_damage` | 0x39985 with 0x36810, 0x35251, 0x36b64, 0x3897a, 0x366af, 0x3afb3, 0x4528f, 0x494a8, 0xfe92d | 10,000 | 0 |
| `beam_fire` | 0x394f7 (with the real ship damage) | 10,000 | 0 |
| `bonuses`, `initiative` | 0x366dd, 0x35d0d, 0x42de8 (with 0x36a63, 0x36139, 0x36266, 0x35c7f and the leader skills), 0x42e66 | 10,000 each | 0 |
| `missiles` | 0x3cd21, 0x3dfe0, 0x3df8d, 0x3e095 (with 0x35eae) | 10,000 | 0 |
| `missile_hit`, `missile_volley` | 0x3a0b9, 0x3d2df (missiles and torpedoes at ships) | 10,000 each | 0 |
| `turn_effects`, `missile_killer` | 0x4a790, 0x4a4e4, 0x4a5ce, 0x3b627, 0xaba09 | 10,000 each | 0 |
| `auto_resolve` | 0x41e88, 0x41f20, 0x40c2a, 0x4221f, 0x41f80, 0x4215c, 0x420c0 | 10,000 | 0 |
| `retreat` | 0x42a61, 0x45964 (with 0x4588c) | 10,000 | 0 |
| `auto_rounds` (#82) | the auto-resolve round loop 0x40410..0x40648 of 0x40148 (run in the middle of the routine, with the real target, damage and four volley routines) and the colony damage step 0x423f6 | 10,000 | 0 |
| `planet` (#82) | 0x3a3c3 (hit on the planet slot), 0x3a6ca (a weapon slot's shots at it) | 10,000 | 0 |
| `point_defence` (#82) | 0x36c9c, 0x36ed1, 0x37173 | 10,000 | 0 |
| `turn_start` (#82) | 0x42b70 (with the real retreat 0x45964 and speed 0x4528f) | 10,000 | 0 |
| `energy` (#82) | 0x3b077 (with the real beam modifiers, facing, ship damage, dead test) | 10,000 | 0 |
| `load_side` (#82) | 0x416cf (auto-resolve loader), 0x42371 (colony hit points) | 10,000 | 0 |
| `leaders` (#89) | 0x40034 (fleet leader skill maxima) with 0x3677d, 0x35f4d, 0x3607a, 0x367ae, 0x367df | 10,000 | 0 |
| `special_weapons` (#89) | 0x3a82f (special weapon dispatch, effects off) with 0xac136, 0xacf83, 0xad98a, 0xad3ca, 0xaba09, 0x3b627, 0x39985, 0x4528f; 0x4213b (auto-resolve weapon 38) | 10,000 | 0 |
| `fighters` (#89) | 0x3ac20 (fighter bombs), 0x3ad57 (fighter beams at a ship or a stack) with 0x3df8d, 0x3dfe0, 0x39985, 0x3a0b9 | 10,000 | 0 |
| `troops`, `setup`, `round`, `board` (#105) | 0xec15c (with 0xdc323, 0xdc416, 0xdc449), 0xec3ce, 0xec4fe, 0xec767: the ground fight (section 7c) | 10,000 each | 0 |
| `capture`, `raid` (#105) | 0x37da8 (boarding by a capture stack), 0x37308 (a raid) with the fleet leader bonuses 0x35fda / 0x360aa (0x36036, 0x36106), 0x35cad, 0x384a8, 0x35251, 0x3897a, 0xfe92d and the ground routines; texts, sounds, the hand-over 0x38312 and the destruction 0x39e15 are stand-ins | 10,000 each | 0 |
| `launch`, `move` (#105 part 4b) | 0x3c892 (launch a stack, with 0x3d21d, 0x3cc9c, 0x3cd21), 0x3ceb7 (stack flight, with 0x3bbf6, 0x3bccd, 0x3bb3d): section 7e | 10,000 each | 0 |
| `retarget`, `kill`, `coords` (#105 part 4b) | 0x3ddd8 (new target of a stack, with 0x3a142), 0x3bc80 (stack removal, with the real retarget), 0x3bf72 (formation points) | 10,000 each | 0 |
| `strategic` (#105 part 4b, #119) | the whole 0x40148 including the round loop with its real volley routines and, since #119, the real officer / ship removal / Antaran counter / net presence routines (section 7f, 7g, `check_strategic.py`) | 3,000 | 0 |
| `sphere` (#105 part 4b) | the spherical weapon effect 0xade18 with effects off, picture header a stand-in (section 7d, `check_sphere.py`) | 10,000 | 0 |
| `tech`, `structure`, `antaran`, `net`, `officers`, `shipkill` (#119, `check_callees.py`) | the nine tech lookups 0x56b26 .. 0x5eb39 and 0x56d3a with the real EXE tables, the monster branch of 0x58387, 0x646f9 / 0x6474b, 0x79cf9, 0x944a3 / 0x941c6, 0xa163a (section 7g); `strategic` now runs them for real | 3,000 each | 0 |

The rows of #82 were run 2026-12-15 (`-n 10000`, one seed). Every check also ran with deliberate mistakes in the model
(constants shifted by one, a branch swapped, a quirk removed): each was caught, so a zero is not an empty comparison.
Integer rules everywhere: fields are 16-bit and wrap; divisions truncate toward zero (C `IDIV`); "1..100" is the game's
`rnd(100)` ([`rng.md`](rng.md)), so "rnd(100) < 30" is a 29 % chance and "rnd(100) <= 30" 30 %.

## 1. Battle state

**Combat ship record** (0x139 bytes, array behind the pointer at 0x18a864, count in the s16 at 0x1918c0; slot 0 is the
planet/colony). Own field names as in `combat.py`: +0x20 owner (side; values above 8 are the non-player sides), +0x21/+0x22
grid x/y, +0x24 removed (5 = retreated), +0x25 hull class, +0x26 shield type, +0x27 shield strength, +0x29 s16[4] shield
points per facing, +0x31 drive (0 = immobile base or planet), +0x32 computer, +0x33 armour type, +0x34 beam attack,
+0x36 beam defence, +0x38 missile defence, +0x3a base speed, +0x3b speed, +0x3d moves left, +0x40 cloak state,
+0x42 ship this one holds with slowing beams, +0x43 web damage, +0x45 stored energy, +0x4a held in stasis by (0xff = no),
+0x4b retreat flag, +0x4c u8[5] installed special bits, +0x52 8 weapon slots of 11 bytes (id s16, count, arc, modifier
bits u16, ammunition s16, state, shots left, fired), +0xaa structure, +0xac crew level, +0xad leader, +0xaf marines
(0xff = none), +0xb0 departed, +0xb2 u8[5] damaged special bits, +0xc0 structure damage, +0xc2 armour points,
+0xca/+0xcc drive/computer system maximum, +0x100 drive points, +0x102 computer points, +0x104 s16[8] weapon slot points,
+0x114 s16[8] points per weapon unit, +0x124 s16[8] special slot points, +0x134 shield system points, +0x136 vortex
turn counter, +0x137 held by vortex of (0xff = no). A special "works" when its installed bit is set and its damaged bit
clear (0x4b0d3).

**Missile/fighter stack** (0x1a bytes, 300 records behind 0x18ab14): +0 weapon id, +2 owner, +4 launching ship, +6
target, +8 target is a stack, +9/+0xb position, +0xd partial damage, +0xf units in the stack, +0x11 modifier bits,
+0x13 distance travelled, +0x17 fighter shots, +0x19 state (1 = flying).

**Globals:** s16 per player ordnance damage percent at 0x191224 (100 = no ordnance tech), nebula flag 0x1918ca,
attacker/defender side 0x1918ac/0x19188e, colony in the battle 0x191878 (-1 = none).

## 2. Distance and range bands (oracle-verified)

- Grid distance = larger axis difference + half the smaller (truncated). A **range band** = (distance + 2) / 3 between
  the nearest squares of the two ships (big ships cover more squares): band 0 = same square, band 1 = 1..3 squares,
  band 2 = 4..6 and so on.
- Shield facing hit = relative bearing of the attacker: 316..45 degrees facing 0 (front), 46..135 facing 3, 136..225
  facing 2 (rear), 226..315 facing 1.

## 3. Beam attack, defence, initiative (oracle-verified)

- **Beam attack** = crew attack (level 0..4: 0, 15, 30, 50, 75) + computer bonus (computer table +20, only while the
  computer system has points) + 50 with special 5 + side attack bonus + racial attack (player record +0x8a6, sides 0..7).
- **Side attack bonus:** a ship of the side without a drive and hull class 3 gives +10, class 4 +20 (the last such base
  found counts; class 2 gives 0); + the best weapons skill of the side's leaders; against a non-player side (attacker or
  defender above 8) also the best lore skill and +20 if any ship of the side has special 28.
- **Leader skills:** normal skill (level + 1) x 5, improved skill (level + 1) x 15 / 2, level at most 5 (helm: leader
  +0x2a bits 0x40/0x80, weapons +0x2b bits 0x40/0x80, lore +0x2a 0x10/0x20, pilot +0x2a 0x04/0x08).
- **Beam defence** = 5 x speed (-20 when the speed is 0) + crew defence (0, 15, 30, 50, 75) + own specials (cloak state 1:
  +80; special 17: +100; special 18: +50) + best helm skill of the side + racial defence (player +0x8a5; only ships with a
  drive, sides 0..7). The side-wide base bonus is coded here too but always 0.
- **Missile defence** = half the crew defence (7, 15, 25, 37) + jammer (special 38: 130, else 21: 100, else 9: 70; only
  the best one) + special 17: +50, special 18: +25 + half the best helm skill + 70 if any ship of the side has special 38
  + racial defence. The ship's own jammer and the side-wide 70 do not add up: only the larger counts. No speed term.
- All three values are recomputed for every present ship by 0x42de8.
- **Initiative** = speed + beam attack / 10 (truncated). Ships act in falling initiative; the sort comparator has no
  tie-break (equal values keep whatever order the sort routine leaves).

## 4. A beam shot (oracle-verified)

One call fires all shots of one weapon slot (`combat_beam_fire`):

1. Weapon flags (weapon table +18) add modifier bits: flag 0x100 adds 0x40, 0x200 adds 0x100, 0x40 adds 0x10.
2. **To-hit change** = range table [band] (0, 0, -10, -20, -30, -40, -55, -70, -85 for bands 0..8); modifier 2 (the
   long-range mount) halves the band first, modifier 4 (the defence mount) doubles it (at most 8), special 25 divides it
   by 3; weapon flag 2 doubles the penalty; modifier 4 then adds +25.
3. **Damage percent** = 100 + range damage table [band] (0, 0, -10, -20, -30, -40, -50, -60, -65; not with modifier 0x20
   or weapon flag 4) + 50 with special 15 + 50 with modifier 2 - 50 with modifier 4.
4. **Attack difference** = attacker beam attack - target beam defence (or the stack's defence, section 7); modifier
   0x80 = three shots at -20, modifier 0x10 +25.
5. **Damage range:** factor = ordnance percent of the attacker's side - 100 + damage percent; minimum = (factor x weapon
   minimum + 50) / 100, at least 1; maximum = (factor x weapon maximum + 50) / 100, at least the minimum.
6. **Threshold** = 40 - to-hit change, at most 95 (no lower limit).
7. Per shot: roll 1..100 (weapon flag 0x400: always 100); a roll above 95 becomes 100, else roll + attack difference,
   at most 100. Special 8 on the target: rnd(100) <= 30 turns the shot into a miss (also tested, by mistake, on the ship
   record with the stack's index when the target is a stack). **Hit when roll >= threshold.**
8. **Damage** = minimum + (maximum - minimum + 1) x (roll - threshold) / (100 - threshold), at most the maximum. So a
   capped roll of 100 always does the maximum.
9. At a ship: the planet slot takes half; special 26 on the target reflects the hit when rnd(damage + 15) > damage
   (chance 15 / (damage + 15)); modifier 0x100 applies the full damage to all four facings, else to the facing hit.
   The attacker's special 32 (damage x 2) and special 1 (armour bypass) are read again before every hit.

## 5. Damage to a ship (oracle-verified)

`combat_ship_damage` for one hit of damage D at facing F:

1. Special 10 (energy store): max(1, D / 4) is taken off and stored (+0x45, s16, wraps).
2. Special 7: D = D / 4.
3. Shields (shield type > 0 and shield system points > 0): modifier 0x40 (shield piercing) skips them unless the target
   has special 13; otherwise D -= shield level (shield table +32: 1, 3, 5, 7, 10), and 3 more with special 13 (in a
   nebula only with special 13). D at least 0. Then the facing's shield points take D up to their current value; only
   the rest goes on.
4. Weapon flag 1: D = 0. Weapon flag 0x10: marines on board lose D / 5 (not with special 7). Attacker special 32: D x 2.
5. Armour bypass = attacker special 1, or modifier 8 unless the target has special 14 or armour type 6. Weapon flag 8
   (the internal-systems weapon): a monster target (owner 10 and above) takes D / 4.
6. Weapon flag 0x20: the structure damage grows by D / 2, and by D / 2 again when still below the structure (a double
   add), and D / 2 is reported on top.
7. Then D is spent in parts: each part goes where `combat_select_internal` points (rnd(100) first):
   - modifier 0x2000 on a missile (drive first): the drive;
   - armour while it has points (not in the bypass pass, not for weapon flag 8);
   - else internal systems with chance space x 100 / (structure left + space) (100 with weapon flag 8, at most 25 for
     monsters, owner 10 and above); space = half the drive points + computer + weapon + special + shield system points;
   - else the structure.
   A system is drawn by weight (drive, computer, weapon slots, special slots, shield; weapons and shield x 3 with the
   attacker's special 1). A weapon slot loses whole units (points per unit +0x114); its count is recomputed and ships it
   held (stasis weapon 0x20, vortex weapon 0x25) beyond the new count are released. The shield system at 0 points clears
   all facings; the drive's loss recomputes the speed and overflows into the structure; a special slot below 0 points
   marks its special damaged. Each point a part absorbs kills a marine with 1 % (rnd(100) <= 1).
8. End of a ship (0x3897a): structure damage >= structure = destroyed (code 4 with special 24); a player ship without drive
   points (and with a drive) = code 3.

## 6. Shields, speed, turn effects (oracle-verified)

- **Shield strength per facing** = (hull class + 1, + 2 instead from class 5) x level x 5; 0 in a nebula without special
  13; x 3 / 2 with special 20.
- **Recharge** at each turn change: 30 % of the strength (100 % with special 30), handed out one point at a time to the
  facings below the strength, in facing order; not in stasis, not with the shield system at 0.
- **Speed:** base speed (+5 with special 2) scaled by the drive points: ships of owners below 10 full at full points down to 0
  at half points, monsters linear; +4 with the player's fast-ship trait (player +0x8bc). Slowing beams (weapon
  0x27) aimed at the ship by working ships: with B beams and hull class C, speed - B x speed / (C + 1), at least 1;
  **C + 1 beams stop it**. Speed 0 clears a retreat order.
- **Vortex (weapon 0x25):** a hit sets the victim's counter to 1; at the end of each of the victim's side's turns it
  counts up and the ship is destroyed at 3, i.e. two turns after the hit (not while in stasis).
- **Web (field +0x43):** after the first turn of the **other** side in the round the full value hits all four facings as normal
  damage, then fades by 5 (the order of a round: [`tactical-ai.md`](tactical-ai.md) "The round loop"; the calls at 0x48C4C and 0x48C85, read
  again 2026-12-28).
- **Start of a ship's turn** (0x42b70, oracle-verified 2026-12-15): the boarding flag (+0x48) and +0x49 are cleared (a
  ship being boarded is marked by the routine at 0x388e7). A ship with an ordered retreat (+0x4b = 1) leaves now
  (section 8; in a network game the routine first waits for the opponent). A departed ship gets 0 movement, cloak state
  2 and 0 shots. Otherwise: speed and movement points = the current speed; cloak state 2 becomes 3 and 6 becomes 7;
  per weapon slot the shots are the slot's count, except for weapon 0x20 slots: the number H of ships this ship holds
  in stasis is shared out slot by slot (a slot with fewer units than H is switched off and H drops by its units; **every** slot with at
  least the H that is left then keeps count minus the number of boarders, for such a slot takes nothing from H); a slot not switched off (state 0xFF) is switched
  on (state 1); special 16 lets kind-0 slots fire again and special 12 kind-1 slots (fired flag 2 unless it is 1); a
  kind-2 weapon (torpedo) with stored ammunition uses up one.

## 7. Missiles, fighters, point defence (oracle-verified unless marked)

- **Speed** of a stack: weapons 14..17: 12; 18, 19: 20; 20 and 40: 24; fighters 28: 6, 29: 8, 30: 8, 31: 10 (+4 each with
  the fast-ship trait); missiles and fighters (not torpedoes) + 2 per drive level above the first; modifier 0x1000 +4.
- **Defence against beams** = 5 x speed computed **without** modifiers (the +4 of modifier 0x1000 does not count) +
  weapon 14: -10, 15: +15, 16: +40, 17: +70; fighters (kind 4): + best pilot skill + racial defence.
- **Hit points of one unit:** weapons 14..17: 4, 8, 12, 16; 18..20 and 40: 5; fighters (best armour bonus + 100) x k / 200
  with k = 6, 10, 8, 4 for 28..31; modifier 0x800 doubles.
  The help text of that modification names other hit numbers than the code, which doubles the unit's points (*read*, 2027-01-01).
- **Beam hits on a stack:** one shot destroys at most one unit; damage below a unit's points stays as partial damage and
  adds to the next shot. (A unit with 0 hit points would hang this loop; not reachable with armour.) The units hit leave
  the stack in the **animation** of the beams, so only with the combat effects on ([`tactical-ai.md`](tactical-ai.md) 14,
  [`original-bugs.md`](original-bugs.md) Q17).
- **Fighter attack** = side attack bonus + best computer + racial attack + best pilot + 50.
- **Volley at a ship** (`combat_resolve_missile`, missiles and torpedoes):
  1. Target special 19: every unit is removed with rnd(100) < 50 (49 %) while the stack is counted, so the stack shrinks
     during the count and fewer than half go.
  2. The target's point-defence fire (0x36c9c, below).
  3. Modifier 0x200: units x 4 (after step 1).
  4. **Evasion** = target missile defence - scanner of the launcher (player sides: 70, 40 or 20 by the three scanner
     techs at player +0x1b7, +0x18b, +0x1cc, else 0; non-player sides 40), at least 0, halved with modifier 0x400;
     weapon 40 is never evaded.
  5. **Damage per warhead** = ordnance percent (+50 with modifier 0x4000) x weapon maximum / 100 (truncated); weapon 20
     loses (max(0, speed x 20 - 20 - f) / 20) x 5 and weapon 40 (max(0, 9980 - f) / 20) x 15, f = stack field
     +0x13, the flight points left (section 7e): they grow weaker with the way flown; both not with modifier 0x20; a result <= 0 empties the stack; the planet slot takes half from kind 2.
  6. Per warhead: roll 1..100; target special 8: rnd(100) < 30 (29 %) misses; cloaked target (state 1): rnd(100) < 50
     (49 %) misses; **hit when roll > evasion**, applied like a beam hit with no weapon flags (all four facings with
     modifier 0x100; modifier 0x2000 sends it to the drive first).
- **Anti-missile weapon (0x21):** every remaining shot of the slot uses one shot and one ammunition and kills one unit
  when rnd(100) < 71 - (range + 2) x 10 / 3 (range in 3-square units): 64, 60, 57, 54, 50, 47, 44 % at 0..6.
- **Point defence at a stack** (0x36c9c, oracle-verified 2026-12-15): the target ship fires at the stack unless its weapon
  is of kind 2, the stack is empty or the ship cannot damage it. The slot states are saved and set to "off"; slots are
  walked in order while the stack lives: a slot fires when it holds a kind-0 weapon with modifier bit 4 (defence
  mount), or weapon 0x21 (anti-missile), or the sphere weapon 13 when it passes the safety test, had a state, and the
  target position is a multiple of 20 that equals the ship's own grid cell times 20. All states are restored at the end.
- **Defensive fire at a moving ship** (0x36ed1): when ship M moves from (x1, y1) to (x2, y2) every other ship of another
  side that is present, not cloaked (states 1, 4) and has a defence range byte (+0xb1) above 0 may fire once: if the
  mover starts at range R1 (at least 1) of at most 8 and ends no closer (R1 <= R2), the chance is (9 - R1) x 100 /
  (9 - (range byte + 2) / 3) per cent (rnd(100) <= chance). The shooter's usable slots (kind 0, not modifier bits 2 or 4,
  state not off, expected damage at that range above 0) are switched on, the rest off, the weapons fire once, then the
  shooter's range byte is recomputed and the states restored. A dead mover ends the loop; a cloaked-4 mover is ignored.
- **Defence range of a ship** (0x37173): 24 if it has a kind-0 slot without modifier bits 2 or 4 that still has shots
  (else -1); lowered, over every present enemy, to (turns the enemy needs to reach this ship's cell - the enemy's
  current speed), at least 1. The byte is compared without its sign: the -1 of a ship without such a slot is 255, which is above 0. Such a ship never
  fires (its chance is negative), but it uses up a random number for every step at which it could.
- **Energy store discharge** (0x3b077, oracle-verified): the stored energy E (field +0x45) is released as one hit:
  damage = (E x (ordnance percent - 100 + the beam damage percent of a shot with weapon 3 at the current range band) +
  50) / 100; against a target with special 8 the hit does nothing with 70 % (rnd(100) > 30); halved on the planet
  slot. The hit is a normal ship damage with the **attacker's** specials 1 (armour bypass) and 32 passed on; a dead
  target is removed; E is cleared.
- The animation of a shot has no rules of its own but the ones of [`tactical-ai.md`](tactical-ai.md) 9, 10 and 14; fighter launch and movement: section 7e.

## 7a. Damage to the planet slot (oracle-verified 2026-12-15)

Ship slot 0 stands for the planet; its fields are reused: shield facings 0 and 1 hold the colony's **barrier** and
**shield**, the structure field is a running total of colony damage points, field +0x26 a shield type (0x17 stops
biological attacks). One hit (0x3a3c3, damage, weapon flags):

- **Weapon flag 0x80 (biological):** the hit is halved if the defender player's byte +0x182 is 3, else quartered if byte
  +0x1d8 is 3; then it hits with probability damage per cent (rnd(100) <= damage) and then counts as **1 point** of colony
  damage (a colony damage record is handed to the colony routine at 0xdd2f2 when the global at 0x1918f6 is set and a colony takes part).
  Planet shield type 0x17 stops it.
- **Other weapons:** special 7 on the planet slot quarters the hit and takes one more. With colony defences standing
  (mask of four kinds from the colony record, 0x3a142) the hit minus the **barrier** (facing 0) goes to the structure
  total, otherwise the hit minus the **shield** (facing 1) goes to the colony itself. Weapon flag 8 stops both, flag 0x20
  doubles both. The structure total grows by that damage; for every (armour bonus of the planet owner's best armour +
  100) points the colony **loses a defence kind** (0x3a19e: a random pick of the buildings 26, 27, 42, 47 still standing,
  one draw each; the planet slot loses the weapons of that kind: missiles and torpedoes, beams, special weapons, fighters)
  and the total keeps the remainder. Damage to the colony
  adds to a second total (field +0xaa, stops growing at 32000); above 100 a colony damage record is handed to the colony
  routine (when the global at 0x1918f6 is set), which may name a loss (three byte results) taking points off the planet shield and
  barrier and switching the planet shield type to 0, and says how many points it used (x 100 taken off the total).
- **Result** = damage to the structure + damage to the colony (16 bit); flag 1 when the planet has a shield type.
- **A weapon slot at the planet** (0x3a6ca): each of the slot's remaining shots rolls damage uniform between the weapon's
  minimum and maximum scaled by the owner's ordnance percent, and goes through the step above; the sum is returned.


## 7b. Special weapons, fighters and leader bonuses (oracle-verified 2026-12-15, #89)

All with the combat effects switched off (global 0x1918f6 = 0; the draw and sound branches are not modelled). With the
effects on weapon 0x22 also turns its target and the view snaps to the target of several weapons, which can change a
battle: [`tactical-ai.md`](tactical-ai.md) sections 10 and 17.

- **Special weapon dispatch** (0x3a82f; arguments: ship, x, y, target, slot, a flag "target is a missile stack"): chosen by
  the slot's weapon id. 0xd, 0x24, 0x2c: effect only, the slot's remaining shots are cleared. 0x20 (stasis hold):
  target not the planet slot and not a stack: the target's hold field (+0x4a) = the ship, stacks aimed at it retarget,
  the slot loses one shot (not cleared). 0x21 (anti-missile): needs a stack target of kind 1 or 4 whose owner differs; runs
  the shot routine of section 7 with the range band of the stack position (pixel distance: (d + 19) / 20, + 2, / 3). 0x22 (gyro):
  target not the planet slot, not a stack: every shot rolls in the weapon's damage range and counts x (target hull
  class + 1); the sum x ordnance percent / 100 is added to the target's structure damage (+0xc0), capped at the structure
  maximum (+0xaa); this damage goes past shields and armour. 0x23 and 0x2d (web): not at the planet slot: every shot adds a
  roll between the scaled minimum and maximum (each x ordnance percent / 100) to the target's lasting web damage (+0x43, section 6), then the slot is cleared. At the planet slot
  nothing is hit, and the shots are cleared only with the effects off (0x1918f6 = 0); with effects they stay. 0x25: black hole catch
  (section 7), not at the planet slot or a stack. 0x26 (all-facings hit): damage = weapon 38 maximum x shots x ordnance
  percent / 100, one normal ship damage on every shield facing (attacker's specials 1 and 32 passed on), also allowed at
  the planet slot; no removal here. 0x27 (hold): target not the planet slot, not a stack, not already held by the ship, and
  the slot has shots: the ship's hold target (+0x42) = target, the target's speed recomputed and the slot cleared. When no
  hold was made and the target is a ship the slot keeps its shots if the ship has no hold target at all; otherwise it is cleared.
  Any other weapon id: nothing.
- **Auto-resolve special weapon 38** (0x4213b): the weapon's maximum damage as four auto-resolve hits (section 9) on the record.
- **Fighter bombs** (0x3ac20): for each fighter of a stack (count at stack +0xf): roll 1..100 (always positive); damage =
  bomb weapon minimum + (100 / (2 x range) + roll) x range / 100 when the weapon's range (maximum - minimum) is above 0, else
  the minimum; one normal ship damage on the given facing (weapon flag 0x100 gives modifier 0x40, the weapon's flags
  are passed as weapon flags). The bomb weapon id is a per-player table (0x191242, players 0..8).
- **Fighter beams** (0x3ad57): base = fighter attack (section 7) - the target's beam defence (ship) or - the stack's
  defence (stack). While the stack has a living target, per fighter: roll 1..100; value = 100 if the roll > 95, else
  roll + base, at most 100; below 40: miss. A hit does the weapon's minimum + (value - 40) x (range + 1) / 60 (the
  minimum alone with range 0), halved at the planet slot. At a ship: normal ship damage on the facing; at a stack: the stack hit
  routine (section 7), the removed units come off the target stack. Per-player weapon table at 0x191254. A dead target stack
  ends the loop; the fighter stack then retargets and the dead stack is removed. (A halving branch for modifier 4 in the code
  can never run: it tests a bit of a field that is 0 or 0x40.)
- **Fighter stacks in the stack resolver** (0x3d2df, oracle-verified 2026-12-15, #89; check `fighter_volley`): the routine
  that resolves a missile or fighter stack (state 1) also handles three more cases than section 7 lists.
  1. **Reload:** a stack aimed at its own launcher (target = launcher, not at a stack) gives its units back: units = count / 4
     (toward zero); for the launcher's weapon slots 0..7 in order, while units remain: a slot with the stack's weapon id and
     ammunition field 0 gets ammunition 1 and shots 0, and its count becomes the units left when that is smaller than the slot's
     count (units are then 0), else the units left drop by the slot's count. The stack is then removed.
  2. **Fighter volley at a ship or at a stack** (weapon kind 4; the same field special 19, point defence and x 4 split as
     for missiles first; no evasion roll): the facing is the **weakest shield facing** (helper 0x3db8f, oracle-verified with this check: the first facing
     with the lowest value below 200, 0 when none is below 200); at a stack the facing is 0. The stack state becomes 0 (it no
     longer flies). Weapon 28 hands over to the capture routine 0x37da8 (ship, target, unit count, x, y) and uses one shot;
     otherwise: unless the weapon is 30 the fighter beam routine fires (at a stack with the at-missile flag) and uses a
     shot unless the weapon is 29; then, when shots are left and the weapon is not 31, the bomb routine drops (also with a
     stack target, indexed as a ship) and uses a shot. The shot byte wraps at 0. A target ship that is now dead is destroyed.
  3. **Afterwards:** shots left: a stack aimed at the planet slot (not a stack) retargets when the planet has no defences
     (0x3a142 = 0), else it stays as is; no shots left: when the launching ship's owner equals the stack's owner, the launcher
     is functional (0x42a27) and the weapon is not 28, the stack turns around (target = launcher, not at a stack, state 1: next
     call reloads); otherwise the stack is removed. (Weapon 29 beams without using a shot, 30 only bombs, 31 beams with a shot and drops nothing.)
- **Ship fire loop** (0x38b5e, oracle-verified 2026-12-15, #89; check `fire_ship`; modelled with effects switched off, where
  every arc is allowed): ship, target (a ship, or with flag 1 a missile stack), the screen position and the flag. The pre-fire
  specials routine (0x3b332: the energy store, a stand-in) runs first. The loop runs only when the target is not in stasis
  (not tested for a stack) and is alive (stack: count above 0). For slots 0..7, while the firer lives and no end was
  signalled: a slot with a weapon id, switched on (state byte = 1, 0x4584c), a set arc bit, ammunition (a torpedo, kind 2,
  needs ammunition 0, every other kind more than 0), in range (0x39f1d) and a legal target (0x389e8) fires; an empty shot
  counter with the fired byte 1 is reloaded from the slot's count (fired byte 0); a cloaked firer in state 1 becomes 2 and 4 becomes 6
  before firing, 3 becomes 2 and 7 becomes 6 afterwards. Then, while shots are left and nothing ended: **beam** (kind 0): the
  beam routine; a reflected part comes back as damage on the firer (facing from the firer's bearing to the target, weapon flags passed on), one
  shot is used; **missile, torpedo, fighters** (kinds 1, 2, 4): launch routine 0x3c892, a torpedo's ammunition becomes the weapon's
  reload value (record byte +13), others lose one; the shots are cleared; **bomb** (kind 3): the planet salvo 0x3a6ca, shots
  cleared, one ammunition used; **special** (kind 5): the special weapon routine, the stasis weapon (0x20) ends the slot. After
  every action: the fired byte 2 becomes 0; against a ship the end signal is the target's death state; against a stack it
  is "count minus the beam total below 1, or an empty weapon id". Afterwards: a dead firer is destroyed (death state passed on);
  a target that died (end signal) and is not yet removed is destroyed. The return value is 1 when the last slot with a weapon fired (an
  unset local when no slot held a weapon).
- **Small rules routines** (oracle-verified, check `fire_rules`): **slot on** 0x4584c: the slot state byte is 1. **Range**
  0x39f1d: the range band (given, or from the ship / stack range routines), doubled by mount bit 4, halved by bit 2 (signed);
  beams reach 8; missiles, torpedoes and fighters any range (weapon 19 up to 8, weapon 40 up to 5); bombs 1 (4 with special 35),
  only at the planet slot; specials 0x27: 4, 0x20: 1, 0x21 / 0x22 / 0x23 / 0x25 / 0x2d: 5, 0x24, 0xd, 0x2c: 1, 0x26 any. **Legal
  target** 0x389e8: at a stack the rules of 0x3a7aa (beams unless mount bit 2; of the fighters only 31; of the specials 0xd,
  0x21, 0x24; never missiles or torpedoes), never weapon 33 at a fighter stack, never at a torpedo stack; at a ship: not in
  stasis, no flag-8 weapon at an original owner of 8 (the invaders) or above 9 (the monsters), but at 9 (the guardian) it is allowed; a bomb only at the planet slot, never weapon 33; at the planet slot
  not weapon 28 and not the specials 0xd, 0x20, 0x22..0x25, 0x27, 0x2c, 0x2d; weapon 28 only at an owner below 9; a ship in a
  vortex is never a target of weapon 37.
- **Leader bonuses** (0x40034): for the first n ships of a fleet list (indices into the campaign ship table, leader at +0x74): a leader
  that is set (not -1) and available (leader byte +0x37 = 0) offers five bonuses, level taken from the leader level routine (0..5): helm (bits
  +0x2a 0x40 plain, 0x80 improved), ordnance (+0x2b 0x04, 0x08), engineering (+0x2a 0x01 x 2, 0x02 x 3), weapons (+0x2b 0x40, 0x80) and
  galactic lore (+0x2a 0x10, 0x20); plain = (level + 1) x 5, improved = (level + 1) x 15 / 2; the five output values keep the largest
  (signed) of the caller's start value and every leader's bonus (the loader of section 9 passes them on to the records).

## 7c. Ground fight, boarding and raids (oracle-verified 2026-12-15, #105)

Code: `original/tools/ground.py` (the four ground routines) and `Battle.resolve_capture` / `Battle.resolve_raid` in
`combat.py`; checks `troops`, `setup`, `round`, `board`, `capture`, `raid` (`oracle/check_ground.py`). Texts, sounds and
the screen are no-ops in both; the call that hands a captured ship over (0x38312) and the destruction call (0x39e15) are
stand-ins whose arguments are compared. The planet invasion that also uses these routines lives elsewhere and is not part of
this section.

- **Side block** (0x37 bytes per side, built by 0xec767, filled by 0xec3ce, used by the round 0xec4fe): +0 u16 player, +0x22
  u16 the other player, +0xc u16 the fighters of class 1 (the boarding and the raid only use class 1), counts of classes 0..4 as
  words from +0xa, four strengths (classes 0..3) as words from +2, hit points per unit of class 0..3 as bytes from +0x12, +0x16
  the current class, +0x17 hits taken by the front unit, +0x18 / +0x19 the class that was hit / killed in the last round
  (0xff = none), +0x24..+0x36 the 0x13-byte troop block of the player, whose last word (+0x34) is the side's own bonus. The
  fifth count word (+0x12) and the hit-point bytes share memory, which the model keeps (a side that has only empty classes
  stays at class 4 with a count that is never 0).
- **Troop block of a player** (0xec15c; the player number 8 and above, i.e. no player, gets a fixed block with every item at its
  best level and the byte "2 x level - 4"): byte 0 = 10 when technology #9 is known (byte 3 in the player record at +0x117 +
  number), bytes 1 / 2 = 10 / 1 for technology #24, bytes 3 / 4 = 10 / 1 for technology #144. Items by best known level: **armour**
  (0xdc323: levels 1..6 need technologies #187, #191, #203, #117, #2, #201; the stat byte 6 = 5 x level), **rifle** (0xdc416:
  levels 1..5 need #145, #101, #73, #128, #138; stat byte 0xa = 0, 5, 10, 20, 30 for levels 1..5), **ground shield** (0xdc449:
  level 1 needs #124; stat byte 8 = 20). The tech-id bytes 5, 7 and 9 are copied too but only used elsewhere. Byte 0xb = race byte
  +0x8a7 (signed), byte 0xc = 1 when race byte +0x8aa is set, else byte 0xd = -10 when +0x8a9 is set, byte 0xe = 10 when +0x8ac is
  set and the call's flag is set (no boarding or raid sets it), byte 0xf = 0 for a player whose control byte (+0x28) is 0x64, else the
  difficulty byte (0x191cb0) - 2.
- **Strengths and hit points** (0xec3ce, own block P, the other side's block Q): base = stat bytes 6 + 0 + 8 + 0xa; t = signed bytes
  0xd, 0xb + byte 0xe + signed byte 0xf + the side's own bonus word. Class 1: strength = base + t + byte 3; hit points per unit =
  byte 0xc + 1 + byte 4. Class 0: base + t + 10 + byte 1, hit points byte 0xc + 2 + byte 2. Class 2: base + t - 10. Class 3: the
  stat sum of the **other** side's block + t - 20 (0 + t - 20 without a block); classes 2 and 3 have byte 0xc + 1 hit points. The
  class pointer then moves to the first class with fighters (class 4 at most).
- **Round** (0xec4fe): side A rolls 1..100, then side B rolls 1..100 (A first); total = the strength of the front class + the roll
  (16-bit signed). The side with the **lower** total takes one hit, both on a tie. A hit raises the front unit's hit counter;
  when it equals the class's hit points the unit dies (the class count falls, the counter resets, the class pointer moves
  on past empty classes) and the kill byte +0x19 holds its class, otherwise +0x18 holds the class that was hit.
- **Set-up of a fight** (0xec767: both players, fighter counts, bonuses): both blocks cleared, troop blocks as above, the bonus
  words stored, then 0xec3ce for A (own = A, other = B) and for B.
- **Boarding** (0x37da8, `resolve_capture`; for a fighter stack of weapon 28, section 7b): nothing when the two ships belong to
  the same owner. Boarders = the stack's units (signed 16 bit), defenders = the target's marine byte. The attacker's bonus = the
  best **commando** bonus of the owner's fleet (0x35fda: every ship of the owner that is not departed or removed with a leader
  >= 0; leader record byte +0x26 bit 4 = (level + 1) x 2, bit 8 = (level + 1) x 3; the largest value, at least 0). The defender's
  bonus = the owner's best commando + best **security** bonus (0x360aa: leader byte +0x2b bit 0x10 = (level + 1) x 2, bit 0x20 =
  (level + 1) x 3) + 20 when the target ship has special bit 29 intact (0x4b0d3). Rounds are fought while both counts are above 0;
  after each round a side that lost a unit (kill byte not 0xff) loses one from its count. Boarders left: the target's marine
  byte = boarders - defenders left (a won boarding; the ship goes to the boarders through 0x38312 with a text flag); boarders
  all dead: the marine byte = the defenders left. The text flag is 0 when (global 0x18ab10 if the target's owner is the attacking side of the battle (0x1918ac), else global 0x18ab12) is 0 and the target's owner is a player slot below 8 with control byte 0x64, or when global 0x191900 is 0 and the capturing ship's owner is such a player; otherwise 1. Only the text box style depends on it.
- **Raid** (0x37308, `resolve_raid`; ship, target, a raider count that is written back): nothing for equal owners. The bonuses
  are as for a boarding plus the **crew** bonus of each ship (0x35cad: the fourth column of the crew table of the ship's crew
  level, 0, 5, 10, 15, 20), and both sides' strengths are the class-1 strengths of the ground set-up. For each of the n raiders:
  draw a random number for the raider, one for the defence (in this order), difference d = (strength A + roll) - (roll +
  strength B) in 16 bits. **d > 20:** two picks, each takes a part of the target (0x384a8) and applies the 50 damage points with
  internal damage 0x35251 (a pick that finds no part does nothing; the damage left after the first pick goes to the second).
  **d > 50:** one defending marine dies (when any is left). **d < -50:** the raider is lost. After all raiders: when any part was
  hit and the death test 0x3897a says the target is dead, the ship is destroyed (0x39e15); the marine byte gets the marines
  left; the raider count is written back.
- **Part chosen by a raid** (0x384a8): one random roll 1..100 is drawn and discarded. Weights for 19 parts in order: drive points
  / 2, computer points, 8 weapon slots, 8 special slots, shield points; each part with points gets weight 100 - points x 100 /
  internal space (16-bit words; the space is the sum of 0x36b64), parts without points weight 0. The weighted choice (0xfe92d)
  picks: 0 = drive, 1 = computer, 2..9 = weapon slot, 10..17 = special slot, 18 = shield; none = no part. Note that a part with
  *more* points gets a *smaller* weight (a quirk of the original): a part holding all the points has weight 0.
- Quirks worth keeping in Classic: the raid divides by the internal space and faults when it is 0 while a part has points
  (unreachable: the points are part of the space); a crew level above 4 would read past the crew table.

## 7d. Spherical weapon effect 0xade18 (oracle-verified 2026-12-15 with effects off, #105 part 4b)

The special weapon routine (section 7b) only starts this effect when the draw-effects global 0x1918f6 is 1 (that is why the oracle
checks of 7b, which run with it 0, do not touch it). Arguments: firing ship, screen position x and y, kind (weapon 0x2c = kind 0,
0x24 = kind 1, 0xd = kind 2; kinds 3 and 4 are the engine-explosion variants of other callers), shots. The routine draws an
animation and **also applies the damage**; the drawing loop is skipped when global 0x1918f6 is not 1 or the fast-forward flag is set, the
damage parts run either way.
- **Radius:** the animation picture of the kind is loaded (kinds 0..2 from one effects archive entry each, kinds 3 and 4 from another
  archive) and radius = half the picture width in pixels; a ship or stack is hit when the squared pixel distance from the weapon's
  centre to its centre is at most radius squared. The radius is therefore **data of the player's graphics**, which agrees with the
  community figure of 6 / 6 / 4 / 6 squares (120 / 120 / 80 / 120 pixels, squares of 20 pixels). The model needs the width as an input
  from the importer, not a table.
- **Which ships:** ships 1 .. count-1 that are not removed, not in stasis and not the firing ship, inside the radius (removed byte 5 is
  skipped too).
- **Damage roll:** kind 0 and 1 and 2 roll `shots` times in the weapon's own damage range (weapon 0x2c, 0x24, 0xd) and sum
  (one random number each, minimum + roll - 1), then x the firing player's ordnance percent / 100; kinds 3 and 4 use the given damage.
  The loss with distance applies to kinds 3 and 4 only: damage x (100 - distance squared x 100 / radius squared) / 100; at least 1.
- **Ships:** `hull class + 1` extra rolls: roll 1..damage; **a first roll of 1 counts 1, any other first roll is thrown away for a
  second roll 1..damage** (both draws are made, as the oracle shows); the rolls are summed. Kind 2 (weapon
  0xd) adds the unrolled damage straight to the target's structure damage (+0xc0) and takes no armour or shield. The other kinds apply the
  summed damage as a normal ship damage (0x39985) from the facing of the bearing to the firing ship. Every hit ship that is then dead
  (0x3897a) is destroyed (0x39e15).
- **Missile and fighter stacks inside the radius:** stacks of weapon kind 2 (torpedoes) are immune; fighters (kind 4) are skipped on a
  50 % roll; otherwise the damage becomes damage x (100 - distance fall-off) / 100 x 25 / (hit points of one unit) as a percent chance
  per unit: each unit rolls 1..100 and dies when the roll is at most this chance; a stack that has lost all its units is killed.
- **Oracle check** (`oracle/check_sphere.py`, `Battle.sphere_effect`, 10,000 random states, 0 mismatches, 8 model mutations caught,
  negative control fails): the routine runs with the draw-effects global 0, so the animation loop is skipped and only the rules
  part runs; the picture loader (0x127c27) is a stand-in that returns a header whose width word is chosen per case and that
  logs the archive and entry asked for (kinds 0 and 1: effect archive A entry 0x34, kind 2: A entry 6, kind 3: archive B entry 0, kind 4:
  B entry 1), the ship centre offsets, draw positions (0x34543), bearing, stack removal and ship destruction are stand-ins. Kind 3 draws
  `rnd(10)` before the picture is asked for (the sound variant roll), also with effects off. The order inside the routine: stacks first (one
  pass over all 300 records), then the damage to the hit ships, then the dead ships are destroyed. Quirks: a stack with 0 hit points per unit
  faults (division); kinds above 4 use an unset picture pointer. With effects on, the loop in front also redraws; the damage parts are the same.

## 7e. Stacks of missiles, torpedoes and fighters: launch, flight, retarget, removal (oracle-verified 2026-12-15, #105 part 4b)

Code: `Battle.launch_missile`, `step_toward`, `missile_reached`, `move_missile`, `kill_missile_real`, `retarget_real`,
`formation_points` in `combat.py`; checks `launch`, `move`, `retarget`, `kill`, `coords` (`oracle/check_stacks.py`, the
whole 300-record stack table of the original is mapped). The target resolver 0x3d2df (section 7 / 7b) is a stand-in
here whose arguments are compared; the facing helper (an integer arctangent, see below), the ship centre offsets 0x49ed1,
the launch animation 0xaf37e and, in `launch` and `move`, the removal routine are stand-ins too.

- **Launch** (0x3c892; ship, target, weapon slot, flag = target is a stack): the first stack record with weapon 0 is used
  (none left: nothing happens). The record is cleared, then: launcher, owner (the ship's owner), weapon id / count /
  modifier word from the slot, target and target kind. Position = the launcher's centre offset + grid x 20 (16 bit). Facing
  = the 16-way facing from the stack to the target's centre (or to the target stack). Shot counter byte (+0x17) = 0xff
  while the global that is set during the combat set-up is non-zero, else 0. Flight points = speed (0x3cd21, one byte) x
  20, speed byte, state 1. A **fighter stack** (weapon kind 4) has **four times the slot's count** and a shot counter by
  weapon: 28 -> 1, 29 -> 2, 30 -> 1, 31 -> 4 (the oracle decided; the decompiler showed another order). Then the stack
  resolves at the target's position: with the draw-effects global 1 (and, with the super-fast flag set, not for weapons
  0x13 and 0x28) the launch animation routine is called instead (it resolves later); otherwise 0x3d2df runs at once.
  A stack that survives and equals an older record (weapon, modifier word, target, position and target kind; not
  itself) is **merged**: the older count grows by the new count and the new record is removed.
- **Facing** (0x3f5f1): the arctangent helper (0x1384b9, integer degrees 0..359 of the vector from the first to the second
  point; its rounding is not a plain floor or round, so it stays a stand-in) is negated into 0..359, times 4, plus 45,
  divided by 90, modulo 16 (16 facings of 22.5 degrees). `Battle.facing16` is a hook.
- **Step** (0x3bbf6): along the axis with the larger absolute difference (ties: the x axis) the step is `step` (a byte) with
  the sign of the difference; the other axis gets `step x other / difference` (truncated toward zero), all 16 bit.
- **Hit test** (0x3bccd): the squared distance from the stack to the point is below the squared hit radius of the target's
  hull class (a table of nine words, the player's graphics-independent rule value), or below 64 when the target is a stack.
- **Move** (0x3ceb7; stack, point, step): a fighter stack aimed at a ship first moves its aim point on the x axis by
  half the target hull's hit radius (truncated). Already at the point: return 1, nothing else. Otherwise (weapon above 0):
  step = the smaller of the step and the remaining flight points; the stack moves by the step vector; every stack aimed at
  this stack (target kind 1, weapon above 0) moves after it with the same step and resolves (0x3d2df) when its move returns
  non-zero; then the position is clamped so that it stays at least 3 short of the point on an axis it moved along;
  hit = the hit test; flight points fall by the step; facing = the 16-way facing to the point. Finally a **seeker stack**
  (weapons 0x14 and 0x28) that has not hit and whose modifier word lacks bit 5 is removed when `damage - fuel <= 0` (16
  bit), where damage = the weapon's maximum x (the owner's ordnance percent, +50 with modifier bit 14) / 100 and fuel =
  (remaining distance / 20) x 5 (weapon 0x14) or x 15, the remaining distance being (shot counter + 1) x speed x 20 minus the
  flight points left.
- **Removal** (0x3bc80): the record is cleared, then every stack aimed at it (target kind 1) runs the retarget routine.
- **Retarget** (0x3ddd8): applies to fighter stacks and to stacks of a player whose byte +0x145 is 3 (technology #46 is known: the technology states
  stand from +0x117 on). It picks,
  among the ships of the **other** side (the opponent of the launcher's owner), the one with the smallest range band
  (0x28836, the first of equal bands wins) that is a legal target for the weapon (0x389e8 with modifier 0), not the
  old target, not departed, with cloak byte not 4, not in stasis, not removed; the planet slot only when the colony still
  has a defence mask. Without a ship a fighter stack flies back to its launcher when that is not removed; everything
  else is removed (0x3bc80). A new target resets the target kind to ship.
- **Formation points** (0x3bf72): for the stack's facing there is a table row of eight (x, y) offset pairs (inside the code
  object); for n = 2..9 stacks drawn the routine copies pairs into two zeroed arrays of nine words: n = 2 half of points 1 and 5; n = 3 points 1
  and 5 (even stardate) or 3 and 7 (odd) at array places 1 and 2; n = 4: points 1, 3, 5, 7 at places 0..3; n = 5: the
  same at places 1..4; n = 6: points 1, 2, 3, 5, 6, 7 at places 0..5; n = 7: the same at 1..6; n = 8: points 0..7;
  n = 9: points 0..7 at places 1..8; other counts leave the arrays zero. Only drawing positions; the stardate is the dword at 0x18afd8.
- Quirks: a stack that follows itself (target kind 1 and its own number) never returns from the move routine; the original
  loops record by record through all 300 records on every launch, removal and move (a stack table of 300 records).

## 7f. The strategic combat routine as a whole, 0x40148 (oracle-verified 2026-12-15, #105 part 4b)

Code: `Battle.strategic_combat` (the round loop is `q_rounds`, section 9); check `strategic` (`oracle/check_strategic.py`).
Arguments: attacker fleet (list of campaign ship numbers, count), defender fleet (list, count; 0 = the colony in
the given slot defends), star number (the star count itself = the Antaran home), colony slot, two words passed on to the
end-of-combat message. Result: the 16-bit attacker count minus defender count.
- **Set-up:** the round counter is cleared and the 0x4095-byte record block is cleared (the original's table of 500 records). The
  attacker side = the owner (signed byte +0x63) of the first attacker ship; the defender side = 8 at the Antaran home, the colony's owner byte
  when no defender ship is given, else the owner of the first defender ship.
  **Shortcuts:** attacker 9 (monsters) against a defender side of 8 or above: every defender ship is removed (0xa163a) and the result is 1;
  defender 9 against an attacker side of 8 or above: every attacker ship removed, result -1.
- **Loading:** record count 1 (the slot 0 record is the planet slot), colony defence flags 0; the attacker fleet's leader
  bonuses (0x40034, four values and a per-side counter) and the record loader 0x416cf (arguments: fleet, count, the four
  bonuses); attacker count = records - 1. A defender side below 8 at a star below the star count whose owner passes
  the first net test (0x79cf9) and then the second (0x3868f, flag 1) loses the net: result -1 and **no battle**
  (all sunk: chance `combat.net_chance` by hull class, `rnd(201) + 74` points without shields; *verified* oracle 2026-12-24, #652; ported, #808; measured
  alone 2026-12-24, #759: 19.8, 29.7, 38.4, 49.3, 78.5 and 100 % of the tries by hull class 0 to 5, 75 to 275 points with a shield of 5 as without; the numbers stand in `sim/minefield.hpp`.
  The defenders are counted as all records less the attackers **left**, so sunk attackers count as defenders and a side without anything left wins after round 50). Otherwise the
  defender is loaded the same way (the Antaran home uses 0x3fef2 instead); defender count = records - attacker count, minus 1
  when the colony flags are 0; the flags are saved for the message. The round loop (section 9) gives the result.
- **Afterwards, per record:** a record with state above 0 and hull class above 4 at a star other than the Antaran home
  removes a colony building of the colony slot: hull class 6 -> kind 0x28, 7 -> 8, 8 -> 0x29 (0x145ea). A record with a campaign ship: if the
  side's counter (set by the bonus routine) is above 0, or the owner is below 8 with byte +0x11b = 3 or +0x8b0 non-zero, the
  record's damage and the ship's damage word (+0x7d) become 0; otherwise the ship's damage word is the record's damage
  (when the byte 0x191cb4 is 1) or the ship helper's structure (0x58387) x (damage x 100 / hit points, truncated) / 100. A **destroyed** record
  (state above 0) with a ship, of a side other than the attacker's, adds hull class + 1 to the loss sum (until 2026-12-27 this said "living", #1557). A destroyed record with a leader: leader byte +0x37 above 0 (signed): the leader goes back
  to the pool (0x944a3) and the ship's leader word is cleared; else a leader of a player with byte +0x1ca = 3 waits in a list (the original's list has no bound), any
  other is removed (0x941c6).
- Both sides players (below 8): a colony in the slot costs the relations of the two (-10000, kind 10, flag 1), and the loss sum x -15 (kind 11, flag 0) (0xf975c).
- **Waiting leaders:** each looks through records 1.. for a living record (state 0) with a ship whose owner equals the leader's owner byte (+0x3a): if that record has no leader the
  leader takes it over (ship words updated); no match: the leader goes back to the pool when a record of its owner was seen at all, else it is removed.
- **Removal of the dead:** per record: at the Antaran home a dead record of side 8 and hull class below 6 calls 0x646f9; otherwise a dead record with a ship: side 8 calls 0x6474b, a
  leader still on the ship goes to the pool, the ship is removed (0xa163a).
- **Monsters:** result at least 1, attacker below 8, defender side 10 or above and the first defender ship's byte +0x13 non-zero: result 1 and the monster state update (0xf9711);
  mirrored for result at most -1.
- **Message and colony:** the end-of-combat message is built (0x40d40: the two words, the star, the saved colony flags, the result); a colony slot whose population byte is 0
  and whose 49-entry building queue is empty is destroyed (0xdcdac, flag 1).

Not part of the check (stand-ins, arguments compared): everything in the list above that is called outside the round loop
(0x40034 / 0x416cf / 0x3fef2 are checked separately in `leaders` and `load_side`).

## 7g. How a colony enters a fight, the ported callees, played battles with defences and bombs (verified 2026-12-15, #119)

**Colony entry (two played battles, 2026-12-15; the whole battle step in the routine oracle since 2026-12-17, [`turn-sequence.md`](turn-sequence.md) 9).** The fight of one side against another at a star is made by
`combat_at_star` (0xe938c), called per picked attacker by the campaign's battle loop (0xeaaa1). Its inputs are the star, the attacker
side, the defender side (-1 = the colony's owner) and the **target planet** (-1 = none). A planet is turned into its colony slot
(planet record +0 colony index) and that slot is what reaches the strategic routine (section 7f) as "colony slot"; the colony
therefore **only takes part when a planet was chosen as the target**:
- A human attacker chooses in the select-combat dialog: clicking the own fleet icon is refused (an own fleet cannot be attacked), a click
  **on the planet** picks the colony as the target (verified: the fight "at planet II" with the colony record present).
- An AI attacker (0xe7dca) compares a strength score for the enemy fleets at the star with one for the best colony target; the
  colony target (a colony index) wins when no enemy ships are there or its score is higher. With enemy ships at the star the AI picks the
  fleet and the colony stays out (planet -1, colony slot -1): this is why editing the defence bytes of a colony whose ships
  were at the star changed nothing in the first attempt (section 14).
- The ships come from `combat_collect_ships` (0xe6a0c): campaign ships in orbit (mode byte 0) at the star, attacker side from the start of the
  buffer, defender side from slot 500 downwards. `combat_choose_mode` (0xe7343) returns 0 (no fight) unless the attacker has ships and
  the defender has ships or a colony slot is given, then runs the auto-resolve routine when Tactical Combat is off.
- The colony **mask** is built by the side loader 0x416cf (section 7f, `Battle.q_load_side`): one bit per standing defence byte of the
  colony record (+0x150 -> 1, +0x151 -> 2, +0x160 -> 4, +0x165 -> 8) when the colony's owner is the defender side. Verified: with all four
  bytes set the game's mask read 15, with only +0x151 set 2, and the model's loader (fed with the saved game's tables) built the same records.
- The base records after the colony: bytes +0x15e, +0x13e, +0x15f -> hull classes 6, 7, 8.

**Ported callees** (oracle-checked, `oracle/check_callees.py`, 3000 random cases per check, all 0 mismatches, `--control` fails, mutations caught;
code `original/tools/combat_callees.py`):
- the nine tech lookups (best missile 0x56b26, beam 0x568eb, bomb 0x56ca2, shield 0x5679e, drive 0x56726, computer 0x5680d, armour 0x5685f,
  computer attack 0x5eb39, special weapon of a hull class 0x56d3a): the **last known tech wins** for shield, drive, computer and armour (known = tech state 3 in
  the player record's byte array at +0x117; indices 1..5, 1..6, 1..5, 2..6 of the EXE's own tables); weapons pick the known one with the highest top damage
  (strictly higher wins, so the first of equals) among kind 0 (beams), 1 or 2 (missiles), 3 (bombs), 4 or 5 (specials, ranked by a byte);
  defaults 14 / 3 / 0x15 when nothing is known; the special weapons 0x25 and 0x26 need a hull class above 3 and 4. Sides 8 and above are
  fixed answers (e.g. beam 0xb for side 8, bomb 0x18 for every monster side, computer 5, armour 6 for sides 8 and 9). The computer attack is the table value of the
  best computer plus the race's signed attack byte (+0x8a6) for players.
- the net presence test 0x79cf9 (bit of the player number in the star record's byte +0x3f). **The minefield itself** (0x3868f, flag 1 here, flag 0 in a
  tactical battle: [`tactical-ai.md`](tactical-ai.md) 13) strikes the attackers' records before the defenders are loaded: per record `rnd(100) <=
  combat.net_chance[hull class]`, then `rnd(201) + 74` points without the shield. A destroyed record gets state 2 and the attacker count drops by
  one; 1 = none is left. *Verified* (oracle, 2026-12-24, #808): in `check_strategic.py` (3,000 worlds, 0 mismatches) and in whole turns. Ported:
  `Combat::q_minefield`. Until then the C++ turn had no minefield in automatic battles, and no comparison showed it, because the recorders answered
  "no net" for this routine. Quirk: the defenders are counted as all records less the attackers **left**, so every attacker lost here counts as a
  defender; a defender with nothing left then wins after round 50.
- **The computer players' estimate** of an attack (the fleet step 14 and the choice of targets in step 25) does not know the minefield: with and
  without one at every colony the original moves the same ships and picks the same fights (*verified*, oracle, 2026-12-24, #808).
- the ship structure helper 0x58387 for monsters: owner 10 -> 400 or 750, 11 and 12 -> 500 or 2500, 13 -> 300 or 1000, 14 -> 500 or 1500 (the
  larger value when the ship's byte +0x13 is non-zero); sides below 10 call the design helper (stand-in).
- Antaran bookkeeping 0x646f9 and 0x6474b: three arrays of nine 16-bit counters (0x19117a, 0x19118c, 0x19119e), floor 0.
- officers: return to the pool 0x944a3 (state byte +0x39 = 0, +0x37 = 0, place +0x35 = -1; the ship's leader word or the star's governor
  slot byte (+0x42 + slot) is cleared; a governor recalculates the colonies, 0xe2d72) and removal 0x941c6 (state 0xfe); ship removal 0xa163a
  (ship check 0x77ff5, the first officer of kind 0 with level above 0 on the ship goes to the pool, location word 0xffff, mode byte 5).
- `check_strategic.py` now runs all of these for real in the whole routine (only the colony recalculation and the ship check remain stand-ins whose
  calls are compared): 3000 worlds, 0 mismatches; a mutation of the pool routine and one of the Antaran counters are caught.

**Still stand-ins:** the relations and monster wrappers 0xf975c / 0xf9711 (a game-type test, then the diplomacy change and the monster event;
in a network game they send a message instead), the end message 0x40d40 (text), the colony destruction 0xdcdac (messages, leader handling, home
planet and queue clearing), the building removal 0x145ea and the damage-record routine 0xdd2f2, the design structure helper.

**Played battles** (headless, exact English 1.31 install, 2026-12-15; `combat_spot.py prepare colony|bombs`, picking the planet in the select-combat dialog):
- **Colony with all four defences** (two human frigates attack the home colony of an AI empire whose frigate had left): the game's mask read 15,
  4 records (the colony record with 0x2a8 hit points, two ships, one base record), the defenders won (result -2). The model reproduced the result, the final
  random state and every record byte, and its **loader reproduced the original's records** from the saved game's tables (`compare`, with the tech lookups
  ported above).
- **Bombs** (two human attackers on hull class 5, knowing the tech #119 bomb, against a colony with the beam defence only): the bombs hit the colony record from round 4 on (the
  record ends with damage and state "dead"), the attackers won (result 2): result, random state and records equal, loader equal (mask 2).
- The dumps stay in `local/tmp/combat5/` (own game data, not committed).

## 7h. The winner and a beaten colony (verified 2026-12-17, #187)

`battle_colony_beaten` (0xE87D2) runs after a battle of step 25 that the attacker won against a colony it had chosen as the
target (and only while the colony still has an owner). Its input is the attacker's ships in orbit after the battle. C++
`ColonyAttack` / `ColonyLoss` (`src/sim/include/openmoo2/sim/colony_attack.hpp`); the routine names below are our labels.
**Verified:** the routine and every callee run for real inside the whole step 25 in the routine oracle
([`battle_search_ref.py`](../../original/tools/oracle/battle_search_ref.py), `--provoke --weaken`: weak colonies, transports,
the mind-control race pick, the planet-destroying weapon, monsters and side 8 at colonies, human transports) and the C++
step matches **717 cases** in draws, random state and every table byte (Tactical Combat off and on; 1,680 battles, 910
colony attacks with bombing, biological hits, invasions, ownership changes with captured technologies, mind control,
surrenders, destroyed colonies and planets, human choices). Stand-ins: the screens and clips, the two popups of the human
attacker (an answer drawn by the tool and replayed; the bombing popup applies the hits as `colony_apply_combat_damage` does),
the monster state wrapper and the side-8 counters. In those 717 cases the bombardment with Tactical Combat on was a drawn
result too; with `--bombard real` the original's own routine runs (2026-12-18, see below).

- **Before that, the choice of the target** (`battle_best_colony_target`, 0xE78A7; read in the disassembly 2026-12-30, #2548): a computer empire takes a colony only where its ships are stronger than
  the enemy's with the orbital base, and its bombs **more** than the ground defence (0xE79E9, compared without a sign, equal is not enough). So a fleet without any bomb never attacks a colony, also none without
  a ground defence, and the later branches for "no bombs" are never reached. The worth is worth x ships / enemy x bombs / ground defence; both products are cut to 32 bits (0xE7B12, 0xE7B19; original-bugs Q30).
- **An outpost** (colony byte +6) is destroyed (cause 1); the empire's colony count in the presence row drops.
- **Monster sides and side 8** (owner 8 and above): sides 10..14 first update their monster state (planet, -1). The bomb
  record (0x49 bytes: attacker, colony, hits, losses, see `BombRecord`) is filled by the bombardment and all hits are applied.
  Side 10 first writes 20 bomb hits into the record, which the bombardment then overwrites. When the colony belongs to the
  human and something was hit, side 10 plays its clip and, unless the colony is gone, turns the planet barren (type 0, food
  0, environment, race limits, colony recalculated); the bombing results are shown; a colony with nothing left is destroyed.
  Side 8 then sends all its ships home (one side-8 counter down per hull class, ships removed) and its presence bit at the
  star goes.
- **The bombardment** (`colony_bombardment`): the attacker's warships in orbit (all 500 slots). With Tactical Combat off the
  auto-resolve records of the fleet and of the colony (the colony's own bases included) fire three volleys (missiles, beams,
  bombs) at the planet record; bomb hits = the planet's damage / 40, no biological hits.
- **The bombardment with Tactical Combat on** (`colony_bombardment_tactical` 0x42781, C++ `tactical_bombardment`): the
  warships are loaded as tactical records, all at cell (0, 0) next to the planet slot (the colony's own bases are not
  loaded, nobody fires back), and every ship fires everything it has at the planet, **ten volleys**. Before each volley all
  slots are ready again with their full shots; a weapon with loads that is not a missile loses one load per volley, so bombs
  and torpedoes count as in a battle of ten rounds. The combat effects are off here: damage is only counted. Bomb hits = the
  damage that reached the colony / 100, biological hits = the successful draws (section 7a). Defence buildings that still
  stand take the damage first and **fall for good, also in the trial bombardment** that only fills the human's question.
  Quirk of the original: the damage total is a 16-bit word, so the strongest weapon can wrap it to a negative number, which
  then counts as no bomb hits. **Verified** (routine oracle, 2026-12-18, `battle_search_ref.py --bombard real --arm`: all
  weapon kinds, planetary shields, biological weapons): 251 cases of step 25 with 403 bombardments equal in hits, draws,
  random state and every table byte. The nebula flag and the fighters' weapons are leftovers of
  the last tactical battle in the original (only 0x47939 writes them), but nothing depends on them here: with either flag the hits and the random state are the same
  (four weapons, no shield and all three planetary shields, 48 pairs), and fighters of all kinds do no hit at all, whatever weapon the table holds (*verified* oracle 2026-12-24).
- **Hits during a battle** (combat effects on, section 7a): the bomb and biological hits strike the colony at once through
  the same routine as after a battle (0xdd2f2); a planetary shield building that falls (asked in the order 28, 23, 24) also
  takes its points off the planet slot. **Verified** (routine oracle, 2026-12-18, `tactical_setup_ref.py --bombs
  --colony-real`): 65 of 65 finished battles equal at the end of the loop and after it; in 16 of them defences fell, in four
  the colony itself lost pops, troops or buildings.
- **One bomb hit** (`colony_building_destroy_pick`, a budget of hits): one draw over the standing buildings (all but 8, 9,
  26, 27, 40..42, 47), the infantry (costs 1, 2 with armour tech, +1 with race byte +0x8AA), the tanks (2, 3 with the tank tech,
  +1), the production in progress (one place) and the pops; a target costing more than the budget ends the bombing. The
  **last pop** dies only when nothing else is left, and only when its growth counter (+0xB4 + race) is at most 100 (else the
  counter loses 100); the colony is then gone (record +0x42). A destroyed building runs the building removal; every killed pop
  adds 1 (the last pop 10) to the owner's grievance against the attacker (player +0x6FF + 2 x attacker).
- **One biological hit**: a reservoir pick among the pops that are not androids; with two or more pops `rnd(pops +
  infantry + tanks)` decides between a pop and the troops (only a draw above the pops hits the troops, so there are some then:
  infantry by `rnd(infantry + tanks)`, without infantry a tank); with one pop the troops go first, the last pop as above (but a colony with buildings stays, empty).
- **A human attacker** first sees a trial bombardment (its draws count), the planet-destroying weapon in orbit (weapon
  0x26 in a slot of a ship in orbit) and the ground blocks of an invasion, and chooses (hook `TurnHooks::colony_choice`,
  default: leave it): **destroy the planet** (the colony goes with cause 2, the planet becomes kind 1, a planet special and
  the star's special go), **bomb** (a new bombardment, the hits applied, then asked again: an empty colony is destroyed;
  without troops, weapon or mind control the choice ends), **invade** (below, the ground combat screen replays the fight from
  the saved state), **mind control** (the ownership change with captured technologies). Every choice costs the relations
  of both empires -10000 (kind 10). A popup answer outside these would make the original ask forever.
- **A computer attacker:** mind control first when possible (`mind_control_possible`: race pick +0x8B8 of the attacker, a
  ship of hull class 2 or more in orbit, the owner without the pick and without an officer having skill 0 at the star - the
  original asks twice for the same skill). Else the bombardment; with no hits and no planet-destroying weapon it goes straight
  to the invasion. A computer defender at difficulty 3 and above **surrenders** the star when it may (not its home star, no
  surrender mark yet, the star in the attacker's supply range, the defender has another star) and the bombs reach twice the
  population: the star's mark +0x67 + defender becomes attacker + 8 and the two make peace. Both always come together, for nothing in the original can forbid the peace (the locked treaty of a campaign is ours, #2550 Q1). In a Remake campaign a
  locked war rules out that surrender (#2590). Otherwise: with pops of the
  attacker's own race in the colony the bombs fall one by one until a trial invasion will succeed (ten trial ground fights,
  seven must be won; with transports arriving next turn the troops grow by four for each of them less two in all, and the fight starts with the infantry) - a last pop
  of the own race is spared when the attacker's personality (+0x27) is not 1 and it has transports, or the mind-control pick while the owner has not; without own pops, when the attacker reaches two of the defender's stars or the
  defender has only this one, the planet-destroying weapon destroys the colony (cause 2; only the colony: the planet stays and can be settled again, and a
  human victim sees no film, unlike a human's use, which makes it an asteroid field; 0xE9084, *verified (oracle)*: the 717 cases above hold such attacks and compare every byte of the planets; *verified live* 2026-12-27, English,
  battles computed: the report of the battle, then the next window at once, no film; in the save the colony is gone with cause 2 and the planet keeps kind 3; the Remake has a rule for it, `opt.combat.computer_destroys_planets`, #1499) or all hits fall at once; else the
  same hit-by-hit bombing (which stops at the last pop). Then the biological weapons penalty (every other computer empire
  -rnd(10), kind 6), the bombing results for a human defender, relations -10000 (kind 10, the killed pops as value), an empty
  colony is destroyed. Last, with troops in orbit and the colony neither destroyed nor surrendered, the **invasion**.
- **Invasion** (`colony_invade`): the ground blocks (`invasion_info`: 4 troops per transport against tanks, infantry and a
  militia of a fifth of the free pops; the troop blocks of section 7c with the commando officer of the fleet and the colony's
  governor) fight rounds until one side has no class left. A winning attacker takes the colony (`colony_change_owner`) and
  lands (`invasion_landing`: one of the troops left becomes the first infantry; then, from the last transport to the first, each one takes four of the rest and survives while at
  least four are there, the others are lost; what is over joins the infantry, up to the planet's limit. 8 troops left and 3 transports: one transport survives, 4 infantry); a winning defender keeps its survivors and the transports are lost.
- **Ownership change** (`colony_change_owner`): the old owner's grievance +10 and + the population; the governor leaves when it
  was the last colony there; the home planet moves; the pops of the new owner's race (and natives, androids, and with the
  mind-control pick all) become loyal, pops formerly of the new owner lose the conquered mark, the others get it; two
  governments sell two buildings for half their cost; buildings 1, 2, 22 and the ground troops go; the queue is cleared. With
  an invasion or mind control the new owner may **capture up to four technologies**: per building of the colony a `rnd(1000)`
  against 125 (computer: 115 + 5 x difficulty) divided by the number of captures + 1, then per pop one more draw against 65
  (55 + 5 x difficulty) for a weighted pick among the old owner's technologies. A captured technology runs the gain routine
  (design refresh, speed and range of the empire, the star masks for four technologies, the empire's colony recalculation).
  All of this runs inside the gain, before its last part: with Tactical Combat on a computer empire draws the rolls of its five
  designs first, and an empire with the Random-research pick draws the reveal of a hidden application of the field after them
  (*verified* 2026-12-23, #410: turn 95 of a recorded game; the remake had the two the other way round, so every later draw of
  the turn, the player's battle included, was shifted). `battle_gain_tech` in the turn loop, also for the guardian's reward.
- **Building removal** (`colony_remove_defence_building`, also called by the auto-resolve and the tactical end of combat for
  lost stations and bases): the building byte; stations (8, 40, 41) drop queued ships of hull class 2 and more, building 22
  drops queued transports, building 9 moves the home planet, buildings 3, 8, 14, 40, 41, 45 recompute the star masks (45 also
  the arrival times), buildings 15, 23, 24, 28 recompute the environment, the race limits and the colony (with 23, 24, 28 on
  a planet type below 2 the queued item 0x2C goes too). The routine returns the caller's register (40 in the battles).
- **Race limits** (`colony_population_limits`): the pops are shuffled (one draw each), then for each limit value from the
  lowest the pops of races at that limit leave one by one while there are more than the limit (natives first, then foreign
  pops, own pops that were conquered, androids, the owner's race; the last pop takes the free place); when nothing grows on
  the planet the farmers become workers.
- **Colony destruction** (`effect_destroy_colony`): the colony's events end, the governor leaves (to the pool with a level, else
  out of the game), the message entry, a new home planet, the queue cleared (queued ships released), the planet free, the
  record zeroed with owner -1, the star masks.

**The player's own bombing** (*verified* 2026-12-28, #1934): the bombs fall one by one, three to four a second. CANCEL while they fall
keeps back those that have not fallen yet; what was hit so far stays hit.

Not ported: network games (they send messages instead of the screens).

## 8. Retreat (oracle-verified unless marked)

- A retreat order sets the flag +0x4b to 1; the ship leaves at the **start of its next turn** if still alive: removed
  = 5, flag 2, missiles aimed at it pick new targets, and ships it held (stasis, vortex, slowing beams) are released.
  A speed of 0 clears the order whenever the speed is worked out, so an immobile ship cannot leave. A black hole does not work it out: rare exception M59 in
  [`original-bugs.md`](original-bugs.md) (*verified* 2026-12-24, oracle).
- Any present enemy ship with special 37 blocks retreat for the other sides (0x42a61).
- The computer player's retreat decision (0x2bba1; *verified*, per-routine check of [`tactical-ai.md`](tactical-ai.md) 7, 2026-12-17) compares total hit points with expected damage; it needs the
  retreat option on and no blocker. Before a battle (0xe6caa) a side with ships at a star may withdraw them (mode 9); a
  space-flux event kills withdrawing ships of a side without the fast-ship trait. A computer player may only retreat when
  it owns another colony (0xe7303).
- After a lost battle (*read* in our port of the battle search, which is compared with the original): the loser's ships stay when it still has a colony or outpost at the star, and after a battle over
  a colony only when it has a second one. Else they withdraw, or are lost in a space flux.

## 9. Auto-resolve: Tactical Combat off (oracle-verified volleys, loader and round loop)

Each side becomes a list of 0x21-byte records (pointer 0x18a844; slot 0 = the colony): owner, hull class, state (0
alive, 1 just died, 2 dead), shield type (7 = quartering special), best missile/beam/bomb/special weapon of the side,
missile defence, beam defence, beam attack, beam and missile damage bonus percent, hit points, damage.

- **Target:** a random living enemy ship; when none is left the attacker side may hit the colony slot.
- **Damage:** shield 7 = damage / 4, else damage - shield level, at least 0; damage adds up to at most 30000; the ship
  dies at its hit points.
- **Beam volley:** shots = hull table +16 for the hull class; hit when rnd(100) >= 40 - (beam attack - beam defence),
  threshold at most 95 (**no** automatic hit above 95); damage uniform in the weapon's min..max, both raised by the beam
  bonus percent; a killed target is replaced by a new random one within the volley.
- **Missile volley:** missiles = hull table +18 at the weapon's maximum damage (+ missile bonus percent); hit when
  rnd(100) >= missile defence - scanner (as tactical, but **70** for non-player sides), a roll above 95 always hits.
- **Special volley:** hull table +20 shots (weapon 0x25: half, 0x26: a quarter, rounded up), uniform damage.
- **Bombs:** hull table +22 bombs on the colony slot from round 4, attacker side only.
- **Officers of lost ships** (*read* in our port, 2027-01-01): an owner who knows technology 179 saves them. An officer moves to a surviving ship of the side without one, waits in the pool when all
  have one, and is lost when no ship survives; without the technology the officer dies with the ship.
- **Round loop** (0x40148, oracle-verified 2026-12-15 for the part from the counter set-up to the result): up to 50 rounds; each record not yet counted dead, in slot order, picks one target
  at the start of its turn (a ship destroyed earlier in the same round still fires: it is counted dead only after the
  round); rounds 1..3 (bases and the colony always) fire missiles (side 8 fires beams instead), from round 3 specials
  and beams; the colony with defence flag 4 also hits the strongest enemy 4 times with the damage of weapon 38. The
  target chosen at the start of the turn is passed to every volley (the volley routines keep it), so a later volley
  starts with a ship that may have died in the earlier one. After each round dead records are counted off. Result =
  attacker count - defender count (after 50 rounds: 0 if no defender is left, else -1). The defender count starts as
  records - attackers, minus 1 when the colony has no defence bit set. The colony record is not counted among the dead
  until its defences are gone (below). A colony with defence bit 4 may find **no strongest enemy** (-1) for the
  4 hits although the plain target routine gave one: when every living enemy came with at least as much damage (+0x1F, from
  an earlier battle) as this battle gives it hit points. Such a ship lives until something hits it. The four hits then go to
  the memory before the table and are lost, without a draw, and the turn goes on with a new plain target
  (oracle-verified 2026-12-19; `fix.combat.out_of_range_reads` gives the hits to the plain target).
- **Colony damage after every round** (0x423f6, oracle-verified): while the colony record is alive (state 0 or 1) and its
  damage / 40 is positive, the standing defences go in the order bits 4, 1, 2, 8: the colony routine at 0x145ea removes
  the building and returns its strength S (it returns the caller's ECX, which holds 40 at every call: S is always 40,
  found 2026-12-17, #187); the record's damage drops by S (bit 2 also lowers its missile defence by 10);
  the damage left is kept modulo the last S (40 if none went); a colony with no defence bit left and state 0 becomes
  "just died" (1).
- **Loading a side** (0x416cf, oracle-verified 2026-12-15, tech lookups replaced by functions of the player): the side is
  the owner of the first ship (or of the colony when there are no ships). Its best known missile, beam, bomb, shield and
  computer attack, drive and armour come from the tech routines. For every ship whose byte +0x11 is 0 a record gets: state 0, the
  ship's owner and hull class, the side's weapons, the special weapon for the hull class, hit points = hull table +26 x
  (armour bonus + 100) / 100 (hull value alone for sides above 9), beam defence = hull table +24 + (drive - 1) x 10 +
  the race defence byte (players only), beam attack = the computer attack, bonuses 0; then every component of the ship
  (bit in +0x17 and not in +0x76, component kinds 1..7 of the component table 0x176f0c, 39 records of 47 bytes, kind
  byte +0, value s16 +1) raises one of five **running maxima**: kind 1 beam attack, 2 and 7 beam bonus percent, 3 and 6 beam defence,
  4 and 6 missile defence, 5 and 7 missile bonus percent; the record gets the maxima plus the leader bonuses (first
  bonus to beam defence, second to both bonus percents, the stacked one to beam attack).
  **The maxima are not reset between ships of a side** (a later ship inherits earlier components). The owner's leader
  (+0x74) and damage (+0x7d) are copied. The colony record (slot 0): hull class 4, hit points from 0x42371 (40 x
  (population byte + two counters + buildings present except three kinds)), defence bits +1 missile (record byte +0x150,
  the best missile), +2 beam (+0x151), +4 (+0x160), +8 (+0x165, the special weapon of hull class 5); the three
  colony bytes +0x152, +0x14d, +0x14e multiply its (zero) beam defence and add 10, 30, 20 to its missile defence; the
  colony is dead (2) when no bit is set. One planetary base record (hull class 6, 7 or 8, in that priority by colony
  bytes +0x15e, +0x13e, +0x15f) follows when the colony takes part. Without a colony of the defending side the colony
  record is dead.

## 10. Weapon flags and modifier bits used above

| Weapon flag (+18) | Effect | Weapon ids (1.31) |
|---|---|---|
| 0x2 | range penalty doubled | 5, 12, 27, 43 |
| 0x4 | no range dissipation | 1, 2, 10 |
| 0x8 | damage only to internal systems; monster targets take a quarter | 6 |
| 0x10 | marines lose damage / 5 | 8, 11, 42 |
| 0x20 | extra structure damage (section 5 step 6) | 7 |
| 0x40 | +25 to hit | 11 |
| 0x100 | shield piercing | 4 |
| 0x200 | all four facings | 12 |
| 0x400 | roll fixed at 100 (always hits, maximum damage) | 27, 40, 43 |
| 0x800, 0x1000, 0x80 | not read by the routines above | 20; 13; 25, 26 |

Modifier bits (bit n = record n of the modifier table): 0x2 long-range mount, 0x4 defence mount, 0x8 armour piercing,
0x10 +25 to hit, 0x20 no dissipation, 0x40 shield piercing, 0x80 three shots, 0x100 four facings, 0x200 warheads x 4,
0x400 halves evasion, 0x800 unit hit points x 2, 0x1000 speed +4, 0x2000 drive first, 0x4000 damage +50 %.

## 11. Community hypotheses (`community-patches.md` 5.3/5.4)

| # | Result |
|---|---|
| H18 | **Confirmed** (rolls above 95 hit for the maximum; diff >= 99 always maximum; threshold min(40 + penalty - 25 defence mount, 95); weapon flag 0x400 always hits; special 8 still makes it miss). The 1.50 variant does not apply to 1.31. |
| H19 | **Confirmed**: table 0, 0, 10, 20, 30, 40, 55, 70, 85 by band (distance + 2) / 3; defence mount doubles the band (max 8); long mount halves it; weapon flag 2 doubles the penalty; new: special 25 divides the band by 3. |
| H20 | **Confirmed** with the band numbering of H19 (bands 0 and 1 both 100 %): 100, 100, 90, 80, 70, 60, 50, 40, 35 %; rounded to nearest, minimum 1; flag 4 weapons unaffected. |
| H21 | **Confirmed** exactly for ship beams (formula of section 4 step 8; percents additive, ordnance included, round to nearest). Missiles and fighter beams truncate (`fighter_beam`, section 7b, oracle 2026-12-15). |
| H22 | **Confirmed** (attack and defence parts, +25/+25/-20 modifiers, -20 immobile, +50/+100 specials, +80 while cloaked) with one correction: the base bonus +10/+20 goes to the **attack** of the base's side only (the defence part is coded as 0). **Phasing lasts ten own turns** (*verified* oracle 2026-12-24, a battle of 14 rounds): state 4 from the start, the counter +0x41 goes from 10 down by one at the end of each own turn, then the ship is only cloaked (state 1) for the rest of the battle. A shot shows it for that turn and the next one (states 6 and 7); the counter stands still meanwhile. A ship with special 6 as well never phases: the plain cloak goes first. |
| H23 | **Confirmed** (5 x speed + -10/+15/+40/+70, speed 12 + 2 per drive level, fighter speeds 6/8/8/10, + racial + pilot) except: the +4 of modifier 0x1000 is **not** in the defence (only in the movement speed). |
| H24 | **Confirmed**: evasion - scanner (0/20/40/70), clamped at 0, then halved by modifier 0x400; jammers 70/100/130 not cumulative; specials 25/50; crew 7/15/25/37; half the helm skill; new: a side-wide 70 from special 38 that does not stack with the ship's own jammer; non-player scanner 40 (tactical) / 70 (auto-resolve). |
| H25 | **Confirmed** exactly (64, 60, 57, 54, 50, 47, 44 %; one unit per hit). Reach: range band 5, so 15 squares (0x39f1d, oracle 2026-12-15); the 44 % of band 6 never comes up. |
| H26 | **Confirmed** (section 7d, oracle 2026-12-15, `check_sphere.py`): the effect routine 0xade18 decides radius (half the width of the effect picture, squared pixel distance; matches 6 / 6 / 4 / 6 squares), the `hull class + 1` extra rolls with 1s rerolled, structure-only damage of weapon 0xd (no shield or armour) and the stack kill chance. The 50 % fighter evasion and the immunity of kind 2 stacks hold as well. Explosions (kinds 3 and 4): section 7d and [`tactical-ai.md`](tactical-ai.md) 9 (whole battles, 2026-12-17). |
| H27 | Field special: **confirmed** mechanism (49 % per unit while the stack shrinks, before the x 4 split). Quartering special **confirmed** (D / 4). Special 8: **confirmed** 30 % vs beams, 29 % vs missiles. Cloak vs missiles **confirmed** 49 %. Energy store **confirmed** max(1, D / 4) before shields and quartering, s16 store. Hard-shield -3 **confirmed**. Recharge 30 % / 100 %, x 1.5 strength **confirmed**. Raiders sent over with special 0x23: a third arrives at a ship with special 7; systems are repaired at half the rate of the structure (both [`tactical-ai.md`](tactical-ai.md) 11 and 15, per-routine check 2026-12-17). |
| H28 | **Confirmed** for armour piercing (not vs special 14 / armour type 6), shield piercing (not vs special 13), weapon flag 8 (internal systems only, quarter vs monsters, whose internal chance is capped at 25 %), drive first (modifier 0x2000), armour bypass special 1. **Refined:** reflection is a chance of 15 / (damage + 15). The other special weapons: section 7b (`special_weapons`, oracle 2026-12-15). |
| H29 | Formula **confirmed** (speed + attack / 10); tie-breaks **refuted** for the comparator (it returns "equal"). |
| H30 | **Confirmed**: hull class + 1 slowing beams stop a ship (fewer slow it proportionally); vortex destroys two turns after the hit. The web (weapon 0x26): section 7b, on all four facings, then again every turn with 5 points less each time (0x4a5ce, oracle 2026-12-15). |
| H31-H34 | H32 partly: weapon system points are pooled per slot and lost in whole units. H34: raids, section 7c (oracle 2026-12-15). Satellites: [`tactical-ai.md`](tactical-ai.md) 13; command points: [`economy.md`](economy.md). |

## 12. 1.40b23 and 1.31 differences

The 1.40b23 code differs from 1.31 in combat only at the two places listed in [`fixes-140b23.md`](fixes-140b23.md):
item 1 (the end-of-turn cloak update for every side) and item 14 (with ship initiative, the vortex step 0x4a4e4 is called
in the initiative branch; in 1.31 that branch calls the web step twice, once per side, so with ship initiative on 1.31
never counts a vortex victim down there; both are Remake options, [`tactical-ai.md`](tactical-ai.md) section 19). None of the oracle-checked routines changed. **Classic follows 1.31.**

## 13. Quirks of the original worth keeping in Classic

- The miss special 8 is tested on the ship record with the stack's index when a beam targets a stack (section 4 step 7).
- Weapon flag 0x20 adds the extra structure damage twice when the ship is not yet at its maximum.
- Auto-resolve passes the turn's first target to all volleys of a ship (section 9).
- The side defence base bonus is computed and thrown away (section 3).
- The missile defence ignores the speed modifier (section 7).
- The fighter speed and fighter attack read the owner's player record without a range check (an owner of -1 reads the
  record before the array); the stack hit loop never ends for a unit with 0 hit points.
- Loading an auto-resolve side keeps the component maxima across ships (section 9); a side whose owner byte is 255
  reads the player record before the table; the hits of a colony with defence bit 4 can go to record -1 and are lost (section 9).
- The planet slot with defences standing takes the hit against the **barrier** into the structure total only; the shield
  is used only when the defences are gone (section 7a). The weapon routine for a slot at the planet adds the low 16 bits
  of the damage stored back (the upper half of the roll stays).
- The ship fire loop returns an unset local variable when no weapon slot held a weapon (the value is whatever the stack
  held); a fighter stack aimed at a ship index far outside the missile table is not reachable.
- Faults that players reported (repairs, hidden and frozen ships, fighters, the field against missiles, super-fast mode) with
  measurements: [`original-bugs.md`](original-bugs.md) 2.6.
- A defensive-fire chance divides by 9 - (range byte + 2) / 3, which is zero for range bytes 25..27 (a divide fault;
  unreachable, the range byte is at most 24, or 255 for none).

## 14. Open points

Done in #82 (2026-12-15): point-defence fire (0x36c9c, 0x36ed1, 0x37173), the energy-store attack (0x3b077), planet damage
(0x3a3c3, 0x3a6ca), turn start (0x42b70), colony damage (0x423f6), the auto-resolve loader (0x416cf, 0x42371) and the
round loop (0x40148, middle part). Done in #89 (2026-12-15): leader fleet bonuses (0x40034), the special weapon routine
(0x3a82f with its effect-free callees), fighter bombs and beams (0x3ac20, 0x3ad57), auto-resolve weapon 38 (0x4213b)
(section 7b), and the **first played-battle spot check** (below).

**Spot check in a played battle (2026-12-15, headless DOSBox, exact English 1.31 install):** a start save was edited
(one hostile AI frigate moved to the human home star, war declared on the Races screen's field, tactical combat off)
and the turn ended. Hooks written into the running game through the REST memory PUT
(`original/tools/oracle/combat_hook.py`, the way `rng_record.py` hooks `rnd`: a 5-byte jump at 0x40410, the first
instruction after the side loader returns, and at 0x4064a, after the round loop) copied the auto-resolve records, the round
globals and the RNG state at both points into a ring in free memory (the stub code was run in the routine oracle first). The
game shows the "select combat" dialog first; clicking the fleet icon (not CLOSE, which skips the battle) runs the
auto-resolve. Result for that battle (2 human frigates + a dead colony record against 1 AI frigate, 3 rounds): starting
from the captured records and RNG state, `Battle.q_rounds` returned the same result (2), ended on the **same RNG state**
and produced **byte-identical records** (one human frigate with 2 damage, the AI frigate dead with 7). One battle with one
colony-less side set-up only: the colony defences, bombs and the loader were not exercised (the loader's own tech lookups
are still replaced in the model). Driver: `original/tools/oracle/combat_spot.py` (`compare` was run; `run` was
assembled from the steps done by hand and is untested as one command).

Done in #89 part 3b (2026-12-15): the fighter and reload branches of the stack resolver 0x3d2df, the weakest-shield helper
(0x3db8f), the ship fire loop 0x38b5e (effects off) and its rules routines 0x4584c, 0x39f1d, 0x389e8, 0x3a7aa (section 7b).

Done in #105 part 4 (2026-12-15): the ground fight 0xec15c / 0xec3ce / 0xec4fe / 0xec767, the boarding 0x37da8 and the raid 0x37308 with their bonus routines (section 7c).

Done in #105 part 4b (2026-12-15): the stack routines launch 0x3c892, flight 0x3ceb7, retarget 0x3ddd8, removal 0x3bc80, formation points
0x3bf72 (section 7e), the whole strategic routine 0x40148 (section 7f) and the spherical weapon effect 0xade18 (section 7d, picture
header as a stand-in). **Corrections:** the effect's roll rule (a first roll of 1 counts 1, otherwise a second roll replaces it) and the
fighter shot counters (28: 1, 29: 2, 30: 1, 31: 4).

Second played battle (2026-12-15, #105 part 4b): the same set-up with the human colony's four defence bytes edited in the start save (bytes +0x150, +0x160 set); the game's own mask read 0 at the round hook because the colony was not entered (the AI picked the fleets: section 7g), and the model again reproduced the result (2), the final random state and every record byte (`combat_spot.py compare`, environment variable `SPOT_COLONY` sets the colony slot of the model).

Done in #119 (2026-12-15): the colony entry (section 7g), the tech lookups, officer and ship removal, Antaran counters, the net presence test and the monster structure values ported and oracle-checked (`check_callees.py`, wired into `check_strategic.py`), and two played battles with colony defences (mask 15) and with bombs whose records the model's loader and rounds reproduced exactly.

Done in #187 part 5 (2026-12-17): the colony destruction, the building removal with the colony recalculation and the whole attack on a beaten colony (section 7h).

Still open (stays in #105): the stand-ins listed in section 7g (relations / monster wrappers, end message, design structure helper), the boarding helpers 0x388ce, 0x388e7; the pre-fire specials 0x3b332; the beam routine's reflection part; the callers that use the effect kinds 3 and 4 (engine explosions; the kinds themselves are checked); the animation of the effect and the launch animation 0xaf37e (they only draw); the facing arctangent 0x1384b9; and more played battles (unequal fleets with leaders, tactical combat).

## 15. C++ port (issue #120)

The rules of sections 2 to 9 (except the tactical grid and the animations) are implemented in `src/sim` as pure integer
code on the original's record layout as bytes (`sim/record_table.hpp`: typed little-endian accessors, an access outside a
table is counted in `faults()`), one routine per routine of the model:

| File | Content |
|---|---|
| `sim/combat.hpp`, `src/combat_core.cpp` | `CombatState` (the ship, stack, player, leader, auto-resolve, campaign ship and colony tables and the globals), `Combat`, helpers, speed, side bonuses, beam and missile defence, initiative, turn effects (recharge, vortex, web) |
| `src/combat_damage.cpp` | beam shots (sections 3, 4) and damage to a ship with its internal systems (section 5) |
| `src/combat_missile.cpp` | missile, torpedo and fighter stacks: speed, defence, hit points, volley at a ship, the fighter branch of the stack resolver, anti-missile fire (section 7) |
| `src/combat_special.cpp` | fighter bombs and beams, the special weapon dispatch, the energy store (section 7b) |
| `src/combat_auto.cpp` | the auto-resolve volleys, the round loop, the colony's losses, the side loader, leader fleet bonuses (section 9) |
| `src/combat_strategic.cpp` | the routine as a whole (section 7f); everything outside the rounds is a `StrategicHooks` function |
| `sim/ground.hpp`, `src/ground.cpp`, `src/combat_ground.cpp` | troop block, side set-up and fight round, boarding by a capture stack, raids (section 7c) |
| `sim/combat_rules.hpp` | the numeric rule values, read from `data/rules/classic-1.31/combat.rules` ([`../tools/rule-tables.md`](../tools/rule-tables.md)) |

Routines outside the combat rules (grid geometry, planets, animations, technology and leader lookups, texts) are `hooks`
(`CombatHooks`, `StrategicHooks`): the campaign layer wires its own, the tests the small stand-ins of the oracle checks.
The damage to the planet slot, the fire loop, stacks, the spherical effect and retreats (sections 7a, 7d, 7e, 8) are in `TacticalBattle`
([`tactical-ai.md`](tactical-ai.md)).

**Tests.** `tests/sim/combat_test.cpp` runs generated cases (`combat_cases_<group>.inc`, written by
`original/tools/combat_unit_cases.py` from the model: random states with invented values, no game data; groups beam,
damage, missile, bonus, auto, ground, fighter and strategic, together about 650 calls) and compares the return values, every
table byte that changed, the generator state and the call log of the hooks. Negative controls: a changed rule table and a
changed generator seed make every group fail. `tests/sim/combat_played_test.cpp` is data-gated
(`OPENMOO2_COMBAT_BATTLES` = a folder of `*.case` files that `original/tools/combat_battle_cases.py` writes from the
played-battle captures of section 14; they hold the player's game data and stay under `local/`): the four captured
auto-resolve battles end with the original's result, random state and record bytes. The rule numbers are generated from
the official 1.31 program by `original/tools/combat_rules_gen.py` and read by the model (`combat_rules.py`) and the C++ code
from the same file.

