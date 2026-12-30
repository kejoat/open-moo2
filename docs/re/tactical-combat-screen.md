# The tactical combat screen: map, ships, panel

Status 2026-12-16 (issue #185, first step). How the 1.31 original draws the screen of a played battle (Tactical Combat on),
in own words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared
project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (instance id 3, REST API memory reads
taken at the moment of each capture), compared pixel for pixel with the remake. The rules of the fight are in
[`combat.md`](combat.md), the recorded draws of played battles in [`turn-sequence.md`](turn-sequence.md) section 3a.
Pictures: [`formats/lbx-images.md`](formats/lbx-images.md). No game texts here: texts are given by their place.

**Marks:** *verified* = reproduced against a raw capture (every compared pixel equal, see "Verification"); *static* = read in
the code, not compared with a capture; *hypothesis* = a guess.

## What the screen is

A big scrolling map of space (a grid of 20 x 20 pixel cells) above a 129 pixel panel. The map shows the planet or colony (when
the battle is at one), the ships of both sides and the effects of shots; the panel holds the selected ship's name and picture,
its weapon list, its systems, the buttons and a radar of the whole map. The player moves and fires with the pointer: a click on
empty space moves the selected ship (about 3 pixels of pointer per move point), a click on an enemy ship fires the selected
weapon group, the buttons give orders to all ships (AUTO) or to the selected one. The pointer at the screen edge scrolls the
view.

## Entering the screen

From the end-of-turn battle search (step 25 of [`turn-sequence.md`](turn-sequence.md)): the "select combat" dialog of the star
lists the fleets and colonies at war there; a click on the enemy fleet's icon (or the planet) starts the battle, CLOSE skips it.
The combat routine (`tactical_combat_main`, 0x47939) first resets the view to the cell (0, 0) and all layer offsets to 0, builds
the ship records, loads the pictures (`COMBAT.LBX`, `CMBTMISL.LBX`) and then **scrolls the view to the first ship** with the same
routine the pointer uses at the screen edge. With **Tactical Combat off** (the default) no screen is shown: the strategic
resolver runs ([`combat.md`](combat.md) section 9). A screen redraw increments the tick (word 0x19187a, wraps at 32000).

## Screen geometry (verified, Classic 640 x 480)

| Part | Position | Notes |
|---|---|---|
| Map | x 0..639, y 0..350 (the clip rectangle of every map draw) | 32 x 18 cells of 20 x 20 pixels; the cell (x, y) has its top-left corner at ((x - view x) * 20, (y - view y) * 20) |
| Panel | picture `COMBAT.LBX` 0 (640 x 129) at (0, 351) | frame, the tab row, the buttons and the radar background; its holes show what was drawn before |

The view's top-left cell (words 0x1918f0, 0x1918f2) is clamped to 0..49 (x) and 0..50 (y) by the scroll routine and by the jump to a place (0x49a41, 0x49d09; the right edge reached in a capture). Ship
positions are bytes (cells); the largest seen is 65. The battle grid (word array 0x1849a8, 68 words per x column) marks the
cells that hold a ship; the value 2000 marks a cell the current ship may move to ([`tactical-ai.md`](tactical-ai.md)).

## Background: three parallax layers (verified)

Drawn into the clipped map in this order, each picture at its offset (x, y) **and** at (x - 640, y), (x - 640, y - 480) and
(x, y - 480) so the 640 x 480 picture tiles:

1. `COMBAT.LBX` 46 (space: indices 1 black, 2 and 3 the two dark greys, 128 / 129 two blue greys, 0 transparent) or, inside a
   nebula (word 0x1918ca = 1), entry 35 (an opaque 640 x 480 picture);
2. entry 47 (stars, an RLE picture, 1,796 pixels);
3. entry 48 (small stars).

The screen is cleared to **palette index 1 (black)** first. The offsets
(words 0x191880/82, 0x191886/84, 0x19188c/8a = layer 1, 2, 3, x then y) are state: **right after the combat routine has
centred the view they are the view cell times 20 (layer 1), 80 (layer 2) and 160 (layer 3), taken modulo 640 / 480**
(*verified* in two battles: view (9, 25) gives 180, 20, 80, 80, 160, 160). When the player scrolls they change with the
history, not with the view alone: after the pointer scrolled from view (9, 25) to (49, 25) the layers read 20, 20, 80, 80, 160,
160, and after a corner-slam from (9, 25) to (0, 0) 230, 130, 280, 40, 560, 80. **Rule:** a jump of the view (0x49d09) adds 20, 80 and 160 per cell; the pointer at the edge
(0x49a41) moves each layer **once per pass, however many cells the pass moves** (1, 1, 2, 2, then 3 cells), by 10, 40 and 80 pixels and **the other way round** (view to the right:
offset smaller). *Verified*: both recordings follow from it in all twelve numbers (16 passes for 40 cells; 5 and 11 passes for 9 and 25 cells). The remake does the same
(`TacticalBattle::scroll_view`).

## Palette (verified)

The screen palette is FONTS palette 3 (its pointer pictures too) with, on top: the **attacker's ship colour block** (palette part of `CMBTSHP.LBX` colour block entry 44: colours 32..63), the
**defender's ship colour block** copied to colours 96..127, and the planet's palette part (`CMBTPLNT.LBX` type block entry 5:
colours 224..255). The palette part of the 1 x 1 picture `COMBAT.LBX` 11 is **not** on the screen: it differs from FONTS palette 3 only in the
colours 0, 76 (the tip of a missile) and 223 (the shadow of the yellow lines), and all three are those of FONTS palette 3 (*verified* 2026-12-19). Colour 177 is the pointer cell's box, 199 the scan lines of the panel.

## Ships (verified for all facings: turns through all 16 in 20 pictures, 2026-12-20, and whole recorded battles, [`tactical-animations.md`](tactical-animations.md) "Verification")

- **Picture:** `CMBTSHP.LBX` entry `colour * 45 + picture`, `colour` = the owner's empire colour (player record +0x26, 0..7; the
  eight colour blocks of 45 entries) and `picture` = the design's picture number (combat record s16 +0xc4); entry 44 of every
  block is the 1 x 2 picture that carries the block's palette part. Monsters (sides 10..14) use `MONSTER.LBX` instead (a recorded battle
  with one of side 13, 2026-12-24, [`tactical-animations.md`](tactical-animations.md)). Pictures are 59 x 60 with 20 frames: 5 facing steps x 4 engine frames, key interval 4 (frame 0 of each
  step is the key frame, 1..3 are deltas, composed as the other pictures: `formats::decode_frame`).
- **Facing** (record byte +0x23, 0..16, steps of 22.5 degrees, 0 = to the right): quarter `q = (facing - 1) / 4` (0 for facing 0);
  q 0: step = facing; q 1: step = 8 - facing, mirrored left-right; q 2: step = facing - 8, mirrored both ways; q 3: step =
  16 - facing, mirrored top-bottom. The mirroring is the original's two flips (mode 0 and mode 3) of its 98 x 98 work bitmap.
- **Engine frame:** 1, 2, 3, 2 by `(tick / 2 + slot) mod 4` for sides below 10 (sides 10 and up: `(tick / 2) mod 4`). Frame
  = `step * 4 + engine frame`. *Verified* with the two ships of a battle at their different slots.
- **Place:** the picture's top-left corner is the cell's corner plus (dx, dy): size class `(hull + 1) / 2`: 0 gives -16, 1 gives
  -6, 2..3 gives +4, more gives 0 for both; quarter 1 adds -2 to x, quarter 2 adds -2 to x and -1 to y, quarter 3 adds -1 to y;
  then always -2 in x and -3 in y. *Verified*: hull class 0 facing 0 (-18, -19) and hull class 2 facing 2 (-8, -9, an orbital base).
- **Side colours:** the attacker's ships (record side = word 0x1918ac) keep the picture's colours 32..63; the other side's ships
  have colours 32..63 turned into 96..127 (and the palette part of their own colour block lies there). *Verified*.
- **Transparency:** colour index 0 of a ship picture is not drawn (the game copies the frame into a bitmap and draws that).
  *Verified* (the outline pixels of the pictures are index 0).
- **Which ships are drawn:** every record that is not removed (byte +0x24 = 0), in slot order, the planet slot first, so ships lie
  over the planet. Of a cloaked ship (byte +0x40 = 4) only an outline is drawn, of both sides' ships, during the
  player's own turn ([`tactical-animations.md`](tactical-animations.md) "States of a ship"); beams, missiles, fighters, shield flashes and explosions are drawn over the ships by their own routines (not reproduced).

## Planet and colony (verified)

Slot 0 is the planet or colony slot. Its picture is `CMBTPLNT.LBX` entry `type * 6 + size` (type = planet type byte +8, size = size
byte +5 of the planet record, sizes 0..4 give 56, 80, 108, 134, 150 pixel pictures); entry `type * 6 + 5` carries the palette
part (colours 224..255). Drawn at the cell's corner plus (9, 7) for size 2 and plus (0, 0) for the other sizes (*static* for the
others). The slot's own hull byte is 3.

At the **extra star** the slot has no colony, but it is not removed (in every other battle without a colony it is, 0x4aa1a). Its pictures are
`CMBTPLNT.LBX` 60 on the map (108 pixels, placed like size 2), 61 for the portrait and 62 for the palette part (0x4a8d3). The radar does not
show it. *Verified* (2026-12-23: two battles, all pictures).

## The selected ship's ring and the pointer's box (verified)

- **Ring:** the selected ship (word 0x1918f8; not the planet slot) of the viewer gets a ring picture of 4 frames, frame
  `(tick / 2) mod 4`: `COMBAT.LBX` 32 (hull class 0), 33 (1..2), 34 (3..5), at the cell's corner plus (-3, -3), (-5, -4) and (-8, -8).
  The side of the ship must be the viewer's (or the debug flag 0x191f3a = 1).
- **Pointer's box:** when the pointer is over a grid cell of the view (cell x < 32, y < 18) that is empty (grid value 2000) and
  no other mode blocks it, a 20 x 20 box outline in colour 177 is drawn at the cell, clipped to the map (a pointer at y 355 shows
  the top ten rows of the cell above the panel).

## Bottom panel (verified for the picture and fills, static for the rest)

The panel picture has no holes along its outer edge: its first row (351) is black but for a notch in the middle, and outside of the
round corners 9, 5, 3, 2 and 2 pixels are black in rows 351 to 355, from row 356 on the outermost column. *Verified* (2026-12-30) in the
picture and in a recorded battle of the original, which so shows a black line between the battlefield and the frame. The map's click field
goes on under it to row 359. The Remake shows the battlefield there ([`../design/widescreen.md`](../design/widescreen.md), "The panel");
Classic keeps the line and the corners.

The panel picture `COMBAT.LBX` 0 has five holes: the ship name (x 15..102, y 361..374), the systems title (401..489, 361..374),
the weapon list (114..263, 378..466), the portrait window (15..102, 379..453) and the systems list (401..488, 379..467). Behind
the holes the screen shows **scan lines**: colour 199 on every other row, black between: on the odd rows below the window's top
row for the name, title and weapon list, on the even rows for the systems list. The portrait window shows the ship's
picture with its engines off. Texts: the name (font, centred), the tab row (WEAPONS / SPECIALS, the active one lit blue), one line per weapon
slot in the weapon list (count, weapon name, damage, the lit state by colour: ready / used / unusable) and the systems list
(drive, shields, computer, structure, armour, then maximum and remaining speed; lines at 0x3459e), the radar (the map's ships as
blobs, the view as a frame). Details: "Panel contents" below.

**Names in the panel's title and in the scan window** (*verified* 2026-12-20, #279, English and German data, battles inside a turn with
each kind of orbital base and with none): a ship shows its own name, a base the name of its hull class (technology names 548 to 550),
the planet the star's name and its place among the star's planets as a roman numeral. The first place is the plain "I" here, not the word
that the boxes and lists use for it (H string 0xA0); the orbit number does not matter. A planet with weapons takes its turn like a
ship, its name then stands in the panel's title.

Buttons (the stored picture holds the normal state): AUTO (273..329, 364..), SCAN (337..), BOARD, RETREAT, WAIT, DONE and OPTIONS;
their click points (recorder, [`turn-sequence.md`](turn-sequence.md) section 6): AUTO (300, 373), WAIT (300, 429), DONE (364, 429).
The routine 0x34921 draws the pressed or switched states from the pictures `COMBAT.LBX` 8, 1.. (the tab pictures at (114, 361) and
(187, 361), the toggles at (273, 364) and (337, 364), frames 0 / 1).

### Panel contents (2026-12-18, verified where a capture shows it, else static)

The whole screen of the remake equals a capture of the original at the start of a battle (same state, same animation tick,
same pointer position) except for about 10 of 307,200 pixels (a star or two and edge pixels of the portrait). *Verified:* name,
portrait, damage bars, weapon list, systems list, buttons, tabs, radar and pointer of a battle of two frigates against a colony.

- **Portrait:** background `COMBAT.LBX` 45, the ship's picture in frame 0 of its facing at window + (16, 11), + (14, 11) for the
  facings 5..12; slot 0 the planet picture at + (16, 15). Below it two bars (armour; structure from the left and systems from the
  right) whose lost part is covered, over it one star per crew level. The shield as coloured
  outlines round the ship by strength and facing, the colony's troop and building lines over the small planet picture and the red line of a
  ship without speed ("0x2d1ed", *verified*) are described in [`ship-window.md`](ship-window.md) "In a battle".
- **Bars of a ship and of an orbital base** (0x2cbcc, *verified (oracle)* 2026-12-25, #915): the upper one is the armour, covered from both ends by lost x 88 / full / 2 pixels, the lower one the structure from the left and the systems from the right
  (lost x 44 / full, at least 2). *Full* armour = the armour points of the hull table's row, raised by the armour's percentage, three times that with special 14. The row is the hull class; **a record without a drive (+0x31 = 0) takes the row of the colony's base instead** (0x4a884: colony building 40, 8, 41 -> row 6, 7, 8;
  row 8 when the defender is side 8). For the bases that is right: 72 of them, each loaded by the original (0x4bbd5; 6 armours, with and without the specials 27 and 14), show a whole bar when whole and 22 covered pixels on each side with half the armour. A ship without a drive is measured by the wrong row: whole, with the
  first or second armour, it shows this much covered on each side (of 44): class 0: 41, 42, 42 at a colony with the small, middle, large base; class 1: 36, 39, 40; class 2: 22, 29, 33; class 3: 7, 19, 25. Without a base at the colony the row lies in front of the table and the bar stays whole. With more armour than the base the division without a sign covers all of it (*oracle*, never seen in the running game). Special 27 triples the structure.
- **Bars of a monster** (0x2cbcc): the upper one (entry 0x59) shows the systems, the lower one (0x58) the structure, each covered from both
  ends by lost x 88 / full / 2 pixels. *Static.* **Bars of the planet:** the upper one is always empty; the lower one (0x58) shows its
  structure against 100 + the percentage of its owner's best armour, with the ends always covered by one pixel, and is empty without
  defences. *Verified* (a planet with four defences).
- **Bars of a monster:** both are drawn whole, then the lost ends of the lower one, then those of the upper one; the line they share belongs to the upper
  one (*verified* 2026-12-23, #252).
- **Lists:** weapons with count, name, modifiers and arc, missiles and fighters with the ammunition; each of the eight slots has its line, an empty one leaves
  it free (0x2e96f, *verified* 2026-12-23); colour by state: fires at the
  target under the pointer, ready, used, off. The count has the colour "used" when nothing is left to fire, the name only goes by the
  switch (*verified*, #252). Specials: damaged ones in the colour of "off".
- **Under the pointer:** another ship replaces the systems list by its portrait, a stack by its picture, its target and its number. While the
  window of a scanned ship is open the panel shows the current ship alone, with its systems (*verified*, German recording 2026-12-20).
  **While SCAN or BOARD is lit** the pointer over a ship or stack changes nothing in the panel either: no target window, and the weapon
  lines are not lit as "fires at the target under the pointer" (*verified* 2026-12-20, English recording of a base in a battle inside a turn:
  pointer over an enemy ship, over an own ship, over the base itself; `pending-252g.txt`, #252). In two battles of 2026-12-24
  the list was lit while the box that refuses a boarding was open and dark again after it, whatever ship was clicked; in nine cases of a third battle it stayed dark. Which
  battle does it is *not known* (*hypothesis*: the box opens on the display page that is not shown, with an older list); the remake keeps it dark.
- **The portrait is older than the ship:** the panel is only made again with the whole screen (0x2c601): for the next ship, by a move or
  an order that changes the move points, a refused order, the grid and move box switches and every jump of the view, so also a click on
  the radar. Not by SCAN, BOARD, scrolling, a weapon's switch or the tabs. A ship without a drive (a base) turns by two steps when its side's turn
  starts, after the panel was drawn, so its portrait keeps the facing from before until then. *Verified* 2026-12-22 (English and German
  recordings: no pixel changes with SCAN and BOARD, the portrait changes with the click on the radar; #252).
- **A cloaked enemy ship** (state 4) is treated like any other (*verified* 2026-12-23, #470, English, a battle against one ship whose
  state was set to 0 and 4): the pointer over it becomes the one for firing, the panel shows its name, picture and bars and
  lights the weapons that reach it, SCAN opens its data window. On the map only thin outlines are drawn in the player's turn.
  Only the shot is refused. Classic does the same; the Remake hides the ship from pointer, panel and SCAN (`battle_hide_cloaked`).
- **Radar** (0x2f172): cell x 1.5 at (500, 364). Ships are blobs of 2, 3, 4 or 5 pixels (hull class 0, 1..2, 3, 4..5) in the
  side's colour ramp, the current one pulses (+0, 2, 5, 2, two ticks each) and is drawn last; the colony's picture pulses in its own turn, too (its sixteen colours from 0x60 on go down by the same numbers, not below 0x60); stacks single dots of colour 0x1c; the colony a small planet picture
  (`COMBAT.LBX` 0x36 + colour x 4 + planet size, at - (7 - size)), the smallest size a blob of 4. The view is four corners of 8 pixels, 50 x 29,
  colour 0x8a.
- **Pointer pictures over the map** (0x46f42): nothing to do 2, an own ship 1 (the arrow), an enemy 12, in stasis 1, a legal cell
  4 + direction (8 of them), scan mode 13 over a ship, else 14, board mode 3 over a foreign ship, else 2, the other side's turn a
  turning clock 15..18. All but the arrow have their hot point at (12, 12). A ship of hull class 1..2 or 3..5 is held at its middle:
  the legal cell is found 10 or 20 pixels up and left of the pointer, and the box is 2 or 3 cells wide.
- **Scan:** while SCAN is lit a click on a ship or the planet opens the window with all its data ([`ship-window.md`](ship-window.md)).
- **Keys:** a AUTO, s SCAN, b BOARD, r RETREAT, w WAIT, d DONE, o options, c (or a click on the portrait) the current ship in the
  middle of the view, t end of the side's turn, z AUTO without pauses. Fields, held buttons and what the open options panel leaves:
  [`input-fields.md`](input-fields.md) "Battle".

**Ship pictures:** the block is that of the side that built the ship (record +0x138), the colours are those of the side it fights
for. Monster sides (8 and up) use `MONSTER.LBX` (entry = picture number, palette picture = side + 5); picture 0x2c is its entry 25.
A ship whose turn is over (+0x48 bit 2) or that has left shows frame 0, engines off; ships of sides 10 and up do not shift
their engine frame by the slot. Fighter stacks: `CMBTFGTR.LBX` type x 16 + facing, colours 0x50..0x5f become the side's;
missiles and torpedoes `CMBTMISL.LBX` the same way (0x3c2dc). *Verified* (#252). A stack is drawn as 1 to 9 units:
[`tactical-animations.md`](tactical-animations.md) "The units of a stack".

**In the remake** the OPTIONS button opens the panel with the switches and SELF DESTRUCT, as in the original, and
flights, turns, beams, missiles and explosions are animated ([`tactical-animations.md`](tactical-animations.md)); the attacks of fighters
and the boxes after a capture and after a raid ([`tactical-boarding.md`](tactical-boarding.md)) are too.

## What a played battle does after the start (from [`turn-sequence.md`](turn-sequence.md) section 3a)

The AUTO button hands both sides to the computer for the rest of the battle: every ship picks a target, moves, fires. The turn loop and the computer player are in [`tactical-ai.md`](tactical-ai.md) (#187): the effect routines that draw tens of
thousands of random numbers around every shot (`combat_fx_particles`, `tactical_beam_effect`) save and restore the random state,
so they do not change the game's stream; the recorded AUTO battle has 76 draws that count, and the original's own routines run
in a reference executor reproduce them. The remake runs AUTO on a whole battle state (`--tactical FILE` with a state file,
[`tactical-ai.md`](tactical-ai.md) section 12): one round every 10 ticks, the ships jump to their new cells. A battle with a human
side is played with the orders of [`tactical-ai.md`](tactical-ai.md) section 15.

## Set-up file (the remake's input)

`ui::parse_tactical_setup` reads a text file, `#` starts a comment, one line per fact (numbers only; positions in cells):

```
viewer V              the human side
attacker A            the attacking side
view X Y              the view's top-left cell (0..49, 0..50)
layers a b c d e f    optional: x and y offsets of layer 1, 2, 3 (default: view * 20, 80, 160 modulo 640 / 480)
tick N                the screen tick
nebula 0|1
selected S            slot of the selected ship (-1 none)
hover X Y             optional: grid cell under the pointer (the box)
planet TYPE SIZE      optional: the planet slot's picture
ship SLOT OWNER COLOUR X Y FACING HULL PICTURE REMOVED     one line per combat record, slot 0 = planet slot
```

`original/tools/tactical_setup.py ID OUT.txt` writes this file from a running original (reads the combat records and the
globals through the REST API); the remake's own set-up of a battle from a save is **not** written yet (the placement of the ships
on the grid is done by the combat routine at 0x47939 and not reverse engineered).

## Verification

Captures of the English 1.31 original (headless, pointer parked in the panel or relative moves only: any corner slam scrolls the
view): (1) a ship battle at its start (two attacking ships in view, one defender off screen, the pointer over the map edge for the
box), (2) a colony battle at its start (planet slot, a starbase, two attackers; the ring on the selected ship), (3) the same battle
after the view was scrolled to the planet (planet, starbase of the defender with the colours 96..127, layer offsets read from memory).
Each is compared with the remake's `draw_tactical` through `tests/ui/tactical_data_test.cpp` (`OPENMOO2_TACTICAL_CASES`: lines
`<setup.txt> <capture.png> [ignore=x,y,w,h]...`; the text windows, portrait and radar of the panel and the capture's pointer are
ignored). Result (2026-12-16): **0 differing pixels** in all three cases (258,158, 258,000 and 257,459 pixels compared). Two ignored details beyond the windows: the capture's pointer, and in case 3 one pixel of the orbital base's picture (an overlay or animation of that special hull, open); in case 1 the pointer touches the box's last rows, so its rectangle starts at y 346. The tick of a capture is taken as the value that fits (the screen keeps counting while it
waits: a memory read taken after the capture was 1..4 ticks off).

## Options panel (recorded in the running original 2026-12-20; see the marks)

The OPTIONS button of the panel (`TacticalButton::options`) slides a picture up over the map (built in `ui/tactical_options.*`,
drawn over the finished screen). Everything below is *verified* in the English 1.31 original unless marked.

- **Picture and buttons:** the picture (COMBAT.LBX entry 9, 170 x 180) lies at x 0xF8, top row 0x12A when open (it slid from
  0x1BD, *static*: 7 pixels per page). The button that closes it (entry 10, 68 x 19, shows the word OPTIONS) is at (0x12A, 0x12D);
  SELF DESTRUCT (entry 3, 100 x 20) at (0x11B, 0x15C), measured, the original's code says 0x11C. While the panel is open the picture covers the order buttons.
- **Lamps:** five switches with the labels in the picture (missile warning, fast animations, legal moves, shield arcs, grid), their
  lamps (entry 2, 8 x 7, frame 0 off, 1 on) at x 0x10B, y 0x58 + 0x10 k below the picture's top row. **Click zones**
  (the field table, 2026-12-23): 144 x 14 pixels from (264, 383) on, 16 apart. A click flips the switch's word at once; the map shows it at the next picture.
- **Words:** missile warning 0x1918C4 (the original also keeps a copy at 0x191906), fast animations 0x19187E (the flight speed
  of `tactical-animations.md`), legal moves 0x1918EE, shield arcs 0x1918CC, grid 0x1918E4. At the start of a battle all five
  come from the player's settings (a new settings file: all off except the warning, which is on).
- **Where they are kept** (*verified* 2026-12-23, #235: memory, saves and settings file around several battles): five bytes in the order
  fast animations, legal moves, missile warning, shield arcs, grid (0x191C90..94 = settings block +0xB4). A battle copies them into
  the words at its start and writes the words back at its end, so the next battle starts as the last one ended, also after a restart of the program.
  A save has them at 0xE2..0xE6, but **loading does not take them from it**. OpenMOO2 does the same: `battle_*` in its settings
  file ([`../design/settings.md`](../design/settings.md)), the bytes written into saves; a replay carries the two that count in a turn.
  **The missile warning changes battles fought with AUTO, too** (*verified* 2026-12-23, #235: memory of a running battle at its first
  round, then the whole battle in the oracle): the ships of both sides stop where a missile would hit them. OpenMOO2 had it off at
  the start of every battle until then.
- **Grid:** lines of palette colour 4 at every 20th pixel column and row **starting at 0**, over the whole map area (y 0..350),
  above the star layers and below the ships and the arcs.
- **Legal moves:** a box of the ship's size (20, 40, 60 or 80 pixels) from the top left of every cell the waiting ship can
  reach, in colour 0x81 (0 in a nebula), **drawn on the space or nebula picture, under the layers of stars**: the stars stay
  visible in the boxes.
- **Shield arcs:** the lines between the four arcs of the selected ship: from its middle (cell top left + half its size) to the
  edges of the map (x 0..639, y 0..350) in colour 0x54, over the grid, under the ships (`0x32243`). The far ends of the four lines
  are fixed offsets from the middle: (+-2000, +-2000) at the facings 0, 4, 8, 12; (+-9239, -+3827) and (+-3827, +-9239) (and the
  mirrored set) at the odd ones; the axes at 2, 6, 10, 14. The line is clipped to the map first and then drawn by the library's
  run-length line, the one of the galaxy map's movement lines.
- **Letters of the arcs:** beside the ship each arc has its letter (F, R, B, L for front, right, back, left; A, D, I, S in Italian,
  *static* 2026-12-27), font 0, colours 0x81 / 0x89, at 15, 22, 25, 30, 33, 33 pixels from its middle for the hull classes 0 to 5 (at the
  facings 2, 6, ... as far on both axes; at the odd ones 23/25 and 19/50 of it), 2 pixels further left and 3 up.
- Lines and letters turn with the ship step by step while it turns, and are gone during a flight. *Verified* at all 16 facings'
  kinds and for the hull classes 0, 2, 3 and 5 (20 pictures of turns, every pixel).
- **Fast animations** is the flight speed word (the moves and the shots take half the pictures): see `tactical-animations.md`.
- **Missile warning:** the word that makes a move ask whether the ship may fly into the reach of missiles
  (`tactical-ai.md`, move test).

**Verification:** `tests/ui/tactical_options_capture_test.cpp` compares the whole screen of the remake with raw captures of
the original: the closed panel with all five switches on (the map with grid, move boxes and arcs), and the open panel's
picture with its lamps and buttons. Masks: the pointer, and the two ship pictures whose engine pictures follow the clock; the
panel's text windows as in the other screen cases.

## Open points

- The options panel's slide: 21 pages of 7 pixels without any wait in the routine (0x34c42). Measured with two small stubs at its start and end that
  store the timer word 0x46C (headless DOSBox, three times open and three times closed, 2026-12-20): 1 timer tick each time, so the page flip does not
  wait for the display there and the speed is the machine's. The remake draws one step for each of its 60 pictures a second (0.35 s).
- The nebula background (entry 35, not captured).
