# The box after a boarding (tactical screen)

Status 2026-12-20 (issue #252, part d). Read in the code of the 1.31 original and **recorded in the running original**
(headless DOSBox, English data; every number below is *verified* unless marked). No game texts here: the texts are
messages of the player's own data, given by number. The rules of the fight are in [`combat.md`](combat.md) section 7c.

## What the player sees

A boarding by a capture order (the BOARD button, a ship, CAPTURE) ends the ship's action with **one box over the battle
screen**, drawn in the notice box's frame (the same family as the report after an auto-resolved battle): a title in the big
font, six lines of text and a CLOSE button. It lies in the middle of the 640 x 480 screen (frame x 130..509, y 145..333, the
body is 7 lines of 15 pixels). The map behind it is the screen as it was; the panel stays as it was.

| Line | Content (message numbers of the player's data) |
|---|---|
| title | message 0x30 + the boarded ship's name, centred on x 320 (font 5, spacing 2) |
| 0 | message 0x5c + the capturing side's bonus, a tab 175 pixels from the start of the line, message 0x5d + the other side's bonus; the line is centred in a text area from x 150 that is (346 + the line's own width) / 2 pixels wide: 327 with the English texts and two bonuses of 10, 331 with the German ones |
| 1 | marines sent (right edge x 230) and marines defending (right edge x 405) |
| 2 | marines lost, then message 0x64 (starts at 232); the defenders' number and word the same, 175 pixels to the right |
| 3 | rules `-------` at x 198 and x 373 |
| 4 | marines left of both sides |
| 5 | empty |
| 6 | the result, centred: message 0x33 all attackers lost, 0x32 the ship was captured, 0x31 it destroyed itself |

A number that is right aligned to a tab ends 4 pixels behind the tab's place (measured). All text is in the colour ramp of the
notice box over the combat screen (base 0xA0, as the other notice boxes over the map).

**The numbers:** the bonus shown is the side's *class 1 strength* of the ground fight (side block word at +4), less the
difficulty offset (troop block byte 0xf) when the computer plays that side; for a human side it is the strength as it is.
Marines lost = marines at the start - marines left; the "left" numbers are those at the end of the fight, **before** the
survivors are counted against the other side (a won fight shows the attackers left, not the surplus). *Verified* in two
fights (10 against 20: all attackers lost, 14 defenders left; 10 against 3: captured, 1 left).

## When and how long

The box is shown whatever the effects switch says. A human taking part (the original's text flag 0) makes it wait for the
player (CLOSE, any click closes it in the remake; Enter, Escape and F3 too, a letter, Space and Up not: *verified* 2026-12-27); else it closes by itself after 54 timer ticks.
A side on AUTO does not count as a human taking part: the end of 0x37308 asks the AUTO word of the boarded ship's side and that of the current ship. *Verified*
2026-12-24 (English 1.31, the same raid twice): by hand the box was still open after 8 seconds, with the AUTO words set it had closed and the battle had gone on.
The whole screen is made anew after either (0xa613f stands behind both ways).
Sound entry 67 starts with the box and fades out (10 steps) when it closes. The screen is drawn fresh after it, and **the move grid is filled
once more with the boarding mode off**, as after every message window of the battle (*verified* 2026-12-23: after raids closed with a click and
with Escape, and after a second boarding was refused; the scripted reference executor has no windows, so its cases keep the grid of the mode).

## The window before a boarding

The question is centred over 261 pixels with blanks two pixels wider than in the other wrapped texts (*verified* by captures of the
English 1.31, 2026-12-23; the cause of the wider blanks is not known, the German text was not compared). The bar of the slider runs
from x 186 over value x 216 / maximum pixels (y 253 to 263, colour 0xC1) and ends with one black column (0x34f5f). RAID, CAPTURE and the two arrows have
held pictures; the window equals the captures pixel by pixel with each of them held.

## When a boarding is refused

With BOARD lit, a click on a ship that cannot be boarded opens the **red-lit warning box** (0x77433, the picture of `WARNING.LBX`) with the
reason: messages 0x3E to 0x46 of the player's data (monster, planet, own ship, own captured ship, out of range, still moving, no marines,
shield, hard shield; 0x459e7). BOARD stays lit. The other refusals of the battle (retreat, self-destruct of the planet, a second boarding, a cloaked
target) use the notice box with the CLOSE button (0x77423). *Verified* for all nine (still moving: German 1.31, 2026-12-22; the others English 1.31, 2026-12-24, ships
prepared in memory; the whole screen but the pointer and the blinking dot of the current ship on the radar).

The checks stand in this order: a monster, the planet, an own ship (taken in this battle or not), the range (4 with special 0x23, else 1), still moving (not with special
0x23), no marines, and with special 0x23 at a distance or against a ship under way the facing shield and special 0xD. The facing shield does not end
them: a target with both gets **two boxes**, one after the other (0x45BA3, *verified* 2026-12-24).

**The weapon list under the warning box** (*verified* 2026-12-24, English 1.31, #615). Before the box is drawn, its start (0x77961) switches to the plain pointer and
has the screen drawn once more. That drawing (0x2F869) lights the weapon lines that bear on the ship under the pointer when the pointer's picture is 1 or 12:
in board mode it never is, with the box's pointer it is. And the plain pointer's hot point is its corner, 12 pixels up and left of the one that chose the ship.
So the list is bright when the pointer's corner stands on a ship the weapons bear on (seen: a monster, the planet, a foreign ship), and dark when only its
middle does. One ship refused twice for the same reason, the pointer about 20 pixels apart: once bright, once dark. The target window does not follow (it is
drawn on the page behind), a stack under the corner would show its own (*static*). After the box the whole screen is made again, dark.
Classic does the same; `fix.ui.refused_boarding_list` keeps the list as it was.

The pointer in board mode has its hot point at (12, 12) of its picture: with the pointer's corner in the lower right part of a ship the click
already means the next cell. There is no ship, so nothing happens and no box opens, in the original as in the remake (*verified* 2026-12-22, a
click in the middle of the 20 x 20 pixels of a small ship).

## In the remake

`sim::BoardingReport` (`combat.hpp`) is told by `Combat::resolve_capture` through the hook `boarding_report` after the ship
changed hands, and the battle passes it on as the event `boarding` (`tactical_events.hpp`). The screen's player queues one
frame with the box (`ui/tactical_boarding.cpp`, `TacticalFrame::boarding`), `modal` when it waits for a click.

**Verification:** `tests/ui/tactical_boarding_test.cpp` compares the box with raw captures of the original, the whole frame
interior (the 368 x 180 pixels inside the rim, which shows the screen behind it): 2 cases, 66,240 and 62,940 pixels, 0
differing (one case ignores the CLOSE button, which the capture's pointer lit). The numbers come from
`tests/sim/tactical_boarding_report_test.cpp`.

## The box after a raid

A raid (RAID instead of CAPTURE) ends with a box of the same frame, whose text is left aligned in the same area (x 150, 327
wide) and whose height follows the number of lines. The routine is the original's raid (0x37308), which adds up what each
raider broke. *Verified* (a recorded raid and nine in the emulator, every pixel of the screen).

| Line | Content (message numbers) |
|---|---|
| title | 0x2a + the ship's name; a title wider than 380 pixels gets a smaller spacing or font |
| 1 | 0x5d + the defence's strength (the number the rolls use). The original also makes the line of the attackers' bonus but then writes this one over it, so it never shows |
| 2 | empty |
| parts | 0x2f when nothing was hit; else in this order: the drive 0x2b; the shield generator 0x2c + state; the computer 0x15 + state; each weapon slot (number of hits, weapon name, 0x2e); each special device in the order of their numbers (hits, name, 0x2e). State = 0x2e when nothing is left of it, else 0x2d |
| losses | after an empty line (directly below 0x2f when nothing was hit): raiders killed, 0x5e for one, 0x5f for more; then marines killed, 0x60 or 0x61. Only lines with a number above 0 |

- **The number of a weapon or device line is the number of hits, not of weapons lost:** a slot of one weapon that was hit twice
  says 2 (and the plural name from two on), and a weapon that was only damaged is called destroyed, too. *Verified*, kept.
- A ship that the raid destroys breaks up first, then the box appears over the map without it. *Verified.*
- Waiting and sound are those of the capture box.

In the remake `sim::RaidReport` is filled by `Combat::resolve_raid` while it applies the hits (no random number and no rule
depends on it), told by the hook `raid_report` and the event `raid`; `ui::raid_report_text` makes the text.

**Verification:** `original/tools/oracle/tactical_frames.py ... raid SHIP TARGET MARINES` and `capture ...` run the original's routines and
keep the picture with the box; `tests/ui/tactical_anim_test.cpp` plays the same fight by the rules and compares all 640 x 480
pixels: 9 raids (three of them with the ship's explosion) and 5 captures, no pixel differs. The first raid equals the
recording in DOSBox.
Ten boxes of raids and captures in battles recorded with AUTO on both sides (German 1.31) are equal as well, with everything before and after the box
([`tactical-animations.md`](tactical-animations.md), Verification).
