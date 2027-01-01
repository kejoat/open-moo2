# The ship design screen: size list, three text panels, weapon table, special systems

Status 2026-12-19 (the picture #175, editing and refits #246). How the 1.31 original builds the screen that the DESIGN button of the build list opens (screen id 3 of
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
buttons CLEAR, CANCEL and BUILD. Here the player edits a design or makes the design of a refit; the remake does both (see "Editing").

## Opening and leaving

- **Original:** colonies list -> a colony -> CHANGE (the build list) -> DESIGN -> a click on one of the six design names of the right
  list opens the screen on that design slot (slots 0..4 are the five ship designs; **no sixth entry opens the screen**). CANCEL (or the
  escape key) goes back to the build list, BUILD stores the design into its slot first. *Verified* (click path in the headless original,
  slots 0..4 of four saves). **Slot 5 is unreachable (verified 2026-12-17, 1.31 EN, headless, a Tactical-on save, positive control: a click on the
  fifth design name opens the screen):** with the DESIGN mode armed a click on every other entry of the right list (the upper group of fixed items with the colony ship and the other special ships, the gap rows, the last item for spying) does nothing. The sixth design record of the player (save offset
  +0x515) is the start colony ship design that the game itself uses when it creates colony ships (it is not the spy item, which has no design
  record); the original never shows it in this screen and its pixels were never compared. The DESIGN button reacts only in saves whose byte 0x106 is 0 (the Tactical Combat setting *on*, the four
  test saves); with the byte 1 the program makes no field for the button (*verified* 2026-12-17, [`build-screen.md`](build-screen.md) "REFIT and DESIGN").
- **What the screen shows when it opens:** the slot's hull, picture, name and weapon and special lists, but with the **best known
  drive, computer, armour, fuel cell and shield** of the viewer (the design template, [`ship-design.md`](ship-design.md) section 5:
  `initial_template`). A slot whose design is older than the viewer's technology therefore shows the new parts, a cost that already
  contains them and, when a new shield takes more room than is free, a negative free space and no BUILD button. *Verified* (a save with a
  shield, a computer and eight special systems added to a design: 150 BC, -147 space, the dark BUILD picture).
- **Remake:** the DESIGN button of the build screen and REFIT open it as in the original. Besides that there are the start option
  `--ship-design` (needs `--load`; `--design-slot N` picks the slot 0..4, default 0; slot 5 is refused, as the original never opens it)
  and the key **D** on the galaxy map (documented in `--help`); BUILD stores the design there too. Inside the screen the keys **1..5**
  switch to the design slot of that number as long as nothing was changed (a convenience of the remake), Escape and CANCEL leave. With
  Tactical Combat off the game designs the ships itself: the remake then shows the screen without BUILD.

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

The picture arrows (`DESIGN.LBX` 1, 2, 21 x 14, at (17, 82) and (94, 82)) are part of the background, their second frame shows them
pressed. The boxes use 15, 16 (scroll arrows), 19, 20 (the same dull), 21 (frame of the weapon list's scroll bar), 22..25 (the filters
beam, missile, bomb, special), 26, 27 (CANCEL, ACCEPT of the weapon box), 28..30 (the weapon box: top, middle, bottom), 31 (marker of the
chosen row), 32 (arc panel), 33..37 (arc pictures), 38..42 (arc texts), 43..47 (rack texts), 48 (modification panel without buttons),
49..66 (modification buttons) and 67..71 (the box of the shields, computers and special systems).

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
  So a design that the game itself has made is shown faster than the ship built from it: its stored speed is the one of a full hull, the
  screen counts the space that is used, and BUILD stores the shown one. *Verified* (a recorded screen of the running original: a scout
  that was never built anew has 10 in the save and 12 on the screen; seen again 2027-01-01, #2873).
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
  (and, in the English data where it equals the program's own word, in font 1 with the normal letter spacing). *Verified* for plain, bit 1,
  bit 2 and bit 14 weapons and for the word; in French, Italian and Spanish data the word stands in the font of the other values (*verified* 2026-12-28, #2141), in German data, too (*static*: every edition's program compares with the English word); in the list of the weapon box it is small in French, too (seen the same day).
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

## Editing (issue #246)

Unless marked otherwise *verified*: every click path below was recorded in the running original (1.31 EN, headless, 2026-12-19) together
with the screen's working copy of the design, and the remake gives the same pictures and the same bytes (see "Verification").

### The main screen

| Click | Effect |
|---|---|
| a hull size | the new hull class with its first picture (class x 8; class 5 has only picture 43) and a **default name**, also when the size was chosen already. All six sizes are always offered (*verified* 2026-12-24: an empire of the first turn could choose the largest): what the empire cannot build is refused by the build screen, not here (the messages about orbital bases and techniques exist in the program, but the routine that asks for them answers only "allowed" or "refit", *static*). Held and let go beside the list the size changes too, but the name stays (*verified* 2026-12-23) |
| the picture arrows | the next or previous of the hull's eight pictures (round the corner; nothing for class 5). The name follows (see "Names") |
| plus, minus | one weapon more when it fits (at most 99), one less but never below one; holding the button repeats, one step in two ticks of the 18.2 Hz clock (*verified* 2026-12-24: 38 readings). It counts at the press; slid on to another button that one lights (*verified* 2026-12-24 for CLEAR, CANCEL, BUILD and the arrows) and counts when the button is let go |
| a weapon line, the first free line | the weapon box of that slot; nothing when the empire knows no weapon |
| a line of the special systems, the first free line | the special systems box of that slot |
| the shield's name | the shield box; instead a message (H 82) when no shield is known or the design holds special 7, which rules shields out |
| the computer's name | the computer box, or the message H 80 when none is known |
| the name field | typing (see "Names") |
| CLEAR | empties all weapons and special systems; hull, shield, computer and name stay |
| BUILD (only when the hull holds it all) | stores the design in its slot (99 bytes, cost, speed and stardate new) and goes back to the build screen; **designing costs nothing** |
| CANCEL, Escape | leaves without storing |

**Keys** (*verified* 2026-12-27 by the field table of the running game, #1560): the page has Escape, `L` (CLEAR) and `B` (BUILD); the weapons' box `-` and `+` (its arrows), `B` `M` `O` `S`
(the four filters), `A` (ACCEPT) and Escape (CANCEL); the box of the special systems `-`, `+` and Escape; those of shield and computer Escape alone. No digit and no cursor key does anything.

**The free line.** The empty line under the last weapon (special system) shows a text only while the pointer is on it: bright when
something known still fits (H 383, 24, 26 for weapons, 384, 25, 27 for systems), dim otherwise. A hovered line or name pulses: its light
colours move by -2..3.

**Names.** BUILD stores the name without the blanks at its ends ([`ship-design.md`](ship-design.md), "Store"); one default name of
the ship name list ends in one, and the remake takes it the same way. The default name is text `race x 48 + hull class x 8 + (picture and 7)` of the ship name list (`SHIPNAME.LBX`). The picture
arrows take the next default name, unless the player gave the design a name of his own: the program notices on every pass of the loop that
the name differs from the stored one. This mark is reset only by a click on a size and when a box closes, **not when the screen is
opened**: whoever leaves the screen with an own name finds that the arrows leave the name alone next time (a forgotten reset, kept in
Classic). In the field the first Backspace empties it, later ones take one letter; characters 0x20..0x7E except the underscore; a
letter is taken while the text before it is not wider than 134 pixels, at most 14 characters by typing; Enter or a click elsewhere keeps the
text, Escape brings the old one back; blanks at both ends are cut; an empty name becomes the stored one. The same text field serves other
screens of the original. (Letters typed while the program still waits for the picture are added without the width check; not modelled.)

### The boxes

All boxes lie over the darkened screen (three times the darkest blend class); the pulse of a hovered line under the box stays at the
shade it had at the click. A click beside the box closes it like CANCEL. While a box is open the bottom bar leaves the cost and space of
the part it replaces out. The boxes list **only what the empire knows** (technology state 3).

- **Shield, computer** (`DESIGN.LBX` 67..71): first "none", then the known types in order with cost and space (shields) or cost and
  beam attack (computers) at the design's hull class and the empire's miniaturization. A click on a row takes the part at once.
  Colours: 91 the present type, 89 every other one, **also one that does not fit** (it can be chosen all the same: the design is then over-full and
  BUILD is dark). The code has 87 for a type whose mark is 0 (0x67312), but every known type gets the mark 1 (0x6626E); *verified* 2026-12-28 with
  2 spaces left and shields of 5: until then this said 87. The columns are centred with the widths of the *wrong* headings (the computer box uses the first heading's width
  for the second column, the shield box exchanges the two): kept.
- **Special systems**: "none", then the known systems in the order of their numbers, ten rows with a scroll bar (its rule: [`planets-list.md`](planets-list.md) "Scroll bar"); description, space and
  cost at the design's hull. A click takes the system. Refused with the red warning box: a system that is already in another slot
  (H 65) and one that another system of the design excludes (H 66, H 67; the exclusion lists of
  [`ship-design.md`](ship-design.md) section 9). **The space is not checked**: the design may become over-full.
- **Weapons**: "none", then the known weapons sorted by the research cost of their field (dearest first), ten rows with a scroll bar.
  A weapon that does not fit (one of it, with a forward arc and no modification, in place of the slot's weapons) is dim. The number in
  brackets after the name should be how many fit; the program divides a wrong value and shows only 1 or 0 (kept).
  - Four **filters** (beams, missiles with torpedoes, bombs, specials) take kinds out of the list; they stay as they are until the
    program ends, also for other designs. When the chosen weapon disappears, "none" is chosen and the list keeps its place.
  - A click on a row chooses the weapon with its standard arc (forward for beams, all round for the others), five shots for
    missiles and no modifications; for the weapon the slot already holds its own values. A second click on the chosen row, or a click
    on "none", is ACCEPT.
  - **Arcs** (forward, extended forward, extended back, back, all round) for beams, **racks** of 2, 5, 10, 15 and 20 shots for
    missiles; torpedoes ignore the click, bombs and the special weapons answer anywhere in the arc panel with H 79 (a notice box with CLOSE).
  - **Modifications**: the buttons of those the weapon allows and the miniaturization of its field has reached. Bits 1 and 2 (heavy
    mount, point defence) exclude each other. Cost, space and damage in the row follow at once.
  - **ACCEPT** stores the weapon: one of it in an empty slot; in a used slot as many as the space of the old stack holds (at least
    one, at most 99). "none" empties the slot, the weapons below move up on the screen.

### Refits

REFIT in the build screen leads here when the empire has no design of the ship's hull class, or with the line "design screen" of the
second popup. The screen then holds the ship's own design (through the empire's sixth design record) **with the best drive, armour,
fuel, shield and computer**. The hull size cannot be changed (a notice box with CLOSE, H 13, also for the present size). BUILD puts the
refit into the build queue.

- The **cost read-out** shows a price, not the cost: the larger of half the hull's cost after the government's discount and twice
  (cost of the design - cost field of the ship); 0 at the moment the screen opens.
- The **build queue** charges the larger of a quarter of the hull's cost (no discount) and the same double difference
  ([`ship-design.md`](ship-design.md) section 11), so the two numbers differ for small changes (live: 10 shown, 5 charged; a dearer
  weapon 34 in the queue). Classic keeps the two numbers, also in a game of the Remake (#2737); in the Remake, with `opt.ui.refit_price_shown`, the read-out is
  the queue's price (#2090).

### In the remake

`sim::DesignEditor` is the working copy with all lists and limits, `ui::ShipDesignScreen` shows it, and BUILD sends the command
`StoreDesign` (or the refit order with the design), which checks everything once more
([`../design/commands.md`](../design/commands.md)). The mouse wheel scrolls the lists of the boxes in Remake mode
([`../design/comfort-features.md`](../design/comfort-features.md)).

## Verification

`tests/ui/ship_design_data_test.cpp` (`OPENMOO2_DESIGN_CASES`, one case per line, see the head of the file): the remake gets the same
input as the original (`steps=`) and every pixel of the screen and every byte of the working copy (`template=`, from 0xF5 on it holds only
marks of the lists) are compared; `stored=` compares the 99 bytes of the stored design after BUILD, `price=` the refit price.

- The drawing (#175): design slots 0..4 of **four saves** and **one patched save** (shield, computer, eight special systems, an over-full
  hull): 21 cases, 0 differing pixels.
- Editing (#246): 45 click chains with 140 recorded moments (every box, filter, arc, rack and modification type, all messages, sizes,
  pictures, names, refits of two ships, eight stored records, three refit prices): 0 differing pixels and bytes outside the ignored rectangles. Ignored are the
  pointer's parking place and, in a few cases after a *second* box, places of the background picture that stay open (palette index
  0, the frame's holes): the original never clears them, so remains of earlier boxes show through; the remake shows the darkened screen there,
  which is right after the first box.
- German data: twelve moments (both screens, every box, two message boxes), 0 differing pixels.
- The order: `tests/sim/commands_parity_test.cpp` with a stored design and a refit from the design screen.
- The rules behind the numbers are checked against the original's own code in the routine oracle ([`ship-design.md`](ship-design.md)).

## Open points

- The original's **help boxes** (a click with the right button) are part of its general help system (#258).
- Slots of other empires and a design of a hull class above 5 (classes 6..8 are monsters) are not shown.
- A patched save in which **every** technology and field was marked as known hung the original when the weapon box opened. The cause is the mark on research field 0x4A, which follows itself: with it the
  miniaturization of a technology of that field never ends ([`original-bugs.md`](original-bugs.md) L4). A game does not get there; all eight technologies of the field alone do no harm. The box itself offers the
  weapons 1 to 39 only.
