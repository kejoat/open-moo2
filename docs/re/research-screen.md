# The research screen ("change current research" box): opening, layout, texts, colours, input

Status 2026-12-19 (issues #126, #253). How the 1.31 original shows the research choice box when the player clicks the research
readout of the galaxy map, in own words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra
(a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install. The rules
behind the boxes (which field a column shows, the cost, the points) are in [`research.md`](research.md) (sections 3 and 4);
pictures: [`formats/lbx-images.md`](formats/lbx-images.md); fonts: [`formats/lbx-fonts.md`](formats/lbx-fonts.md); text
tables: [`formats/lbx-text.md`](formats/lbx-text.md). No game texts here: techs appear as `tech #N` (index N of the tech
name table).

**Marks:** *verified* = reproduced pixel for pixel against raw captures by a throw-away Python compositor (all 472 x 480
pixels of the box, three saves; only the 64 transparent corner pixels differ, they show the map below, and the pulsing
highlight colour, section 6). *static* = read in the code, not compared with a capture. *hypothesis* = a guess.

## 1. The two dialogs of one routine

One routine (`research_dialog_run`) serves two dialogs; a flag selects them:

| | **box** (flag 1, this document) | **advisor dialog** (flag 0, static + one capture) |
|---|---|---|
| opened by | a left click on the research readout of the galaxy map (the fifth box of the right panel), verified | the start of a turn when the player has no valid target (research.md 4.1), verified by one capture |
| screen | drawn **on top of the galaxy map** (the map below is not redrawn: its frame and the right panel stay) | opaque, a full screen with the research advisor picture on the left |
| background | `TECHSEL.LBX` 14 (472 x 480) at (80, 0), palette part 224..239 | `TECHSEL.LBX` 0 (472 x 480) at (161, 0) (palette part 149..191); the scientist of the empire's picture set, section 8 |
| headline | part of the background picture | part of the background picture |
| header pictures | `TECHSEL.LBX` 15..22 | `TECHSEL.LBX` 1..8 |
| bottom button | `TECHSEL.LBX` 27 (92 x 19, two frames) | none: the dialog has no way out but a pick |
| slot table | `0x17C1D5` | `0x17C1B5` (same 8 positions, 81 pixels further right) |
| colour sets | `0x17C26F` (palette entries 0xE1..0xE9) | `0x17C247` (0xF1..0xF9) |
| the list | built with the **current target field set to 0 first**, so the field being researched is listed in its column | built with the real target: the target field is skipped (research.md 4.1) |
| pick | sets target field and app, the box closes | the same |

The remake implements both (`ui::ResearchBoxScreen`; the advisor's art: `ui/research_advisor.hpp`). Every picture of sections 2-9 was compared pixel for pixel with captures
of the original (34 pictures, English and German, 0 pixels differ; the data test reads the case lists).

## 2. Layout of the box (verified)

Everything in screen pixels of the 640 x 480 screen. The box is drawn once over the map and redrawn when the hover state
changes.

1. **Background** `TECHSEL.LBX` 14 at (80, 0): the frame, the eight empty slot boxes, the headline strip and the bottom
   bar. Its palette part (colours 224..239) is applied first (colours 224..232 are the greens of the texts, 233..238 blues,
   239 the pulsing highlight colour); the base palette stays the map's (`FONTS.LBX` palette 0 plus the map frame part).
   64 pixels at the four corners are transparent. Under it, a rectangle of colour 0 from (x + 4, 4) to (x + 471, 472): six more
   see-through pixels at the right edge look black (*verified* 2026-12-23, both dialogs in 0x10DC12).
2. **Eight header pictures**, one per slot: `TECHSEL.LBX` 15 + p for the slot at screen position p (0..7), frame 0, drawn at
   (slot x + 6, slot y). Frame 1 is the pressed look (while the button is held and as long as the list of section 9 is open, verified).
3. **Cancel button** `TECHSEL.LBX` 27 frame 0 at (269, 452) (frame 1 = pressed, while the mouse button is held, verified).
4. **Texts** of the filled slots (section 3). A slot without a field (its column has nothing researchable) shows only its
   header picture.

**Slot positions** (table `0x17C1D5`, pairs of u16; the slot box is 218 x 82 pixels, its outline in the hover state is
(x - 2, y + 18) to (x + 215, y + 99) inclusive):

| position p | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| x | 95 | 322 | 95 | 322 | 95 | 322 | 95 | 322 |
| y | 30 | 31 | 135 | 135 | 240 | 240 | 347 | 347 |

**Which column is at which position** (table `0x17C23F`, u8[8]): position p shows column 4, 2, 6, 8, 7, 1, 3, 5 (the same
order as in research.md 4.1); the column's first field is `tbl_research_chain_start[column]`. The header picture index
follows the **position** (15 + p), not the column.

## 3. Texts (verified; fonts of `FONTS.LBX` entry 0, glyph rules in `formats/lbx-fonts.md`)

| Text | Font | Position | Colour set |
|---|---|---|---|
| **field title** | 4 (height 15) | (x, y + 21), left aligned | normal, or **target** set when the field is the current target |
| **cost** = `"%i " + unit`, right aligned | 3 (height 13) | right edge: x + 212, so the first glyph at x + 212 - (width - 1); y + 2 | as the title |
| **app line** i = 0..3 | 3 | (x + 10, y + 40 + 15 i) | target set when the slot's field is the target **and** the line is bright (below), else normal |

- **Title text**: the field's name, index f of the tech name table (`TECHNAME.LBX`, entry = language number, headerless packed
  strings: field f = string f, app a = string 83 + a, verified for the 83 + 212 ids). A **repeatable field** (f >= 0x4B) has no
  name of its own in the box: its title is one fixed text of the E strings (number 644 counted from the first string of the
  block) and its single line is the name of app f + 0x81 (the tech name table string 83 + app) followed by one space and the
  **Roman numeral of the dialog's counter** (next point), no numeral when the counter is 0 or above 20.
- **Counters are bumped while the box is open (verified):** on opening, the eight completion counters of the repeatable
  fields (player +0x1D1 + 0x4B ..) are **saved and increased by one**, on leaving they are restored. So the box shows the
  numeral and the cost of the **next** completion. Verified: counter 2 in the save, target field 0x4B, points 20000 -> cost
  shown 25000 (= 15000 + 10000 x 3 - 20000) and the numeral for 3; after the pick the memory holds 2 again.
- **Cost number**: `max(cost - accumulated, 0)` with the bumped counters (research.md 3.1 for the cost). Verified: points 100
  against a field of cost 80 shows 0, against 250 shows 150.
- **Unit text** (after the number and a space): chosen by the language byte of the program: 0 (English), 2, 3: the research
  point abbreviation; 1: the German abbreviation; 4: the Italian one. It lives in the EXE (not in any data archive), so the
  remake keeps a small own table per language (English default); the German value is FP, the Italian PR (*static*; the PP of before was a misreading, #1590), English verified.
- **Placeholder**: a field without any selectable app shows one line with the message `BILLTEXT.LBX` number 62 (message
  archives interleave the six languages: entry = 6 x number + language, verified: entry 372 for English). Verified.
- **Bright app lines.** With the slot's field being the current target (+0x321): the title and the cost use the **target
  colour set**. An app line is bright when the player is **Free-research** (+0x8B5 = 1) or the field is one of the six special
  fields (22, 23, 28, 29, 55, 57) - every line, since all apps are given - or when its **name equals the target app's
  name** (case-insensitive compare of the strings; a repeatable field's line has the numeral appended and so is *never*
  bright, verified). Other lines and other slots use the normal set. Verified for all four cases.

**Colour sets** (8 bytes each = the eight colour slots of the font, `0x17C26F`; the palette entries are of the box's part):

| set | slots 0..7 |
|---|---|
| normal | E1 E4 E4 E4 E3 E3 E4 E5 |
| hover | E1 E7 E7 E7 E5 E6 E7 E8 |
| target | E1 E8 E8 E8 E7 E8 E8 E8 |
| (two more, 0x17C287 and 0x17C28F) | E1 E5 E5 E5 E4 E5 E5 E5 / E1 E4 E4 E4 E3 E3 E4 E4: not seen in use |

No outline (style 0). Slot 0 draws the dark E1 pixels that the glyphs carry at their edges.

## 4. The list the box shows (verified; model `original/tools/research.py` `human_choices`)

Per position p (0..7): column c = order[p]; start at `chain_start[c]` and follow the next-field links to the first field
with state 2 (researchable). **Unlike the advisor dialog the current target is not skipped** (the dialog clears it while it
builds the list). No such field: the slot is empty. A field below 0x4B lists its apps with state 1 in slot order (at most 4);
none: one placeholder line. A repeatable field lists its one app. The list is built when the box opens and not again.

## 5. Input (verified unless marked)

- **Opening**: a left click on the research readout of the right panel (approximately (545, 346) to (615, 416), edges not
  measured, the click at (575, 380) works). The map keeps running below.
- **Hover**: the slot under the pointer is highlighted (below). Every line owns the 15 rows from y + 40 + 15 i on; the last
  line also owns the rest of the slot box, and the line last touched stays the *current line* of the slot (a slot starts with
  line 0). Static, pictures of two lines verified.
- **Left click on an app line**: that line is chosen: target field := the slot's field, target app := the line's app (the
  points collected stay), the box closes. Verified by the player's record in memory before and after: only +0x321 and +0x322
  change (box: field 10 / app 163; advisor dialog: field 5 / app 72). The placeholder line sets target app 0 (*static*).
  The choice falls when the button is **let go**: the line under the pointer then is taken, also when the button went down on
  another line; while it is held the highlight follows the pointer and pulses at half speed (*verified* 2026-12-20, #269).
  Before the box closes, the chosen slot blinks in three phases of four timer ticks (0.22 s each): plain, highlighted, plain. The
  highlighted phase shows title, cost, line and outline in the hover look but **no bracket**, and the pulse stands still
  (*verified* 2026-12-20 in the advisor dialog: 25 pictures a second over the whole blink; the box over the map runs the same routine).
- **Left click on a header picture**: opens the **field list** of the column (section 9).
- **Right click on a line**: the help of that technology opens (section 10).
- **Cancel button or Escape**: closes the box without a change (verified). The advisor dialog has neither.
- The box does not change the game by being opened or cancelled (the counters are restored).

## 6. Hover look (verified)

Over a slot (every slot looks the same):
1. the slot's **title and cost are redrawn in the hover set** (they are one colour step darker than the target set, so a
   hovered target slot looks dimmer);
2. a one-pixel **outline rectangle** in the highlight colour (x - 2 .. x + 215, y + 18 .. y + 99 for slot origin x, y);
3. the **current line is redrawn in the hover set**, and a bracket in the highlight colour: a vertical line at x + 1 from
   y + 37 down to the line's middle row r = y + 45 + 15 i, and an arrow head there: a horizontal run x + 1 .. x + 8 on row
   r and one pixel each at (x + 7, r +- 1), (x + 6, r +- 2), (x + 5, r +- 3) (verified from the difference of a hover capture). When the slot gives **every** app (Free-research player or a
   special field being the target) the bracket is drawn for **all** lines of the slot instead of only the current one.

The highlight colour is palette index 0xEF (advisor dialog: 0xFF). Its box colour is blue, but the screen **pulses it in
green**: six-bit colour from (8, 32, 0) to (40, 63, 8) and back in eight steps; red runs 9, 17, 25, 33, 39, 31, 23, 15.
One step lasts two timer ticks (measured: 0.11 s per step, so 0.88 s for the whole wave). Verified by the palette of a
series of captures.

## 6a. Orders and the first-turn question (verified 2026-12-17, English 1.31, headless)

- **The pick is the command `ChooseResearch{field, app}`** (`docs/design/commands.md`). The remake's box sends it and closes;
  a pick the sim refuses (`bad_field`, `bad_app`) leaves the box open.
- **First-turn question.** With the human's research target cleared (field and app 0; a new game starts so), the first
  press of TURN runs the whole turn (the research step does nothing without a target: the collected points stay 0) and the
  original then shows the **advisor dialog** (flag 0 of section 1: opaque, advisor picture on the left, a headline asking for a new
  research, header pictures `TECHSEL.LBX` 1..8) **before the map of the new turn is usable**; the map's
  stardate is already the new one behind it. A pick sets the target as the box does (the first line of the first column gave
  field 4 / app 13, the same values as the start save's own target). Without a target the dialog cannot be cancelled
  (no CANCEL button).
- **Remake:** the windows after a turn ask for it ([`turn-reports.md`](turn-reports.md) section 1, checks 3 and 4); it stays open until a
  field is picked. Nothing opens when no field is left.
- A saved target field of 0x4B or above (a repeatable field) is cleared when the advisor dialog opens (*static*): after each
  completion the player chooses again.

## 7. Open

- The rectangle of the research readout on the map was measured only by clicks.
- The music of the advisor dialog (stream 0x75) was read in the code, not heard.

## 8. The advisor dialog (*verified* 2026-12-19 by captures of three races, pixel equal)

The eight slots of the box 81 pixels further right, over a full screen. Order of drawing: the scientist, `SR_R<n>_SC.LBX` entry 0 at
(0, 0) (n = the empire's picture set, player +0x25, as one hex digit; frame 0, for set 7 frame 0x11), with its palette part and that
of `SCIENCE.LBX` 0; a black area (165, 4) .. (632, 472), which stays visible through a few empty pixels of the panel in column 632;
the panel `TECHSEL.LBX` 0 at (161, 0). Colours are the box's, 16 entries higher (the target set ends in 0xF9).

- The scientist stands still. The repeatable fields count as in the box. The target field is skipped, unless it is a repeatable one.
- No CANCEL and no Escape: a field has to be picked. After a pick the slot blinks as in section 5 (*verified* 2026-12-20).
- Music stream 0x75 plays in this mode only; the box over the map leaves the music alone (*static*).
- Remake: `ui/research_advisor.hpp` holds what differs; `ResearchBoxScreen` shows it when its art has a scientist
  (screen name `research-advisor`). It knows nothing about turns, so any caller can open it with
  `load_research_advisor_art(assets, view, race)` and a pick handler. Data test: `turn_windows_data_test.cpp`.

## 9. The field list (verified by captures: both columns, pages, hovering; English and German)

A left click on a header picture opens a list of **all fields of that column** over the other half of the dialog. The header
stays pressed while it is open.

- **Place**: for a slot of the left column at dialog x + 205, for one of the right column at dialog x + 6, y 31. Below it the
  rectangle of 268 x 419 pixels is filled black. Pictures of `TECHSEL.LBX`, box / advisor dialog: frame 23 / 9, RETURN 24 /
  10 at (+187, 434), arrow up 25 / 11 at (+247, 77), arrow down 26 / 12 at (+248, 398); **both arrows are always there**, one without a page in its direction is only switched
  off (*verified* 2026-12-27, 1.31 English, headless: first page of a longer list, the field of the upper arrow has kind -1001 and its picture stands; until then this said that it is missing).
- **Title**: two messages of `BILLTEXT.LBX` after each other, 64 + branch and 63, font 4, centred at +134, y 47.
- **Groups**: one per field, from x + 16, y 73 on; a group of n apps is 19 + 15 n + 8 high, and a group that would pass y 424
  starts the next page. Line 0 is the name of the field (a repeatable field has the fixed text), the apps stand 10 pixels to
  the right. Widths 223 and 213; a longer text is **squeezed**: narrower blanks first, then the gap between the letters, then
  the next smaller font (label `text_squeeze_print`; the smaller font is centred in the height of the larger one). Only German names need it.
- **Colours** say what the player knows: known, open now, target, or closed (`sim::ResearchListState`; rules at label
  `research_field_list_chain`).
- **Input**: pointing at an app shows it in the hover colours. A **right** click on it opens its help (section 10), a left click on it
  does nothing (*verified*). A left click anywhere else, or Escape, closes the list; RETURN is shown pressed for four timer ticks
  first.

## 10. The help of a technology (#274; *verified* 2026-12-19 by captures, English and German, pixel equal)

A right click on a line of a slot, or on an entry of the field list, opens a box; any click or key closes it. In the box over the map and
in the advisor dialog alike.

- **Which technology**: the line under the pointer. The last line of a slot also owns the rest of the slot's box, as for a left click.
  The record of the help file has the number of the technology.
- **The box** is the notice box with a title (the one of the help on other screens), in the middle of the height for its text. Its left edge is
  x 130 over the map and x 84 in the advisor dialog. The title of the record stands in font 5 in the middle.
- **Text**: the record's text in font 3, its lines widened to the full width, the last line of a paragraph not. The German records hold the code 8
  for a place where a word may be divided; a hyphen is shown only where the line ends there.
- **Cost**: three rows below the text, in the middle: message 61 of `BILLTEXT.LBX`, the cost of the **whole** project (not what is left) and
  the unit. An entry of the field list shows the cost of its own field.
- **While it is open** the picture below stands still: the highlight keeps the colour it had. An entry of the field list gets the bent
  mark of a slot's current line in front of it.
- Remake: `ui/research_help.hpp` (`ResearchHelpBox`, texts loaded with the dialog's art), `ResearchBoxScreen` opens it.
