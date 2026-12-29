# Score screen, hall of fame and the end-of-game sequence (issue #207)

Status 2026-12-23, 1.31 English `ORION2.EXE`. Marks: *live* = seen in the running original (headless DOSBox, saves
with the end state written into the player record, captures compared pixel by pixel); *static* = read from the code.
Rules and numbers of the score: [`council.md`](council.md) section 9. Clips: [`videos.md`](videos.md). Names are ours
([`labels.csv`](labels.csv)); no texts of the game are given here, the screens read them from the player's data.

## 1. The sequence after a game-ending turn (static + live)

The turn routine's end check ([`council.md`](council.md) section 6) hits; for the outcome the original plays its
clips (the remake: `ui::ending_steps`), then runs the score routine for the empire named by the check (`score_screen`
0x9F712): it builds the score screen, shows it and waits for a click (*live*), gives the score its place in the hall of fame,
shows one message in a box over the score screen (the box of the planets list's warnings, *live*; a text of seven lines or more stands there in font 3, below) and, after the next
click, the hall of fame table; a last click ends it and the game returns to the main menu. The box comes only when the score
enters the table; a score below every entry goes from the page straight to the table. The remake builds the same
sequence as one `ui::ScreenChain` (`app::open_end_of_game`): clips (only when a sound sink exists), page, box and table, then the main menu.
When a file of the page or the table cannot be read, the player is told which one, in both modes, and TURN shows the end as soon as the file is
back (#1146). What the original does without the file was not tried.

**What plays when** (*live* 2026-12-23, prepared saves, #235):

| The game ends because | Clips | Page for |
|---|---|---|
| the human was elected and accepts | the ceremony, `WININFIN`, `GENWINFN`, then the rest of the turn | the human, with the council row |
| another empire was elected, the human accepts | the rest of the turn, `LOSERFIN` | the human |
| the human refuses a ruling | one message; the game goes on, nothing is shown | - |
| every other empire is beaten | `GENWINFN` once | the last empire |
| empires carry the mark "home of race 13 beaten" | for **every** marked empire, last to first, computer empires too: `ANWINFIN`, `GENWINFN`, page, box, table; then the next empire | each of them |
| the last human is beaten (ships left or not) | `LOSERFIN` | the empire at the computer |
| one of several humans is beaten | nothing; the empire is missing from the choice of the next player | - |

The menu of the game has no way to give up. **Keys** (*live* 2026-12-23): a clip ends with any key and either mouse button; the page with
Escape, Enter or the left button; the box with Enter, F1 to F10 (F2 and F3 pressed 2026-12-27) or either button (not Escape); the table with Escape, Enter or the left
button. Everything else does nothing; a right click on the table, opened from the main menu, was tried again on 2026-12-28 (twice, nothing). Classic does the same, the
Remake takes any key, and on the table a right click, too (`ui::EndPageKeys`, #1849).

The end check comes before the news of the turn: the news' random draws are not made when the game is over, so the icon rows start from the
state the turn itself left (*live*: the generator read at the page). Without a `HOF.M2` the original first fills the table with its
defaults (56 steps of the generator), and the icon rows come from the state after that; the remake does not make these draws.

**The message's font** (0x77433, *verified* 2026-12-23 in English and German, every pixel of the box): the red warning box prints in font 4 in
226 pixels. When the text would be higher than 120 pixels (seven lines or more), it is laid out again in font 3, once, whether it fits then or not. The first
line stands at y 232 minus half of (line pitch x further lines + 1), each line in the middle. The best score's English message is the one that needs it.

## 2. The score screen (SCORE.LBX, live)

Entry 0 = the picture with its palette (640 x 480; the title plate "hall of fame" is part of it), entry 1 = the red cross
(42 x 48), entries 2 .. 14 = the portraits of the 13 races (40 x 46), entry 15 = the table's picture, entry 16 = the
pointer. Rows (font 4, text colours = font colour set 4 with palette colours 0xD0 (slot 0), 0xD2 (slots 1, 3..7) and
0xD1 (slot 2), horizontal spacing 1 where the font table says 2; the dots use the set (0xD0, 0xD1), i.e. the dimmer
orange), left edge x 144, values right-aligned at x 500, a dot every 3 pixels from 4 pixels after the label up to the
number:

| Row | H string | Value | Condition |
|---|---|---|---|
| turns | 0x15E ("%d" = stardate - 35000) | time part | always |
| people | 0x15C ("%d" = inhabitants) | people part | always; below it up to 16 icons |
| eliminated | 0x158 none, 0x159 one, 0x15A "%d" | conquest part | always; one box per eliminated empire |
| captured | 0x154 one, 0x155 "%d" | captured part | always; below it up to 16 icons |
| technology | 0x15D | tech part | always |
| Orion | 0x15B | Orion part | always |
| Antares | 0x153 | Antares part | always |
| council | 0x156 | council part | only when the part is above 0 |
| total | 0x157 | the final score (after the race modifier) | always; a three-row rule over the number; the number starts where its dots end, up to two pixels after the place at x 499 - its width (0x9DC76, German and English captures, #272). With a race modifier the working stands before the result, `(sum x factor) result`; the factor is percent / 100 "." percent % 100 without a leading zero for the hundredths (205 % = "2.5"), below 100 % only "." percent (*verified* 2026-12-22 for 240 %) |

Row tops (pixels, all rows filled; lower without pictures, see "Icon rows"): 143, +22, +45, +67, +45, +17, +17, +17, (+17 when the council row shows), then +23 for the total.
The H strings are the game's message pool ([`labels.csv`](labels.csv) `message_text`), the same table the HStrings
reader serves.

* **Icon rows** (*static* 0x9FCF0, 0x9FF36, 0x9D816, 0x9E3D1 and *verified* 2026-12-22 on two captures and a memory image
  of the screen's work block, #235). Both rows are drawn by lot with the game's random generator; its state is put
  back afterwards, so each row starts from the state the turn left and play is not touched. The remake draws from a
  copy of its generator with the same rule: the rows equal the captures pixel for pixel.
  * **People:** `RACEICON.LBX` pictures of the colony screen (28 x 28; job, conquered ones golden), 22 pixels apart from
    x 140, 13 pixels under the row's top. All inhabitants of the empire go into a list, which is shuffled by n swaps of the entries rnd(n) and rnd(n).
    Each race gets `(count * 160 / people + 5) / 10` icons, in ascending race number, at most 16 in all (a race below
    a tenth of the row gets none); each icon shows the next inhabitant of that race in the list. A race with fewer
    inhabitants than icons (any empire with fewer than 16 people) runs out: the routine meant to repeat one tests the
    wrong variable, and every icon left shows the first inhabitant of the first colony of the game, whoever owns it.
  * **Captured colonists:** `min(16, captured)` golden icons (entry `race * 13 + 12`); for each one an empire is drawn
    with 5 parts for an empire this one eliminated and 2 for one it declared war on (player byte +0x60F + k = 1), and
    the races are sorted. Without such an empire there is no icon at all. With fewer than 16 the unused places (0) are
    sorted in front, so race 0 stands there instead of the right ones.
  * `fix.ui.score_icons` repeats the race's own inhabitants and leaves the unused places out (bug B14 in
    [`original-bugs.md`](original-bugs.md)).
  * A row without icons is lower: 20 instead of 45 pixels to the next row; without an eliminated empire 17 instead of 67.
* **Eliminated boxes:** the portrait of the empire's race (40 x 46) at +2, +2 in a box of 43 x 49 pixels at x 140 + 44 k
  (outer ring (27, 26, 22), inner ring (13, 13, 12), 6-bit colours), the red cross at +1, +1, the stardate word
  as `stamp / 10 "." stamp % 10` at the top and the empire's leader name at the bottom, small font (1) in the colours of
  the rows, outline style 4 with colour 2 (1 for the outline of slot-0 pixels, as the star names), both under the cross; the two rings come last (*verified* 2026-12-22).

*Verification* (2026-12-17 and 2026-12-22; captures and saves are local files, never committed): the data-gated test
`tests/ui/score_screen_data_test.cpp` (`OPENMOO2_SCORE_CASES`) compares whole screens of two games, one in both languages, the icon rows
included (`seed=<hex>` gives the generator's state when the screen came up). Every pixel is equal outside the mouse pointer. The
icons are mapped to the screen's colours from the palette part of `COLONY2.LBX` picture 50 (colours 80..255; 0x9E3D1 asks the colony screens' picture
choice for kind 13), not from the palette of the fonts: the two differ in the colours 120..127 only, which the scientists' icon uses.

## 3. The hall of fame table (SCORE.LBX entry 15, live)

Ten rows, the highest score first: row k at y 135 + 29 k; leader name at x 164, race name at x 292 (1 pixel lower),
difficulty word at x 364 (1 pixel lower; E strings 545, 280, 190, 318, 328 for difficulty 0 .. 4), score right-aligned
at x 501; font 4, colour set (0xEF, 0xF4); the rank numbers are part of the picture. The row just entered glows
(*live* 2026-12-23, 14 pictures with the counters read before and after each): every text colour but slot 0 lies p places further up the
palette, p runs -1, 0 .. 6, 5 .. -1, one step every 6 passes of the loop (0x9EE43; the word 0x1947C4 is the row in ascending order;
`ui::HallGlow`). The loop waits for nothing but the page switch; a whole cycle took about 0.56 s in the emulator, the remake takes 6 passes of the
18.2 Hz clock per step (the real speed on a PC of the time is *not known*). In the other languages (German: *live* 2026-12-19, #272) the race and difficulty words of
all rows share one font: the smallest that any of them needs from font 4 and spacing 2 down (spacing 2, 1, then the next
font) to be narrower than 67 (race) and 86 pixels (difficulty); the spacing is the smallest of each column, and their top is
the row's y + 16 - the font's height. *Live* (2026-12-19, #235): the table text equals the capture pixel for pixel once the font colour set (base, limit) gives slot 2 the colour base + 1 (slot 0 = base, the others = limit); the row just entered equals too, with the phase of its glow (four English pictures, 2026-12-23).

## 4. The file `HOF.M2` (static + live)

452 bytes in the game folder (when it is written: "When the file changes" below):
word 0x82 (the marker), 10 leader names (20 bytes each, from +2), 10 score words (+202), 10 race words (+222),
10 difficulty bytes (+242), 10 race names (20 bytes each, +252). The table is kept in ascending score order
(a load sorts it through the C library's sort; of two equal scores the one that stood first stays first, because the comparison asks for the old place then, 0x9F47A (*verified* 2026-12-24, oracle, three tables with equal scores); the remake uses a stable
sort: the same).

**A missing or broken file** (0x9F540, *live* 2026-12-24, English 1.31, one game won without a file: the table recomputed from the generator's
state equals the file the original wrote in every score and difficulty, the race names in their length): the original fills the table before the icon rows of the
score page are drawn by lot, from the same generator. In this order: ten swaps of two race numbers `rnd(11) + 1` each in a list 0..12; eight swaps (two `rnd(8)` each)
in its own list of ten names; then for the rows i = 0..9 with k = 10 - i the score `250 + 125 k + 15 (rnd(k + 1) - 1) + 10 rnd(5)`: 56 draws.
Difficulty i mod 5; the first two rows are always race 5, the others the shuffled race of their number; the race *word* stays 0. So the highest score comes first in
the file, and only a load sorts. **The first score entered therefore drops the best default entry, not the lowest** (seen: 1600 went, 385 stayed).
Classic does the same (`sim::HallOfFame::defaults`); the ten leader names stand in the program only and are not copied: Classic takes ruler names of the
player's data. **Looked at from the main menu** without a file (*live* 2026-12-26, English 1.31, #1313): the original writes the table at once (452 bytes, ten falling
scores), shows it sorted, and a second look shows the same picture and leaves the file as it is. A game that ends later finds that file and loads it sorted, so no
draws are made then and the lowest entry drops (*static*, 0x9EA3B loads before it fills). Classic
does the same. A **broken** file (no marker 0x82) is filled and written at the look, too (*static*, 0x9F286), and Classic does that, with the broken one kept beside it. At the
end of a game the original goes on with the contents of a broken file as they are (*static*: 0x9F4AD asks only whether the file can be opened); Classic does not copy
that: it enters the score in an empty table. The Remake has a table of its own that begins empty (below).

**Entering a score** (`sim::HallOfFame::insert`): the last entry (ascending order) whose score is at most the new one
is the place; every entry below it moves down one place (the lowest drops out) and the new one is stored there; a score
below every entry changes nothing. The message after the first click is H string 39 when the score is not below the
best entry (a new best), else 40; both take the leader's name. With a set cheat byte (player +0xE69) nothing is entered and the box
shows H string 23 instead (*live* 2026-12-23). The main menu's HALL OF FAME button shows the same table (`app::open_hall_of_fame`).

**When the file changes** (*verified* 2026-12-29, English 1.31, prepared saves, the file read twenty times a second through an end of the game; #2180). Two winners at the invaders'
home, so two rounds of films, page, box and table:

| Moment | With a `HOF.M2` | Without one |
|---|---|---|
| the films | unchanged | none |
| the page opens (the last film is over) | unchanged | the ten made-up entries are written, the highest first |
| mouse button down and up on the page, the box opens | unchanged | unchanged |
| **the box is closed, the table opens** | **the score stands in the file** | **the same**, in place of the best made-up entry |
| the table is closed, the films of the next empire | unchanged | unchanged |
| the box of the next empire is closed | its score, too | the same; the table was loaded in between, so the lowest entry drops now |

A score below every entry (a lost game) and a cheat code write nothing; without a file the made-up table still is, when the page opens. The page of the table then shows the ten made-up entries in
order, the highest on row 1. With two winners of whom the first enters nothing, the score of the second drops the **lowest** entry (both seen 2026-12-29: 415 went, 1535 stayed). So whoever ends the program in a film, at the page or at the box has no line in the
table; seen with the emulator ended at the page and at the box, with a file and without.
Classic does the same (`app::HallAtTheEnd`: `page_opens`, `place`, `save`), but its file holds the first score's table already in rank order, where the original leaves
that to the next load. In the **Remake** the score stands in the file as soon as its page is seen: closing the window there does not lose it, and in a film nobody finds a score that no page has shown.

**Our files** (`app/hall_store.*`), in the user's folder, in `userdata` in portable mode, or beside a named configuration file (headless runs without a settings file
keep the table in memory only). Each mode has its own (S145, #1313):

| Mode | File | Begins |
|---|---|---|
| Classic | `HOF.M2`, the original's name and layout; older versions of the program used it for both modes | with the ten made-up entries, at the first look or the first finished game |
| Remake | `HOF-REMAKE.M2`, the same layout | once as a copy of the `HOF.M2` that is there then, or empty |

- The Remake's file is made by whoever comes first: the Remake when it reads its table, Classic before it writes its own. So neither the made-up entries nor a new score of
  Classic get into the Remake. That the file is there says that it is done; whoever deletes it gets a new copy of `HOF.M2`.
- When it cannot be made (no room, `HOF.M2` held by another program) the Remake shows what it could read, and it is tried again the next time. Classic writes no made-up table
  until it is done. A score of Classic is written all the same: then it comes into both tables, which is better than losing it.
- Two programs at once: the file is only made where none is (`create_file`, `core/safe_file.hpp`), so nobody replaces a table the other one has just made. Whoever enters a score holds the folder
  (`core/folder_lock.hpp`, as with saves and settings) and enters it in the table that is in the file then, so both scores stay when two games end at the same time (#2174).
- A write of Classic's made-up table that failed is tried again at the next look.
- The Remake says once a run that its table, or the `HOF.M2` it wants to copy, is damaged (#1729); Classic says nothing, as the original.
- A damaged `HOF.M2` is not copied; it stays for Classic, which keeps it as `HOF-old.M2`.
- An older version started again uses `HOF.M2`, Classic's table, for both modes and does not touch the Remake's.
- A map of a campaign enters no score in either ([`../design/campaign.md`](../design/campaign.md)).

## 5. After the end of a game (*live* 2026-12-24, English 1.31)

- The end of a game changes no save: slot 10 is the same file as before. Back in the main menu CONTINUE is lit when slot 10 holds a game and loads it;
  without that file it is grey.
- **The table looked at before the first game ends** (*verified* 2026-12-26): HALL OF FAME in the main menu without a `HOF.M2` writes the made-up table; a game won in the same run then loads that file, so the **lowest** made-up entry drops
  out (395 went, 1555 stayed), not the best one as in a run without a look.
- **All humans of a hot seat game beaten:** the losing clip starts, then the page of the human at the computer. Seen by loading such a save: the
  turn goes on by itself because no human is left, and the page is the first human's. Played on 2026-12-26 with two turns ended by hand: the clip runs to its end (387 frames), then the page of the one who ended the turn last.
- **The invaders' home with Tactical Combat off:** the battle's report over the map (no film was seen before it), then the invaders' clip and the winning clip, the page with
  250 points for the home, box and table. The same battle in the remake: same losses, same score; a lost one leaves a save that differs in two marks only.
  *Verified* once more 2026-12-28 (#2102, 80 prepared ships, English 1.31): the films, the page and the message, every pixel of the last two equal but for the pointer.
