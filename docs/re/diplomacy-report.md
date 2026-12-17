# The race report ("tech review" of one empire)

Status 2026-12-17 (issue #189, first step). How the 1.31 original draws the race report that the REPORT button of the diplomacy
screen opens, and what the remake shows of it. Sources: static reading of the report routine (`race_report_screen`, 0x10a6c0) in
Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1 captures of the English 1.31 install (instance id 93,
2026-12-17). No game data and no game texts here: texts are message numbers, races and techs numbers or described neutrally.
The screen that opens it: [`diplomacy-screen.md`](diplomacy-screen.md); the sibling scene: [`diplomacy-audience.md`](diplomacy-audience.md).

**Marks:** *verified* = reproduced against raw captures (every pixel of the left panel equal in 8 captures of 3 saves, see "Verification"); *static* = read
in the code only; *hypothesis* = a guess.

**What the remake does today:** the whole **left panel** (portrait with its frame, leader name, title, active spies line, alliances and
wars block) is pixel-equal to the captures; the header, the arrows and the tabs are drawn at the verified places; **the right half
(the panel's fill, the technology list, the detail box with its picture and description) is not drawn**: that part is the tech
review proper and needs the technology tables (categories, names, tree marks, pictures, descriptions) and the rule for which
technologies are listed; see "Open". The screen opens from the AUDIENCE-like REPORT mode (a click on REPORT, then on a portrait) and
with the start option `--report N` (empire number N, needs `--load`); RETURN, Escape leave, a click on a tab chooses it.

## Pictures (`RACERPRT.LBX` and `RACES.LBX`, verified unless marked)

- `RACERPRT.LBX` **0**: 640 x 480, palette part 0 + 256 (the screen's palette), drawn at (0, 0); it has **holes** (transparent index 0)
  where the original paints the right panel with filled rectangles in four greens (indices 176 to 179) before the picture
  (static: the routine fills rectangles, then draws the picture; the rectangles are not reproduced yet).
- **1**: 106 x 47, two frames (the RETURN button's frames; the normal one is part of the background; *static*). **2** and **3**:
  13 x 15, the scroll arrows, drawn at (410, 65) and (410, 395) (exact in captures); **4** and **5**: two-frame variants (*static*,
  probably the pressed arrows). **6..9**: the four tabs (100, 53, 63, 76 x 16 pixels, two frames: normal, chosen) at x 216, 318, 373, 438
  and y 427: ACHIEVEMENTS, COLONY, WEAPONS, EQUIPMENT; the chosen tab uses frame 1 (exact in captures).
- `RACES.LBX` **32 + race**: the empire's portrait at **(70, 28)**, 76 x 88, in the screen's palette; the frame around it is the two rings of
  the diplomacy screen (outer ring on the picture's edge, inner ring one pixel inside) in the empire's colour with **the same palette
  indices** (67 139 147 38 61 95 106 47 and 70 138 149 35 59 96 110 49); the four corner pixels are **not** special here. `RACES.LBX`
  **46 + race** (the spy icon) is loaded too (*static*; for the active spies line when spies exist).

## Texts

All are BILLTEXT messages (six languages interleaved) and E strings; colours are palette indices of the screen: glyph slot 0 = 20 (the grey
of the plates), slot 1 = 185, slot 2 = 184 (the greens).

| Item | Source | Font | Place (verified) |
|---|---|---|---|
| header | BILLTEXT 6 | 4 | centred at x 416, top 31 |
| leader name | the player record's name | 3 | centred at x 106, top 142 |
| title | first word: E string 616 + byte +0x27 (0..6); second word: E string 623 + byte +0x28 (0..5); the human player (byte +0x28 = 100) has the first word only | 4 | wrapped to 128 (hypothesis: only the range 105 to 140 is known), lines centred at x 106, the block centred at y 188, pitch 17 |
| active spies | BILLTEXT 28 when none (messages 0x4B for one and 0x4A for more with the number; *static*, the count's source was not read) | 3 | centred at x 106, top 222 |
| alliances / wars block | BILLTEXT 31 and 32 (labels), 29 and 30 ("none"), the races' names (E string 645 + race) one per line; labels and lists in a block of lines with an empty line between, the block centred at y 376 | 4 | centred at x 107, top 334 for five lines (pitch 17) |

Which empires are listed (*hypothesis*, consistent with 8 captures): every living other empire whose treaty byte in the reported empire's
record is 2 (alliance) for the alliances list and 4 or more (limited war, war, total war) for the wars list; the viewer is one of them (an
alliance with the viewer showed the viewer's race). The title words, the "none" words and the names are the player's own data; the
personality and objective bytes are +0x27 and +0x28 of the player record (0x25 + 2 and + 3).

## Behaviour of the original (static)

The REPORT mode of the diplomacy screen opens the report for a clicked portrait (listed, met and living empires); RETURN leaves. The tabs switch the
technology list (ACHIEVEMENTS, COLONY, WEAPONS, EQUIPMENT); a click on a technology shows its detail on the right (the name, a picture of the
technology on a grid and a description); the up and down arrows scroll the list (static). Captures show: the list is grouped by category
headings (the first group, the ground combat group and so on), a technology that builds on another carries a tree mark, the chosen one is
highlighted and shown in the detail box, and on opening the last entry is chosen.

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

## Open

- **The right half**: the panel fill (rectangles in the greens 176..179 behind the transparent holes of picture 0), the header band, the list
  box with category headings, names, tree marks and highlight, the scroll arrows' use, the detail box (the technology's name, picture and
  description) and which technologies each tab lists (the original lists, for the reported empire, the technologies it has that the viewer
  knows about; the rule and the category tables were not read). The default selection is the last listed entry (captures).
- The active spies line with spies (the routine that counts them, messages 0x4A and 0x4B with the number), the exact wrap width of the title,
  the vertical centring of the alliances block for more than five lines, the empires counted for alliances and wars (which treaty values,
  whether unmet empires are listed) and the German and other languages.
