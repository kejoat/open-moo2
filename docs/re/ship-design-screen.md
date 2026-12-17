# The ship design screen: size list, three text panels, weapon table, special systems

Status 2026-12-16 (issue #175). How the 1.31 original builds the screen that the DESIGN button of the build list opens (screen id 3 of
the screen dispatcher), in own words with own names ([`labels.csv`](labels.csv), `design_screen_*`, `design_weapon_*`). Sources: static
reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31
install, compared pixel for pixel with the remake. The rules behind the numbers (cost, space, miniaturization, the design template) are
[`ship-design.md`](ship-design.md); pictures: [`formats/lbx-images.md`](formats/lbx-images.md); the weapon and component tables:
[`rule-tables.md`](rule-tables.md) 2.1b. Sibling screens: [`leaders-screen.md`](leaders-screen.md), [`fleets-screen.md`](fleets-screen.md).
No game texts here: every text appears by its place and its string number, the remake takes all of them from the player's own data.

**Marks:** *verified* = reproduced against a raw capture (every pixel equal, see "Verification"); *static* = read in the code, not
compared with a capture; *hypothesis* = a guess.

## What the screen is

A window with a name field, a list of the six hull sizes (the design's hull highlighted), the ship picture with its hull space, three
text panels (drive and armour, shield and computer, the combat bonuses), a table of the weapons (count, name, damage, arc, cost, space,
modifications), a table of the special systems with a description each, and a bottom bar with the design's cost, the free space and the
buttons CLEAR, CANCEL and BUILD. In the original this is where a design is edited; **the remake is read-only** (see "Open points").

## Opening and leaving

- **Original:** colonies list -> a colony -> CHANGE (the build list) -> DESIGN -> a click on one of the six design names of the right
  list opens the screen on that design slot (slots 0..4 are the five ship designs; **no sixth entry opens the screen**). CANCEL (or the
  escape key) goes back to the build list, BUILD stores the design into its slot first. *Verified* (click path in the headless original,
  slots 0..4 of four saves). **Slot 5 is unreachable (verified 2026-12-17, 1.31 EN, headless, a Tactical-on save, positive control: a click on the
  fifth design name opens the screen):** with the DESIGN mode armed a click on every other entry of the right list (the upper group of fixed items with the colony ship and the other special ships, the gap rows, the last item for spying) does nothing. The sixth design record of the player (save offset
  +0x515) is the start colony ship design that the game itself uses when it creates colony ships (it is not the spy item, which has no design
  record); the original never shows it in this screen and its pixels were never compared. The DESIGN button reacts only in saves whose byte 0x106 is 0 (the Tactical Combat setting *on*, the four
  test saves); with the byte 1 the click did nothing in the first tests (*hypothesis* for the cause).
- **What the screen shows when it opens:** the slot's hull, picture, name and weapon and special lists, but with the **best known
  drive, computer, armour, fuel cell and shield** of the viewer (the design template, [`ship-design.md`](ship-design.md) section 5:
  `initial_template`). A slot whose design is older than the viewer's technology therefore shows the new parts, a cost that already
  contains them and, when a new shield takes more room than is free, a negative free space and no BUILD button. *Verified* (a save with a
  shield, a computer and eight special systems added to a design: 150 BC, -147 space, the dark BUILD picture).
- **Remake:** the remake has **no build list screen yet** (the original's DESIGN button lives there), so it opens the screen by
  - the start option `--ship-design` (needs `--load`; `--design-slot N` picks the slot 0..4, default 0; slot 5 is refused, as the original never opens it), and
  - the key **D** on the galaxy map (documented in `--help`).
  Inside the screen the keys **1..5** switch to the design slot of that number (a convenience of the remake, read-only), Escape and a
  click on CANCEL leave. When the build list exists the DESIGN button opens the same screen for the chosen slot.

## Layout and pictures (all verified, Classic 640 x 480)

Pictures: archive `DESIGN.LBX` and `SHIPS.LBX`. Palette: `FONTS.LBX` **palette 4** (entry 5; palette 0 lacks the blue of the chosen size
button) with the palette part of `SHIPS.LBX` entry `colour * 50 + 49` applied on top (colour = the viewer's colour 0..7), as the fleets
screen does. Pictures carry translucent colours (blend classes 0xF0..0xFF): the background is drawn over the cleared screen (index 0).

| Part | Position | Notes |
|---|---|---|
| Background | (0, 0), `DESIGN.LBX` 0 | frames, the title, the three panels, the empty tables and **the buttons CLEAR, CANCEL and BUILD in their normal state** |
| Hull size list | x 118, tops 54, 70, 85, 103, 118, 133 | `DESIGN.LBX` 6 + class, frame 0 normal, **frame 1 = chosen** (the design's hull class) |
| Ship picture | ((54 - w) / 2 + 39, (58 - h) / 2 + 58) | `SHIPS.LBX` entry colour block x 50 + picture (template +0xE7) |
| Count buttons | plus (19, row top - 1), minus (55, row top - 1) | `DESIGN.LBX` 13 (plus), 14 (minus) lit; 17 (plus) and 18 (minus) **dull** |
| Dark BUILD | (544, 439), `DESIGN.LBX` 12 (74 x 29) | over the BUILD button when the hull holds less than the design uses |
| CLEAR, CANCEL, BUILD fields | (374, 443), (461, 443), (547, 443); 68 x 23, 68 x 23, 70 x 23 | `DESIGN.LBX` 3, 4, 5 (frame 1 = pressed) |

Also loaded but not drawn on this screen (they belong to the replacement boxes of the editing part): `DESIGN.LBX` 1, 2 (the picture
arrows, 21 x 14, at (17, 82) and (94, 82), part of the background), 15, 16, 19, 20 (scroll arrows), 21 (scroll bar), 22..27 (filter and
box buttons), 28..37 (box parts), 38..66 (arc, rack and modifier pictures and texts), 67..71.

Drawing order: background, hull size list, ship picture, name, the panels' texts, the weapon table with its count buttons, the special
systems, the dark BUILD picture, the hull space, the bottom bar.

## Texts (fonts, colours, positions)

Fonts are the six fonts of `FONTS.LBX`; colour slots map as the original's colour sets: **set A** (fonts 2 and 3) palette indices
`0x55, 0x5B, 0x56, 0x5B x 5`, **set B** (font 4) `0x55, 0x59, 0x58, 0x59 x 5` (slot k = glyph value k + 1). No outline. Spacing 1 for
the panels, **2** for everything printed from the weapon table on (the original sets it once before the table and never resets it).
All positions are the glyph cell's top-left; "right" texts end at x + 1 (the original's right aligned print), "centred" texts are
centred on x with `x - width / 2`. *Verified* (every text of 21 captures).

| Text | Font | x, y | Content |
|---|---|---|---|
| Design name | 4, set B | 28, 24 | the template name |
| Drive name | 3 | 236, 56 | tech name list entry 449 + drive type |
| Parsecs line | 2 | 251, 71 | H 382 with the drive table's parsecs per turn |
| Combat speed line | 2 | 251, 86 | H 84 with the shown combat speed |
| Armour name | 3 | 236, 107 | entry 384 + armour type |
| Structure line | 2 | 251, 122 | H 85 |
| Armour points line | 2 | 251, 137 | H 86 |
| Shield name | 3 | 437, 56 | entry 391 + shield type, or H 54 (no shield) |
| Strength line | 2 | 453, 71 | H 89 with the strength, or H 87 (no shield) |
| Blocked line | 2 | 453, 85 | H 90 with the points, or H 88 |
| Computer name | 3 | 437, 97 | entry 443 + computer type |
| Attack line | 2 | 453, 112 | H 91 with the computer table's attack percent |
| Beam defence label / value | 3 | 437, 125 / right 618 | H 92; sign and number (`+65`) |
| Missile evasion label / value | 3 | 437, 137 / right 618 | H 93; the number and a percent sign |
| Table headings (y 156, clip x 16..626, y 155..285) | 3, spacing 2 | 83, 249, 316, 359, 414, 479 | H 94 (weapon type), 95 (damage), 96 (arc), 389 (cost), 48 (space), 97 (modifications) |
| Weapon row `r` (y 170 + 13 r) | 2, spacing 2 | name 85; count right 49; damage centre 267; arc centre 329; cost centre 377; space centre 436; modifications centre 529 | see "Weapon lines" |
| Special headings (y 306, clip x 17..626, y 305..435) | 3, spacing 2 | 30, 280 | H 98 (special system), 56 (description) |
| Special row `r` (y 320 + 13 r) | 2, spacing 2 | name 35; description **left** 270 | entry 344 + special id; the description of that id |
| Hull space label / value | 3, spacing 2 | 25, 129 / right 106 | H 48; the template's hull space |
| Cost label / value | 4, set B, spacing 2 | 24 / right 135, y = (24 - font height) / 2 + 2 + 442 | H 389; the cost |
| Space available label / value | 4, set B | 163 / right **352** | H 99; hull space - space used (negative allowed) |

## Numbers

All from the design template of the slot ([`ship-design.md`](ship-design.md) section 1) after the initial template routine; the C++ is
`sim::make_ship_design_view`.

- **Parsecs**: the drive table's parsecs per turn of the template's drive (not the player's faster-drive bonus). **Combat speed**: the
  template's base speed rule, +5 with special 2 (the screen switches the augmented-engine global on when it opens). *Verified.*
- **Structure points**: hull hit points x (100 + the best known armour's percent) / 100 + hull hit points, **x 3 with special 27**.
  **Armour points**: hull hit points + the design's armour percent of them, **x 3 with special 14**. *Verified* (a design with special 14
  and without 27 shows 4 and 12).
- **Shield**: strength = (hull class + 1, hull class 5 + 2) x shield level x 5, x 3 / 2 with special 20; points blocked = shield level, +3
  with special 13; no shield: the two "no" lines. *Verified* (the fifth shield type on hull class 0 with special 20 and 13: 37 and 8).
- **Attack**: the computer table's attack percent (column 7). **Beam defence** = (combat speed + 5 with special 2) x 5, +100 with special
  17, +50 with special 18; **missile evasion** = 70 (special 9) + 50 (17) + 25 (18) + 100 (21) + 130 (38). The speed special is counted
  twice (the shown speed already has it): defence +200 with speed 15 and special 17. *Verified* (+55, +65, +200 and 350 percent).
  (The routine also adds 50 to a local attack value for special 5; the screen does not print it.)
- **Free space** = hull space - space used; BUILD exists when the hull space is not smaller than the space used (signed), otherwise the
  dark picture replaces it. *Verified* (-147).

### Weapon lines

One line per weapon slot of the template (8 slots, in slot order) with a weapon id above 0.

- **Name**: the weapon's name from the tech name list, entry 397 + id for a count of 0 or 1, the plural entry 496 + id for 2 or more;
  weapons of kind 1 (missiles) get ` (ammunition)` appended. *Verified* (singular, plural, missiles).
- **Damage**: the weapon's minimum and maximum ([`combat.md`](combat.md) weapon table): modifier bit 14 and bit 1 give x 150 / 100 on both
  (bit 14 is tested first), bit 2 gives `(min x 50 + 50) / 100` and `max(that, max x 50 / 100)`, no bit changes nothing; equal values print
  once, different ones as `min-max`. The weapon ids 0x0D, 0x19, 0x1A, 0x1C..0x25 and 0x27 print the word of H 101 instead
  (and, in the English data where it equals the program's own word, in the second font style). *Verified* for plain, bit 1, bit 2 and bit 14
  weapons; the word weapons *static*.
- **Arc**: the text of the first arc bit set in the order 1, 2, 4, 8 = messages 3, 4, 6, 5 of the Ken text archive (`KENTEXT.LBX`, entry
  6 x message + language), bit 0x10 prints the literal all-round mark; nothing for 0. *Verified* for bits 1, 2, 4, 8 and 0x10.
- **Cost and space**: the stack's total divided by the count (truncating), at least 1 (count 0 gives 1). *Verified.*
- **Modifications**: the short names of the set modifier bits, bit k = tech name list entry 481 + k (k 1..14), each followed by a comma and a
  blank, the last pair removed; without a bit H 100. *Verified.*
- **Count buttons**: the minus is lit when the count is 2 or more, else dull; the plus is lit when one more weapon of the stack fits
  (`count_increment_fits`: the space of one more plus the space used is within the hull), else dull. *Verified* in all captures.

### Special systems

One line per special system id above 0 in the template's eight special slots, in slot order: the name is the tech name list entry
344 + id, the description is entry `id` of the description set of `TECHDESC.LBX` (the language's second entry: entry 1 for English,
3 for German; 39 records of 100 bytes). *Verified* (eight systems in one capture).

## Verification

Captures of the English 1.31 original (pointer parked on the title bar: only that rectangle, `ignore=320,0,30,30`, ignored): design
slots 0..4 of **four saves** (20 captures: the sample start game after some turns, a game with ships in flight, a mid game with ordered
fleets, a game with many ships; Tactical Combat on) and **one patched save** (slot 1 with a shield, a computer and eight special systems
added by hand, back and extended-back arcs, a heavy and an overload mount, an over-full hull), each compared with the remake's
`draw_ship_design` through `tests/ui/ship_design_data_test.cpp` (`OPENMOO2_DESIGN_CASES`: lines `<save> <capture.png> slot=N
[ignore=x,y,w,h]...`). Result: **0 differing pixels** in all 21 cases. Harness notes: the DESIGN click needs a click on the right
list entry after it (the entry picks the slot), a capture can lag one UI step (snap twice), the first click after a load may be lost.

## Open points (what editing needs)

The screen is drawn in the state the original shows; none of the following exists in the remake yet.

- The **hull size list** as buttons: a click changes the hull class (new space, new default name from the text block, an error box for a
  class that needs an orbital base, a construction technology or, in refit mode, is dark: `design_screen_size_error`).
- The **count buttons**: plus raises the count (capped at 99, only when it fits), minus lowers it (not below 1); a held button repeats.
- The **weapon replacement box** (a click on a weapon name or on the empty line): filters (beam, missile, bomb, special), the arc buttons
  (pictures 38..), the rack and ammunition choice for missiles, the 14 modifier buttons with their tooltips (status bytes: usable, preview
  space) and the weapon notes (40 strings of the description archive).
- The **special system replacement box**, the **shield** and **computer** replacement fields (a click on the panel name), the **picture
  arrows** (cycle the ship picture inside the hull class).
- The **name field** (a text input of up to 15 characters; an empty name keeps the slot's old one), **CLEAR** (empties weapons and
  specials), **BUILD** (stores the template into the slot, `design_store_template`) and **CANCEL** (drops it), the refit mode (cost of
  the change instead of the full cost) and the help list.
- The **flashing colours** of the hovered field and the texts of the empty lines ("no new weapons can be added" and its siblings) that show
  while the pointer is on an empty weapon or special line (`design_screen_flash_colours`).
- Slots of other empires and a design of a hull class above 5 (classes 6..8 are monsters) are not shown.
