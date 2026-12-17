# The colonise and outpost question (issue #204)

Status 2026-12-17. What the 1.31 original asks after a colony ship or outpost ship has arrived with a colonise order (planets
list SEND, [`planets-list.md`](planets-list.md)), and what the answers leave behind. Source: headless DOSBox captures and saves of
the English 1.31 install (colony ship from a real order; the outpost ship from the same save with the ship kind byte set to 4),
compared with the remake (`tests/sim/commands_parity_test.cpp`, `tests/ui/build_screen_data_test.cpp` case `colonise`).
*Verified* = seen in the running original; no game texts here, texts are numbers of the R string table (`RSTRING<language>.LBX`).

## When it appears (*verified*)

Not at the arrival itself: after the turn in which the ship arrives, at the refresh of the map, a question box opens over the galaxy
map. A ship that already sat at the star when the order was given never arrives and is never asked (three turns later it still had
the order). Condition in the remake (`sim::colonise_questions`): ship of the viewer in orbit (mode 0) at the star of the order's
planet, ship kind 1 (colony ship) or 4 (outpost ship), colonise flag (+0x24) = 1, and the star's arrival mask (+0x34) holds the
viewer's bit. The turn itself founds nothing (the remake used to count the question as YES).

## The box (*verified*, pixel equal over the galaxy map)

The question box of `CONFIRM.LBX` (the one of the colony screens' questions: box at (161,117), YES at (235,302), NO at (345,302)).
Text: R string **175** (colony ship) or **176** (outpost ship) with the planet's name (star name and place numeral, "I" shown as the
H string 0xA0 word, as the build screen does). Font 4, centred in the 224 pixel column, the block centred in 126 pixels from y 152
using height = lines x 17 - 1 (this changes the 3-line case by one pixel; the colony screens' questions have two lines). The text
colours are the ramp at palette index 0xE3 (the colony screens' ramp is 0xE6); over the galaxy map the original's text is the
darker orange (202,101,8). Keys as in the other question boxes (Y / N, Enter, Escape).

## The answers

* **YES, colony ship** (*verified*): the colony is founded on the planet in the empire's reserved colony slot; the landing scene
  opens ("colony built on ...", the founding facts in the corner, a name prompt for the star with ACCEPT), then the colony screen
  of the new colony; RETURN leaves it for the map. The ship record is freed (mode 5, +0x1C = 0xFFFF, +0x24 = 0, star word 0xFFFF).
  No star report popup follows. The remake founds the same colony record (checked field for field against the original's save,
  data-gated parity case `colony-yes`) but does not show the landing scene or the name prompt yet (follow-up).
* **YES, outpost ship** (*verified* 2026-12-17): no landing scene. A bare colony record in the reserved slot: owner, reserved byte
  +1 = 0xFF, planet word +2, +4 = 0xFFFF, **outpost byte +6 = 1**, no colonists (+0x0A = 0), queue words +0x115..+0x124 = 0xFFFF,
  +0x12F = 4, everything else 0; planet colony word = the slot; star: owner mark +0x14 and controller +0x37 = the empire if they
  were 0xFF, colonised mask +0x38 gets the bit, visited +0x33 stays; ship freed as above. Then the star report popup of the arrival
  (the arrival mask is consumed). `Ai::found_outpost` writes exactly this record (parity case `outpost-yes`, equal to the save).
* **NO** (*verified* 2026-12-17): the box closes and the star report popup of the arrival follows; the ship stays in orbit (mode 0)
  and its colonise order is cleared (+0x1C = 0xFFFF, +0x24 = 0); nothing else changes (parity case `colony-no`, except the star's
  +0x35 "ships present" mask, which the original's refresh sets and the remake's turn leaves to a later step).

## In the remake

`ColoniseShip{ship, accept}` (text form `colonise P SHIP 1|0`, [`../design/commands.md`](../design/commands.md)): YES founds as above,
NO clears the order; both consume the star's arrival bit once no other ship of the empire waits there. The app opens the box after
a turn (before the research box), answers send the command and the map view is rebuilt; further questions follow on the next tick.
NO and an outpost YES now end with the star report (`Session::pending_star_report`, shown by the map's next prompt; further questions
or the research box follow when it is closed). Not done: the landing scene and star name prompt after YES for a colony ship (below).

## The star report (*verified* 2026-12-17, pixel equal)

After NO or an outpost YES the star system popup of the arrival opens: the same box as a click on the star (frame, system display,
fleet strip, CLOSE), but **centred on the screen** (box top-left (147, 104), not at the star's quadrant) and with the title
`E string 456` (remake numbering; the original's text is "<ships> arrive at the <star> system") with the star's name instead of the
name line. Data-gated test: `star_system_popup_data_test` word `arrival` (save after the answer + capture; the NO case differs in one
pixel under the animated planets, the outpost case in none; the pointer rectangle is ignored).

## The landing scene (*verified*, not ported, #205)

After YES for a colony ship (before the colony screen): a full-screen scene. Facts from captures of the English 1.31 (two runs from the
same save and seed gave identical frames: the scene is deterministic):

* A title line at the top ("colony built on <star name>", one line, font 4, light blue-grey) and, once the landers have settled, five
  lines at the top left (planet name with the race colony line, climate word, total population, mineral word, gravity word).
* Ground: a 640 x 480 picture of `PLANETS.LBX` (30 entries, picture with its own 80-colour palette part; for the planet type of the capture
  entry 1: 94 % of the sampled pixels equal). Rows above the horizon are transparent in the picture: the sky is not stored in any LBX (all
  pictures with a palette searched): a generated black field with sparse stars, drawn at run time, not reproduced.
* Two landers animate for about three seconds, then rest at fixed positions; the final frame is static. A click advances: the name
  prompt opens over the scene (a box titled with the "enter star name" text, the current star name in a field, an ACCEPT button), ACCEPT
  leaves for the colony screen.
* Not yet measured: the lander sprites' archive, the sky generator, the planet type to background mapping of the other 29 pictures, the
  text colours.

