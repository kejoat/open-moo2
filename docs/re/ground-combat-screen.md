# The ground combat screen of an invasion (#229)

Status 2026-12-18: **static** (read from the 1.31 code, routines 0xB6D05 .. 0xB93A8) plus **verified** observations of the
running original (DOSBox instance 82, one invasion of the edited save `inv`: 12 attacking infantry against 3 infantry and
1 militia, 30 screenshots 1.6 s apart with the screen's counters read from memory at each one). The animation of the
single troops was **not** traced pass by pass in the running original (the live run was cut short, see "Not examined"),
so everything about the troop sprites is static. Facts are marked *verified*, *static* or *hypothesis*. No game texts
appear here: texts are named by their number in the language's string table ("E string", ESTRINGS.LBX entry 0).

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

Set-up (0xB7491): the colony's font, the colony screen's pictures, the combat animations (section 4), the colony globals
(colony, planet, star, orbit), the building array of the colony (the same routine as the colony screen's, 0xBC30B, which
reseeds the generator with the colony number and restores it), the **top line** (below), the two sides' unit arrays are
cleared and filled (section 5); a fade out, palette update, `Fill 0`, one drawing pass, a fast fade in; the generator is
then set to `seed` and the loop starts. Per pass:

1. mark time, music (streaming), clear and add the fields, **draw** (0xB7289), flip the video pages, read input;
2. on input (a key or a mouse click, any of them): when the fight is still going (both sides' current class byte +0x16
   below 4) and the screen is not yet in fast mode, **fast mode** is switched on; otherwise the screen **ends**;
3. release time (wait for the tick).

After the loop: background music, stop all sounds, the screen returns to the screen it was called from.

The draw pass 0xB7289: when the full-redraw flag is set: fill 0, the two colony background pictures (picture selector 1,
then selector 0: the star field and the planet's landscape, the same two pictures as the landing scene: COLONY2.LBX 49 and the
PLANETS.LBX backdrop of the planet type and scenery); then the two summary boxes (section 3), the colony's buildings
(the colony screen's routine; but the capture shows none, see section 9), copy to the back page and set the refresh stencil (the full-redraw flag is cleared). Then the title
line (section 3), clip window (0,0)-(639,479), the troops (section 5), the flic queue (explosion pictures), clip off, and
the generator is set to the state saved at the pass start: **the generator state at the start of the pass is restored after all the drawing**, so the
animation's random draws never change the fight; every pass between two rounds draws the same random numbers.
Then the fight: the pass counter is incremented; while both sides' class byte is below 4 and the fight has been started
(the fight-started flag, set by the first pass): every 6th pass (pass counter divisible by 6) or, in fast mode, in every iteration of a
loop that repeats until a side has lost, one **ground round** (0xEC4FE, combat.md 7c) is calculated. In fast mode the
whole fight is therefore decided within one pass (the troop pictures catch up through the totals check, section 5).
*Verified*: rounds come about 3 per second (a fight of 12 against 3+1 troops was over after about 4 s), and the screen
**stays after the fight** until a click or key (class byte of one side 4 and counters frozen over 20 s).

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
  x0 + 255. The lines in the order of the side block: byte +0x24 (technology number 9, value +0x24: *static*),
  armour (technology number +0x29, value +0x2A), shield (+0x2B / +0x2C), rifle (+0x2D / +0x2E). The **name of
  technology number t is entry 83 + t of the language's TECHNAME list** (*verified* for the armour and the rifle: the
  names equal the capture, left of the values to the pixel). Then the race bonus lines (*static*): byte +0x2F (E string
  0x1B5), +0x31 (0x16C), +0x32 (0x1F1), +0x33 (0x7B, only in a certain release check), the officer line (+0x36).
  *Hypothesis*: their value is the signed byte itself;
- the **troop columns** (0xB896D): one column for every class with a non-zero count (+0xA + 2 k), centred at
  `x0 + 0x105 / (n + 1) * (column + 1)` with `x0` = 1 (attack) or 378 (defence) and `n` the number of columns, in
  **font 1** and **the attacker's colour in both boxes** (*verified*: a red attacker's columns in the orange defender's box
  are red); from the bottom up: the combat line `strength - byte +0x33` (E string 0xD) at y = 176, the hit points of a
  unit (E string 0x16 for one, 0x17 for more) at y = 167, the count with the class's name (E string 0xE) at y = 158, the
  class's picture bottom-centred at y = 157 (0xBB723: the player's troop icon, race dependent; *not* implemented, see
  section 9). Class names: armour 0xC3 / 0x1F8, infantry 0x1AC / **0x14D** (*verified* for a race whose player byte
  +0x1A7 is 1: the infantry is named by 0x14D; so 0x1AC is the case of byte 3; the armour pair is assumed the same way),
  militia 0x174, rebels 0x1BC. *Verified*: lines of the attack box column to the pixel (combat, hits and count).

## 4. Pictures (COLGCBT.LBX, *static*)

| Entry | Content |
|---|---|
| 0..4 | 23x27 attacker infantry: 0 walk (11 frames), 1 death (17), 2 fire (12), 3 hit (16), 4 stand (1); 23x27 canvases with a figure of about 10 px (as in the captures) |
| 5..9 | 23x27 defender infantry/militia, same order as 0..4 (11, 17, 12, 18, 1 frames) |
| 10..14 | 37x33 defender armour (4, 16, 14, 15, 1 frames), used when the defender's player byte +0x12F is not 3 |
| 15..19 | the same slots for byte +0x12F = 3 (12, 18, 7, 13, 1 frames) |
| 20 | 9x8 picture drawn at the lower left corner (the pointer) |
| 21 | 261x149 summary frame |

COLONY.LBX 7 (6 frames of 23x23) is the explosion picture. Slot of a unit picture = picture table [side][class][state - 1]
(side stride 0x50, class stride 0x14, state 1..5: 1 = hit by the kill (death), 2 = stand, 3 = fire, 4 = walk, 5 = hit
reaction, mapping of the five entries per class as listed above: state 1 = entry 1, 2 = entry 4, 3 = entry 2,
4 = entry 0, 5 = entry 3); the classes 1, 2 and 3 of a side share the pictures of its class 1; the attacker has no class 0
pictures. Each picture's colour block is replaced by the empire's colours (0xB8EFB: indices 0xC0..0xC7 from the colour
array of the player's colour byte, 0xE8..0xEB from the short array; nothing for colour 2).

## 5. The troops (*static*)

Two arrays of 40 unit records of 25 bytes (side stride 1000 at 0x196B94). Record: +0 x (s16), +2 y (s16), +5 state
(0 = free, 1 death, 2 stand, 3 fire, 4 walk, 5 hit reaction), +6 class (0xFF after death), +7 side, +8 animation frame
(s8), +9 beam counter (s8), +0xA dy per frame (s16), +0xC "is target" flag, +0xD target (pointer), +0x11 and +0x15
sound handles.

- **Start** (0xB7825, per side): all 40 slots cleared; the number of free slots is limited to 10; for each of up to 10
  units (while a class still has fewer pictures than troops: 0xB877D, class order 0..3, counted over the side's four
  count words) a unit is made (0xB88B2): state stand, x = 50 (attack) or 590 (defence) + `rnd(50) - 20`, y = `rnd(85) +
  0x168` (at most 0x1AE), dy = `rnd(3) - 2`; the array is then sorted by `y + picture height` (0xB7B92, bubble sort,
  swapping neighbours). Extra troops enter later as **reinforcements** (0xB86B4 / 0xB87CD): at most 10 per pass, from
  x = -10 or 640 at y = 0x168 + `rnd(85)` or from the picture's height.
- **Per pass** (0xB7ACC, for side 0 then side 1): first the totals check (0xB7990: a record in state 2 or more whose
  class has fewer remaining troops than pictures goes back to state 1 with frame 0 = dies), then every record's turn
  (0xB7E84), then the forced firing pairs (0xB7A12: a record that nobody shot at is paired with the weakest framed
  enemy; if none, an explosion is queued at the record), then the reinforcements, then the sort.
- **Unit turn**: nothing for a free record. The side block's kill byte +0x19 equal to the record's class and the record
  not already dying: the record dies (state 1) and the kill byte is reset to 0xFF with the full-redraw flag; the hit byte +0x18
  equal to the class: the record reacts (state 5) with probability 2 in the number of active records of the class
  (`rnd(n) <= 1`) and the hit byte is reset. Then the record's picture is chosen by (side, state, class); a firing
  record (state 3) or one with a target takes a target (0xB7E22: the first record of the other side in state 5 or 1 that
  is not targeted), draws a beam (0xB8F5F, line effect picked by the rifle technology number in the side block: ids
  0x49 / 0x65 / 0x80 / 0x8A / 0x91 differ in length 70 / 100 / 20 / 70 / 1, sound handle 9 / 1 / 0x13 / 0xD / 0xC) and plays
  its sound (E sound effects 0x1C or 0x1E when the target dies, 0x1F for a walking infantry); the frame counter advances
  every second pass (pass counter even) until the picture's last frame, then **the next action** is chosen (0xB828C: death
  frees the record, stand goes to fire (when both sides still fight, probability 1/2) or walk, fire goes to walk or
  stand by `rnd(2)`, walk to fire / stand / walk by `rnd(4)` with an x or dy change of `rnd(3) - 2`, hit goes to stand);
  walking records move sideways by one pixel in the direction of the enemy every second frame (x += 1 - 2 * side) and
  by dy with the walk cycle (0xB861F: frame table `{1,0,0,0,0,0,1,0,0,0,0}`; for a defender whose byte +0x12F is not
  3 every third frame).
- **Walls**: a move must keep the record below the top line's y (table 461 / 430 / 404 / 381 by top line 0..3) and
  inside the side's x limit (attack up to 242 on its own side, defence from 391); a record that cannot move turns to the
  stand state and picks a new dy `rnd(3) - 2`; beyond y = 480 its dy becomes -1 (0xB83ED / 0xB8575).
- **Top line** (0xB77A6): from the colony's building array (the 6x6 grid cells numbered row by row from the back): 1 when
  cell 0 is occupied (cell 0 is then cleared), or cells 1, 6 or 7; else 2 when cells 2, 8, 12, 13 or 14 are occupied;
  else 3. The y limit is the troops' horizon: the buildings stand in front of it. *Hypothesis* (not checked in the
  running original): the cell numbering, and that the capture's colony gives line 3.

## 6. Input and what follows (*verified* for the click)

Any key and the left or right mouse button count the same (0xB7664 reads the combined input). First input while the
fight runs: fast mode (the fight is decided in the next pass). Input after the fight (or in fast mode once the fight is
over): the screen ends and the caller goes on (the colony's capture / losses, the notice about captured technologies
and the star report belong to the caller). *Verified*: after the click the game continues with the news broadcast
(the turn's next screen).

## 7. Sounds (*static*)

The beam sounds above (sound effect ids 1, 0xC, 0xD, 0x13 by rifle technology), 0x1C or 0x1E on a kill, 0x1F as the
walk cycle's footstep; streaming music keeps playing; when the screen is left: background music, all sounds stopped.

## 8. Not examined (no live trace)

- The pass-by-pass unit arrays of the running original (so the unit logic above is a reading of the code only), the
  flic queue (explosions, hit hearts) and the exact beam drawing routine 0x13BEC4 (about ten parameters).
- The fade in and out around the screen (fast fade, 0xC5C44) as a picture sequence.
- The hit and kill sound effect ids as numbers of the sound table (the ids above are the routine's arguments).
- The help list (0xB9369).
- Whether the pass counter starts at 0 in a fresh process (assumed, it is a zero-initialised global).

## 9. Comparison with captures (#229, *verified* 2026-12-18)

The remake draws the screen from the player's own data; `tests/ui/ground_data_test.cpp` (data-gated, owner's PC) compares
its frame pixel for pixel with two captures of the original (DOSBox, one invasion of 12 infantry against 3 infantry and
1 militia; save around the invasion, colony of an empire with colour 7, attacker colour 0): the first frame (fight title)
and the last (after the fight, attacker won).

| Capture | Pixels compared | Differing | Not compared |
|---|---|---|---|
| first frame (fight) | 273,875 of 307,200 (89.1 %) | **0** | the troops at the lower corners, three troop icons in the boxes, the three grey rocks of the backdrop, the corner pointer |
| last frame (taken) | 294,975 of 307,200 (96.0 %) | **0** | the standing troops, one troop icon, the rocks, the corner pointer |

Everything else is equal: stars, landscape, the darkened boxes and frames, the title in both fonts, both headings in both
colours, the item lines (names and values), and the three lines of every troop column.

What is **not** matched (open):
- the **troop icons** above the columns (one picture per class, bottom-centred at y = 157; the source is the player's troop
  animation of the race: not found yet);
- the **buildings**: the original draws no colony buildings on this screen (the colony of the capture has four) but three
  grey rocks in a row at about y 290; the remake draws neither (the rocks are not identified: which sprites and why only
  three);
- the **troops**: positions, walking and beams are a port of the static reading (section 5), not compared; the original's
  run was never traced pass by pass. In the remake the unit picture is drawn centred on x (hypothesis) with y as the
  top, the beam is a plain line in the empire's colour (the original uses its generic beam routine by rifle
  technology), and there are no sounds and no fade in (static: the beam sounds by rifle technology, 0x1C / 0x1E on a
  kill; the screen opens with a fast fade).
