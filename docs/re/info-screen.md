# The information screen (the INFO button of the galaxy map)

Status 2026-12-19 (issue #237). How the 1.31 original builds the screen behind the map's INFO button: the income chart at the left and
five pages at the right (history graph, technology lists, race statistics, turn summary, reference), and what the remake
shows of it. Sources: static reading of the screen's routines (0x106CAC .. 0x10A064) and of the message composer (0xEEC98) in Ghidra, and
headless DOSBox Staging captures of the English and the German 1.31 install. No game data and no game texts here: texts are
message numbers, meanings are in own words.

**Marks:** *verified* = the remake's picture equals captures in every pixel (section "Verification"); *static* = read in the code only;
*hypothesis* = a guess. What has no mark is verified.

## The screen

| Part | Where |
|---|---|
| Background | `INFO.LBX` 0 at (0, 0); it has holes, the plates of the pages are painted into them |
| Page buttons | entries 3 .. 7 at x 21, y 50, 77, 102, 128, 154 (the chosen page shows the lit frame) |
| Stardate | at the top, from the save; a comma in every language but English (*read*, 0x106EAA; seen in German). The map differs: a comma in German and French only ([`galaxy-map.md`](galaxy-map.md) "Stardate readout") |
| Income chart | x 20 .. 190, y 190 .. 460, the same on every page |
| RETURN | click field (535, 434), 91 x 30; entry 2 has two pictures of it, released and held down, but both are the same as the background to the dot, so holding it shows nothing (*compared* in the data 2026-12-30) |
| Pointer | entry 1 is the mouse pointer of this screen; its palette is the screen's |

Other entries of `INFO.LBX`: 8 .. 11 the four graph buttons, 12 and 13 the outlined arrows, 14 and 15 the filled arrows, 16 .. 19 the tabs of the
technology lists, 20 the button for more race cards, 21 the back button, 22 .. 25 the parts of a chart bar (column, cap, legend, base).
Page titles are `BILLTEXT` messages 5 + page.

**The page and the graphs are kept:** player byte +0xE5F holds the four graph switches (bits 0 .. 3) and the page (bits 4 .. 6). A new game
starts with 0x4F: all graphs on, page 4 (reference). A click on a graph button writes the graph bits at once, leaving the screen writes the page; bit 7
stays. *Verified* 2026-12-19 (memory and save, #259); the remake writes the same byte into the running game.

**Input:** the pointer alone chooses a list entry (no click needed); buttons, tabs and arrows take a click; RETURN leaves.

## Where the values come from

| Shown | Player record |
|---|---|
| Income (first bar) | +0xAE (s16) |
| Maintenance of buildings, freighters, ships, spies, tribute, leaders | +0xB8, +0xBA, +0xBC, +0xBE, +0xC0, +0xC2 (s16 each) |
| Net income | +0xAE minus the sum +0xB4 (s32) |
| Empires of the graph | the viewer, then the living empires it has met (+0x584 + empire) in number order |
| Empires of the statistics | the same, then those it only heard of (+0x58D + empire), then the eliminated ones |
| Every empire at once | when the race pick +0x8BA or the leader ability byte +0xE75 is set, all living empires are listed (*verified* 2026-12-24 for the race pick: five names and curves) |
| Race statistics | the 31 pick bytes from +0x89F: government, nine values, 21 abilities |
| Histories (350 bytes each) | population +0xB9B, buildings +0xCF9, ships +0x8DF, known technology +0xA3D |

The histories are written by step 50 of the turn ([`turn-sequence.md`](turn-sequence.md)); a byte counts as many units as the game's scale for
that graph says.

## Drawing

**Plates** are filled rectangles with a three row pattern (palette 179, 177, 177; left edge 180, 178, 178; right edge 178, 176, 176). The
first three and the last three rows are parts of their own (two pixels narrower at both sides), and each part starts the pattern anew.

**Income chart.** A value is shown in percent of the largest one, rounded: `(value * 1000 / largest + 5) / 10`. The column picture sinks by
the missing percent, the cap picture cuts its top, the base picture closes it. The income stands at x 30; the other bars that are not
0 are 18 pixels apart, centred around x 120, the last value at the right is the first one listed. The legend has seven lines, 16 pixels apart,
from y 344. The net income line is red when it is negative. The first legend line is the number with the language's ending behind it, centred
at x 92 of the line (letters 1 apart when wider than 126). The Remake writes the amount where the percentages stand and the word centred
like the names (#1890); a number too long for that stands closer, then in thousands, never cut.

The other bars are centred by the number of values that are not 0, less one for the income. With an income of 0 that is one too few: a single
maintenance bar is not drawn and two stand 9 pixels further left. *Hypothesis* for the original (not watched); Classic does it so, the Remake
centres by the bars it draws (#2302).

**History graph.**
- The curves of the switched-on graphs are **added up**: one curve per empire. With no switch on there is no curve; opening the page with none on switches all four on (*read* 2026-12-28, 0x107E95).
- Ten smoothing passes: every value becomes the mean of its neighbours, left to right, and the result feeds the next one.
- The top of the graph is the first of 25, 50, 100, 250, 500, 1000, 2000, 4000 ... above the highest smoothed value of any listed empire;
  it is printed at the top of the axis. The graph is 250 pixels high. The remake scales in 64 bits in both modes: with the scales of an altered
  save near 65535 the products pass 32 bits (what the original does there was not looked at, #2300).
- Time axis: the axes cross at (238, 390); eight dates, 50 pixels apart. One turn is 10 pixels wide for the first 35 turns, 5 up to 70 turns, 2 up to
  175 turns, then 1. After 350 turns the graph rolls: it shows the last 350 turns (*verified* 2026-12-24 with a history written into a save: turn 300 has the axis 3500 to 3535, turn 420 the axis 3507 to 3542).
- The viewer's curve is drawn last, so it lies on top. Names stand in up to three columns of three, in the colour of the empire.

**Technology lists.** The same lists, picture and description as the race report of another empire ([`diplomacy-report.md`](diplomacy-report.md)), for
the viewer's own known technologies.

**Race statistics.** Four cards per page (corners (226, 64), (422, 64), (226, 247), (422, 247), 183 x 164 pixels); one more button turns to the next
four, and after the last page to the first. A card lists the government and every pick that is not 0. An empty card shows one line
(message 15); an eliminated empire has an outlined red text under its heading (message 14).

**Lists with pages** (turn summary, reference): an entry that would pass the bottom starts the next page. An arrow is drawn filled while there is
a page in its direction, outlined otherwise.

**Justified text** (reference). The pixels that are missing to the width (measured without the gap after the last character, plus one) are given
out one by one in rounds. A round first widens the blanks (B), then the gaps after every character from the first non-blank one on (A). The order
of the rounds depends on the number of blanks in the line:

| Blanks in the line | Rounds |
|---|---|
| more than a quarter of the characters | B A B, over and over |
| more than an eighth | B B B A B |
| fewer | B B B B A B A |

After three A rounds only blanks grow. Double blanks count twice. The last line of a paragraph stays left-aligned; a line that ends with a
broken word (soft hyphen) gets one pixel less.

**Too long list lines** are squeezed: first the blank gets narrower (down to a limit per font: 0, 1, 1, 1, 2, 3 pixels for fonts 0 .. 5), then the letter
spacing (down to 1), then the next smaller font is used (*verified* 2026-12-28: one entry each of the French, Italian and Spanish reference needs it, #2140).

**Soft hyphens.** Byte 8 in a description marks a place where a word may break. It has no width; when the line breaks there, a hyphen is
printed. German texts use it often.

## Turn summary

Plate (218, 60) to (612, 414), heading message 26 with the stardate, centred at x 414. The list shows the **records of the message queue** of the
viewer (100 records of 18 bytes, shared between the empires, save offset 0x3211E; [`turn-reports.md`](turn-reports.md) section 4). Without a record one line says so (message 16).

- Text from x 249, 345 pixels wide, lines 17 apart, first line at y 96. An entry is as high as its lines, rounded down to tens, plus 8 (so
  entries of four lines stand closer to the next one).
- The entry under the pointer is chosen and pulses (palette entry 191). The choice is kept per page.
- **A click on a record about one of the viewer's colonies (kind 0) closes the information screen and shows the galaxy map** (*verified* 2026-12-24, two saves of real games: hunger and a finished building). It was meant to
  open the colony: 0xEF6F0 finds it, notes its star and orbit and asks for the colony screen, but the information screen asks for the map whenever it ends (0x107085) and writes over that. The window that opens by itself
  after a turn uses the same routine and does lead to the colony ([`turn-reports.md`](turn-reports.md) section 4). Other records do nothing (*verified*, a record of a war).
  Repair: `fix.ui.message_to_colony` opens the colony (#1013, [`original-bugs.md`](original-bugs.md) B20).
- A record of an unknown kind leaves an empty entry: only the list mark is drawn.

**Record kinds** (byte 0; R = `RSTRING` number of the format; kinds 0, 1, 2, 4 .. 7 and 9 are in [`turn-reports.md`](turn-reports.md)):

| Kind | R | Meaning (own words) | Fields |
|---|---|---|---|
| 3 | - | prints nothing | |
| 8 | 113 | a hyperspace flux keeps the ships in place | |
| 10 | 117 | a spy sent to an empire was lost | +2 empire |
| 11 | 118, 119 | defending spies killed (one / several) | +2 number |
| 12 | 120 | mines at a foreign star hit the arriving fleet | +2 star |
| 13 | 121 | the same, with an officer aboard, and the officer's fate | +2 star, +3 officer, +4 fate |
| 14 | 122, 123 | ships lost in a retreat (one / several), the reason (R 139 ..), the officers lost (R 142) | +2 star, +3 reason, +4 number, +6 officers |
| 15 | 126, 127 | an officer killed a spy (text for the officer's empire), or a spy was murdered by nobody knows whom (text for every other empire) | +2 empire of the spy, +3 empire it worked against (the same = a defending spy), +4 officer, +5 empire of the officer |
| 16 | 128 | an anomaly at a star | +2 star |
| 17 | 129 .. 133 | two empires change their treaty: war, peace, alliance, non-aggression or the end of a peace | +2 which one (R 129 + it), +3 and +4 empires |
| 18, 19 | 134, 135 | a space monster had young / ate its young | +2 star |
| 20 | 136 | one or two technologies found among artifacts | +2 star, +3 and +4 technologies |
| 21 | 137 | a joke of the first of April | |
| 22 | 138 | an officer dismissed for lack of money | +2 officer |

The Italian format of kind 15 names the spy before the empire, the others after it; the routine asks for the language (*static*).

**A second window of the same list** opens by itself after a turn (0x10FB02, pictures `TURNSUM.LBX`); when it does is in
[`turn-reports.md`](turn-reports.md) section 4; the remake has it too (`ui::TurnSummaryScreen`) and both lists read the same queue.

## Reference

Main page: two plates, categories at the left (heading message 10) and topics at the right (message 11), one every 20 pixels from y 100. Their click fields are x 221..411 and 421..611,
y 98 + 20 k .. 118 + 20 k: neighbours share a line of pixels, and the upper one has it (*verified* 2026-12-29, the table of the fields read in the running game, #2424).

- The categories are the E strings 660 .. 675 (one whose name starts with a digit or a lower character is skipped); category k lists the entries that entry k of the
  `HELP` archive names (records of 84 bytes). The topics are entry 15 of the archive.
- **A topic** opens its text: title centred at y 67, text justified in 381 pixels from (224, 99).
- **A category** opens a sorted list at the left (x 223, 17 pixels per line, 175 wide, with pages; the fields y 96 + 17 k .. 113 + 17 k share their lines in the same way; it opens with the entry under the pointer, else the first one) and the chosen entry at the right: title (font 4, a centred
  block around y 128), text justified in 186 pixels from (422, 160).
- The back button (386, 427) leads to the main page.

## What the remake does

Built in `sim/info_view.*` (values), `sim/summary_messages.*` (records to texts), `save/message_queue.*` (the queue of a save) and `ui/info_*.cpp` (drawing, input). The
screen opens with the INFO button, with the key I ([`../design/comfort-features.md`](../design/comfort-features.md)) and with the start option `--info N` (page 0 .. 4). The mouse wheel
turns the pages of the lists.

The list that opens after a turn takes its texts from the same composer.

## Verification

Data test "information screen: every page equals DOSBox captures of the original" (`tests/ui/info_screen_data_test.cpp`, variable `OPENMOO2_INFO_CASES`): 109 captures of
the English and 24 of the German 1.31 from 18 saves, compared in every pixel outside the mouse pointer and one small spot of the capture tool (20, 470, 24 x 10).
They cover every page, every tab, both arrow states, all graph combinations that were captured, the choice by pointer, the reference categories and topics, and
all record kinds above. Three kinds of saves were made by editing copies (all technologies known, other race picks, a filled message queue); the original
displayed them, but such states did not come from play.

Not seen in a capture: more than eight listed empires' worth of cards, pressed buttons. Escape leaves the screen (*verified* 2026-12-24).
