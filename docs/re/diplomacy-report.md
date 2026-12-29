# The race report ("tech review" of one empire)

Status 2026-12-17 (issue #189, first step). How the 1.31 original draws the race report that the REPORT button of the diplomacy
screen opens, and what the remake shows of it. Sources: static reading of the report routine (`race_report_screen`, 0x10a6c0) in
Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (instance id 93,
2026-12-17). No game data and no game texts here: texts are message numbers, races and techs numbers or described neutrally.
The screen that opens it: [`diplomacy-screen.md`](diplomacy-screen.md); the sibling scene: [`diplomacy-audience.md`](diplomacy-audience.md).

**Marks:** *verified* = reproduced against raw captures (every pixel of the left panel equal in 8 captures of 3 saves, see "Verification"); *static* = read
in the code only; *hypothesis* = a guess.

**Part 6 (2026-12-17, #189): all four tabs verified** (the tab click works with the tab row at y 427..443, click y 435; the earlier try missed the row), the default choice is the first entry, the name centring rounds up, entry 191 pulses (section "Part 6").

**Part 5 (2026-12-17, #189): the list and the detail box are drawn** (section "The list and the detail box", pixel-equal with 8 captures of 3 saves).

**Part 3 (2026-12-17, #189): the panel fill is drawn** and pixel-equal with 8 captures of 3 saves everywhere except the list text and the detail box
(section "Panel fill"); what remains of the right half: the list text, the detail box (name, picture, description).

**Part 7 (2026-12-24, #903): the active spies line with spies**, verified in English and German (section "Part 7").

**What the remake does today:** the whole **left panel** (portrait with its frame, leader name, title, active spies line, alliances and
wars block) is pixel-equal to the captures; the header, the arrows and the tabs are drawn at the verified places; **the right half is drawn too since part 5** (the technology list of the tab, the detail box with its picture and description).
The screen opens from the AUDIENCE-like REPORT mode (a click on REPORT, then on a portrait) and
with the start option `--report N` (empire number N, needs `--load`); RETURN, Escape leave, a click on a tab chooses it.

## Pictures (`RACERPRT.LBX` and `RACES.LBX`, verified unless marked)

- `RACERPRT.LBX` **0**: 640 x 480, palette part 0 + 256 (the screen's palette), drawn at (0, 0); it has **holes** (transparent index 0)
  where the original paints the right panel with filled rectangles in four greens (indices 176 to 179) before the picture
  (the routine fills rectangles, then draws the picture; reproduced, see "Panel fill").
- **1**: 106 x 47, two frames (the RETURN button's frames; the normal one is part of the background; *static*). **2** and **3**:
  13 x 15, the scroll arrows, drawn at (410, 65) and (410, 395) (exact in captures); **4** and **5**: two-frame variants (*static*,
  probably the pressed arrows). **6..9**: the four tabs (100, 53, 63, 76 x 16 pixels, two frames: normal, chosen) at x 216, 318, 373, 438
  and y 427: ACHIEVEMENTS, COLONY, WEAPONS, EQUIPMENT; the chosen tab uses frame 1 (exact in captures).
- `RACES.LBX` **32 + race**: the empire's portrait at **(70, 28)**, 76 x 88, in the screen's palette; the frame around it is the two rings of
  the diplomacy screen (outer ring on the picture's edge, inner ring one pixel inside) in the empire's colour with **the same palette
  indices** (67 139 147 38 61 95 106 47 and 70 138 149 35 59 96 110 49); the four corner pixels are **not** special here. `RACES.LBX`
  **46 + race** (28 x 28, the spy icon of the reported empire) stands in the active spies line, once for each spy (Part 7).

## Texts

All are BILLTEXT messages (six languages interleaved) and E strings; colours are palette indices of the screen: glyph slot 0 = 20 (the grey
of the plates), slot 1 = 185, slot 2 = 184 (the greens).

| Item | Source | Font | Place (verified) |
|---|---|---|---|
| header | BILLTEXT 6 | 4 | centred at x 416, top 31 |
| leader name | the player record's name | 3 | centred at x 106, top 142 |
| title | first word: E string 616 + byte +0x27 (0..6); second word: E string 623 + byte +0x28 (0..5); the human player (byte +0x28 = 100) has the first word only | 4 | two lines (a line feed between the words), squeezed to 164 x 42 like the other texts of the plates (0x10AB39), lines centred at x 106, the block centred at y 188, pitch 17 |
| active spies | BILLTEXT 28 when none, 0x4B for one, 0x4A for more (the code 0x82 in it is the number); whose spies: Part 7 | 3, with spies 2 | centred at x 106, top 222, squeezed to 164 (0x10ABDE): the German text is wider and gets narrower blanks (verified 2026-12-19) |
| alliances / wars block | BILLTEXT 31 and 32 (labels), 29 and 30 ("none"), the races' names (of the player records, *verified* 2026-12-23; not the string table's) one per line; labels and lists in a block of lines with an empty line between, the block centred at y 376 | 4 | centred at x 107, top 334 for five lines (pitch 17) |

Which empires are listed (*verified* DOSBox 2026-12-24, 0x10A6C0): every other empire whose treaty byte in the reported empire's
record is 2 (alliance) for the alliances list and 4 or more (limited war, war, total war) for the wars list, in the order of their numbers; the viewer is one of them. Nothing else is asked: an
empire the viewer has **not met** is named as well (an eliminated one has no treaties left; with one set by hand it was listed, too). The title words, the "none" words and the names are the player's own data; the
personality and objective bytes are +0x27 and +0x28 of the player record (0x25 + 2 and + 3).

## Behaviour of the original (static)

The REPORT mode of the diplomacy screen opens the report for a clicked portrait (listed, met and living empires); RETURN leaves. The tabs switch the
technology list (ACHIEVEMENTS, COLONY, WEAPONS, EQUIPMENT); a click on a technology shows its detail on the right (the name, a picture of the
technology on a grid and a description); the up and down arrows scroll the list (static). Captures show: the list is grouped by category
headings (the first group, the ground combat group and so on), a technology that builds on another carries a tree mark, the chosen one is
highlighted and shown in the detail box, and the entry under the pointer is chosen (see "Part 6" for the default).

## Verification

Captures of the English 1.31 install, headless, of edited saves (d2 and d3 of the diplomacy screen work; `local/tmp/audience/`), compared with
`tests/ui/report_screen_data_test.cpp` (`OPENMOO2_REPORT_CASES`, `MOO2_LBX_DIR`): every pixel of the **left panel** (x below 212, all rows) is equal:

| Save | Empire | Shows | Result |
|---|---|---|---|
| d2 | 1 | race 9, both title words from the data, no allies, no wars | 0 pixels differ |
| d3 | 1 | race 6, an alliance with the human's race | 0 |
| d3 | 7 | race 10, "none" twice | 0 |
| d3 | 3 | race 1 | 0 |
| d1 | 1, 2, 3, 4 | four empires: an alliance with the human, a war with the human (the wars list names the viewer's race), a pact | 0 |

## Which technologies each tab lists (2026-12-17, issue #189, second step)

*Rule (static, routine 0x108611 of the tech review, shared with the player's own review):* every tab has a fixed table of byte pairs
(id, flags) in the program's data (four pointers at 0x17BB0E); flags 4 = a **category heading** (the id is a BILLTEX2 message number),
flags 2 = a technology (the id is the application number), flags 8 = the end. A technology is listed when the **reported empire's**
state byte of that application (`+0x117 + id`) is 3 (known); a heading is listed with its technologies and dropped when none of them is known; the
order is the table's order (not sorted by name or cost); a technology's name is TECHNAME entry 83 + id (as on the research screen). The entry that
is selected with the pointer outside the list is the first listed one (Part 6); the lists scroll with the arrows (410, 65 and 410, 395, *static*).
**The tables** (read from the running original's memory, numbers only; heading message 0 is the last group of the first and of the other tabs
(the capture names it "Miscellaneous"), the order of the headings is the table's):

**ACHIEVEMENTS** (tab 1): heading 1: 55 16 186 189 109 69 41 40; heading 2: 43 173 147 182 114 166; heading 3: 170 99 195 29 8 7 6 3 113 108 193 107; heading 5: 89 46 59 4 179; heading 4: 24 144 124 9 138 128 73 101 145; heading 0: 91 176 180 92 77 65 42 200 84 62 32

**COLONY** (tab 2): heading 6: 198 68 162 87 74 178 183; heading 7: 50 19 142; heading 9: 49 154 152 156 22; heading 11: 76 136 21 155; heading 12: 75 135 164; heading 10: 15 129 130 134 169 27 168 133 132 67 14 103; heading 8: 141 86; heading 0: 61 197 52 5 131 39 163 18

**WEAPONS** (tab 3): heading 13: 174 47 123 105 54 137 79 127 97 115 78 70 104 100; heading 14: 139 146 12 202 149 106 121; heading 15: 28 48 118 10 71 119; heading 16: 83 31 66 17; heading 17: 165 30 171 148 140 80 13

**EQUIPMENT** (tab 4): heading 18: 81 112 161 37 36 35 34 33; heading 19: 56 82 201 2 117 203 191 187; heading 20: 20 95 88 11 96 72 120; heading 22: 63 184 194 98 51 167; heading 21: 110 44 143 122 58; heading 24: 160 116 181 157; heading 23: 45 153 60 53 102 126 38 93 94 199 111 57; heading 25: 1 175 85 151 26; heading 0: 150 125 185 90 177 190 188 23 172 159 64 196 158 25 192

*Check (verified on one capture):* the edited save d2 gives every empire the same 19 known technologies; intersecting them with the ACHIEVEMENTS
table gives 9 entries in four groups (5 + 1 + 2 + 1), exactly the 9 entries and the four group headings of the capture, in the table's order.
Not yet checked: the other three tabs, other saves.

*Seen in a capture (d2, report of an AI empire, tab ACHIEVEMENTS, English):* the header "TECH REVIEW" (BILLTEXT 6) centred at x 416; the list
box from x 222 to 416 and y 60 to 410 with the headings (bright green, larger) and the technologies (dim green, indented by 10 pixels), the
selected technology brighter and marked with a small tree mark at its left; the detail box on the right (x 434 to 612): the name centred at
x 523 (top 70) in a framed band, below it a 136 x 120 picture of the technology on a green grid, below that its description wrapped to
about 170 pixels; the up and down arrows (410, 65) and (410, 395). (All measured and built in part 5, see below.)

## Panel fill (verified, 2026-12-17, part 3)

The picture `RACERPRT.LBX` 0 has holes (index 0) over the whole right half; the original paints behind them (`ui::draw_panel_fill`, compared with
8 captures of the saves d1, d2, d3: **0 differing pixels outside the list text, the name, the picture and the description**):

- **Texture:** rows 23 to 462 of x >= 212 get the greens 178 and 179 as a scanline pattern, `(y - 23) mod 3 == 0` is 178 (bright), the other two rows 179.
- **Three boxes**, bands of 177 on the texture: the list (x 219..424, y 61..413), the name band (x 434..611, y 61..104) and the description
  (x 434..611, y 265..413). Rows `(y - 61) mod 3 == 2` show the texture (two rows on, one off). The two first and the two last rows are inset by 2 pixels
  on both sides (rounded corners).
- **Edges:** the dark right edge 176 at `right + 1` (178 in the rows that are off), the left edge at `left - 1` is 178 (180 in the rows that are off); the
  rows next to the inset rows (the row above the box and the row two above its last one) use the inset position; the row after the last has none.

## The list and the detail box (verified, 2026-12-17, part 5)

Pixel-equal with the 8 captures of the saves d1, d2, d3 (all four panels, except the capture's pointer): `ui::draw_report` draws the chosen tab's list and the
detail box (`tests/ui/report_screen_data_test.cpp`, cases with `select=` and `pal191=`). Tab ACHIEVEMENTS was compared in part 5, the other three tabs in part 6.

- **Layout** (`tech_review_page_groups`): the groups follow each other from y 64; a group is a heading line of 16 pixels, 13 per entry and a gap of 6; a group
  that would end below y 409 starts the next page (the arrows at (410, 65) and (410, 395) turn the pages; *static*, the remake follows). Headings start at x 223,
  entries at x 233 (indent 10). **Fields** (*verified* 2026-12-28, the table read on the information screen's page, #2138): x 223 to 400, 13 rows each from two rows above the entry's text; the first
  one of a group begins with the heading (27 rows). **A heading** wider than 187 pixels is squeezed like the other lines that are too long ([`info-screen.md`](info-screen.md) "Drawing"; 0x10A3AD,
  *verified* 2026-12-28 with French, Italian and Spanish data, #2194); an entry has 197 pixels (*static*, no text needs them).
- **Fonts and colours** (palette indices): heading font 3, entries font 2, glyph slot colours from three tables: normal `178 185 183 182 184 185 185 186`,
  chosen `178 191 183 185 187 188 191 191` (heading of the chosen group, the chosen entry and the tree mark), and the same shape with 190 in slot 1 for an
  application the **viewing (human) empire does not know** (its state byte is not 3). Palette entry 191 pulses (the original cycles three colours over it:
  captures show (36,130,0), (93,186,12), (101,194,16), (125,219,20), (134,227,24), (158,251,28)); the remake does the same.
- **Tree mark** of the chosen entry: a vertical line at x 225 from group y + 13 down to the entry's y + 6, a horizontal stroke to x 231 and an arrow head (three
  pixels up and down, tip at x 231), all in colour 191.
- **Choosing:** the original chooses the entry **under the pointer** (a hover callback), a click on a tab switches the list. With the pointer outside the list the
  captures show varying entries (first entry of a group, the last of another; in four openings of 2026-12-24 always the first of the list); the rule is not understood
  (the routine selects by click-field ids, which collide with the previous screen's). The remake chooses by pointer and begins with the **first** entry.
- **Detail box** (the chosen application): a black 180 x 139 field with the grid picture (`APP_PICS.LBX` 0) at (433, 115) and the application's picture
  (`APP_PICS.LBX` entry = application number, its palette part 192..255 applied) over it; a fourth fill box (434..611, y 115..254, like the other three);
  the name (font 4, centred in 176 pixels from x 434, text top y 72, glyph slots as above); the description (`HELP.LBX` record = application number, text from
  offset 103, font 2, left-aligned from (436, 268), lines 13 apart, a box of 173 pixels: a line of 173 fits, one of 174 does not (captures of 2026-12-19), a blank advances by the font's space, a double blank is
  two spaces). The name is TECHNAME 83 + application, the category headings BILLTEX2 messages.
- **Arrows:** filled (entries 4 and 5) while there is a page in that direction, outlined (2 and 3) otherwise; a page turn chooses the first entry of the new page (captures of the same
  lists on the information screen, 2026-12-19, [`info-screen.md`](info-screen.md)).
- **A name wider than the name band** is printed in two lines.
- Not understood: a tab without any entry (the box would stay empty).

## Open

- The first-open choice on tab ACHIEVEMENTS with the pointer outside the list (captures show entries 0 to 9, no rule found; the remake takes the first), the pulse period of entry 191.
- The vertical centring of the alliances block for more than five lines and the German and other languages.

## Part 6 (2026-12-17, #189): tabs, default choice, pulse

Captures of save d1 (empire 1), headless, English 1.31, instance 96. *Verified* (pixel-equal in the remake test, `tab=` cases):
- **Tabs COLONY, WEAPONS, EQUIPMENT** use the same list/detail code and the tables above: all three captures are pixel-equal (every pixel outside the capture's pointer). The
  earlier "tab click did not register" was a wrong y: the tab row is y 427..443, the click must land inside it (y 435 works with the normal `mouse X Y` click).
- **Default choice:** after a tab click (pointer on the tab row, outside the list) the first entry of the tab is chosen. A second report opened later also chose the first entry
  of the tab it showed. Only the first opening on tab ACHIEVEMENTS showed other entries (0 to 9 over 12 captures; no rule found, *hypothesis*: a leftover field id).
  The remake defaults to the first entry.
- **The original remembers the chosen tab** between report openings (opening the report of another empire after leaving on EQUIPMENT showed EQUIPMENT again). The remake does the same (`Session::report_tab`, shared by every opening of the report, also for another empire; unit test).
- **Name centring:** the name is centred in 178 pixels with the left margin rounded **up** for an odd text width (`(178 - w + 1) / 2`), seen with two names (widths 79 and 111).
- **Pulse:** palette entry 191 shows (VGA 6-bit) red 9..39, green = red + 23, blue = (red - 9) * 7 / 30 **rounded** (six of the captured colours fit only so) over seven captures (8-bit: 36,130,0 to 158,251,28); the remake runs a triangle wave
  over this range in the original's steps (`list_pulse_red`, #277): red goes in steps of 8 between 8 and 40 and is set one inside the end where it would pass it, so it shows only
  9, 17, 25, 33, 39, 31, 23, 15 and again, one step in two ticks of the 18.2 Hz clock, a round in 0.88 s (*verified* DOSBox 2026-12-24: the palette entry read against the clock, 36 changes).

## Part 7 (2026-12-24, #903): the active spies line

- **Whose spies:** those of the **reported empire at the viewer**, never the viewer's own at that empire, nor those either keeps at home. The routine reads `spies[viewer]` of the
  reported empire's record (+0xE57, low six bits; [`espionage.md`](espionage.md) section 1); the viewer is the current player (global 0x19199C), so several people at one computer
  each read about the spies at themselves. The number is exact and nothing hides it: spies in the hide mode are counted, too. The mode is not shown.
  The Remake with several people at one computer leaves out what the other one has ordered in this turn (#1521).
- *Verified (run)*, a game the original's own turn code had played for 195 turns (routine oracle, idle human; no spies set by hand): two computer empires had sent 2 and 12 spies to the human,
  who had none anywhere. Loaded in DOSBox, the reports say 2 and 12.
- *Verified (run)*, a changed save with another number in every direction (theirs at him 1, 2, 63, 0, his at them 5, 0, 7, 9, at home 21 and 11 to 14) and one with theirs 5, 6, 10, 40 and
  his 1, 63, 2, 0: always theirs. A real game reaches all of them: a computer player sends up to 63 of its spies to one empire (espionage.md section 10).
- **Icons** (record 0x17BF43, filled by 0x10CE64, step from 0x10CDD8, drawn by 0x10CFD7): picture 46 + race of the reported empire at (24, 216), one for each spy, the step
  between two of them `min(28, (164 - 28) / (n - 1))`: side by side up to five, 27 pixels for six, 2 for 63. The row begins at the left edge and is not centred.
- **Words** over the icons, font 2 (font 3 only for "none"), centred at x 106, top 222. Pixel-equal in English and German for 0, 1, 2, 5, 6, 10, 12, 40 and 63 spies.
