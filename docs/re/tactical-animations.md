# The animations of the tactical combat screen

Status 2026-12-19 (issue #252: flights, turns, beams, missiles, explosions). How the 1.31 original shows what happens in a played
battle, in own words with own names (`labels.csv`). The screen itself is in
[`tactical-combat-screen.md`](tactical-combat-screen.md), the rules are in [`combat.md`](combat.md). No game texts here:
weapons are given by their number.

**Marks:** *verified* = the remake's frames are pixel-equal to the frames the original's own code draws (see
"Verification"), or seen in DOSBox; *static* = read in the code; *hypothesis* = a guess.

## The frame loop

- All animations run inside the rules: the routine that moves, turns or fires draws its own frames and returns when they are
  over. Nothing else goes on meanwhile. The effects switch (word 0x1918f6) leaves them out. *Static.*
- A frame = the background page (map, panel), the ships, the effect, the page flip. The page with the panel is drawn anew only at
  certain moments, so **the panel keeps showing the ship as it was before** the flight, turn or volley. *Verified.*
- **Pace:** a flight waits for nothing but the page flip, so it shows one frame for each picture of the display (60 a second in the
  640 x 480 mode). Turn steps and the frames of beams, shields and damage numbers wait one tick of the timer (18.2 a second).
  *Static*; the rate of the waiting screen is *verified* in DOSBox.
- **Clicks** during an animation are lost: the buttons are not looked at, and the press is forgotten. *Verified* (DOSBox, flight).
  Under AUTO the turn of a ship asks for a click before, between and after its actions (0x29837); whether one made during a flight stops AUTO is *open*.
- The random numbers of the beams come from a copy of the battle's generator, which is put back at the end. *Verified.*

## Flight (`tactical_move_ship`, 0x3ee0f)

The ship first turns to the direction of the flight, then flies in a straight line, **2 pixels a frame** (12 with the fast speed
option, 6 in a network game) from cell to cell, with the engine sound (entry 31) at the start. The engine pictures go on with the
screen tick. The cell box of the pointer is drawn before the ships. *Verified* for the normal speed.

## Turn

Through the nearer side, one facing (22.5 degrees) at a time, one full frame each with a wait of one tick, then one more frame
without a wait. *Verified.*

## While the computer plays a ship

Its own ships and, with AUTO, the player's. *Verified* with a recorded battle (see "Verification").

- **Pictures:** one when the ship's turn starts, one more when the view has to jump to it, then one after each of its weapon slots, whether that
  slot fired or not (0x455a4, 0x2f4ee). The next ship follows at once, also over the end of a round. Making the whole screen again (0x2c601)
  always shows it as a picture of its own: after a turn on the spot to face the target (0x3fa61), after a jump of the view, after the box of
  a boarding or a raid. A box that was closed also leaves the word 0x19194C, so the ship's turn ends with one picture more (0x4337b), with the
  ship's own panel and after the draw of the self-destruct check. The box that says that a monster has taken a ship (0x29790) does the same.
  *Verified* 2026-12-23.
- **The stored screen** (0x124dec stores, 0x124d41 brings it back): a flight stores its still picture, with the other ships and stacks in it, and it
  stays until the whole screen is made again. The pictures of a launch and those after a weapon slot (0xaf4b8, 0x2f4ee) draw all ships and stacks
  over it once more, so an engine or a trembling fighter shows two of its frames at once. Every picture of a volley starts with it as well
  (0xa833a, 0xa8957), so do the numbers of a hit (0xa94a9) and every step of a turn on the spot (0x3f7c0). *Verified.*
- **Stacks aimed at a turning ship** are drawn with the ship over the still picture. Only the still picture of a flight leaves them out (word
  0x191904, set at 0x3f05c); for a turn on the spot they are in both and show two frames at once. *Verified.*
- **A stack that reaches a ship during its turn on the spot** hits it there and then: in the pictures of the hit the ship is drawn apart, over the
  stored screen, with the panel as it was last made. *Verified.*
- **A ship right of the view** is not drawn at all when no cell of it is in the view (0x33b19), though the picture of some hulls starts a pixel
  further left. *Verified.*
- **Colours of the weapon list:** when AUTO was just switched on, no line is lit or dark any more from the second picture on.
- **The panel** is made when the ship's turn starts and when the whole screen is made again, not for each shot or step. Only after a shot the
  weapon list and the systems list are drawn once more, but on the page behind: they change in the second picture after the shot. The portrait
  and its bars stay.
  The portrait also keeps the facing of that moment. Ships without a drive that turn at the start of a round do not make it again. *Verified.*
- **Weapon list:** all lines have the normal colour (0x2e2cd). After the current ship (or the planet) has shot at stacks, the lists are drawn again before
  the pictures of the next fighter attack (word 0x1918f4), so weapons lost since are gone there; the portrait and its bars stay. *Verified.*
- **Tabs and AUTO:** the screen is made without the tabs and with AUTO as the player at the screen has switched it (0x2c6ba). Each
  picture then draws the tabs and all buttons over it (0x34921, from the end of 0x2f4ee) if the word 0x191900 is 1: AUTO is on for the current ship.
  The ship order (0x455a4) sets that word only after the first picture of the new ship, so this one still goes by the ship before: the
  player's ship after one of the computer has no tabs in it, the computer's ship after one of the player with AUTO still has them once.
  **The first ship turn of a battle** has the lit tab also when the computer plays it, unless AUTO is on for the side of the player at the screen. Reason: every picture draws the buttons whose
  click fields exist (0x11E718, called by 0x124ECB). The routine that makes them (0x465D0) leaves them out for a computer's ship and with AUTO; the battle calls it once before a ship
  is named (0x48A43) and next with the second ship's turn. The pictures before that call (the first one, two when a ship of the player begins) are without them. *Verified* 2026-12-28 (#1781: the number of fields and the tab's pixels at every picture of the first two turns; two recorded battles with AUTO).
- **No ring** round the ship.
- **Radar** (0x2f172): it belongs to the panel, so all blobs keep their places from when the screen was made. Each picture then draws the
  current ship's pulsing blob where the ship is now (0x2f4ee), so after a flight there are two blobs until the screen is made again. The old
  one keeps the pulse of the moment the flight began, because the flight's still picture becomes the stored screen (0x3ee0f, 0x124dec). Instead of that, for
  ships of a human player whose turn has had a pass without a move (word 0x1918da = 2), ships and stacks are drawn a second time as they
  are now, the current ship not on top and without its pulse. So a missile just launched is a dot on its own ship. The still picture of a flight draws
  all things of the radar anew and the later pictures keep them. While stacks fly, the radar shows them where they were when the panel was
  made. *Verified* 2026-12-23.
- **The missile warning** takes the radar's place only in the turn of a ship of a human player (0x2fd2e): monsters, raiders and the computer keep the radar.
  *Verified.*

## Beams (`tactical_beam_effect`, 0xa8197)

When a ship fires, all its beam slots together are one volley. If the target is not completely on the screen the view goes there
first, which is one frame of its own.

- **List:** one entry for each weapon slot that fired, up to 16. Two entries can be on the screen at once; the second place starts
  when the beam in the first one is 9 frames old or over. Each place has sixteen palette colours of its own (144..159, 160..175).
- **Frames of a beam:** frame 0 is only the burst at the muzzle. Then the head moves by the weapon's speed along the longer
  axis. The number of frames is (range + shown length) / speed, at least 3; from more than 6 frames on the beam is twice as fast. The
  beam has arrived when the head is at the target or in the last two frames.
- **Pulses:** the modification 0x80 fires a beam three times, one after the other. The weapons 1, 2, 27, 40, 43 and 46 draw three beams
  behind each other (frames n, n + 1, n + 2); for 27, 40 and 43 the modification also doubles the speed and halves the length.
- **Fire points:** a slot leaves the ship from 1 point up to 10 shots, 2 up to 29, 3 up to 59, 4 up to 98, 5 from 99 on (weapon 27:
  at least 2). With an odd number the last one is the middle of the ship. The others are in `FIREPTS.LBX`: one entry for each ship
  colour, after a 4 byte header 16 bytes for each ship picture, 4 points of two 16 bit numbers (x, y). The side the target is
  on picks the first point, (0x1a, 0x18) is taken away and the rest is turned with the ship. Monsters fire from the middle.
- **Misses** go past the target: each beam gets its own offset, drawn at its first frame, up to half the shield's diameter.
- **At the target** an explosion of 17 x 17 pixels runs while the beam is there (`BEAMS.LBX` 0x41, 0x42), with sound 29 (a stack: 28).
- **Shield:** a beam the shield stops ends a third of the shield's diameter before the target. At the planet the diameter for this is that of slot 0's
  hull class (63), not of the shield that is drawn (0xa6eae, 0xa96d2; *verified*). The shield lights up there: ten pictures,
  the middle ones (4, 5 and 6) again while beams arrive, one picture a tick, so about six pulses a second (seen in the remake's battle pictures, whose frames equal the original's, 2026-12-29, #2438), then it fades. The pictures are five views (0, 22.5 .. 90 degrees), mirrored for the rest of
  the circle, in a set for each hull size; another set is taken when a shot got through, one picture covers the whole ship for the
  modification 0x100. Diameters: 25, 46, 63, 76 for the hull sizes, 117, 155, 193, 215 for planets. Sound 38, or 42 while a beam is thrown back ([`game-audio.md`](game-audio.md)).
  The shield is glass of four colours (20 + 3 i percent); the ship, or the planet (0xa9e69), is drawn once more below it, lightened by 30 + 4 k percent.
- **Light in the pictures** (*read*, 2027-01-01, #2641): in the ten pictures of a planet's shield (`BEAMS.LBX`) the white spot at the hit grows in 0 to 4, fades in 5 and 6 and is gone from 7 on, so
  under fire the light jumps at each return to 4. The burning web (`CMBTSFX.LBX`, four pictures for each view) is four separate sets of flames of about equal light: 26 to 31 percent of its places
  change by a tenth of white or more at each step. The web that opens (20 pictures, 19 for the smallest hull) ends in six whole balls, turned another way than the web that stays.
- **A stack that is shot at** loses the units a beam has destroyed from the picture after the hit on (0xa8f5d). *Verified.*
- **Colours:** the palette entries 144..175 of the last beams stay for all pictures that follow, also in the glass over other ships. *Verified.*
- **Damage numbers** stay nine frames and move one pixel up and one aside in each: the damage behind the shield in the reds, what the
  shield took 20 pixels to the left in the blues, on the far side of the target.

| Weapon | Sound | Kind of beam |
|---|---|---|
| 1, 2 | 12, 15 | short wide bolts, three behind each other |
| 3, 4, 9, 41 | 1, 23, 19, 19 | thin bolt; heavy: the whole line at once |
| 5, 6, 8, 10, 12 | 9, 14, 22, 2, 13 | wide bolt; heavy 5, 6 and 8: the whole line, heavy 12 (and 5 with 0x100): broad ray |
| 7, 11, 42 | 11, 21, 21 | broad ray over the whole way |
| 27, 40, 43 | 5 | bolts with a ball at the head; its four pictures go on with every ball drawn in the battle |
| 46 (stored energy, see below) | 18 | wide bolt, pink |

"Heavy" is the modification 0x10. The numbers for each weapon (colours, length, speed) are in `tactical_beams.cpp`. The weapons 9, 11, 40,
41 and 42 are *static* only.

**Number 46 is no weapon.** The weapon table ends with number 45. The number only names the look of the energy that a ship has stored
in its special 10 and releases before its weapons fire (`combat_energy_discharge`, 0x3b077; the range band must be below 8, see
[`combat.md`](combat.md)): always one shot and so one fire point, with what the hit did as its number, as a volley of its own. *Verified.*
The two marks of the hit are swapped there: the shield lights up when the energy went through to the hull, and stays dark when the
shield took it (a bug of the original that only changes the picture; kept). *Verified.*
**Stored energy glows** round the ship as long as it lasts (`ship_energy_ring_draw`, 0x3b3ed), below the ship's picture: `CMBTSFX.LBX`
0x33 for hull class 0, 0x32 for 1 and 2, 0x31 for 3, 0x30 for 4 and 5, frame (tick / 2 + ship) modulo the count; the ship of an
animation that is drawn apart shows frame 1. Not for a ship held in stasis, by a black hole or in a web. *Verified* for class 0.
With 46 in a weapon slot, which no design has, the original reads the bytes behind the table, the first row of the next one, as a
weapon: the damage of 11872 seen in the first part of the work came from there and not from a rule.

### Beams that are thrown back

Special 26 throws single shots of a volley back (the rule is in [`combat.md`](combat.md)). The list then has an entry more behind the weapon's own:
the same weapon with the damage done to the ship that fired. *Verified* with 15 volleys (445 pictures, 2026-12-22).

- The weapon's own beam flies first. When it is over, or nine pictures after its start in the second slot, the field lights up at the target:
  `BEAMS.LBX` 0x59 + 5 x size + turn, as glass and mirrored like a shield, 29, 52, 71 or 86 pixels wide. A beam that comes while the field is lit
  and does nothing to the target ends a third of the field's width before it.
- Then the volley stands still and the shot flies back as a volley of its own: from the target to the ship that fired, from one fire point (weapon 27: two),
  from a third of the field's width off the middle, while the field is lit at the ship that threw it back. It has its own flash, sound, shield light and number, and
  ends when all of them are over. After one more picture the rest of the list goes on.
- The picture in which the way back begins was already drawn once: that one is never shown, but it takes a tick, and its ships are still below the next one.
- **The field's pictures** are counted by a number that never starts again at 0: the field has all its pictures the first time and is only a
  short flash afterwards.
- **The panel:** what the shots did to the current ship is on its portrait and bars from the second picture on; the lists of the panel follow after the volley.
- **Two numbers at once:** when a number has been shown for its nine pictures, the next one of the list is left out of that picture and goes on in the one after it.
- The end of a bar is grey as soon as anything is lost, also when the loss is less than a pixel.

### The bolt

A mixed beam has two colours, the body and the core; sixteen palette entries are made of them: from dark to the body's colour, over to
the core's, and brighter than that. It is drawn in lines of one colour for each pixel:

- **Thin bolt** (`tactical_beam_line`, 0xa6b9c): a core line whose colours rise to the head and a line on each side of it. Every
  eighth pixel is lighter and moves with the frame; some pixels jump by a few colours at random.
- **Wide bolt:** five or six lines that start at one point and spread at the head.
- **The whole line at once:** from the muzzle to the target in every frame; its end shakes by up to 2 pixels.
- **Broad ray:** a wide bolt over the whole way from the muzzle to the target.

### The light of the ship below a shield

The sixteen tables that lighten a ship (`brighten_tables_build`, 0x12e9a1) are made while a battle loads, with the search for
the closest colour that all remapped pictures use ([`star-system-popup.md`](star-system-popup.md) "Palette quantiser"). That search
works on a list of the colours sorted by red, and at this moment the list is still the one of the **screen before the battle**: the
window in which the place of the battle was chosen, with the galaxy map's palette and the colours of that system's planets in
192..255. So the same volley lightens a ship a little differently at another star. *Verified* (2026-12-20): with the palette read from the
running game in that window all 1280 compared table entries are right, and every frame of the volleys with a lit shield is equal but
for two frames with two pixels each. The remake keeps the palette of the window for the battle (`ui::TacticalSetup::screen_before`); without
it (the computer attacks, no window) it takes the map's. At the extra star no window but a film comes before the battle: ten pictures of a lit shield there differ in up to 400
pixels (2026-12-23, *open*; that the film's palette is the cause is a *hypothesis*).

### `BEAMS.LBX`

153 entries: 0 the first colours, 1..0x40 bursts at the muzzle (4 kinds x 16 directions, 3 pictures), 0x41 and 0x42 explosions (7),
0x43 shields, 0x58 the ball (4), 0x59 reflecting fields, 0x6d shields a shot got through, 0x81 covered ships, 0x85 planet shields.
The colours 144..175 at the start of a battle come from `SPHERSFX.LBX` entry 0. They are **black** instead when a ship of a fleet or of the
extra star carries weapon 0x25 or 0x26 (looked up at 0x48457), or the colony has the defence building of its record byte +0x160
(0x3a142, bit 2): the tables of those weapons' glasses are made then, and that clears the entries (0x48887, 0x489c8). It shows in the first
picture of the first volley and in whatever uses these colours before it. *Verified* (2026-12-23: one battle with the building and two at
the extra star start black, sixteen without them do not; weapon 0x26 in a fleet: 2026-12-24, 162 of 162 pictures of a battle).

## Missiles and torpedoes

- **Launch** (`tactical_launch_fx`, 0xaf37e): a sound, then the new stack flies 3 steps of 12 pixels (one of 36 with the fast speed
  option), one full frame each without a wait. The weapons 19 and 40 fly on at once until they arrive. Sound by weapon: 14, 15, 16 and 17
  have entry 32 at four speeds (+500, 0, -1500, -2500 samples a second), 18, 19 and 20 the entries 61, 60 and 59, all others 32. *Verified*
  but for the fighters.
- **Flight** (`tactical_move_stacks`, 0x44ea4): the stacks of a side fly together; one full frame for each step in which at least one
  of them is on the screen. *Verified.*
- **Caught in the field** of special 0x13 (`combat_field_catches`, 0xac472): 15 pictures of `CMBTSFX.LBX` 0 round the ship, one tick each,
  sound 4 until the end. The entry has seven pictures and nobody sets the first one again: the next catch of the battle goes on where the last one
  stopped (*verified* 2026-12-24, five catches in the battle with the monster of side 13; the first catch of a second battle in the same run went on, too: the picture stays loaded, with its place in memory and its number, *verified* 2026-12-24). The picture's own colours replace 144..175 and stay. A stack of which nothing is left is still drawn as one
  unit meanwhile. The view goes to the ship first if it is not on the screen. *Verified* but for the view.
- **Hit:** when the hit did anything, the shield lights up once where the stack came from and the damage number rises on the right; with
  nothing taken by the shield only the number is shown, nine frames. *Verified.*
- The sound of a shield (38) is deeper the larger the ship: 2500 samples a second less for each hull class, 15000 for a planet.

- **Web:** the lasting damage at the start of a round (0x4a5ce) hits all four facings. If anything was done, the numbers of the four together rise as
  for a stack's hit, but no shield lights up. The view goes to the ship first if a part of it is outside. *Verified* 2026-12-23.

### The units of a stack (`tactical_draw_stack`, 0x3c2dc)

A stack is drawn as number / 5 + 1 units, up to 9 missiles or 4 torpedoes (18 flies like a missile); fighters as number / 4. An odd one
flies in the middle, the others stand round it in places that depend on the facing (a table of 8, for torpedoes 4 places for each of the
16 facings); two missiles stand at half the distance, and which of the places three missiles or two torpedoes take changes with the parity
of the stardate. The units are drawn from stack 299 down to 0. Every unit drawn moves the picture on by one, so each shows another frame:
unit n has frame (start + n) modulo the number of frames (4; weapon 19: 6). The start is 0, but (tick + stack) modulo 3 for a stack that is
aimed at the current ship and for weapon 19. *Verified* for missiles and torpedoes.

The clipped draw leaves out a run of pixels that would start in the last column (0x1489f4), so a unit that only reaches column 639 is not seen (*verified* 2026-12-23).
A stack is drawn as a whole or not at all: only when the cell of its middle is on the screen (0x3ce4f). *Verified* with fighters at the left edge.

## States of a ship

What special devices leave on a ship is part of every picture of the map (the routine that draws a ship, 0x30062, and the background).
*Verified* with 15 turns and flights (hull classes 0 to 5, several facings); the pictures are entries of `CMBTSFX.LBX`:

- **Cloaked** (record byte 0x40): in the states 1 and 5 the ship's picture is darkened: `COMBAT.LBX` 0x31 holds 15 maps of 60 x 60 steps
  (map (tick + 2 x slot) modulo 16, at most 14); each pixel goes down its colour ramp by that number + 2 (at most 15; half as much in
  the side ramps 64..79) and vanishes at the ramp's end. In the state 4 only a thin outline (colour 5) is left, of both sides' ships, and
  only while it is the player's own turn; else nothing is drawn.
- **Held by a field** (byte 0x4A not 0xFF): a glass ball over the ship, entry 0x35, 0x3A, 0x3F or 0x09 (hull class 0, 1..2, 3, 4..5) +
  the step of the facing, mirrored like the ship, in the glass of the shields.
- **In a web** (word 0x43 above 0): entry 0x1F, 0x1A, 0x15 or 0x10 + a step, frame = tick modulo the number of frames.
- **In a black hole** (byte 0x137 not 0xFF): entry 0x2E - (hull class + 1) / 2, frame (tick / 2) modulo 8, + 8 while more than one turn is left.
  Only the first of these three that applies is drawn.
- **Towing beam** (byte 0x42 = the ship it holds): entry 2, frame 6, laid along the line between the middles of the two ships below all ships:
  turned in whole degrees, stretched to the line's length (`picture_along_line`, 0x130098). While one of the two flies, frame
  tick modulo 3 + 4, and all ships are drawn again over the still picture.
- Web, hole and towing beam have tables of glass of their own, made while the battle loads if a ship has the device: the beam from the colours
  80..87 (23 + 3 x (class - 1) percent), the hole from 144..159 (60 + 2 x class), the web from 177..191 (30 + 6 x class, at most 100).
- A picture that goes through a bitmap (these, the shields) is drawn frame over frame from the first one on, also when its frames are complete.

## Special devices at work

What is drawn while a device is used, before its effect counts. The view first goes to the target if a part of it is outside (not for the
hole and the towing beam). All pictures are entries of `CMBTSFX.LBX`; "line" = laid from the middle of the firing ship to the middle of the
target like the towing beam. With the fast speed option every second picture is left out (not of the web and the towing beam). SOUND = entry of `SOUND.LBX`.

| Weapon | Pictures | Ticks each | Sounds |
|---|---|---|---|
| 0x20 (field, 0xac87a) | entry 1 as a line, 7 pictures, the firing ship over it; then the glass ball of "Held by a field" at 0, 10 .. 90 percent of its size | 2, then 1 | 10, 10 again |
| 0x22 (gyro, 0xac136) | one picture; entry 8 as a line, 8 pictures; 8 more with the last three in turn while the target makes a step each; then it spins as many steps as the rolls gave, about 130, without the beam; the damage number | 0, 1, 2, 0 | 11, 11, 3 |
| 0x23, 0x2D (web, 0xacf83) | entry 0x0E flies from ship to ship, 6 pixels a picture (24 with AUTO), then entry 0x24 .. 0x27 (hull class 0, 1..2, 3, 4..5) opens in the glass of the web (AUTO: every second picture) | 0 | 27, 68 |
| 0x25 (black hole, 0x3b627) | entry 0x2F as a line **below all ships**, 12 pictures; it ends half of its height (entry 0x2F) above the target's middle | 1 | 10 |
| 0x26 (converter, 0xad98a) | entry 0x28 as a line, 18 pictures; from the tenth on entry 0x29 over the target; the damage numbers | 2 | 20 |
| 0x27 (towing beam, 0xad3ca) | entry 2 as a line below all ships, pictures 0 to 7; then the whole screen again | 1 | none |

- The colours of the lines come from the pictures (entries 1 and 0x2F, 0x28 their own, the gyro's from entry 0x44: palette entries 144..175). They are
  drawn as colours, only the towing beam is glass. The hit of the converter has a glass of its own: the colours 144 + 2 x class of entry 0x28,
  53 + 3 x (class - 1) percent.
- During the gyro's pictures the map lies below them as it was in the first one, so the engines of the other ships are drawn over each other. While
  the target spins nothing else moves.
- **Cloak** (0xacb4a), one tick a picture, sound 10, only for a ship of which a part is in the view: the ship gets dark (24 pictures) when its cloak closes at
  the end of its side's turn, bright again (24) when it fires or boards, goes out of sight (60) and comes back dark (36). The darkness has levels: level
  0 is the plain ship, 6 the cloak that stays; a pixel goes down by map x level / 4 steps up to level 4, then by map + level - 4. The level is
  picture / 4, 6 - picture / 4, picture / 3 (at most 20) and 12 - picture / 3; the map is picture modulo 16. The effects switch only counts for a
  ship that fires or boards.
- **Teleporter** (0x3e598): when the new place is outside the view, the view jumps there first, which is one picture (*verified*). Then 10 pictures without a wait, the ship loses 10 percent more of its pixels in each at the old place and gets them at the
  new one; sound 55, its pitch (2 - hull class) x 2500: lower for the hulls above class 2, higher for the two smallest (*read* 2026-12-28). In the first one the list of weapons is a black box. Each partly dissolved picture takes a draw from the game's random stream ([Q8](original-bugs.md)).

## Retreat (`0x32d94`)

A ship that retreats leaves at the start of its side's turn, whoever plays it. The panel stays as it was last made. *Verified* with recorded
battles for ships of both sides (hull class 0, 20 pictures each).

- One picture with the view at the ship (another before it when no corner of the ship was on the screen). It turns towards its side's edge,
  facing 8 for the attacker and 0 for the defender, one picture a step.
- Then a flash opens in front of it: `CMBTSFX.LBX` entry 0x2A, 20 pictures of 59 x 157, one a tick, with colours 144..175 of its own that stay
  afterwards. The gap between the ship and the flash is 28 pixels for the attacker and 31 for the defender, counted from half the width of the ship's picture
  (without its empty border). The flash is kept 4 pixels away from the upper and left edge and inside the map on the right.
- The ship flies into it: 9 (attacker) or 10 (defender) pixels a picture for the first five, then 8. It is cut off at the middle of the flash
  (column 33 of the flash, 30 for the defender), so it vanishes there; the flash closes without it.
- Sound: entry 52, 2500 samples a second lower for each hull class above 2 and higher below. With the fast speed option or in a network game every
  third picture and three times the way (*static*).

## Fighters (`tactical_fighter_attack_fx`, 0x3e1a4)

Fighter stacks (weapons 28 to 31) launch and fly like missiles. The raiders (side 8) have pictures of their own for the first type, the block after
those of the empires (0x4a269; *verified* 2026-12-23). A stack of fighters is drawn as number / 4 units (at most 9) in the
same places as missiles; the picture of a unit goes on with the screen tick when the stack is aimed at the current ship. **In
flight the units tremble:** in every picture whose screen tick is a multiple of 3 each unit is moved by rnd(3) - 2 pixels in both
directions, from a generator that is seeded with the time of day (hundredths of a second) + the unit's number + the stack's number and
put back afterwards. *Verified* with the time of day 0 (the emulator's); the remake uses its own tick counter there.

When a stack of fighters arrives at its target (ship or stack) the attack is shown, if the effects are on and nobody fast
forwards. The option for fast animations does not matter (*static*, 0x3dac0; OpenMOO2 left the attack out with it until 2026-12-23):

- If the target is not completely on the screen the view goes there first: one whole picture of its own. *Verified.*
- **Beams:** the stack is left out of the picture and its units are drawn over it where the stack is, without trembling. Each
  frame stays one tick. In every frame one beam leaves each unit (from 2 pixels up and to the left of its place) for the middle of
  the target, always in the first of the two beam slots; the weapon is the best defensive beam weapon of the stack's side, the
  one the rules use for the fighters' shot. It is the ordinary beam of that weapon (see "Beams") but *bare*: no flash at the
  muzzle, no explosion and no shield light at the target, nothing ends it short of the target, at least 2 frames
  (not 3) and, for a weapon without mixed colours, at most 20 pixels long at speed 5. The sound of the weapon starts with the
  first frame of every unit. The units' pictures go by the tick after the map's, and lists of the panel that were drawn again show from the second frame on
  (*verified* 2026-12-23, an attack on the planet in its own turn). The routine that gives a unit's beam its next picture (0xa9033) puts the random state back at its end, so each frame draws its pixels
  from the same state. **Exception:** once the beam of an earlier unit is over, it returns early (0xa90e9) for the units behind it that still fly, and
  their two rnd(3) of the arrival stay in the game's stream (original-bugs.md Q8; *verified* 2026-12-23).
  Frames are drawn until the beams are over, one empty frame included. *Verified* for the weapons 1, 3, 6, 10 as the fighters'
  beam, with 3 to 12 units, at the faster and slower speed of the beams.
- **Damage:** then the damage numbers of the hit rise as for a stack that hits a ship (nine frames, to the right of the ship, the
  stack drawn again with its trembling). Nothing is shown for a hit that did nothing. A number at a stack of missiles starts 8
  pixels to the right of and above its middle, without a blue one (*static*, built).
- A stack that has attacked flies on to its launcher in a later turn when it has no attack left; nothing is shown when it arrives
  there. *Verified* (the bombers with one attack).

`tactical_destroy_animation`, 0xaec7b)

Pictures of `CMBTSFX.LBX` 3 (hull class 0), 4 (1, 2) or 5 (3 to 5), one tick each, every second one with the fast speed option. The ship is
drawn for the first half of them. One more full frame follows without a wait. *Verified* for class 0.

- In the first picture the list of weapons in the panel is an empty black box; the list comes back with the second one. *Verified*, kept.
- **Sound:** hull class + rnd(3) - 1: 0 and 3 entry 29, 2 and 5 entries 30 and 43, else entry 24. The rnd(3) is drawn from the battle's
  own random numbers (Q8 in [`original-bugs.md`](original-bugs.md)). *Verified* for class 0.
- **Monsters** (sides 10 to 14) have pictures of their own that replace the ship at once: 16 frames for its facing, one pair of entries for
  each kind of monster from 0x45 on (the larger one for hull class 2), and the sounds 62 to 66. One frame without
  a wait comes before the last one. *Verified* for the sides 10, 12 and 14.

## Blasts (`combat_spherical_effect`, 0xade18)

Weapon 44 and 36 (`CMBTSFX.LBX` 0x34), weapon 13 (entry 6), a ship whose drive is destroyed (`SPHERSFX.LBX` 0) and a ship that destroys
itself (1). The map is drawn once; after that each picture is drawn over it, one tick each, one time more than there are pictures (the last one
is shown twice).

- All ships the blast reaches are drawn again in every frame, each moved aside by rnd(5) - 3 pixels both ways while the front passes it,
  also from the battle's own random numbers (Q8).
- A ship that explodes falls in: its picture turns one facing a frame and shrinks by 10 percent of its size a frame (a ship that destroys
  itself: 8 percent from the fourth frame on) by leaving out pixels. It is gone below 2 percent.
- The blast is glass: 15 colours of its picture's palette part, 53 + 3 (i - 1) percent. Entry 6 is drawn with the glass of the shields.
- Then all damage numbers rise together, always on the right of the ship, for 9 frames. The ships of the blast's map stay below the ones drawn
  now, so the dark edges of their earlier engine pictures show (*verified*). A number that ends makes the next one in the list wait for a
  frame, so every second one ends a frame later (*verified*).
- Then the ships the blast has destroyed break up, one after the other.
- Sounds: weapons 20; a destroyed drive 47 and 8, once in ten also 33; self-destruction 25 and 8.

*Verified:* the weapons 13, 36 and 44 and a destroyed drive, also with the fast speed option (weapons 13, 16 and 44). *Static:* a ship that
destroys itself.

- When a ship that this blast has destroyed explodes itself, its blast is drawn over the map of the one before: that map stays the stored screen until the
  whole screen is made again. *Verified* 2026-12-23.

## Bombs (`tactical_bomb_fx`, 0x33f60)

Bombs (weapon kind 3) do their damage first; then the pictures of the slot follow, only with the effects on. *Verified* 2026-12-23 with one salvo of explosive
bombs; what is marked *static* below was only read in the code.

- The view goes to the firing ship if a part of it is outside. The whole screen is made again and every picture is drawn over it, one tick each. The first
  one still has the lists of the panel from before.
- **Way:** the bombs fly from the middle of the ship to the middle of the planet, 6 pixels a picture (12 with the fast speed option, *static*): `CMBTMISL.LBX` 0x90 + facing
  (0..15), for biological loads 0xA0 + facing (*static*), the corner 17 pixels up and left of the point. The picture goes on with every draw.
- **A ship with special 0x23** (*verified* 2026-12-24 with a recorded battle): a beam (0xad7f5, `CMBTSFX.LBX` 0x0F as a line, 8 pictures, sound 20) sets them down near the planet and they fall
  from there. The point is found in steps of 20 pixels: the first one whose squared distance is at most the squares of half the planet picture's width and height
  + 0xE10. All eight pictures of the beam still have the lists of the panel from before the bombs, and the ship, drawn once more over the beam, is one
  tick ahead of the map; the panel is made anew after the beam.
- **At the planet:** `CMBTSFX.LBX` 7 (7 pictures, corner 12 pixels up and left of the middle) with sound 24. At the same time the damage rises from (8, -8) to
  the right, nine pictures; people killed by a biological load 10 pixels further left in the greens from 0x50 on (table 0xa65d5, *static*).

## In the remake

The simulation tells what happens through a listener (`sim/tactical_events.hpp`); it runs the same way with and without one. The
screen turns that into a queue of frames (`ui/tactical_anim.hpp`) and shows it before it goes on; the beams of a volley are planned as
a list of things to draw (`tactical_beams.cpp`, `tactical_bolts.cpp`) and drawn over the map (`tactical_beam_draw.cpp`); stacks, break-ups
and blasts are in `tactical_hits.cpp`, their pictures in `tactical_effects.cpp`, the places of a stack's units in `tactical_formations.cpp`. The key for
AUTO without pauses (z) leaves the rest of the queue out. Sounds go out as `audio::EffectOrder` with the frame.
In the Remake, when no frame follows, the closing fades of a device, jump, cloak, missile field or bomb hit go out as the last frame ends (#2670).
Classic leaves them for the next frame. The timing of these fades in the original has not been verified.

## Verification

`original/tools/oracle/tactical_frames.py` runs the original's own code for one action from a memory dump of a battle and keeps
every picture it would show, with waits and sounds. `tests/ui/tactical_anim_test.cpp` compares them with the remake's (all 640 x 480
pixels; `anim` lines in the file of `OPENMOO2_TACTICAL_CASES`). Result (2026-12-19):

- Flights: four, 207 frames, turns: three, 12 frames: no differing pixel.
- Beams: 15 volleys with the weapons 1 to 8, 10, 12 and 43, with and without the modifications 0x10, 0x80 and 0x100, hits, misses and
  shields, 1 to 99 shots: 194 of 213 frames have no differing pixel. 18 others differ in 1 to 37 pixels of the ship below a lit shield,
  one has another shield picture; see "Open". Weapon 27: the frames of its volley are equal as well.
- Missiles, torpedoes, break-ups and blasts (2026-12-19): 23 actions with the weapons
  13 to 20, 36 and 44, with hits, kills by structure and by drive, several kills, the field, monsters and the fast speed option: 510 of 528
  frames have no differing pixel, the other 18 differ in 2 to 27 pixels of the ship below a lit shield (see "Open").
- Fighters (2026-12-19): 9 actions (weapons 29, 30, 31 with 3 to 12 units, targets on and off the screen, the fighters' beam weapons 1, 3,
  6 and 10, the return flight of a bomber): 306 of 306 frames have no differing pixel. One more with point defence at stack
  number 0 as well (2026-12-22): a shot that misses is spread as if it went past the planet, because the original only asks for target number 0;
  and the panel with its radar stays as it was before the stacks started.
- Special devices, cloak and teleporter (2026-12-22): 22 actions (weapons 0x20, 0x22, 0x23, 0x25, 0x26, 0x27 and 0x2D, hull classes 0, 3 and 4, two
  directions, the fast speed option; the four changes of a cloak; one teleport without the two places of the ship): 826 of 826 frames have no
  differing pixel.
- `tactical screen: shown missiles and explosions do the same as others`: 2 x 24 volleys for each battle of the test table, told and not
  told, end in the same state with the same random state.
- `tactical screen: a battle ends the same way with its animations on, off and skipped`: the whole end state and the number of rounds
  are the same for every battle of the test table.

- A battle recorded in the running German 1.31 (2026-12-22): two ships and a base against a ship of the computer, AUTO from the first round, compared
  picture by picture with the remake that starts from the same state (`battle` lines in the file of `OPENMOO2_TACTICAL_CASES`). Of the 1583 different
  pictures of nine rounds 1577 have no differing pixel, in the same order and with no picture of the remake between them that the
  original does not show. The other six are the first ones, while the player's ship waits for its first order: the page read at the flip has no lit
  tab and another frame round the systems window, but four screenshots of the same moment (German 1.31, pointer at four places) show both as the
  remake does. So they are no fault of the remake; that both are drawn after the flip is a *hypothesis*.
- **A battle with weapon 0x26 in the fleet and one with a bomber that has special 0x23** (German 1.31, prepared saves, 2026-12-24): 162 of 162 and 272 of 291
  pictures. The other 19 are the known ones: nine of a teleport's noise and ten of lit shields.
- **The random state** at the end of all 37 ship turns of that recording is the same. For the last ship of a round the recording's last picture is
  older than the draws at the end of the side's turn that follow; with these the state equals the one of the next recorded picture (7 of 7).
- **Five more battles with AUTO on both sides** (German 1.31, 2026-12-22/23), compared from the first picture to the last one before the game leaves the
  battle. In each the first four or five pictures differ, while the player's ship waits for its first order (see above); everything else but the lit
  button below has no differing pixel, in the same order:
  - a retreat on each side: 248 of 253;
  - raids with the transporter: 102 of 111; four others are the box with the CLOSE button lit by the key that closed it (the remake closes at once);
  - two ships launch fighters, which fly, attack and come back: 474 of 478 (the clock that seeds their tremble stood still for the recording);
  - raids and captures, among them the computer taking a ship of the player: 118 of 127, five of the others are lit CLOSE buttons;
  - a capture that ends the battle: 14 of 20, one of the others is a lit CLOSE button.
  - The retreat of the last ship ends four of them. The random state at the start of every ship turn is the same in all five.

## Open

- **Shield light:** the brightest values of the light's mask (29, 31, 143) point far behind the sixteen tables that lighten a ship. What the original reads there is
  undefined, so a few pixels in up to six pictures of a flash stay different. *Verified* with the memory of the running game; not copied.
- **Bombs:** a replay from a battle state alone stops at the first bomb that hits the colony, because the colony's losses need the whole game. The pictures up to
  there are equal but for the number, which then only counts the bombs before it.
- The boxes after a boarding and a raid are in [`tactical-boarding.md`](tactical-boarding.md).
- The pixels a teleporting ship loses are not the original's: it picks them with a table of noise from its program, the remake with noise of its own.
- The routine that sends an enemy ship to a random place (0xabff3, with the beam 0xad7f5) has no caller that was seen and is not built.
- The counter of the field that throws beams back is never set to 0 again, not even for the next battle; the remake's goes on as well (*static*).
- Some shields begin with the picture that covers the whole ship for one frame when the beam is already over: the original reads the
  entry before the first one of its list (an undefined value). Not copied.
- Network games, and the fast speed option outside the special devices: *static* only.

## The pace between (#2427, Remake only)

The Remake's switch of the fast animations has a third place, on the options panel (its lamp is lit on the left side, a tooltip names the place) and on the settings page. It shortens what the original's fast animations
shorten, by half as many pictures, and leaves alone what they leave alone (beams, the towing beam, the web, waits):

| | normal | between | fast |
|---|---|---|---|
| flight of a ship, steps of 2 pixels | every one | every second | every sixth |
| launch of a stack | every one | 2 of 3 | every third |
| explosions, a ship that breaks up, special devices, cloak, teleporter | every one | 3 of 4 | every second |
| retreat | every one | 2 of 3 | every third |
| bombs on their way, pixels a picture | 6 | 8 | 12 |

Of a flight exactly half as much would be 7 of 12 steps; every second one lets the ship move evenly. The battle is always played as at the normal speed: the word of the original's switch stays 0, only
the listener is told less (`TacticalBattle::show_half_pace`, `sim::shown_at_half_pace`, `TacticalPlayer::next_picture`). So this pace never changes a battle, also without `fix.combat.screen_independent_rules`.
