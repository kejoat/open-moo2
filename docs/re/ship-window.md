# The window with all data of a ship

Issue #268. Routine `0x31F25` (opening, input), drawing `0x30631`. One window for a ship of the campaign and for a ship, a base or the
planet of a running battle. *Verified* = compared with DOSBox captures of 1.31 (2026-12-19, English unless noted); the rest is read in
the code (*static*).

## Where it opens

| Where | Action | Caller |
|---|---|---|
| Fleet panel of the galaxy map | right click on the cell of an own ship | `0x89183` |
| Fleets screen | right click on the cell of an own ship | `0x73980` |
| Leaders screen, ship page | right click on a ship of the box on the right | `0x94C1D` |
| Battle | SCAN, then a click on any ship, base or the planet (own or foreign) | `0x33C05` |

Foreign ships outside a battle: nothing happens (own-ship test `0x72651`). In the fleet panel and on the leaders screen the scanned ship
is forgotten when the window opens, on the fleets screen it stays. In a battle the scan mode stays on afterwards and the bottom panel
keeps showing the ship whose turn it is. All *verified*.

## Closing, and a new name

- A left click anywhere closes the window; the right button does nothing. *Verified.*
- Outside a battle the name is a text field, x 262..364, y 50..61. A click in it starts typing (a `_` blinks behind the text). The first
  Backspace empties the field, later ones take one character. Enter keeps the text, Escape brings the old name back. A click elsewhere
  keeps the text and closes the window at once. The name loses the spaces at both ends; an empty one is not taken. *Verified.*
- At most 14 characters, and a new one is only taken while the text so far is not wider than 103 pixels. *Verified.*
- The rest of the name's window, right of the field, takes clicks without doing anything. *Verified.*

## Where the data comes from

The window always works on a combat record (0x139 bytes, [`combat.md`](combat.md)). For a ship of the campaign `0x4CB1E` makes one, a
sibling of the battle's loader with these differences: the shield's points are scaled by its damage, the combat speed falls with the
drive's damage (0 at a third of damage), and the damage stands as it is stored. With Tactical Combat off the ship is first refitted with the
best equipment of its owner (`0x5794B`). The attack, defence and evasion come from `0x54E5B`. *Verified* with twelve ships, with Tactical
Combat on and off.

**A new name in the record** (*verified* 2026-12-28): the text and one 0 byte are written, what stood behind them in the 16 bytes stays. The remake clears the rest; no screen shows it.

`0x36470` triples the drive's hit points for special **0x1B** (not 0x1F, as the remake had it). *Verified*: the window shows them.

**A ship without a drive ends the program** (*verified* 2026-12-25, #1047: two right clicks in the running game; in the oracle the division at 0x4CF97 stops, with the drives back it does not): the speed is
scaled by the drive's hit points, and without a drive there are none. An early warship of a race with the fast-ships trait is such a ship ([`original-bugs.md`](original-bugs.md) Q21). The remake shows the window in
both modes, with the armour of the ship's own hull. In a battle the window works, but the original takes every record without a drive for an orbital base (0x31310) and prints that one's
full armour, so a whole ship looks damaged; the remake does so only without `fix.combat.fast_ships_without_drive`.

**Parsecs a turn** are the drive's alone: the fast-ships trait raises the combat speed one line below by 4 and leaves this line as it is, although the ship flies 2 more
(*verified* 2026-12-26, one ship with the trait off and on, #1081). With `fix.ui.ship_numbers` the window on the map adds them; the ship design keeps the drive's number, for there the line describes the drive.

## Layout

Positions are relative to (159, 46). Pictures: `COMBAT.LBX` 5 (the frame, drawn last, at (-9, -9)) and 11
(the colours, see below). Background: 388 rows of 326 pixels, two rows of colour and one black. The
inner windows have black rows and rows of colour 0xC7 in turn. All texts have a shadow to the lower right: colour 0, and 1 for the glyphs'
shade slot.

| Part | Place |
|---|---|
| Name | window (109, 3)-(224, 19); outside a battle from x 113, in a battle centred at 166 |
| Ship picture | window (10, 26)-(95, 105), a 98 x 98 picture at (10, 24), the ship at (16, 11) in it |
| Officer or race emblem | window (236, 26)-(308, 105); officer at (236, 22), emblem at (246, 39) |
| Bonuses | title centred at 167, y 26; beam attack, beam defence, missile evasion at y 41, 53, 65, right edge 214 |
| Crew, marines | y 83 (centred at 166) and y 97 |
| Drive, armour | titles y 118, hit points right-aligned at 160; two lines each at y 132 and 144 |
| Computer, shield | titles y 160, one line each at y 175 |
| Weapons | title y 193; up to eight lines, 11 pixels apart: count, name and arc; ammunition; modifiers |
| Specials | title y 304; two columns; damaged ones red |

**Nothing here has a limit of width** (*verified* 2026-12-30, 1.31 French and Spanish, headless, prepared ships, #1871): a name of 14 wide letters runs over the right edge of its window (from the map's x 113), a long
weapon with its arc up to and over the ammunition (99 of the longest Spanish one with an arc of 360 degrees: 173 pixels, the column has 147), and a list of modifications to the edge of the screen. The modifications a
weapon can really have always fit (at most about 110 pixels in the five languages). Classic does the same. The Remake squeezes weapons, modifications, specials, armour and shield names
to fit their columns, then clips any excess. The damage sign and the shield's hit points have their space reserved first.

A torpedo tube that loads shows one square per round of its reload time, red for the rounds still to wait. Monsters have no systems
below the bonuses but one line for the body and one for its strength, and the lists start 33 pixels higher (*static*). Outside a battle the colours
are the closest ones of the screen below (`COMBAT.LBX` 11), in a battle they are the battle's own.

The shield of a campaign ship is drawn as outlines round the ship: four transparent ones (class I..V: 4, 4, 4, 3, 2), then 2, 4, 6, 8 or
10 coloured ones by the shield's class. *Verified.*

## In a battle

The picture comes from `0x2D1ED`, which also draws the portrait of the bottom panel of the battle screen.

- **Ship:** frame 0 of its facing at (16, 11), facings 5..12 at (14, 11). Colours 1 and 2 of the picture are left out.
- **Shield** (a shield type and at least one point left): outlines by `min((full points of a side + 19) / 10, 10)`:

  | Step | Transparent outlines | Coloured outlines from the inside: colour (shown from this many points of the side) |
  |---|---|---|
  | 1, 2 | 4 | 0x51 (1), 0x52 (11) |
  | 3, 4 | 4 | 0x50 (1), 0x52 (12), 0x54 (22), 0x56 (31) |
  | 5, 6 | 4 | 0x50 (1), 0x51 (12), 0x53 (22), 0x54 (32), 0x55 (42), 0x56 (51) |
  | 7, 8 | 2 | 0x50 (1), 0x51 (12), 0x52 (22), 0x53 (32), 0x54 (42), 0x55 (52), 0x56 (62), 0x57 (71) |
  | 9, 10 | 2 | 0x50 (1), 0x51 (12), 0x52 (22), 0x53 twice (42), 0x54 twice (62), 0x55 (72), 0x56 (82), 0x57 (91) |

  The area of side `s` is the mask `COMBAT.LBX` 0x10 + 4 (facing mod 4) + ((4 - facing / 4 + s) mod 4). The gaps between the sides are the
  masks 0x0E, 0x0F, 0x0C, 0x0D for facing mod 4 = 0..3. The ship is drawn again on top.
- **No speed left:** message 0x47 of `KENTEXT.LBX` in red, centred at (45, 70).
- **Planet:** the smallest picture of its type (`CMBTPLNT.LBX` 6 x type) at (16, 15); without a colony entry 0x3D and no text. At (2, 72) the
  population, tanks and infantry (messages 0, 1, 2; the troops only when there are some), from (2, 4) down, 7 pixels apart, the buildings 0x1A,
  0x1B, 0x2F and 0x2A.
- **Officer:** `OFFICER.LBX` 0x115 + portrait number at (235, 25), in the 32 greys at the start of the palette: grey = (red + green + blue / 2) x
  32 / 158 of the 6-bit colours on the screen. Colours 76 and 223 pulse in a battle, so about 40 pixels of one portrait depend on the moment.

*Verified* with 14 captures, 0 differing pixels but for that: the five shield classes with full, partly used and empty sides at eight facings,
no speed, three officers, an orbital base, and a planet with and without tanks.

## No animation

The scanned ship of the fleets screen does not move: eight captures within 1.4 seconds are equal but for the blinking icon on the map, and
every picture of `SHIPS.LBX` has one frame. *Verified.* An earlier note about "a small animation" was wrong.

## In the remake

- Data `sim/ship_window.hpp`, drawing and typing `ui/ship_window.hpp`, the battle's picture `ui/battle_portrait.hpp` (made for the bottom panel of
  the battle screen too), opening `src/app/src/fleet_handlers.cpp`. The name is an order (`RenameShip`, [`commands.md`](../design/commands.md)).
- `ui::TacticalRun::scan` opens it in a battle.
- Differences: in the Remake the name's window stands in the middle of the box, at (105, 3)-(220, 19), on the map and in a battle (#2430), the name in its middle, also while
  it is typed (#1888; the click area goes with it). The headings of the bonuses and of the crew stand in the middle, too (#2430). The field of the officer or emblem
  mirrors the ship's, (230, 26)-(315, 105) instead of (236, 26)-(308, 105), its picture in the middle; behind an officer it has the rows of the portrait: 10 columns in each of the four gaps, the original has 10, 10, 16 and 17 (#2593). Classic keeps all of the original's places. In the Remake Escape closes the window when no name is typed, as every box of it; with Tactical Combat off the best equipment is
  only shown, while the original writes it into the ship at that moment (the turn does it anyway).
- Check: `tests/ui/ship_window_data_test.cpp` (`OPENMOO2_SHIP_WINDOW_CASES`) compares every pixel of the window.

## Open

- Monsters and the guardian are not compared with captures.
- The names of the modifiers are joined as in the code; a ship with more than three on one weapon was not captured.
