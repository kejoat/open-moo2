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
| 0 | message 0x5c + the capturing side's bonus, a tab 175 pixels from the start of the line, message 0x5d + the other side's bonus; the line is centred in a text area 327 pixels wide from x 150 |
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
player (CLOSE, any click closes it in the remake: *hypothesis* for the keys); else it closes by itself after 54 timer ticks.
Sound entry 67 starts with the box and fades out (10 steps) when it closes. The screen is drawn fresh after it.

## In the remake

`sim::BoardingReport` (`combat.hpp`) is told by `Combat::resolve_capture` through the hook `boarding_report` after the ship
changed hands, and the battle passes it on as the event `boarding` (`tactical_events.hpp`). The screen's player queues one
frame with the box (`ui/tactical_boarding.cpp`, `TacticalFrame::boarding`), `modal` when it waits for a click.

**Verification:** `tests/ui/tactical_boarding_test.cpp` compares the box with raw captures of the original, the whole frame
interior (the 368 x 180 pixels inside the rim, which shows the screen behind it): 2 cases, 66,240 and 62,940 pixels, 0
differing (one case ignores the CLOSE button, which the capture's pointer lit). The numbers come from
`tests/sim/tactical_boarding_report_test.cpp`.

## The raid box (recorded, not built)

A raid (RAID instead of CAPTURE) shows a box of the same frame with a title (message 0x2a + the ship's name), the
defender's bonus (left aligned, no attacker bonus), an empty line and then **one line for each thing the raid broke**
(the drive, the weapons and special devices that were destroyed, by name from the technology list, one line each).
Its height follows the number of lines. The routine is the raid report of the original (0x37308); the messages it uses
are 0x2a, 0x2b, 0x2c, 0x2e, 0x2f, 0x15, 0x5c, 0x5d. The recorded picture is in `local/refs/ui-tactical/files/` (not
published). Not built: the line texts per part need the part's kind and a reading of the whole report routine.
