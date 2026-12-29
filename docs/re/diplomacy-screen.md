# The diplomacy screen ("race relations") and the audience flow

Status 2026-12-17 (issue #186, first step). How the 1.31 original builds the screen of the RACES button (screen id 6 of the
screen dispatcher) and what happens when the player asks a race for an audience, in own words with own names (`labels.csv`).
Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox Staging 0.83.1
captures of the English 1.31 install (instance id 91), saves edited in the player records (see "Verification"), compared pixel
for pixel with the remake. Sibling screens: [`leaders-screen.md`](leaders-screen.md) (same way of working),
[`galaxy-map.md`](galaxy-map.md). The rules behind it: [`diplomacy.md`](diplomacy.md) (relations, answers, treaties),
[`espionage.md`](espionage.md) (spies, modes). Pictures: [`formats/lbx-images.md`](formats/lbx-images.md); texts:
[`formats/lbx-text.md`](formats/lbx-text.md), [`formats/lbx-fonts.md`](formats/lbx-fonts.md). No game data and no game texts here:
texts are given as message numbers, formats by their fields, buttons by their place.

**Marks:** *verified* = reproduced against a raw capture (every pixel of the screen equal, see "Verification"); *verified (run)* =
seen in the running original without a pixel comparison; *static* = read in the code only; *hypothesis* = a guess.

## What the screen is

One panel for each other empire the viewer knows (at most seven; two columns, four on the left and three on the right, the
bottom right corner holds the bonus line and the buttons). A panel shows the empire's **portrait** in a frame of its colour with
the leader's name, a vertical **mood slider** (how the empire feels about the viewer), the **treaty lines** (treaty, research and
trade treaty with their values, tribute), the viewer's **spies** at that empire and the three **spy mode** buttons ESPIONAGE /
SABOTAGE / HIDE. Under the panels, right: the viewer's own two spy values (SPY and AGENT, in percent) and the buttons AUDIENCE,
REPORT, DECLARE WAR, IGNORE and RETURN. The spies that are at no empire stand in a row of their own under the two values.
The remake does all of it (#190, #935).

## Opening and leaving

- From the galaxy map a left click on the RACES button of the bottom bar opens it (field 386,435, 68 x 37: [`input-fields.md`](input-fields.md);
  the click at (420, 446) opened it) *verified (run)*. The map's screen id 0 is the previous screen;
  leaving writes id 0 back.
- **RETURN** and the Escape key leave to the map (*verified* DOSBox 2026-12-24). In an **audience** Escape does nothing in the original (*verified* 2026-12-19, #235); Classic does the same, the Remake leaves. Leaving writes the three spy mode buttons of every listed panel back to
  the spy bytes (`spy_mode` of the viewer, [`formats/save.md`](formats/save.md) "Spy settings per race") *verified* (earlier run,
  #67) and the ignore mask stays as toggled.
- The remake opens the screen with the RACES button of the map and with the start option `--diplomacy` (`--races` is the same;
  needs `--load`).

## Which empires are listed

*Verified* by captures with contacts, eliminated empires and the lore skill (saves d1..d7).

1. First, in empire order, every other empire that is **alive and met** (the viewer's `contact[o]` byte, +0x584 + o, is 1).
2. Then, in empire order, every other empire not yet listed that is **eliminated** (player byte +0x24 != 0), and, when the viewer
   **sees everything** (the lore skill flag +0xE75, or byte +0x8BA, routine `empire_sees_all`), every other empire. An eliminated
   empire is listed even when it was never met.
3. At most **seven** panels; the rest of the slots are empty panels.

Panel `k` is the `k`-th listed empire. The panels fill the left column first (panels 0..3), then the right column (4..6).

## Pictures (RACES.LBX, all verified, Classic 640 x 480)

Entry 0 the background (640 x 480 **with a palette part of 256 colours**: the screen palette of this screen is that part, not
palette 0 of `FONTS.LBX`; it also holds the dimmed spy strips of the empty panels, the BONUSES box, the buttons AUDIENCE / REPORT /
DECLARE WAR / IGNORE / RETURN in their normal state), 2 the slider knob (25 x 13), 3 the mood bar (8 x 88, a green to red ramp),
1 (10 x 10) the green mark at the pointer while spies are carried, 4 (24 x 24) the pointer, 5 the pointer while a button is lit, 6..8 and 60 buttons (87 x 17 / 88 x 17, two frames, used by the button fields; 8 is AUDIENCE), 9 the RETURN button
(73 x 18, two frames: normal, chosen), 10..16 the ESPIONAGE strip of panel 0..6 (75 x 13 or 14, two frames: normal, chosen),
17..23 the SABOTAGE strip (72 x 13 / 14), 24..30 the HIDE strip (40 x 13 / 14), 31 the **ELIMINATED overlay** (76 x 88, translucent
lettering on a transparent picture), 32..45 the **portraits** (76 x 88) of the races 0..13, 46..58 the **spy icons** (28 x 28) of
the races 0..12 (the viewer's own race: the icon of the viewer's spies), 59 a 378 x 116 picture (not used by the drawing),
61..63 three 24 x 24 icons (picked by the text language: 5 for English, Spanish and Italian, 0x3d German, 0x3e French, 0x3f ...;
*static*, no use seen in the drawing).

**Drawing order of a pass** (*verified*): clear to 0; the background at (0, 0) with its palette; per listed panel the portrait,
for an eliminated empire the overlay 31 on it, the frame; the mood bar (met, living empires only) and the knob (an empty panel,
an eliminated empire and an unmet empire seen through the lore skill keep the knob at the bottom of the empty bar); then per panel
the leader name, the ignore mark, the spy mode strip, the spy icons and the treaty lines; "no contact" for the empty panels; the
two spy values. The buttons are part of the background picture, no button is drawn over it (the AUDIENCE button's chosen frame
appears in the audience mode, see "Behaviour of the original").

## Layout tables (EXE data, read by the code; all verified in captures)

| Panel | Portrait (x, y) | Mood bar (x, y) | Knob x | Treaty text box origin (x, y) | Spy strip (x, y) | Spy icon box (x, y) |
|---|---|---|---|---|---|---|
| 0 | 21, 49 | 105, 49 | 96 | 125, 50 | 120, 126 | 121, 98 |
| 1 | 21, 156 | 105, 155 | 96 | 125, 157 | 120, 233 | 121, 205 |
| 2 | 21, 262 | 105, 262 | 96 | 125, 262 | 120, 338 | 121, 311 |
| 3 | 21, 369 | 105, 370 | 96 | 125, 366 | 120, 445 | 121, 417 |
| 4 | 544, 50 | 528, 49 | 520 | 333, 50 | 332, 126 | 333, 98 |
| 5 | 544, 157 | 528, 156 | 520 | 333, 157 | 332, 233 | 333, 206 |
| 6 | 544, 262 | 528, 261 | 520 | 333, 262 | 332, 338 | 333, 311 |

(the spy strip's three buttons sit at +0, +76 and +149 from the strip x; the text box origin x of the left panels is 125 and the
text is centred at origin x + 91, so at 216 and at 424.)

**Portrait frame** (*verified*): two one-pixel rings, the outer on the picture's edge (76 x 88 at the portrait position), the inner
one pixel inside, and the four corner pixels of the outer ring in a third colour; colours by the empire's colour 0..7 (player byte
+0x26, the palette indices of the screen palette): outer 67 139 147 38 61 95 106 47, inner 70 138 149 35 59 96 110 49, corners
72 97 150 26 57 116 158 73. The frame is drawn over the portrait (and the overlay of an eliminated empire).

**Mood slider** (*verified*): `level = clamp(attitude + 100, 0, 200)` (the viewer's `attitude[o]`, the i8 at +0x617 + o, see
`diplomacy.md`); the knob picture 2 at (knob x, bar y + t[level >> 3] - 6) with `t` = 74 72 68 66 62 60 56 54 50 48 44 42 38 36 32
30 26 24 20 18 14 12 8 6 2 0 (26 entries, a descent of 2 and 4 pixels alternating). An empty panel, an eliminated empire and an
unmet empire keep the knob at `bar y + 75` and draw no bar.

## Texts

BILLTEXT.LBX holds six languages interleaved: **message `n` is archive entry `6 n + language`** (0 English). The numbers the
screen uses: 0x21..0x31 the 17 mood words (one per attitude band), 0x32 the ignore mark, 0x33 "no contact" (with the original's two
diamond marks as control characters), 0x34 and 0x35 the labels of the two spy values, 0x39 the research treaty label, 0x3A the trade
treaty label, 0x3B and 0x3C the tribute lines (with the number code 0x82 for the percentage), 0x36..0x38 three audience refusals,
0x4C and 0x4D the "requesting an audience" boxes (with the race name, code 0x86, and the leader name, code 0x80). BILLTEX2 message
0x1A is the declare-war question (leader name code 0x80), 0x1B "the ambassador cannot talk now". The **treaty words** are E strings
0x275 + treaty number: 0x275 the "no treaty" line, 0x276 pact, 0x277 alliance, 0x278 peace, 0x279 limited war, 0x27A war (a treaty
byte of 6, total war, reads as 5).

**Treaty text of a panel** (*verified*, every combination in the captures): font 2, colours slot 0..7 = 176 185 181 182 184 185 185
186, no outline. The text is built from up to four parts: the treaty word (capitals, only when the treaty byte is 1 or more), then
each of the following **after a line break**: the research treaty (label 0x39, the value `research_rp[o]` as a signed number and
the unit: positive "RP", negative "BC"; German "FP" and "MC"; Italian "PR" and "BC"), the trade treaty (label 0x3A, the value
`trade_bc[o]`, then "BC", German "MC"), the tribute (the viewer's `tribute[o]` != 0: message 0x3B, else the other empire's tribute
about the viewer != 0: message 0x3C; the percentage is 5 times the arrangement 1 or 2). When the text is empty the "no treaty"
line is printed instead. **A missing treaty word leaves an empty first line** (verified: a trade treaty without a treaty is a blank
line and the trade line). The text is a paragraph of width 187 centred line by line at the box centre, **vertically centred in a box of
height 43** with the top at the text box origin y, and squeezed to that height like the colonies list does (first the line pitch
and the spacing, then the next smaller font: three lines in font 2 (pitch 13, 38 high) fit, four lines drop to font 1 (pitch 11,
42 high)).

**Leader name and ignore mark** (*verified*): the leader name (player bytes +0x01, 20 characters) in font 2, colours 176 191 183
185 187 188 191 191, outline style 4 in colour 177, centred at x = portrait x + 38, top = portrait y + 76. The ignore mark (0x32)
in font 1, same colours and outline, centred at portrait x + 37, top portrait y + 66; only for a met, living empire whose bit is set
in the viewer's ignore mask (+0xE60); an eliminated empire never shows it.

**No contact** (*verified*): font 4, the treaty text colours, centred at (text box x + 91, text box y + 10): for every empty panel,
and for a listed empire that is not met when the viewer sees everything (then the leader name is printed under the portrait too).
An eliminated empire that is not met is listed for everybody but shows the text only when the viewer sees everything.
"Sees everything" is in all of these the lore skill flag +0xE75 **or** the race pick byte +0x8BA: the drawing asks
`empire_sees_all` (*verified* 2026-12-27, 1.31 English, headless: one empire met, +0xE75 = 0; with +0x8BA = 1 all four stand there with portrait and name; Classic asks for the lore flag only: #1650).

**Spy values** (*verified*): "label + number + %" in font 3, the treaty text colours, centred at x 466 (SPY) and 567 (AGENT), top
372. The numbers are the espionage port's attack and defence value of the viewer (`spy_skills`, `espionage.md` section 3): tech
bonuses plus picks plus the best spy leader, and the government's defence value for the second.

**Spy icons and strip** (*verified*): for a met, living empire with `n` spies (the low 6 bits of the viewer's `spies[o]`, +0xE57 +
o) the viewer's spy icon (picture 46 + the viewer's race) is drawn `n` times from the box origin; the step between two icons is
`min(28, (187 - 28) / (n - 1))` (28 for one spy; 63 spies overlap with a step of 2). The strip's three pictures are drawn in frame 1
(the chosen mode) or frame 0, the chosen one by the top two bits of `spies[o]` (0 ESPIONAGE, 1 SABOTAGE, 2 HIDE).

## Hover

The pointer on a met, living empire's mood slider (15 x 95 pixels from 6 left of and 6 above the bar; field table, *verified* 2026-12-24) prints the mood word over the knob: the first of the 17 words whose limit (9 21 33 45 57 69 81 93
107 119 131 143 155 167 179 191 255) is not below `attitude + 100`, centred at (bar x + 4, knob y + 1) in the leader name style
(font 2, outline 4 in colour 177). A row of spy icons shows a frame and a number, and so does a portrait while a button is
lit: sections "Spies on the way" and "Click fields". Other hovers show nothing but the pointer (portrait, text, strip: *verified*).

## Behaviour of the original (not in the remake)

*Static* unless marked; the buttons act on the viewer's `players_ptr` record.

- **The four buttons** (*verified* in captures, 2026-12-17, #188): a click chooses the button's mode and draws its chosen frame
  (orange lettering), a second click leaves the mode. The chosen frames are RACES.LBX 8 (AUDIENCE, at 334, 423), 7 (REPORT, 429, 423), 60
  (DECLARE WAR, 334, 444) and 6 (IGNORE, 429, 444), second frame, 87 x 17 (88 x 17 for 8 and 60); the normal frames are part of the
  background. The remake draws the four chosen frames and acts on all four (#190, [`diplomacy-actions.md`](diplomacy-actions.md)).
- **AUDIENCE**: in the mode a click on a panel's portrait (76 x 88 at the portrait place, met and living empires only in the remake)
  opens the **audience** with that empire ([`diplomacy-audience.md`](diplomacy-audience.md), in the remake since #188; next section). The portraits
  are listed in the same order as the panels. In multiplayer game modes 2 and 3 the audience goes to the other human instead
  (static).
- **REPORT**: the same mode with the portrait click opening the **race report** (a separate screen, the tech review of that
  empire's technologies with its portrait, name, a personality title, the active spies line, the alliances and wars lists and four
  tabs) *verified (run)*; in the remake since #189 with the left panel pixel-equal and the technology lists since then complete
  ([`diplomacy-report.md`](diplomacy-report.md)).
- **DECLARE WAR**: at war already nothing is asked (*verified* 2026-12-27, 1.31 English, headless, treaty byte 5); the Remake says that the war is on already, Classic stays silent (#2383). Else the mode and a portrait click ask for confirmation (BILLTEX2 message 0x1A with the leader name: the war starts
  at the next turn change); on yes, and only while the treaty byte is below 4, `war_pending[o]` (+0x897 + o) is set to 0, the war
  begins at the turn end (diplomacy.md section 4.6) *verified (run)* in #67, and again byte for byte in #190 (the remake's
  `DeclareWar{at_once = false}`).
- **Modes end with a click** (*verified* 2026-12-19, #235): a click on a portrait acts and puts the button out; a click on another button while one is lit
  only puts it out, the second button needs a click of its own. **An audience with an ignored empire ends the ignoring** (*verified*).
- **IGNORE**: the mode and a portrait click toggle bit `o` of the viewer's ignore mask (+0xE60) *verified (run)* in #67; the
  proposals and statements of an ignored empire are not shown, stay unanswered and are thrown away at the start of the next turn (0xFE408, 0x5090C, *verified (oracle)* 2026-12-25: 400 states with every kind of mask; 809 messages held back).
- The three buttons ESPIONAGE / SABOTAGE / HIDE of a panel set the spy mode, also with no spy there. How spies get there: next section.

## Spies on the way (*verified (run)* 2026-12-24, English and German, #903 and #935)

- **Rows:** every met, living empire has one, and the viewer's spies at home have one over the buttons AUDIENCE and REPORT. Home: icons from (332, 392), 282 pixels wide, the same step rule
  (21 icons: 12 pixels apart).
- **Under the pointer** a frame one pixel wide surrounds the icon there and all to its right, and their number stands at its upper left (+3, +3; not for a single one; the leader names'
  letters). Over a row without spies nothing shows, but while spies are carried a frame of one icon does. The frame's colour is palette entry 255, which swings (below).
- **A click takes** the framed icons: 3 of 5 on the third icon, 20 of 21 on the second, all on the first. They hang at the pointer: icons from pointer + (3, 2), at most 187 pixels wide, the
  mark 1 at (4, 3), the number at (11, 6); the hand is gone.
- **A click on a row puts them down**, as many as fit: 63 is the most at one place (at home *static*, the same routine). The rest stays on the pointer (20 on 50: 13 stay there, 7 are left; a full row takes none).
- **Every other click brings them back** to where they were taken, and then does its own work: on an empty panel, a portrait or the treaty lines nothing more; a spy button sets the task;
  AUDIENCE, REPORT, DECLARE WAR and IGNORE light up; RETURN and Escape leave the screen. A click with the right button on the row at home opens its help and leaves them on the pointer.
- **No row** has an empire that is gone or not met; a click there is a click beside the rows. That holds for a viewer who sees every empire (lore skill), too, and with a button lit such an
  empire has no field either.
- **Bytes:** written when the screen is left, *static* also when an empire's scene, report or war question opens (0x10C88D). Three moves saved before and after: exactly the two bytes of the two places
  (+0xE57 + o) change, by the number moved; the task in the top two bits of both stays, also for a place with no spy left.
- **In the remake** each time spies are put down is one order, `SendSpies` ([`diplomacy-actions.md`](diplomacy-actions.md)), so the bytes change at once; nothing reads them before the
  screen is left, and U takes the order back. With more than seven known empires the page buttons stand at the right end of the row at home, and carried spies come along to the next page.
- Routines: rows 0x10BA3D and 0x10CE64, hit test 0x10CBDF, taking 0x10CD62, putting down 0x10CCC5, moving a number 0x10CEBE, the pointer's picture 0x10CC4D, frame 0x10CEF6.

## Click fields (*verified (run)* 2026-12-24, field table and clicks, #970)

| State | Fields |
|---|---|
| no button lit | RETURN; the four buttons; per met, living empire its three spy buttons, its mood slider (15 x 95 pixels from 6 left of and 6 above the bar) and its row of icons (x 121..308 or 333..520, from 6 pixels above the icons to 25 below their top); the row at home (328..613, 386..415) |
| spies on the pointer | the same |
| a button lit | RETURN; the four buttons; per met, living empire **one field over its whole panel**: x 0..319 or 320..639, from the portrait's top 89 rows down; the rest of the screen |

- Without a lit button **no two fields overlap**, so there is nothing to win.
- With one lit the panel's field takes the click everywhere: on the portrait, the slider, the treaty lines, the icons and the spy buttons. None of those exist then, and the mood word does not
  show. The portrait of the panel under the pointer gets a frame in the swinging colour, and the pointer is picture 5 (German 61; French 62 and Italian 63 *static*). It stands at the
  pointer's place, the column rounded down to an even one, and so does the hand of this screen (picture 4; seven pictures, odd and even).
- A click anywhere else puts the button out and does nothing more, also on an empire that is gone.
- **The swinging colour** (0x131B5D, *verified (oracle)*, and the colours of the pictures are among them): palette entry 255, once a pass of the loop (two timer ticks). Green runs 28, 35, 42, 49, 56,
  59, 52, 45, 38, 31, 24, 21; red and blue follow it between (10, 20, 5) and (40, 60, 10).

## The audience flow (static, with captures; the scene itself: [`diplomacy-audience.md`](diplomacy-audience.md))

The audience routine (`audience_run`) is entered with the other empire and does:

1. **Opening message.** If the worst relation component (`diplomacy_worst_relation`) of the pair is below -99, or the diplomacy
   mode global is 2 or 3 (total war), the empire will not talk: the message is DIPLOMS entry `0x7E + (treaty < 4)` (the "affairs of
   state" / "recalled when war was declared" kinds) and the scene is the short refusal. Otherwise the empire talks and the first
   message is entry `0x80 + (attitude < -12)` (a greeting, the second kind when the empire dislikes the viewer). Network games with a
   remote human use the network audience (static).
2. **The scene** (*verified*, details and corrections in `diplomacy-audience.md`): a full-screen picture, `DIPLOMAT.LBX` entries `13 + 2 r` (640 x 480, 38 frames, the entrance
   played once) and `14 + 2 r` (480 x 480, 32 frames, the hologram of the race that loops, drawn at (0, 0)), `r` the race (0..12); the
   header (JIMTEXT2 message 68, the race name code 0x86 and a title word, in the empire's colour, top centre), the menu at the left, the message at the bottom (centred,
   green, with the placeholder codes 0x80..0x95 filled by `diplomacy_text_get`, `diplomacy.md`). The entrance is skipped by a click
   or key.
3. **The menu** (*verified (run)*): the heading (JIMTEXT message 30) and eight entries (JIMTEXT messages 31..38): propose a treaty
   (opens the treaty submenu with five kinds and cancel: trade, research, peace, pact, alliance), break a treaty, demand, offer a
   gift, exchange technology, declare war, surrender, leave. Entries that cannot be used are dim: the routine `audience_menu_flags`
   clears the entry's flag when `diplomacy_can_change` says no for all five treaty proposals (propose), when no treaty, trade,
   research or tribute exists (break), and for the tech swap when no swap list exists. A click on an enabled entry runs its
   handler, which asks for details (treaty kinds, an amount, a tech, a system) and then calls the answer routine
   `audience_proposal_answer` (0x19997: `diplomacy_audience_answer` for an AI, the network answer for a human) that returns 0
   refuse, 1 counter, 3 accept; the reply message by proposal (0x83 pact, 0x84 alliance, 0x87 peace, 0x85 trade, 0x86 research,
   0x8A refusal) is shown at the bottom. If the worst relation falls to -100 or below during the talk the empire ends it with
   message 0x82.
4. **Leaving** (the leave entry, or after a refusal): the scene fades out, `audience_end_scene` plays the farewell message, the screen
   returns to the diplomacy screen, which is drawn again from the changed records.

## What player proposals need as commands (#184)

A proposal is made on the audience screen and changes the pair's records through the rules already ported (`Diplomacy::
audience_answer`, `set_treaty`, `declare_war`, `break_treaty`, `set_tribute`, the tech swap and the gift/demand offers). The
commands of #184 need: `propose_treaty(viewer, other, kind)` (1 pact, 2 alliance, 3 peace, 7 trade, 8 research),
`break_treaty(viewer, other, which)`, `declare_war(viewer, other, at_once)` (the audience declares at once, the screen button sets
`war_pending`), `offer_gift` / `demand` (BC, tech or system), `exchange_tech(viewer, other, give, take)`, `surrender`,
`set_spy_mode(viewer, other, mode)`, `toggle_ignore(viewer, other)`. Each answers with the reply message number and the changed
relation components, and draws from the same generator stream as the model (diplomacy.md 5.1, 6.9).

## Verification

Captures of the English 1.31 install, headless, pointer parked at (630, 470) (or on the slider for the hover case), compared with
`tests/ui/races_screen_data_test.cpp` (`OPENMOO2_RACES_SCREEN_CASES`, `MOO2_LBX_DIR`). The saves are edited copies of start saves
(contact, treaties, attitudes, spies, ignore mask, elimination and the lore flag written into the player records; the base saves
have 5, 7 and 8 empires), loaded through the game's load screen and opened with the RACES button:

| Case | What | Result |
|---|---|---|
| d1 | 5 empires, 4 met: peace + research + trade, alliance + three lines + tribute paid, war, pact + tribute received; empty right column | 0 pixels differ outside the ignored pointer |
| d2 | 7 empires, 5 met: five panels (the first one of the right column), spies in all three modes, four-line text squeezed | 0 |
| d3 | 8 empires, 5 met: ignore marks, 63 spies in sabotage mode, limited war | 0 |
| d4 | 8 empires, all 7 met: all seven panels, total war, treaty none + trade (empty first line), spies 1 to 63 | 0 |
| d5 | two eliminated empires listed after the met ones, one with an ignore bit set (not shown), one empty panel | 0 |
| d6 | lore skill: unmet empires listed with "no contact", an eliminated one among them | 0 |
| d7 | lore + ignore marks + an eliminated empire that is met | 0 |
| d1 hover | the pointer on the slider of panel 0 | 0 outside the pointer |

The ignored region is the capture's mouse pointer. Not covered by a capture: the German and Italian units (static), a second
language's text sizes, the mood word for each of the 17 bands (one band seen), the panel states while an audience mode is chosen.

## Open

- The audience scene's menu actions are commands ([`diplomacy-actions.md`](diplomacy-actions.md), #190, #249); the race report screen's lists are built since #189 (see `diplomacy-report.md`).
