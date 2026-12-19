# The animations of the tactical combat screen

Status 2026-12-19 (issue #252, first part: flights, turns, beams). How the 1.31 original shows what happens in a played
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
- The random numbers of the beams come from a copy of the battle's generator, which is put back at the end. *Verified.*

## Flight (`tactical_move_ship`, 0x3ee0f)

The ship first turns to the direction of the flight, then flies in a straight line, **2 pixels a frame** (12 with the fast speed
option, 6 in a network game) from cell to cell, with the engine sound (entry 31) at the start. The engine pictures go on with the
screen tick. The cell box of the pointer is drawn before the ships. *Verified* for the normal speed.

## Turn

Through the nearer side, one facing (22.5 degrees) at a time, one full frame each with a wait of one tick, then one more frame
without a wait. *Verified.*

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
- **Shield:** a beam the shield stops ends a third of the shield's diameter before the target. The shield lights up there: ten pictures,
  the middle ones again while beams arrive, then it fades. The pictures are five views (0, 22.5 .. 90 degrees), mirrored for the rest of
  the circle, in a set for each hull size; another set is taken when a shot got through, one picture covers the whole ship for the
  modification 0x100. Diameters: 25, 46, 63, 76 for the hull sizes, 117, 155, 193, 215 for planets. Sound 38.
  The shield is glass of four colours (20 + 3 i percent); the ship is drawn once more below it, lightened by 30 + 4 k percent.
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

### The bolt

A mixed beam has two colours, the body and the core; sixteen palette entries are made of them: from dark to the body's colour, over to
the core's, and brighter than that. It is drawn in lines of one colour for each pixel:

- **Thin bolt** (`tactical_beam_line`, 0xa6b9c): a core line whose colours rise to the head and a line on each side of it. Every
  eighth pixel is lighter and moves with the frame; some pixels jump by a few colours at random.
- **Wide bolt:** five or six lines that start at one point and spread at the head.
- **The whole line at once:** from the muzzle to the target in every frame; its end shakes by up to 2 pixels.
- **Broad ray:** a wide bolt over the whole way from the muzzle to the target.

### `BEAMS.LBX`

153 entries: 0 the first colours, 1..0x40 bursts at the muzzle (4 kinds x 16 directions, 3 pictures), 0x41 and 0x42 explosions (7),
0x43 shields, 0x58 the ball (4), 0x59 reflecting fields, 0x6d shields a shot got through, 0x81 covered ships, 0x85 planet shields.
The colours 144..175 at the start of a battle come from `SPHERSFX.LBX` entry 0.

## In the remake

The simulation tells what happens through a listener (`sim/tactical_events.hpp`); it runs the same way with and without one. The
screen turns that into a queue of frames (`ui/tactical_anim.hpp`) and shows it before it goes on; the beams of a volley are planned as
a list of things to draw (`tactical_beams.cpp`, `tactical_bolts.cpp`) and drawn over the map (`tactical_beam_draw.cpp`). The key for
AUTO without pauses (z) leaves the rest of the queue out. Sounds go out as `audio::EffectOrder` with the frame.

## Verification

`original/tools/oracle/tactical_frames.py` runs the original's own code for one action from a memory dump of a battle and keeps
every picture it would show, with waits and sounds. `tests/ui/tactical_anim_test.cpp` compares them with the remake's (all 640 x 480
pixels; `anim` lines in the file of `OPENMOO2_TACTICAL_CASES`). Result (2026-12-19):

- Flights: four, 207 frames, turns: three, 12 frames: no differing pixel.
- Beams: 15 volleys with the weapons 1 to 8, 10, 12 and 43, with and without the modifications 0x10, 0x80 and 0x100, hits, misses and
  shields, 1 to 99 shots: 194 of 213 frames have no differing pixel. 18 others differ in 1 to 37 pixels of the ship below a lit shield,
  one has another shield picture; see "Open". Weapon 27: the frames of its volley are equal as well.
- `tactical screen: a battle ends the same way with its animations on, off and skipped`: the whole end state and the number of rounds
  are the same for every battle of the test table.

## Open

- **Not built yet:** missiles and torpedoes, fighters, explosions of ships (the frames after a volley that destroys its target),
  boarding, the other special effects, the options panel. Ships and stacks jump or vanish there as before.
- **Beams that are thrown back** to the firing ship are not shown (the rules count them).
- **The light of the ship below a shield** differs in a few pixels: the original makes its table with a list of the colours sorted by
  red that still belongs to the screen shown before the battle, so the result depends on that screen. *Static*, matched to 93 %
  with one such palette.
- Some shields begin with the picture that covers the whole ship for one frame when the beam is already over: the original reads the
  entry before the first one of its list (an undefined value). Not copied.
- The fast speed option and network games: *static* only.
