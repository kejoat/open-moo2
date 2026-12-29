# The ground combat screen of an invasion (#229)

Status 2026-12-19: read from the 1.31 code (routines 0xB6D05 .. 0xB93A8, *static*) and compared with the running original
(four fights of one invasion, from edited copies of the save `inv`, one of them also in German, 112 screenshots 1.2 to 1.6 s apart with the screen's
counters read from memory at each one; section 9). Facts are marked *verified*, *static* or
*hypothesis*. No game texts appear here: texts are named by their number in the language's string table ("E string",
ESTRINGS.LBX entry 0).

Own names are used for the routines (labels.csv, `ground_*`); the original's names live only in the local `ORIGIN.md`.

## 1. When it appears

Three call sites of the screen routine 0xB7491 (*static*, caller search over the whole program):

| Call site | Context |
|---|---|
| 0xE8C76 | the human attacker chose to **invade** in the popup over a beaten colony (colony beaten routine 0xE87D2, the branch after the choice) |
| 0xE927D | a **computer attacker** invades a colony of a **human** defender (control byte 100); in network play only when the defender is the local human |
| 0xE866E | the display of a battle record (0xE85F7, called twice by the end-of-battle display 0xEA2F1): when the record's ground flag (+0x64) is set |

Not shown (*static*): computer against computer (no call is made, the fight is only calculated), and the risings of
conquered pops (0xED260 never calls the screen). Wherever it is called, the caller saves the random generator before
and restores it after (read and set of the generator state around the call, 0xE925D / 0xE928C), so the screen's own
draws cannot reach the game; before and after the call a flag "fade to the colony palette" is set and cleared (0xC5C7F).
The screen is given the two side blocks (0x37 bytes each, combat.md section 7c) and the generator state **before**
the fight (`seed`, record +0xC6): the fight itself was already calculated by the caller (`ColonyAttack::invade`), the
screen **replays** it from the same seed with the same round routine, so it ends with the same result.

## 2. Frame structure (*static*, the timing *verified*)

One pass of the main loop = one frame = one tick of the 18.2 Hz timer (mark time, ..., release time; *verified*: the
screen's pass counter, a 16-bit global that is **not** reset when the screen opens, advances 28.9 passes per 1.6 s).

Set-up (0xB7491, in this order; *static*): the colony's font, the colony screen's pictures and the combat animations
(section 4), the colony globals (colony, planet, star, orbit), both sides' unit arrays cleared, the **top line** (section
5), the first troops (section 5), the colony's building grid in its second mode (section 4a), the fade out of the old
picture (the standard fade, 10 steps of 10 %), **one drawing pass**, the fade in (10 steps), music track 10, and a wait of
**16 timer ticks** on the still picture. The first troops and the first pass draw from the generator as it stands when the
screen opens; only then the generator is set to `seed` and the loop starts. Per pass:

1. mark time, music (streaming), clear and add the fields, **draw** (0xB7289), flip the video pages, read input;
2. on input (left mouse button, Enter or Escape; section 6): when the fight is still going (both sides' current class byte +0x16
   below 4) and the screen is not yet in fast mode, **fast mode** is switched on; otherwise the screen **ends**;
3. release time (wait for the tick).

After the loop: background music, stop all sounds, the screen returns to the screen it was called from.

The draw pass 0xB7289: when the full-redraw flag is set: fill 0, the two colony background pictures (picture selector 1,
then selector 0: the star field and the planet's landscape, the same two pictures as the landing scene: COLONY2.LBX 49 and the
PLANETS.LBX backdrop of the planet type and scenery); then the two summary boxes (section 3), the colony's buildings
(the colony screen's routine 0xBEBDC on the grid of section 4a; they are drawn **after** the boxes), copy to the back page and set the refresh stencil (the full-redraw flag is cleared). Then the title
line (section 3, in every pass), clip window (0,0)-(639,479), the troops (section 5), the flic queue (explosion pictures), clip off, and
the generator is set to the state saved at the pass start: **the generator state at the start of the pass is restored after all the drawing**, so the
animation's random draws never change the fight; every pass between two rounds draws the same random numbers.
Then the fight: the pass counter is incremented; while both sides' class byte is below 4 and the fight has been started
(the fight-started flag, set by the first pass): every 6th pass (pass counter divisible by 6) or, in fast mode, in every iteration of a
loop that repeats until a side has lost, one **ground round** (0xEC4FE, combat.md 7c) is calculated. In fast mode the
whole fight is therefore decided within one pass (the troop pictures catch up through the totals check, section 5).
*Verified*: rounds come about 3 per second (a fight of 12 against 3+1 troops was over after about 4 s), and the screen
**stays after the fight** until a click or key (class byte of one side 4 and counters frozen over 20 s).

The pass counter (16 bits) is reset by the choice popup over a beaten colony (0xCBAF1), which then counts its own passes
with it, and is not reset by this screen: how long the player looked at the popup decides on which pass the first round
falls and which passes move the pictures on (they change on even numbers). The remake starts at 0.

The title (E strings 0x2F while both sides still fight, 0x3D / 0x3E after: whether the attacker has any troops left;
arguments: planet name, attacker's race name) is centred on column 319 at y = 10 (centred text at column 319);
the first pass after the end sets `title_changed` and a full redraw. *Verified* (screenshot): first text, in the
colony font, over the star field.

## 3. The two summary boxes (*verified* against two captures, see section 9; marked where only *static*)

Drawn only when the `summary` flag (0x17AACA) is set (set by the first pass and whenever the number of columns changes
or a troop dies): the attack box at the left, the defence box at the right.

- the background is **darkened**, not filled: every pixel of the rectangle goes through the first blend table (class 0,
  the same darkening as the build screen's queue box): attack `(2,41)-(259,184)`, defence `(379,41)-(637,184)`; so the
  stars shine through as dark dots. *Verified* (the rectangles to the pixel, edges included). Then the frame picture
  COLGCBT.LBX 21 (261x149) at `(1,40)` / `(378,40)`;
- the **title** is centred on x = 319 at y = 10 in the colony screen's text colours (0xF5 / 0xFD / 0xFC, shadow 0x50):
  **font 3** while the fight runs (E string 0x2F, 217 px wide for the capture's text) and **font 4** after it (E string
  0x3D or 0x3E, 298 px for the longer text). *Verified*, equal to the pixel;
- the heading (E string 0xBB attack, 0x100 defence) is centred on x = **130** (attack) and **508** (defence) at y = 50 in
  **font 2**; the text colours are the three bytes of the empire's colour in a table of the original (own copy in
  `ground_screen.cpp`): colour 0 = 0xEC 0xEE 0xED (red), colour 7 = 0x9A 0x9C 0x9B (brown-orange), slot 0 the glyph
  edges, slot 1 the body; the shadow is black (index 0), which only shows over the stars. *Verified* for colours 0 and 7;
- the **items** (0xB8DBE, one line each, 11 px apart, the first 11 px below the heading, so y = 61, 72 ...): the name at
  x0 + 9 (x0 = 1 attack, 378 defence) in font 2 and the signed value (E string 0x4B, `%+d`) right-aligned to
  x0 + 255. The lines in the order of the side block: byte +0x24 (technology number 9, value +0x24),
  armour (technology number +0x29, value +0x2A), shield (+0x2B / +0x2C), rifle (+0x2D / +0x2E). The **name of
  technology number t is entry 83 + t of the language's TECHNAME list** (*verified* for the armour, the rifles and the item of byte +0x24: the
  names equal the capture, left of the values to the pixel). Then the race bonus lines (*verified* for the first three): byte +0x2F (E string
  0x1B5), +0x31 (0x16C), +0x32 (0x1F1), +0x33 (0x7B, when it is above 0: the computer's bonus at the two highest levels, *verified* 2026-12-24, #653; the release check asked before it is always true in 1.31), the officer line (+0x36).
  The value is the byte itself, signed for +0x2F, +0x31 and +0x33, unsigned for the others; the officer line has
  the officer's **rank word and name** (0x97588, flag 0: E string 776 + level for a ship officer, 782 + level for a colony leader,
  a space, the name; the number is the signed byte +0x36, no line for officer 0 or none) and the word +0x34. *Verified* for a
  ship officer, in English and German;
- the **troop columns** (0xB896D): one column for every class with a non-zero count (+0xA + 2 k), centred at
  `x0 + 0x105 / (n + 1) * (column + 1)` with `x0` = 1 (attack) or 378 (defence) and `n` the number of columns, in
  **font 1** and **the attacker's colour in both boxes** (*verified*: a red attacker's columns in the orange defender's box
  are red); from the bottom up: the combat line `strength - byte +0x33` (E string 0xD) at y = 176, the hit points of a
  unit (E string 0x16 for one, 0x17 for more) at y = 167, the count with the class's name (E string 0xE) at y = 158, the
  class's picture bottom-centred at y = 157 (0xBB723; *verified* for all but the rebels): **RACEICON.LBX entry race x 13
  + n**, race = player byte +0x25 of the block's own player, n = 9 for armour (10 when the player byte +0x12F is 3),
  7 for infantry (8 when the byte +0x1A7 is 3), 6 for militia and 7 for rebels. Class names (0xBB695, the same two bytes
  choose): armour 0xC3 for byte 3, else 0x1F8; infantry 0x1AC for byte 3, else **0x14D**; militia 0x174 (all *verified*);
  rebels 0x1BC (*static*). With the Italian language the count line is `name: number`
  (a format of the program, *static* 2026-12-27; the popup over a beaten colony does the same for the defenders, not for the attacker).
- The numbers of the boxes are those of the last full redraw: a round's loss shows when the falling soldier's picture
  starts to die and once more when it is gone, not at the round itself (*verified*).

## 4. Pictures (COLGCBT.LBX, *verified* by the comparison of section 9)

| Entry | Content |
|---|---|
| 0..4 | 23x27 attacker infantry: 0 walk (11 frames), 1 death (17), 2 fire (12), 3 hit (16), 4 stand (1); 23x27 canvases with a figure of about 10 px (as in the captures) |
| 5..9 | 23x27 defender infantry/militia, same order as 0..4 (11, 17, 12, 18, 1 frames) |
| 10..14 | 37x33 defender armour (4, 16, 14, 15, 1 frames), used when the defender's player byte +0x12F is not 3 |
| 15..19 | the same slots for byte +0x12F = 3 (12, 18, 7, 13, 1 frames) |
| 20 | 9x8 picture drawn at the lower left corner (the pointer) |
| 21 | 261x149 summary frame |

COLONY.LBX 7 (6 frames of 23x23) is the explosion picture. The pictures by state and entry:

| State | attacker infantry | defender infantry | defender armour (+0x12F not 3 / 3) |
|---|---|---|---|
| 1 dying | 1 | 6 | 11 / 16 |
| 2 standing | 4 | 9 | 14 / 19 |
| 3 firing | 2 | 7 | 12 / 17 |
| 4 walking | 0 | 5 | 10 / 15 |
| 5 hit | 3 | 8 | 13 / 18 |

The classes 1, 2 and 3 of a side share the pictures of its class 1; the attacker has no pictures for class 0. A picture's colour block is
replaced by the empire's colours (0xB8EFB: indices 0xC0..0xC7 from the colour array of the player's colour byte,
0xE8..0xEB from the short array; nothing for colour 2).

## 4a. The houses on the field (*verified* for one colony, with and without buildings)

The screen fills the colony screen's 6 x 6 grid (0xBC30B) in **mode 1**: all buildings that are no satellites in the order of their numbers,
then `population / 3 + 1` houses, at most **18** together, each in the next cell of the colony screen's back-to-front drawing
order instead of a random free cell. The house pictures take turns as on the colony screen (by the number of houses so far
and the colony number), the grid is sorted the same way, but no house is moved, the roads are worked out and not
drawn, and there are no plants and no satellites. The colony is the one **after** the fight and the hand-over, so what the bombardment and the
invasion destroyed is missing: the three "rocks" of the captures are the three houses of a colony that lost its buildings; after a failed attack
its two remaining buildings stand among the houses.

## 5. The troops (*verified* by the comparison of section 9, where not marked otherwise)

Two arrays of 40 unit records of 25 bytes (side stride 1000 at 0x196B94). Record: +0 x (s16), +2 y (s16), +5 state
(0 = free, 1 dying, 2 standing, 3 firing, 4 walking, 5 hit), +6 class (it stays after death), +7 side, +8 animation frame
(s8), +9 beam counter (s8), +0xA dy (s16), +0xC "is a target" flag, +0xD target (pointer to a **record**, which keeps
pointing to the same slot when the records are sorted), +0x11 and +0x15 sound handles. A picture is drawn with its **top
left corner** at (x, y).

- **Start** (0xB7825, per side): up to 10 units while a class has fewer pictures than troops (0xB877D, class order 0..3, dying
  ones count as pictures): standing, x = 50 (attack) or 590 (defence) + `rnd(50) - 20`; y = `rnd(85) + 360`, at most 430 (0xB88B2
  draws twice: the first draw is compared with the limit, a **second** one is used), dy = `rnd(3) - 2`; then the sort.
- **Per pass** (0xB7ACC, side 0 then side 1): the totals check (a record of a class in front of the side's current class +0x16,
  i.e. a beaten class, starts to die), every record's turn, the forced pairs, the reinforcements, the sort by `y + picture height` (bubble
  sort, the nearest troops are drawn last).
- **Unit turn** (0xB7E84): the block's loss byte +0x19 equal to the class: the first such record dies, both bytes +0x18 and +0x19 become
  0xFF and a full redraw is due; else the hit byte +0x18 equal to the class: the record shows the hit when `rnd(n)` = 1 with n the records of its class from
  this one on. A firing record without a target takes the first hit or dying enemy nobody aims at, but only when `rnd(n) > 2` with n the
  like-minded records from this one on; without one it walks or stands (`rnd(2)`). With a target the beam is drawn and its counter runs to 11. The frame advances on
  even pass counters; after the last frame (a standing record: at once) the next action follows; then the record is drawn and a walking one steps.
- **Next action** (0xB828C): dying -> the record is free (full redraw); standing -> firing, or walking once the fight is over; firing ->
  `rnd(4)`: 1 and 3 walk, 2 fire again with x += `rnd(3) - 2`, 4 walk with a new dy; after the fight stand; walking -> during the fight
  half the time fire, else half the time stand, else walk on; hit -> standing.
- **Walking**: one column per pass towards the enemy while x is outside 121..458 (only every second frame when the defender has the
  other armour pictures, then for both sides), and dy rows on the frames 0 and 6 (armour: every third frame, without the other pictures).
- **Walls** (0xB83ED / 0xB8575): the picture's lower edge at the end of the next cycle must stay above y = 480 (else dy = -1) and below the **horizon**:
  461 / 430 / 404 / 381 for the top line 0..3; at the horizon a record in front of the slanted edge of the landscape
  (a line (10,361)-(225,461) on the left, (406,461)-(629,364) on the right) turns down (dy = 1). Walking records stop at x = 242 (attack) and 391 (defence).
- **Forced pairs** (0xB7A12): the first dying record nobody aims at gets a shooter: the enemy with the lowest frame that fires without a target, else
  one that stands, else one that walks; with none left an explosion is queued at (x + 15, y + 15).
- **Reinforcements** (0xB87CD): up to 10 per pass, from x = -10 or 640, y like at the start but at most 480 - picture height.
- **Top line** (0xB77A6): 1 when the grid cells 0, 6, 1 or 7 are occupied, else 2 for 12, 2, 13, 8 or 14, else 3. It reads the grid **before** the
  screen fills it, i.e. what the last colony, build or ground combat screen since the program start left there (all empty: 3, also after a ground combat, whose own houses begin at the back).
  *Verified* 2026-12-28 for line 1, row 430 (#2142, two fights with and without a look at a colony before TURN: 13 pictures each); line 2, row 404, is *static*. Classic keeps the line (`Session::ground_horizon`), the Remake always uses 3.

**Beams** (0xB8F5F, 0xB90BA): from the muzzle of the shooter to the body of the target (offsets by side, class and armour pictures), `distance / 5 x beam counter`
along the line, as long as the rifle's beam: 70 / 100 / 20 / 70 / 1 pixels for the rifle technologies 0x49 / 0x65 / 0x80 / 0x8A / 0x91. Each rifle has its
own colours and pattern (flickering ones draw from the generator, which is put back).

## 6. Input and what follows (*verified* for the click)

A left click, Enter and Escape count (0xB7664 reads the combined input); letters do nothing and the right button opens the help
(*verified* 2026-12-23). During the fight a held mouse button counts when it goes down and again when it is let go; **after the fight only the release counts** (*verified* 2026-12-27, 1.31 English, headless:
button held for 1.5 seconds, the screen stays; let go, it ends). F1 to F10 count too (F3 pressed after the fight, 2026-12-27). First input while the
fight runs: fast mode (the fight is decided in the next pass). Input after the fight (or in fast mode once the fight is
over): the screen ends and the caller goes on (the colony's capture / losses, the notice about captured technologies
and the star report belong to the caller). *Verified*: after the click the game continues with the news broadcast
(the turn's next screen).

## 7. Sounds (choice and moment; *verified* 2026-12-24 for the rifle 1, the hit 28, the music and the stop of all effects: every call recorded in a fight of ten shots; the other rifles and the
walking and dying armour *static*; checked by unit tests, never listened to)

SOUND.LBX entries. A shot starts its rifle's sound with the first pass of the beam (technology 0x49: 9, 0x65: 1, 0x80: 19, 0x8A:
13, 0x91: 12); five passes later the hit: 28, or 30 when the target is a dying armour unit; after ten the rifle fades. An
armour unit that starts to walk starts the engine 31, which fades when it stops or dies. Music is track 10 in a loop; on leaving
the background music returns and all effects stop. The fade of a sound is given as 10 ticks of the timer.

The remake plays them through `audio::EffectOrder` (start, fade, stop all). Its fade is half a second.

## 8. Not examined in the running original

**Rebels never stand on this screen**: a rising is only calculated (section 1), and no other fight has troops of their class. A **colony leader** with the troop skill counts in the fight, no line names him
([`original-bugs.md`](original-bugs.md) V181; two fights with one compared 2026-12-28, 26 pictures equal). Not examined: horizon lines 0 and 2, a lost tank, the fade as a picture sequence (*static*),
the help list (0xB9369). Entry 11 of the table of the walk steps is read beyond its end in the original when the other armour pictures
walk (12 frames); the remake uses 0, which equals the captures.

## 9. Comparison with captures (#229, *verified* 2026-12-19)

The remake draws the screen from the player's own data; `tests/ui/ground_data_test.cpp` (data-gated, owner's PC) compares whole
640 x 480 frames with captures of the original, the mouse pointer at the lower left corner excepted. The remake's own turn on the same
saves with the same clicks gives the generator states of the original runs before the fight; these states, the side blocks and the pass counter at the
opening decide every later frame.

| Fight | Covers | Frames | Differing pixels |
|---|---|---|---|
| 12 infantry against 3 infantry and 1 militia, attack won | rifle 0x65, reinforcements, the winners' walk to the middle | 30, passes 7 to 841 | 0 (field of all 30, 13 as whole frames) |
| the same against 5 armour units more, attack won | armour, rifles 0x8A and 0x49, three race bonus lines, officer line, the other infantry picture | 24, passes 23 to 726 | 0 |
| the same with the other armour pictures, attack won | their slower walk, rifle 0x80, an explosion (a unit falls without a shooter) | 24, passes 10 to 776 | 0 |
| 12 infantry against 9 armour units, 3 infantry, 1 militia, attack lost | rifle 0x91, the other end title, buildings on the field | 24, passes 9 to 640 | 0 |
| the second fight with the German program | the German texts | 10, passes 5 to 243 | 0 |

**The enemy lands on the player's own colony** (*verified* 2026-12-28, English 1.31, #1934): four turns of recorded games, the running original from the save with the recorded clicks, 13 pictures each, ours
from the same save. Three fights: 38 of 39 pictures equal, every pixel; the last one lies between two of our pictures. In the fourth the same but for 2,482 pixels of the two darkened boxes, which are
(0, 0, 0) in the original and (0, 4, 4) in ours; nobody can see it, the cause is *open*.
