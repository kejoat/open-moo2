# The galaxy map (main screen): layers, coordinates, sprites

Status 2026-12-13 (issue #61). How the 1.31 original draws the static parts of its galaxy map, in own words with own
names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and
live memory reads; **verified** = reproduced pixel for pixel against raw DOSBox captures (headless DOSBox Staging
0.83.1, English 1.31 install, test config) by the remake's C++ code (`src/ui/galaxy_map.cpp`, data-gated test
`tests/ui/galaxy_map_data_test.cpp`). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); save fields:
[`formats/save.md`](formats/save.md) ("Galaxy block after the ship table"). No game data here.

## Screen layout and coordinates (verified)

- The map window is the screen rectangle **(22, 22) to (527, 421)**, inclusive (506 x 400 pixels). Everything of the
  map is drawn with this clip rectangle; the frame picture around it is drawn with the whole screen as clip.
- The two words ZOOM are part of the frame picture only (rows 445 to 452, columns 249 to 292); the pictures of the two pressed halves cover the rows 428 to 443 and 455 to 473. The pressed pictures of the six
  screen buttons hold all the words of their half (*read* in the pictures, 2026-12-31, #2626).
- Galaxy coordinates (the star table's x/y, 30 units per parsec) become screen pixels per axis as
  `screen = (g - view) * 10 / scale + 21`: the difference is a 16-bit value, the division truncates toward zero
  (signed), and 21 is the screen position of the view's top-left corner. `scale` is 10, 15, 20 or 30 (tenths of a
  galaxy unit per pixel); `view` is the galaxy point at the window's corner.
- The galaxy's extent and its largest scale depend on the star count (set at a new game, stored in the save):

| Stars | Extent (galaxy units) | Whole-galaxy scale | Zoom cap |
|---|---|---|---|
| up to 20 | 506 x 400 | 10 | 0 |
| up to 36 | 759 x 600 | 15 | 1 |
| up to 54 | 1012 x 800 | 20 | 2 |
| up to 72 | 1518 x 1200 | 30 | 3 |

  At the whole-galaxy scale the extent fills the map window exactly (759 * 10 / 15 = 506).
- **After loading a save the map shows the whole galaxy**: scale = the whole-galaxy scale, view (0, 0), starfield
  offsets 0. The view fields the save also holds are not used (verified: a save made while zoomed in, scale 10 and
  view 264,199, reloads as scale 15, view 0,0, and its screen equals the screen of the unzoomed save).
- **Sprite step** (size of star sprites and nebula pictures, 0 = largest .. 3): the step of the current scale (10 -> 0,
  15 -> 1, 20 -> 2, else 3), but at most the zoom cap. So a small galaxy always uses the largest sprites; zooming in
  on a larger galaxy makes the sprites larger.

## Layers in drawing order (verified unless marked)

The map is redrawn every main-loop pass; the static background (steps 1-5) is drawn once after a change and the rest
on top of it every pass.

1. **Base palette** `FONTS.LBX` palette 0 (entry 1).
2. **Starfield**: `STARBG.LBX` 0, 1 and 2, three 640x480 layers drawn in this order, each **four times** at its
   offset (ox, oy), (ox - 640, oy), (ox - 640, oy - 480), (ox, oy - 480) so it tiles when shifted; clip = map window.
   The offsets are 0 after a load. A view change moves layers 0, 1 and 2 by one, two and four times the way, always in the same direction,
   wrapped to 0..639 / 0..479 ("Zoom, keys and clicks"; *verified* 2026-12-24 with the six words 0x19197E to 0x19198E read after two ways, a zoom in and a zoom out).
3. **Frame**: `BUFFER0.LBX` 0 at (0, 0) (640x480 with a transparent hole over the map window); its palette part
   sets colours 0..191; clip = whole screen.
4. Wormhole lines (section "Wormhole lines": drawn again over the nebulae every pass) and the lines of relocated
   ships (section "Relocation lines").
5. **Nebulae**: `STARBG.LBX` 6 + 4 * kind + step (12 kinds x 4 sizes, entries 6..53) with the **top-left corner** at
   the nebula's converted coordinates; clip = map window. Then the **star names** (section "Star names", verified)
   and the panel readouts (texts, see "Stardate readout" and "Panel values").
6. **Black holes** (stars of spectral class 6): `BUFFER0.LBX` 184 + step, centred on the star (see below); clip = map
   window; animated: 16 frames, two passes each. Every hole has its own counter (0x1912F2, one byte for each of the first eleven); they start two passes apart in the order of
   the star table, so **each hole shows the frame after that of the one before it** (*verified* 2026-12-24 with four holes, the counters read four times; the same was seen on a new
   map with three, [`new-game.md`](new-game.md)). They are drawn whatever the position (the clip cuts them).
7. Gate marks (section "Marks at a star"), the movement lines and "eta" texts of the viewer's fleets, the glowing star
   names (section "Marked names and icons"). The fleet icons themselves come after the stars (step 9, section "Fleets").
8. **Stars** (classes 0..5) in star-table order: `BUFFER0.LBX` 148 + 6 * class + size + step (six sprites per class,
   sizes 33, 29, 25, 23, 21 and 17 pixels square; star size 0 = large .. 2 = small), frame 0, centred; only stars
   whose centre lies strictly inside the window border (21 < x < 527 and 21 < y < 421); clip = map window.
   **The stars of 1.31 never twinkle** (*verified* 2026-12-24): the pictures have 5 frames and the drawing code can play them, but nothing calls the routine that would choose a star
   (0x85F2F); every star's counter (+0x64) stood at 255 and no pixel round 35 stars changed in 14 pictures. The random state stays unchanged while the map is shown (25 seconds, *verified*).

9. **Fleet icons** (after the stars, same clip; verified 2026-12-15, issue #108, section "Fleets").

## Star names (verified 2026-12-15, issue #74)

Drawn once per background redraw, after the nebulae and before black holes and stars (so sprites cover names), for
every star that is not a black hole, **whatever its position** (the clip rectangle = the map window cuts them per
pixel: a zoomed-in view shows "ak" of a name whose star is left of the window).

- **Which stars:** the name is shown when (a) the star has a **derived owner** (below) that is one of the empires 0..7,
  in the colour of that owner's empire colour (player race block +0x11, 0..7); or (b) the viewer has explored the star
  (bit n of star +0x33 for empire n): plain colour; otherwise nothing. Checked with save variants (colony of an unmet
  empire, explored and unexplored stars, an unset owner byte; all as expected).
- **Forms of a name** (verified 2026-12-19, #254, edited saves at three scales):

| When | How the name looks |
|---|---|
| every colony at the star is an outpost | small letters, and every colour slot but the first one palette step darker (a plain name two steps). The colonies of **all** empires count, also of those the viewer has not met; at a star the viewer has not explored the Remake counts those he can know of (`ViewOptions::unmet_hidden`, #1614) |
| two or more empires the viewer knows have colonies there | one name in the colours of all of them, side by side in the order of the empires: each gets `colonies * ceil(width / all colonies)` columns (computed in tenths). No outline |
| the viewer sees everything (player +0xE75 or +0x8BA) and has not explored the star | the name in round brackets, in the colour of its derived owner, else plain (the lore byte +0xE75 is set the moment a hired officer has the lore skill, so also in the middle of a turn: the guardian's reward officer joins in the battle step and the map under the boxes after it shows the names; *verified* 2026-12-19, #286, capture and save before and after) |
| the viewer has promised the star to another empire (star +0x67 + viewer = that empire) | a line under the name, as wide as the name, in a colour of that empire; at the scales 10 to 20 a second row one shade beside it |
- **Derived owner** (verified 2026-12-15, issue #91): the original does **not** use the owner byte stored in the save
  (star +0x14, often 255 for colonised stars in edited saves); it recomputes the byte for every star when the free map
  comes up, after a load and at some places of a turn (between them it stands still: section "Behind the windows of a turn"): it counts the colonies per empire (planet of each of the five
  orbit slots -> colony -> owner byte) but only for the viewer itself and for empires the viewer has met (player +0x584 +
  n non-zero), or for every empire when the viewer sees everything (+0x8BA, or the lore byte +0xE75; the latter
  *verified* 2026-12-24, #639: a save whose viewer has met nobody shows the eight colonised stars of the others in their
  owners' colours with the byte set, the six explored ones without brackets; the small
  map of the fleets screen has the colours too); the viewer owns the star when it has a colony there, otherwise the empire with the most colonies (the
  lower number on a tie), otherwise none (255). Seen in the running original: a save whose colonised stars all had owner
  byte 255 had every byte set to the colony owner after the load. Names of such stars equal the capture (owner colours,
  all stars); the remake derives the same in `sim::galaxy_view` from `Star::colonies`.
- **Font by map scale:** 10 -> font 3, 15 and 20 -> font 2, 30 -> font 1 (*verified*, names equal at all four scales).
  Horizontal spacing is set to 1 for every font; outline style 4 (all eight neighbours, see
  [`formats/lbx-fonts.md`](formats/lbx-fonts.md)).
- **Colours** (palette indices of colour slots 0 and 1; fonts 1..3 use no other slot): plain 1 and 12; outline 2, but
  the outline of slot-0 pixels is 1. Per empire colour number 0..7 (slot 0, slot 1): (74, 79), (99, 104), (111, 116),
  (12, 22), (63, 67), (149, 154), (46, 51), (86, 91), read from captures with all eight colours set by save variants.
- **Position:** width w = sum of glyph widths + 1 per glyph; left = star x + 1 - w / 2 (integer); top = star y + half
  the star sprite's width (33, 29, 25, 23, 21, 17 by size + step, as for centring) - star size (0..2). In the **whole
  galaxy view** (scale = whole-galaxy scale) a name with left < 22 is moved to left = 22 and one reaching past
  x 527 to left = 528 - w; zoomed in there is no such moving.
- **Zero-width glyphs** (verified 2026-12-15, issue #92): codes the font has no picture for (width 0, for example codes
  of 0x80 and above, such as the umlaut codes a player can type into a name) add `0 + spacing` to the width w as for
  every code, and inside the map they also advance the pen by the spacing (checked with names with leading and middle
  high codes). A name that is **moved to the border** (left = 22 or 528 - w) is drawn **without** that advance: the
  glyphs after a zero-width code sit one pixel (the spacing) further left per such code, the position `left` itself is
  computed from the full w. Trailing codes change nothing visible. Eight captures (one or three codes, leading, middle,
  trailing, both borders) and the six of the tester equal after the change. Unexplained why the original differs
  (the routines read in the disassembly use the same width tables); not checked: a zoomed-in name cut by the window
  edge (no moving there).
- **Not explained:** 25 pixels in one capture (scale 10 save, a name at the right border over a star) show a pattern
  of the original where the remake draws the name outline; the case ignores that rectangle.

Reproduced by `draw_galaxy_map` (`src/ui/src/galaxy_map.cpp`) with the text drawer `render::draw_text`
(`src/render/src/text.cpp`); the data-gated test compares eleven captures (strict: two with five empire colours;
text-pixel mode `textonly=1` for explored-star captures made before the wormhole lines were drawn, #222): all
equal, among them the live zoomed capture (scale 10, view 264, 190).

**Centring:** a star or black-hole sprite is placed at `centre - (w - 1) / 2` on both axes, `w` = its width (the
original keeps a run-time table of these widths: 33, 29, 25, 23, 21, 17 for stars, 39, 33, 33, 24 for black holes,
i.e. width - 1 for the 40, 34, 34, 25 pixel black-hole sprites; both give the same offsets).

**Clipping** follows the picture blitter's rules, which differ from a plain masked copy when a picture is only partly
inside the clip (stored 0 bytes become transparent, the right edge is cut per run): see
[`formats/lbx-images.md`](formats/lbx-images.md) "Drawing and clipping". Example on the map: a starfield run that
starts on column 527 is not drawn although 527 is inside the window (seen in the captures as black pixels there).

Not on the map screen: the `BUFFER0.LBX` entries 92..147 (31x31 animations with a palette part 0+22) are not the
galaxy-map stars (earlier notes said "star sprites BUFFER0 92.."; the map uses 148..187).

## Fleets (verified 2026-12-15, issue #108)

Method: headless runs of the English 1.31 on the corpus saves and on 24 edited variants (ships moved, owners and states
changed, scanner and stealth fields set, three map scales), memory dumps of the original's fleet tables next to raw
screen captures, then an exact picture match of every icon at the position its table record names. The remake draws
the icons with `ui::draw_galaxy_map` (`draw_fleets`) from `sim::GalaxyView::fleets`; tests: `tests/sim/player_view_test.cpp`,
`tests/ui/galaxy_map_test.cpp`, data-gated comparison in `tests/ui/galaxy_map_data_test.cpp` (cases with ignore rectangles for the not drawn parts).

**Fleets are not stored.** The original groups the ship table each time it redraws after a change (a routine run at
the load and after every ship change): every ship in mode 0, 1 or 2 (orbit, transit, move ordered; modes 5 free and 6
queued are skipped) joins the first fleet that has the same `star_or_trip`, the same x, y and the same owner, else it
starts a new fleet; fleets are kept in the order of their first ship. (The original keeps them as chains of ship slots:
a 5-byte-per-ship table and a list of chain heads.) A ship ordered to move has `star_or_trip` = 1000 + destination star
and, in transit, 500 + destination star (verified: ordered 1008, after the turn 508; the earlier note "a counter" was
this number), so ships of one star split into an orbiting fleet and an ordered fleet.

**Which fleets the viewer sees** (verified with 20 variants; own fleets are always seen). Unless the viewer's player has
the "sees everything" byte (+0x8BA) set, every ship of another owner is tested alone and dropped when it fails; a fleet
without ships disappears:

- *Scan value* at the ship: the largest of (a) for each colony of the viewer: base range + the colony's range buildings
  - parsecs between the colony's star and the ship; (b) for each ship of the viewer in mode 0..2: base range - parsecs
  to it, +2 when the viewer's ship has the working special number 5 (installed bit set, damaged bit clear). When
  the parsecs are 0 the value is 1000 (same spot). Start value -300 (no colony or ship: nothing foreign is seen).
  Distance in galaxy units = larger axis difference + half the smaller one; parsecs = (units + 29) / 30.
  Base range 2; the three player bytes +0x1CC, +0x18B, +0x1B7 equal to 3 give 4, 6 and 9 (the last that applies
  wins; start games had +0x1CC..: 1, 1, 1 and a colony with building id 40, so the effective range was 4). Colony
  range buildings: building ids 40, 8 and 41 add 2, 4 and 6 (the small, the middle and the large orbital base, [`rule-tables.md`](rule-tables.md); the bytes are read
  at colony +0x136 + id, seen: the start colony has id 40).
- *Stealth value* of a ship of empire 0..8, or of a monster owner (9 and up) that can move (parsecs a turn, ship
  +0x14, above 0; the older notes took this byte for the shield, which is +0x12): owner 8: -5; empires 0..7 whose player byte +0x8BB is 1 (racial stealth): 500; else -hull class when the
  ship is in transit, else 0; plus 500 for each of the three special numbers 31, 6 and 23 whose bit is set in the
  **damaged** field (+0x76) - the 1.31 behaviour that fixes-140b23.md item 7 describes (the installed bits do nothing).
  The ship is seen when stealth <= scan value (variants: an owner-1 ship with the racial byte hidden at 3 parsecs
  and seen on the colony's spot; each of the three damaged bits hid a ship, the installed bit did not).
- A monster (owner 9..14) that cannot move (+0x14 = 0: the guardian and all that stand guard) is seen only when the viewer has explored the star whose number is in the
  ship's `star_or_trip` (explored bit n of star +0x33 for empire n). A moving monster has a number of 500 or more,
  so it is not seen this way (verified: ordered and in-transit monsters with +0x14 = 0 were hidden at explored
  stars; the original then reads far outside the star table, so a stale byte there could show one, hypothesis).

**Icon records.** The icon list is rebuilt from the fleet list in its order (verified with 14 captures: kinds and
positions of every record equal the formulas below). A fleet gets a *slot* from its first ship:

| Slot | When | Position of the icon's top-left corner |
|---|---|---|
| 5, in transit | mode 1, or `star_or_trip` >= 500 below 1000, or not at a star | ship position on the map minus (w / 2, h / 2) of the picture BUFFER0.LBX 205 + step (the four own-colour-0 icons: 11x11, 12x11, 12x10, 16x12 give offsets (5,5), (6,5), (6,5), (8,6)) |
| 1, ordered | `star_or_trip` >= 1000 and the ship is exactly on a star | the left slot below |
| 0, 2, 3 at a star | `star_or_trip` < 500 (the star number) | see below |

(An ordered fleet whose destination is the star it stands at gets no icon of its own in the original's list code;
*static*; a click on the star where the fleet stands plans a trip of 0 turns, not such an order, [`fleet-panel.md`](fleet-panel.md) "Status line".) For stars, with `d` = the star sprite width (33, 29, 25, 23, 21, 17 by star size + step,
as for the names), `left, top` = the star centre minus d / 2, `c` = 1 - step, `w` = width of the fleet's own icon:

- slot 0 (top right of the star): x = c + left + d - w / 2, y = top + c - 1;
- slot 1 (top left): x = left - w / 2 - c + 2, y = top + c - 2; for owners 10 and up at map scale 10 or 15 x - 2 (seen
  at scale 15 with owners 10, 11, 14 and not owner 9, nor at scale 20; scale 10 is asked for in the same line of the program, 0xA0A5C, and only human orders are ever seen on the map, so no
  played game shows a monster in this slot);
- slots 2 and 3 (left column): x = (slot 1's x) - 1, y = (slot 1's y) + (11 - step) * (slot - 1).

The slot of a fleet at a star: the per-star counter starts at 2. The first fleet seen at a star gets slot 0. Later
fleets get slot = counter (2, then 3 for all following; they overlap) and the counter rises to at most 3, except that
a fleet of the **viewer** arriving when the slot-0 holder is foreign takes slot 0 and sends that fleet to the slot
the counter has reached (verified with seven fleets at one star: the own fleet in slot 0, the first foreign fleet
demoted to slot 3, the second foreign fleet in slot 2).

**Pictures.** `BUFFER0.LBX` entry for picture number `p` (the empire's colour number for empires 0..7, the owner number
itself for 8 and the monsters 9..14; absent player records give colour 0) and sprite step `s` (0..3 as for stars):
`p` < 8: 205 + 4p + (3 - s); `p` = 8: 237 + (3 - s); 9..14: 241 + 4 (p - 9) + s (the monster entries count the other
way). Always **frame 0**: the original sets the frame to 0 before each draw (the 8 stored frames are not played; the
animation counter that moves every pass is only used by the movement lines). Icons are drawn after the stars from the
last list entry to the first, so the first is on top; the clip is the map window; blitter rules as for stars. A fleet
selected in the fleet popup is drawn only on every other pass (blinking; the remake does the same).

**Icon order (verified 2026-12-15, issue #130).** The icon list is not kept in fleet order: after it is built, and only
when it holds an icon in transit (slot 5), the original sorts it by slot number, highest first, with its C library's
`qsort` (comparison: second slot minus first slot). That sort is not stable, so the order of equal slots (and with it
the icon that ends up on top of the overlapping slots 2 and 3, since the first icon of the list is drawn last) follows
from the algorithm: fewer than 16 icons: a shell sort with the gaps 3 and 1 (insertion with a step of one gap);
16 or more: a quicksort whose pivot is the middle element (30 to 42 icons: median of first, middle, last; more than 42:
median of three medians of three, spaced n/8 apart), moved to the first place, with a partition that gathers equal
elements at both ends and moves them to the middle afterwards, handling the smaller part first. Reproduced in
`sim::sort_icons`; the order of a 19-icon capture (ten fleets at one star) comes out exactly, and the home-star icons
of that capture match pixel for pixel (before, the list was kept in ship order).

The icon of the fleet whose panel is open blinks (section "Marked names and icons").

## Behind the windows of a turn (verified 2026-12-29, issue #1780)

The windows after a turn (summary, leader's offer, reports, questions; [`turn-reports.md`](turn-reports.md) section 1) lie on a map that is not quite the map of the new turn.
Method: seven turns of played games ended again in the running 1.31 (English, headless); at every window and on the free map after the last one the star table, the empire's record, the
list of fleet icons and the picture were read.

| What | Behind the windows | How it was seen |
|---|---|---|
| owner of a star (+0x14: colour of its name, and whether an unexplored star has a name at all) | as noted near the end of the turn's calculation, **before the contacts are worked out** (step 41) | an empire met in this turn: its stars (2, 3, 5 and 5 of them in four games) stay without its colour behind every window, also behind full screens between them, and all change at once on the free map |
| fleets | the icon list of the same moment, **before the turn's research** (step 31) | a better scanner learnt in this turn: 6 icons behind every window, 7 on the free map (the seventh a foreign fleet the new scanner reaches) |
| a leader hired in a window who knows the whole galaxy | a star of **one** empire gets its colour on the free map only; a name shared by **several** empires has all their colours at once, whatever the noted owner says; a star without a name so far has it at once in brackets (*static*) | six stars; behind the summary that followed two of them could be seen, still grey (the report of #1780). With a colony of a second empire put to one of the two while the offer was open, its name had two colours behind that summary, the other one stayed grey |
| lines and "eta" of fleets under way | none | 2026-12-27, #1763 and #1780, also in recorded games: behind the windows of the battles ("attacks", the report "Combat at") and behind the summary. The windows lie on the map as 0x84e9d draws it (background and the layers of the measuring map, 0x8440e: no lines; *static*) |
| date, star pictures, numbers of the panel, explored stars | those of the new turn (the new ships' command points excepted, [`turn-reports.md`](turn-reports.md)) | the same pictures; the star reached in the turn was marked explored behind its first window |

**How it works** (*static*, agrees with everything seen). 0x8A4C4 writes the owner of every star and lists the fleets anew. A turn calls it last at the end of step 29 (the recall of ships
without supply); later only when a ship is sold in a deficit (step 31) and when an empire joins another one (step 46). After the turn 0x8B956 shows the windows, and only after the last one 0x8A84B
notes owners and fleets again (0x8A503, 0xA0305). In between they are noted anew
- when a ship has settled at a star asked about in a window (0xFDB01);
- when a window has led to a colony's own screen or the landing scene and another kind of window follows;
- when the ground combat screen was shown in the battles and the map was not drawn again after it (flag 0x191F39, cleared by the next picture of the map, 0x84E9D). The questions and reports of the battles draw the map, and
  so do the films, whose frame lies on it (0xC6313; *static*). The laboratory with the captured technologies (0x10D0DA) does not: *verified* with conquests in a turn that also brought a first contact, with and without a
  captured technology: the flag stood through the laboratory, and the star of the empire just met had its owner behind the first window already;
- with several people at one computer when the next one sits down and a window waits for him (0xF3AE4): there nothing old is shown.

**The name uses the old owner and the new contacts:** the owner's colour needs, besides the noted owner, a colony at the star of the viewer or of an empire he has contact with *now* (0x78F4B), whichever
it is. So an empire met in the turn shows late, but the names of one whose contact was lost lose their colour at once (*static*; seen in memory only: the five stars still held the old owner, no window over the map came
in that turn).

After a **load** nothing old is left: the owners are written anew before a window that still waits (*verified*: the same offer of a leader once in the turn, 2026-12-29, without the name of a star of the empire just met, and once after loading the save made after it, 2026-12-19, with it).

*Classic* does the same (`sim::HeldMap`, kept in `Session::NewShipsCount::map` from the turn to its last window), the Remake shows the new turn at once. Not followed: a colony's own screen before another window (no map is seen between them); the sight lost with
an own ship that is sold in the deficit of the same turn; a settlement base that founds its colony with the landing scene switched off (the original goes on with the old owners then).

## Movement lines and "eta" texts (verified 2026-12-15, issue #113)

Verified with 15 captures of the headless original (English 1.31) against the remake pixel for pixel (`phase=any` in the
data test; the lines, the texts and the icons around them are all unmasked). The line routine runs once per redraw
after the star marks and star names, **before the icons** (icons and stars cover the line ends; in the remake the lines
come after the black holes and before the star sprites, which matches every capture), once per icon record from the
last to the first. Both the line and the text of one fleet are drawn before the next fleet's line.

**Which fleets.** The fleet's first ship must have a trip number from 500 to 1499 (500 + star in transit, 1000 + star
ordered) and the star number must be a real star. Then one of: the fleet is the viewer's own; or it is foreign, its first
ship's mode is not 0 (not in orbit) and the viewer has a colony at the destination star or any outpost (colony byte +6
set) is there. The first test reads the viewer's bit of the star's byte +0x38, not the colonies (read from the code, *verified* 2026-12-23
with an edited save whose bits were 0 at the viewer's colonies: no line, no text); the remake looks at the colonies, which is the same for
every save the game wrote itself; the outpost may belong to an empire the viewer has not met, at a star he has never seen, and the Remake then draws no line (`ViewOptions::unmet_hidden`, #1615);
or it is the **selected fleet**: the fleet whose panel is open (*verified* 2026-12-18, #222, below).

**None behind the windows of a turn:** section "Behind the windows of a turn". Classic hides them until no window of the turn is left (`GalaxyMapScreen::hide_movement` / `show_movement`).

**Line.** From the icon's centre to the destination star's centre. Icon centre = icon top-left + (w/2, h/2) of picture
BUFFER0 entry 205 + (3 - step) (the colour-0 icon of the current step; the original uses +4, +4 on other screens).
Pattern of eight palette indices, own fleets (viewer): 110 111 114 116 116 114 111 110; all others: 73 74 77 79 79 77
74 73 (the bytes sit in the data segment next to each other). The pixel k of the line, counted from its end with the
smaller row (after the clip, below), gets entry (phase + k) mod 8; the counter is the animation counter 0..7 (it is driven by a
timer, so lines of one pass can be drawn at counters one apart: seen once in flight-10 where one line differs by one step).
Direction: for a line that runs down (to.x > from.x with to.y >= from.y, or to.x <= from.x with to.y > from.y) the pattern
is used as it is with phase 7 - counter; otherwise the pattern is mirrored and the phase is the counter.
Pixels: the original clips the line first (columns, then rows; the end points move, so the pattern starts at the clipped
end), swaps the ends to put the smaller row first, then draws a vertical, horizontal or 45 degree line directly, and
otherwise a run-length Bresenham: with major length M and minor length m, q = M / m, rem = M mod m: `last` = q/2 + 1,
`first` = last (minus 1 when rem = 0 and q is even), error starts at rem - 2m (plus m when q is odd); the first run has `first`
pixels, then m - 1 runs of q pixels (one more when the error, raised by 2 rem, is above 0, then lowered by 2m), then a run
of `last` pixels; after every run the other coordinate steps by 1. Implemented in `render::draw_pattern_line`.

**Text.** Only for fleets in transit (trip number below 1000): the game's text with one number (an H string, number
307 in the English tables; the number is the ship's turns-left byte, +0x6D), drawn right aligned so that its right edge
is at icon left + icon width and its top at icon top + icon height, in font 1 at scales 10 and 15 (sprite steps 0, 1) and
font 0 at 20 and 30, horizontal spacing 1, no outline, the colours of the fleet owner's colour number as for star names
(slot 0 and slot 1). Owners 8 to 14 have the colours 4 and 11 (0x79138; *verified* 2026-12-19 for 8 and 12, #262).

**Selected fleet (verified 2026-12-18, #222; headless 1.31 EN, edited saves with a foreign and an own fleet in transit to
an explored and to an unexplored star).** While the panel of a fleet is open (click on its icon), the map draws that
fleet's course, whoever it belongs to and whether or not the viewer has a colony at the destination: the line (the foreign
pattern for a fleet of another empire, the own pattern for the viewer's) and, for a fleet in transit, the "eta" text with
the turns left. Closing the panel removes both again (a foreign fleet then shows nothing). The line is the same as every
other one, only its pattern phase follows the animation timer, so it is not compared pixel for pixel. The remake keeps the
course of every fleet (`FleetSight::route_to`, `route_eta`) and the map screen marks the fleet whose panel is open
(`selected`). Compared with captures with the panel open and closed (10 cases): every pixel equal except the animated icon
highlight and the pattern phase of the line. A hand-edited save must change the ship's owner at both +0x5D and +0x63: the
original reads +0x63, the remake's loader reads +0x5D (identical in every real save).

## Marks at a star (verified 2026-12-19, #254)

Two kinds of buildings of the viewer mark their star with a small picture below it, at stars the viewer has explored: star +0x3F (bit of the empire) the first
kind, +0x40 the second. The second kind stands left of the star, the first right of it, or left when it is alone. Gap to the star's centre 4 pixels; the lower
edge is at half the star sprite's height, the left picture two pixels lower. There is one size for the largest star sprites and a small one for all others. They are drawn before the names and
the stars. Edited saves with either kind and both, at the scales 10, 15 and 20: pixel-equal.

## Marked names and icons (verified 2026-12-19, #254)

The name of the star under the pointer, of the star whose box is open and of the star a trip line runs to glows; the icon of the fleet under the pointer and
of the fleet whose panel is open plays its 8 frames. These are counters of the drawing itself:

- one brightness for all plain and one-empire names: 0, 1, 2, 3, 2, 1, 0, -1, 0 ... and one step with **every** glowing name drawn, so two glowing names are never equally bright.
  A plain name gets 9/5 of it added (at most colour 16), an empire's 3/2 (7/4 for empire colour 3), at most 8 above its colour;
- a name in the colours of several empires has its own counter 0 to 3, added to every colour slot;
- one frame counter per **icon picture**: an unmarked icon of the same picture sets it back to its first frame, so a marked icon plays only when no icon with this picture is drawn
  after it in the same pass.

The map goes on under the star box and the fleet panel (pointer marks, lines, black holes); under message boxes it stands still.

Lines and black holes have counters of their own. The remake moves the lines like the original, once a timer tick (18.2 a second, #277); before that it did 10 steps a second, and
some pairs of line step and black hole frame that the original shows never came together (tried over the whole common period of 1680 ticks). Picture cases name both counters instead (`lines:N hole:N before:N` of
`tests/app/map_boxes_data_test.cpp`).

**A message box stops the map in another layer order.** The picture under it is the one the background routine makes: there the wormhole and relocation lines lie *under*
the nebulae, while in every live pass they lie over them. Seen in the captures of F10, of all Alt keys and of F4; the remake does the same.

**How fast.** The original's map makes about 18.2 passes in a second and each moves the lines, names and icons one step; the remake does the same since #277 (its screen clock of 60 ticks a second makes the passes, `ui::PassClock`; the display's refresh rate does not matter).

## Relocation lines

With the settings' switch on (default) a line runs from every star whose new ships the viewer sends elsewhere (star +0x54 + 2 x empire, 0xFFFF = none) to the
target star, between the two star centres, with the moving pattern 110, 111, 112, 112 (twice); drawn after the nebulae's wormhole lines and before the star names. Only the viewer's own
relocations are drawn. How the player changes several at once: F4, section "Zoom, keys and clicks". *Verified* 2026-12-19 (#259): three captures equal (two moments with the switch on, one with it off).

## Wormhole lines (verified 2026-12-18, #222)

The faint lines that join the two stars of a wormhole. For every star whose partner byte (+0x29) is not 0xFF (the pairs
are symmetric, so a pair is drawn from both ends, with the same pixels) the line routine draws one line from the star's
centre to the partner's centre when the viewer has explored that star (+0x33 bit of the viewer) or sees everything
(player +0xE75 or +0x8BA non-zero, `empire_sees_all`). One explored end is therefore enough to show the line, and the line
shows the far end whether or not that is known. It is a plain line of palette colour 4 (a dark grey-blue), clip = the map
window, with the same pixel steps as the movement lines (`render::draw_pattern_line` with a constant pattern). The full
redraw draws it right after the frame, but every later pass draws it again over the nebulae and before the star names, so
on screen it covers a nebula (seen in a capture with a nebula between two wormhole stars), and star sprites, icons and the
movement lines cover it. Compared with the map part of 10 captures of the test save (two wormholes in 36 stars, one end of each explored):
every line pixel equal (about 540 pixels per capture). A wormhole whose two ends are both unexplored shows no line; an empire that sees everything (+0x8BA) sees all lines (*verified*
2026-12-24: one save with one end, no end and no end explored: one line of three; the same save with the pick: three). Not checked: a line under a star name (the remake draws the line first).

## Stardate readout (verified 2026-12-16, #178)

**The date after turn 30,535:** all 32 bits count, so 6553.5 is followed by 6553.6 (*verified* 2026-12-27, 1.31 English, headless, a copy of a save with the date changed: map, list of saves, bytes of the new save).
Classic starts again at 0.0: #1639.

The right panel's top box shows the stardate. It is drawn by the panel routine (`galaxy_panel_readouts_draw`) at the end
of every map pass, after the fleets, with clipping off. Text = the stardate x 10 divided by 10, a separator, the
remainder (`3500.1` for 35001): `%d%c%d`; the separator is `.` except `,` when the texts' language is German (1) or
French (2) (the language byte of the game). The string is first measured with a fit routine (start font 2, spacing
2, widest allowed 67 pixels, narrower fonts only below that) which never changes anything for a stardate (it is about
36 pixels wide); then it is drawn in **font 2** with its own spacing, colour slots {14, 23, 15, 23, 23, 23, 23, 23}
(palette indices; slot 2 = 15), **outline style 4** with the outline colours 2 (and 1 for slot 0 pixels), centred
on x = 549 + 62 / 2 = 580 with the top of the glyph cell at y = 29. Checked with the remake's `draw_stardate`
against raw DOSBox captures of two saves (stardate 3500.1 in five captures, 3503.3 in one): the box (x 546..616,
y 24..42) is pixel-identical; the data-gated test no longer ignores it. The German comma is *verified*
(captures of 2026-12-19, #240), and so is the French one (2026-12-24; the Italian program writes a point). The main-loop code also has an option-dependent second stardate text at the top
right (message 218, font 1, right edge x 639, y 0). It can never be seen: the panel is drawn over it in the same pass (#254), so it is not reproduced.
The values in the five boxes below follow in the next section.

## Panel values (verified 2026-12-19, #240)

The same routine writes the values of the player's empire over the five pictures. Remake: `sim::MapValues`,
`save::to_map_values`, `ui::draw_map_values` (`src/ui/src/map_values.cpp`), for Classic and Remake alike.

**Where the numbers come from.** The original shows the sums stored in the player record, also right after a load: saves
with edited jobs and ship sizes still showed the old sums (*verified*). It recalculates them at the end of every turn
and after every change on a screen. The remake reads the same fields: its turn ends with the whole colony pass and every command
recalculates its colony and the sums of its empire at the places where the original does. Only the research estimate is calculated for
the display (turns and chance of [`research.md`](research.md)). The app asks again as soon as the session has another save
(load, turn, order), so no screen has to announce a change.

| Box | Line | Fields (player record) | Text | Centre x | Top y |
|---|---|---|---|---|---|
| money | treasury | s32 +0x32 | `1,234 BC` | 579 | 96 |
| | net income | s16 +0xB2 | `+12 BC` | 579 | 96 + font height |
| command points | balance, total | s16 +0x3A - +0x3C, +0x3A | `+3` and `(6)`, 4 pixels apart | 581 (both together) | 181 |
| food | balance | s16 +0xB0 | `+0` | 579 | 255 |
| freighters | free, total | s16 +0x38, +0x36 | `+0` and `(40)`, 2 pixels apart | 581 (with two spare pixels) | 330 |
| research | see below | +0x30, +0x321, +0xAC | | 579 | 403 |

- A value of 0 or more gets a `+` (not the treasury). Money, food and research points are grouped by thousands with `,` (German:
  a space); command points, freighters and turns are not.
- Only this panel and the leaders screen ask for the money unit of the language (the two callers of 0x7ABA6), the races screen has its own pair of words. The
  offers of an audience (`%d BC`) and the race traits (`0.5 BC`) have one fixed text for every language (*static*, #873).
- Units are in the program, not in the text files: money `BC`, German `MC`; research `RP`, German `FP`, French and Italian `PR`,
  Spanish `PI` (*verified*, all five programs 2026-12-24). The remake names them in one place, `ui/units.hpp`, by the language of the data (#885).
- **Font fit** (`font_fit_style`): font 2 with spacing 2; while the text is not narrower than 67 pixels: spacing 1, then the next smaller font with
  spacing 2, and so on down to font 1 (command points: font 0). If nothing fits, the last try stays and the text sticks out of the box.
- **Colours**: slot 0 = 14, slot 2 = 15, the others 23; outline style 4 in colour 2 (1 for slot 0 pixels). In the fonts 0 and 1 slot 2 is 23 too. The total
  of the command points has no outline, that of the freighters has one.
- **Negative values are red**: 75 (slot 0), 76, 77, outline 73. They pulse: a counter runs from 0 to 8 and back, one step per map pass, and
  counter x 4 / 7 is added to the slots 1 to 7. The totals in brackets stay grey. The counter is the byte 0x191F07, its direction (1 or 0xFF)
  0x191F06; it and the line counter 0x19195E take one step in every pass, so all 16 steps of a round were recorded with their values and the
  whole screen is equal in each (*verified* 2026-12-20, #235; the picture on the screen is the one of the step before).
- Quirk: the treasury takes the colour slots of the font the *income* was fitted to (visible only when the two fonts differ).

**Research box**, first rule that applies:

1. a field was completed and the next one is not chosen yet (+0x30 not 0): H string 387 in font 0;
2. no field is chosen (+0x321 = 0): H string 392, in the font that fits the freighters' total;
3. the estimate is *never* (no points): `0 RP`;
4. the field is known already (estimate 0): the chance at y 391, the points (not grouped) below (*static*);
5. else from the bottom: the points at y 403, above them `~N turns` (H string 225 for one turn, 226 for more; the tilde is the glyph of `@`, 3 pixels
   lower; the text is centred without it), above them the chance in percent, only when it is above 0.

**Clicks** (mouse fields of 69 x 71 pixels at x 545; *verified*, the boxes 2026-12-19, #243, the food picture 2026-12-24: it only plays the click sound 41):

| Box | y | Left click in the original | In the remake |
|---|---|---|---|
| money | 49-119 | tax rate box; a new rate recalculates the empire | done (`TaxBoxScreen`, command `SetTaxRate`) |
| command points | 122-192 | an overview of the command points over the map until the next click | done (`SummaryBoxScreen`) |
| food | 197-267 | nothing (the field has no action) | nothing |
| freighters | 270-340 | asks how many freighters to scrap; a notice (H string 223) when there are none | done (`FreighterBoxScreen`, command `ScrapFreighters`) |
| research | 344-415 | research box | done (`kResearchReadout`) |

**Right click** on any of them opens the original's help page (records 284 stardate, 286 money, 288 command points, 290 food, 291 freighters, 292 research,
296 TURN), in the remake too (#258, [`help-areas.md`](help-areas.md)). What the boxes look like: section "The boxes behind the panel values".

**The label of the event that stops all travel** (*verified* 2026-12-19, three captures equal): while event slot 9 runs (state byte 2, 4 or 6) the routine writes H string 224
at the top right of the map: right edge x 526, y 24, font 3, colours 73, 76 and 74, the last two brighter by 5/9 of the pulse of the red numbers. Two lines (73 and 76) stand above the
text at y 21 and 22, two (76 and 73) below it.

**Buttons:** their mouse fields, how they look while they are held and when they act: [`input-fields.md`](input-fields.md).

**TURN button:** the main screen draws `BUFFER0.LBX` 2 at (544, 441) over the frame; it differs from the frame picture in three pixels at its left edge. The
remake draws it too. A box with fields of its own (freighters, tax, command summary, zoom, F9) shows only the frame's picture there, and so do the question and the notice that
follow the freighter box (*verified* 2026-12-19); F10, the Alt keys, the star box and the fleet panel show the button. The windows after a turn (arrival, leader, summary list and its film, the questions of a battle and its reports), a player's hand-over in hotseat play and the home name prompt of a new game
also stand over the frame's picture: the original draws the button when the map takes over (*verified* 2026-12-22 on more than 50 captures, #235). The three notices of the spies show the button. The colonise
question is like the other windows (*verified* 2026-12-24 on two captures: the frame's three pixels).

**Larger canvas** (Remake): values, click targets and the TURN picture move with the panel (`MapLayout`,
[`../design/widescreen.md`](../design/widescreen.md)). The tooltips of the panel read the same `GalaxyView::values`.

**Checks** (2026-12-19, `tests/ui/galaxy_map_data_test.cpp`, no panel or button rectangle is ignored any more): all captures of the reference suite,
11 new English captures and 9 German ones of edited saves: every pixel of the panel equal. The new cases cover negative values in all boxes, eight-digit
money, five-digit income and research, a breakthrough, no target, no points, and the chance line. The red values match at one step of the pulse per
capture. One turn left (`~1 turn` under 100 percent), a field known already (0 percent over the points) and the units of the five languages: captures of 2026-12-24.

## The boxes behind the panel values (verified 2026-12-19, #243)

Remake: `src/ui/src/map_boxes.cpp` (pictures and input), `src/app/src/map_boxes.cpp` (texts, orders). Classic and Remake show the same
boxes; on a wide canvas they stand in the middle 640 columns. All numbers are H or R string numbers of the player's own text files.

**Tax box** (0xcc20b). `MAINPUPS.LBX` 69 is a whole 640 x 480 picture with the box and its title, drawn at (0, 0). The six rates (0 to 50 percent) are the
entries 62 to 67 at y 198 and x 147, 193, 234, 275, 316, 357; frame 1 is the lit one. ACCEPT is entry 68 at (237, 254).

- A click on a rate or a key `0` to `5` takes effect **at once**: the rate goes into the player record (+0x31) and the empire is recalculated (0xe2d72), so the
  income beside the box changes while it is open.
- ACCEPT and Escape are the same. **There is no way to cancel**: the old rate has to be chosen again. A click beside the box does nothing.
- Right click anywhere: help record 560.

**Command summary** (0x8bab9; the text comes from 0xe2000, the routine that also counts the points; the box is the notice box 0xa5ebc with a title). Title
R 59 in font 5 (spacing 2, fitted to 380 pixels), centred at box x + 190, y + 11; the lines in font 3 start at the left (x + 20, y + 42). In this order, a line only when
its number is not 0:

| Line | Text |
|---|---|
| 5 starting points | `5` + R 42 |
| colonies by their best orbital base: 1, 2 or 3 points for the small, middle or large one | R 43 / 44, 45 / 46, 47 / 48 (several / one) |
| communication technology: 1, 2 or 3 points for every base | points `:` technology name |
| the leader with the highest command skill (of two equal ones the higher number) | points `:` leader name |
| 2 points per colony with the race's command ability | points + R 49 |
| government: half of the sum so far on top | points + R 50 |
| total, only when it is above 5 | total + R 51 |
| warships by hull class (class number + 1 points each) | R 52 (one) / 53 (several) with the class name (technology names 542 + class, 551 + class) |
| other ships, 1 point each | R 54 / 55 |
| points used | R 56 (one) / 57 |
| maintenance | in brackets R 58 and `0 BC`, or `0 * total + rate * missing : cost BC`; nothing when no point is used |

19 hyphens stand after the total and after the points used. The rate is 10 BC per missing point for a human, 12 - difficulty for an AI. Opening the box recalculates the points (a
save with edited ships shows new numbers on the panel from then on: eight captures, #235; `Session::command_count` in the remake). A left click or Escape closes it, a letter does nothing ([`input-fields.md`](input-fields.md) "Boxes").

**Freighter box** (0x8b519).

1. No freighters: the red warning box with H 223. All of them carry colonists (freighters - 5 x colonists on their way < 1): the same box, but **1.31 shows the
   wrong text** (H 230, a message of the fleet screen; the right one is H 236). Option `fix.popup.freighter_box`.
2. Else the slider box 0xc9eb0: `MAINPUPS.LBX` 52 at (175, 137) (in its own palette), H 237 centred in x 194 to 445, y 156 to 247, in the **style the panel was last written
   in** (font 2 of the research points; the small font while a field has to be chosen). Numbers in font 2, green: 0, the chosen number and the most, centred at x 207,
   320, 432. The marker is five columns wide and stands at x 212 + number x 207 / most, y 290 to 301; a click in the field x 212 to 418, y 286 to 298 gives
   (x - 212) x (most + 1) / 207, at most `most` (0x1156e2; *verified* 2026-12-23 with 20 clicks, 20 and 40 freighters, #235). Arrows (entries 74, 75) at (190, 291) and (431, 291): one less, one more. CANCEL (76, also Escape) at (190, 311), ACCEPT (77, no key) at
   (383, 311). **The keys are the wrong way round**: `+` takes one away, `-` adds one (same option). Help record 660. A drag with the button held follows the pointer, and off the field the number
   stays (*verified* 2026-12-24: pressed at x 230, moved to 330: 11 of 20, then down to y 400: still 11).
3. ACCEPT: when the freighters would be used up, or not more than the surplus (+0x38) is left, the question box H 238 (surplus, word, number, word; words H 240 for one,
   H 241) comes first, even for the number 0. After YES the notice box H 239; when it closes, the freighters (+0x36) are gone and the empire is recalculated. Nothing is paid back.

**Food box**: no left click.

**Help window** (0xa59a1). On the map a box of this kind stands at x 84, y (400 - (h + 85)) / 2 + 21, at least 5 (other screens: x 130, centred). All pages of a help entry stand one below the other:
heading in font 4 at x + 20 (none when it starts with the character 20), 4 rows, the text in font 2 (13 rows per line, 339 wide), 8 rows; the first text starts at y 42. A text can
set the column of the words that follow (code 7, `X`, number, full stop); a page with such columns is printed line by line.

**Notice box pattern**: the three rows of dark colours inside every notice box are the colours 2, 3 and 4 of the box's own palette.

**Checks** (2026-12-19). `tests/app/map_boxes_data_test.cpp` gives the remake the same clicks and keys as the original and compares the whole screen: 30 English and
18 German captures equal except for the mouse pointer and the left edge of the TURN button. `tests/sim/commands_parity_test.cpp`: after the orders (30 percent; 50 then 10 percent; 16 of 40
freighters) every byte of the colony table and of the player record equals the original's save, after the next turn the money, the sums and the colonies' outputs.

## Zoom, keys and clicks (verified 2026-12-19 unless marked, #242)

**Choosing a zoom.** ZOOM + or the key + starts a choice: a frame follows the pointer, the map outside it is dimmed (half black). Scales are 10, 15, 20 and 30,
never above the whole-galaxy scale. + and - change the size while choosing; - past the scale shown, or a right click, ends the choice without a zoom. Escape and the other
buttons do nothing. The size chosen last is remembered, also after a cancel. A left click zooms in.

| | Rule (pixels of the 640x480 screen) |
|---|---|
| Frame | width 506 * new / old scale, height 400 * new / old; its upper left corner is the pointer, at least 22, 22. When x + width > 535 the left side is 526 - width, when y + height > 419 the top is 420 - height. So the frame may end up to 9 pixels outside the window before it jumps back (an original quirk) |
| Frame lines | one pixel, drawn top, right, bottom, left, in a pattern that moves one step per picture |
| Dimming | the last window column stays undimmed; black pixels (colour 0) inside the frame are dimmed too |
| Dark tones | the nearest colour of the whole palette. A star box and a fleet panel leave their colours 192 to 255 there when they close until another screen was open (*verified* 2026-12-25 in the palette 0x1B3358; the map's own 192 to 254 are one bright green), so the dimmed map has other dark tones afterwards (#1035). Classic does the same (`GalaxyMapScreen::leave_colours`) |
| Zoom in | new corner = old corner + (frame corner - 21) * old scale / 10; all starfield offsets become 22 |
| Zoom out (ZOOM - or the key - with no choice running) | one step: corner - window / 4 on each axis, kept inside the galaxy; the last step shows the whole galaxy. The star fields move by the **old corner**, not by the way moved |
| Right click on the map | zoomed in: brings that point to the middle as far as the galaxy reaches, in steps of 50 units; the three star fields move with 1, 2 and 4 times the way, always in the same direction |

The offsets were read from memory (*verified* 2026-12-24): from the corner (253, 200) a right click at (60, 60) moved the view to (53, 50) and the layers by (135, 100), (270, 200) and (540, 400), the
same numbers as the remake's; a zoom out from (253, 48) left (253, 48), (506, 96) and (1012 - 640, 192). The length of one picture of the frame's pattern in real time is calibrated on captures, not measured.

**Which star a click picks.** The first star in table order whose centre is at most 12, 10 or 8 pixels away (star size 0, 1, 2). A nearer star later in the table loses.

**Keys.** C, P, F, L, R, I open the screens of the bottom bar, T ends the turn, G opens the game menu. F1 / F2 open the panel of the next / previous own fleet, F5 / F6 the box of the
next / previous star with an own colony. F4 changes relocations, F9 measures distances, F10 saves at once (then the box H 211), Alt + F1 to F8 switch settings. The original has no key for
the ship design screen.

- **Order** (verified 2026-12-19 with three own fleets and six own colonies). F1 goes **down** the list of fleets and F2 up; the list is in the order of the fleets' first ships, not of the
  icons. F5 goes down the star table and F6 up. Both lists wrap. Before anything was opened the place is 0, so the first F1 or F5 shows the last one. A click on a fleet or a star sets
  the place too. **With the panel of another empire's fleet open F1 and F2 walk that empire's fleets.**
- **F4** with no relocation: H 210, with one: H 209. With two or more the pointer turns into a question ("to" pointer inside the map window, "no" pointer outside), and the next star clicked (not a
  black hole) becomes the target of **all** of them, with a notice (H 221 and the star's name). A second F4 changes nothing. A right click or any other function key ends it, but the
  pointer stays as it is until a full screen opens. Escape does nothing. A click on a screen button keeps the question although the pointer is normal afterwards: the next star click still
  relocates (an error of the original; Classic does the same).
- **Alt + function key**: a box with the setting's name (H 165 + k, k = 1 to 8) and ON or OFF (H 231 / 232). F1 turn summary, F2 wait at the end of a turn, F3 enemy moves, F5 select ships,
  F6 animations, F7 select colonies, F8 relocation lines. Alt + F4 belongs to no setting: the box has no name and says ON.

**F9, distances** (verified, five captures). The pointer asks "from", the click on a star sets it and the pointer asks "to"; from then on the last star the pointer touched is the other end. A dashed
green line joins them and the text (H strings) stands 10 pixels right of the second star, or ends 5 pixels before the window's edge: font 2, colours 112, 114, 113, black outline. When a
black hole blocks the way the text is red and in font 1. F9, Escape or a right click end it. The map lies under it in another order: wormhole and relocation lines, stars,
gate marks, names, black holes, icons; no movement lines. A black hole can show the **frame before under the current one** (the outer pixels of the earlier
frame stay visible where the current one is transparent): *verified* 2026-12-22, every pixel of the hole in three captures; a fourth shows one frame alone. So the two are seen
together only for a moment, most likely in the pass in which the frame steps (*hypothesis*; the remake does that).

**With a box open** (star box or fleet panel) the map stays usable:

| Click or key | What happens |
|---|---|
| a star, a fleet icon, the tax picture, F1, F2, F5, F6 | the box closes, the new one opens |
| a screen of the bottom bar, command summary, freighters, research, help windows | opens over it; afterwards the box is back, a fleet panel with no ship marked |
| ZOOM, right click on the map | the map changes, the box stays at its old place with its marks (the right click *verified* 2026-12-26 with the zoomed map and a fleet panel, 1.31 English, #1252; a right click on the box itself opens its help) |
| F4, F10, Alt with the key of a switch, Alt + F9 and F10 | the notice or question stands over the box, which stays visible (*verified* 2026-12-28 with F10, Alt + F1, F9 and F10 over both boxes; the other switches: *assumed*) |
| F9 | the screen of the distances, without the box; afterwards the box is back |
| F3, F7, F8 | nothing (*verified* 2026-12-28 with both boxes, 1.31 English, headless, like the two lines above) |
| TURN | the turn runs and its reports come; afterwards the same star box, or the fleet's panel with no ship marked, is open again (verified 2026-12-19) |
| empty space | nothing |

**Remake.** Classic does all this. In Remake the zoom buttons and + / - move the camera of [`../design/widescreen.md`](../design/widescreen.md) at once, without a frame; star picking and the clicks with a box open are the same,
the letter and function keys above are Classic only (Remake has its own), and D for the ship design screen exists only in Remake.

**Checks.** `tests/app/map_boxes_data_test.cpp` with 23 captures: zoom in twice, out, recentred, frame at its limits, clicks over boxes. Every pixel equal outside the animated places (sun and planets of the
star box, blinking fleet icon, mouse pointer, TURN button edge) and the known outline pixels of the fleet panel's title.

## Verification (2026-12-13)

Remake (`openmoo2 --headless --classic --load ... --snap`, or the free function `ui::draw_galaxy_map`) against raw
DOSBox captures of the original showing the same save. A 36-star game (one nebula, no black holes), English 1.31:

| Capture | Map state | Result |
|---|---|---|
| save loaded (stardate 3500.1) | whole galaxy, scale 15 | 304,917 / 307,200 pixels equal; all others are things not drawn yet: panel readouts (stardate, money, food, ...), the TURN button edge, the star name of the home system, a fleet marker, the mouse pointer |
| a save made while zoomed in, loaded | whole galaxy (the saved view is ignored) | identical to the row above |
| live after zooming in | scale 10, view (264, 199), starfield offsets 22 | 305,111 / 307,200 equal; every pixel of the map window equal (stars and the nebula cut by the window border included); the rest are the panel readouts and the pointer |
| three test variants of the save: whole-galaxy scale 20 / 30 / 10 with zoom cap 2 / 3 / 0, four nebulae of other kinds (some crossing the window border, one at galaxy 0,0), two stars turned into black holes | whole galaxy at scale 20 / 30 / 10 (sprite steps 2 / 3 / 0) | every pixel equal outside the texts, the fleet marker, the pointer and the two black holes; the black holes match one animation frame exactly at the computed place (frames 2 and 3 of the 16 in the same capture), the remake draws frame 0 |

The variants show that the original takes the map scale after a load from the whole-galaxy scale field of the save
and the sprite step from the zoom cap, and they cover raw nebula pictures (step 3) and clipped nebulae on all four
borders. Not yet covered by captures: real galaxies of 20, 54 and 72 stars (the variants keep the 36-star layout).

## Code labels (own names, `labels.csv`)

galaxy_map_loop 0x86188, galaxy_map_function_keys 0x825a8, galaxy_star_at_pointer 0x82cb7, relocation_count_notice 0x89df9,
galaxy_panel_readouts_draw 0x87bae, font_fit_style 0x8fda1, number_group_thousands 0x8e6de, text_pulse_colours 0x8f7df, galaxy_map_fields_add 0x81d73,
tax_rate_box 0xcc20b, command_points_view 0x8bab9, freighters_scrap_box 0x8b519, galaxy_star_names_draw 0x88cb7, galaxy_star_name_prepare 0x85c8a, galaxy_star_name_print 0x87768, font_select 0x120bb5,
font_text_width 0x12066f, galaxy_map_draw_background 0x84a95, galaxy_map_redraw 0x84555, galaxy_starfield_draw 0x8500f, galaxy_nebulae_draw
0x84f8f, galaxy_black_holes_draw 0x83bf9, galaxy_stars_draw 0x85550, galaxy_star_draw_one 0x83b02,
fleet_groups_build 0x5d41e, galaxy_map_hide_undetected 0x5d953, ship_has_working_special 0x5d393, grid_distance 0x134637,
fleet_icons_build 0xa0305, fleet_icon_position 0xa0a5c, fleet_icon_slots 0xa0bb0, fleet_icon_picture 0xa0d78,
fleet_icons_draw 0xa070f, fleet_lines_draw 0xa080d, galaxy_star_marks_draw 0x83741, fleet_icon_frame_reset 0x12b726,
data fleet_chain_table 0x18f5d4, fleet_chain_heads 0x18a248, fleet_icon_records 0x1886c0 (12 bytes), fleet_icon_count
0x1919f8, fleet_chain_head_count 0x191a02, galaxy_star_sprite_load 0x81cd3, galaxy_star_screen_pos 0x85b93, galaxy_star_visible 0x8a188,
galaxy_starfield_scroll 0x8590a, galaxy_map_size_init 0x8cf09, galaxy_size_class 0x798d2, nebula_pictures_load
0x8da07, map_scale_down 0x7926c, map_zoom_level 0x79917; data galaxy_view_scale 0x191992, galaxy_view_x/y
0x19198c/0x191990, galaxy_whole_scale 0x1919a0, galaxy_zoom_cap 0x19197c, galaxy_extent_x/y 0x191a0c/0x191a0a,
nebula_count 0x191f0d, nebulae_ptr 0x18b068, starfield_offsets 0x191980.., star_sprite_widths 0x18b1ac; blitter
clip_rect_set 0x128ab6, clipping_enable 0x12b634, clipping_disable 0x12b65c, picture_blit_rle_clipped 0x1489f4,
run_copy_nonzero 0x148605, picture_blit_raw_clipped 0x14861d. DOSBox linear address = data VA + 0x21e000; the
heap tables (stars, nebulae) are at the linear address the pointer holds.
