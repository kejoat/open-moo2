# The audience scene (diplomacy: asking an empire for an audience)

Status 2026-12-19 (issues #188, #249). How the 1.31 original draws the audience with another empire, in own words with own names
(`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared project) and headless DOSBox
Staging 0.83.1 captures of the English 1.31 install (instance id 93), compared pixel for pixel with the remake (`tests/ui/
audience_screen_data_test.cpp`). The screen that opens it and the rules behind it: [`diplomacy-screen.md`](diplomacy-screen.md),
[`diplomacy.md`](diplomacy.md); pictures: [`formats/lbx-images.md`](formats/lbx-images.md); texts:
[`formats/lbx-text.md`](formats/lbx-text.md). No game texts here: texts are given as message numbers, races as numbers 0..12.

**Marks:** *verified* = reproduced against raw captures (13 captures of 3 saves, see "Verification"); *verified (run)* = seen in
the running original without a pixel comparison; *static* = read in the code only; *hypothesis* = a guess.

## What the scene is

The player asks an empire for an audience: the diplomacy screen's AUDIENCE button chooses a mode and a click on the empire's
portrait opens the scene (REPORT, DECLARE WAR and IGNORE are the same kind of mode, see `diplomacy-screen.md`). A full-screen
picture of a hall shows the ambassador of the other empire as a translucent hologram; at the top the header, at the left the menu
of what the viewer may do, at the bottom the ambassador's greeting. Since #190 the menu entries send commands (treaty proposals, ending treaties, war, surrender, demands and gifts with their pickers for empires, technologies and amounts;
[`diplomacy-actions.md`](diplomacy-actions.md)), the exchange of technology and the system pickers included. "Good bye" and Escape leave,
a click or a key skips the entrance.
It opens with the AUDIENCE mode of the diplomacy screen (`--diplomacy`, then the button and the portrait) and with the start
option `--audience N` (the empire number N, needs `--load`).

## Pictures (`DIPLOMAT.LBX`, verified)

**The ambassador is mixed with the room** (*static*, measured on all frames of all 13 races of the 1.31 data, 2026-12-24, #1021): about 0.62 of the room is left in the picture above row 320 (0.54 to 0.69
by bands of 40 rows); the lamp and the light at the feet, from row 320 on, are solid. The empty rooms are one painting, single pixels differ by at most 33 of 255 between the races. 21 to 27 % of the
pixels ever change by more than 8 of 255.

Entries 0..12 are 24 x 24 pictures of the races 0..12 whose **palette part (0 + 256 colours) is the scene's palette**: the pictures
of the scene have no palette of their own, the audience of race `r` uses the palette part of entry `r` (found by matching the
palette against a capture: 33 of 43,886 sampled pixels differ for the entry of the race, thousands for every other entry).
For the race `r` of the other empire (0..12, the player record's race byte +0x25; race 13 has no scene) entries

- **`13 + 2 r`**: 640 x 480, 38 frames, key interval 0: the room. The frames are drawn over each other from frame 0 (a frame
  alone is a delta); the entrance is the 38 frames played once, frame 37 is the finished room.
- **`14 + 2 r`**: 480 x 480 (558 x 480 for race 11), 32 frames, flag 0x20: the hologram. **Drawn at (0, 0)** over the finished room
  (not centred), frames again drawn over each other from frame 0 up to the shown one (*verified*: the capture equals the composition
  of the room's frame 37 and the hologram frames 0..k for one k; every other k differs in thousands of pixels). **The loop never shows frame 0 again** (*verified* 2026-12-19, static + captures):
  after frame 31 the counter goes to frame 1, and the frames are drawn over what the round before left, not over the empty room.
  Frame 0 is the only whole picture, so from the second round on a few pixels of the last frames stay. The remake keeps 32 pictures of
  the first and 31 of the later rounds (`audience_loop_picture`). The hologram's stripes are part of the pictures, no blending.

The text never covers the entrance: the header, menu and message appear when the room is finished (*verified (run)*: no text in
the early captures). **After a complete entrance the hologram starts with frame 1, after a click that ended the entrance with
frame 0** (0x17BB2, *verified* 2026-12-19 with captures). Frame 0 has the same pixels as the finished room, so the difference is only seen in the message's outline
("Layout notes"). A click ends the entrance where it stands: **around the hologram the room stays as far as it was drawn** (*verified*: captures of
a cut entrance equal the room pictures 5, 7, 8 and 9 there); the remake keeps the last picture in `AudienceState::room`. The loop (0x17C07) looks for a click before each of its 38 steps, and its first step draws the second picture, so a click during the last picture still counts as one that ended the entrance (*static*): the room is complete, the hologram starts with frame 0 (`AudienceState::cut`). The entrance's pace is *verified* (2026-12-24: picture 2 to 37 in 70 ticks, read against the clock): every picture is drawn after waiting until two ticks of the 18.2 Hz BIOS clock have passed since the start of its pass (start-of-pass routine and wait routine around the pass), so about 9.1 pictures a second; the remake counts the 60 Hz screen ticks against that clock (`AudienceScreen::tick`). The hologram has the same pace (*verified* 2026-12-24, 20 pictures): the loop's draw routine is registered with an interval of two ticks (0x1191CA), as the council's scene, whose pace was measured.

## Texts (verified)

All texts use **font 4** and are drawn without a clip. Colours are palette indices of the scene palette (the part's last 32 colours
hold the greens and the empire colours); the glyphs' colour slots 0..7 map to them:

| Item | Slot 0 | Slots 1..7 | Outline | Position |
|---|---|---|---|---|
| header | 0 | the empire's colour (table below) | style 1 in colour 0 | centred at x 320, top 10 |
| menu question | 0xF8 | 0xFD | none | left edge 10, top 118 |
| menu entry (usable) | 0xF8 | 0xFD | none | left edge 10, top 139 + 21 i |
| menu entry (highlighted) | 0xFA | 0xFF | none | same |
| menu entry (dim) | 0xF8 | 0xFA | none | same |
| message | 0xF8 | 0xFD | style 4 in colour 0 | wrapped to 470, lines centred at x 316, block centred at y 440 |

Header colour by the empire's colour 0..7 (player byte +0x26): 0xF3 0xF0 0xFD 0xE3 0xF5 0xEB 0xF4 0xF1 (the original's switch in
the redraw routine; the captures show several different colours, all equal to the table). The message block is vertically centred as
`top = 440 - (height + 1) / 2` with `height = pitch * (lines - 1) + glyph height` (pitch 17, height 15: two lines start at 424, one
line at 432). The entries carry two leading spaces in the data (so the text starts at 18).

Texts: the header is JIMTEXT2 message 68 (race name code 0x86 and a title word); the question is JIMTEXT message 30 and the entries
JIMTEXT messages 31..38 (propose, break, demand, gift, exchange technology, declare war, surrender, good bye); JIMTEXT messages
are six languages interleaved (entry `6 n + language`). The greeting is an alternative of DIPLOMS? entry `0x80 + (attitude <
-12)` (`DIPLOMSE` for English; E, G, F, S, I by language): the used slots are alternative wordings of the message and the original
draws one with the game's generator: **one draw per message shown** (*verified* 2026-12-19, the generator's steps counted in 19
audiences); a fixed text (the exchange's answer, the pickers' prompts) draws nothing. The placeholders the greetings use are **0x80 the viewer's leader name, 0x81 the
viewer's race name, 0x82 the other race's name, 0x83 the other leader's name** (race and leader names are those of the
player records, +0x15 and +1; *verified* 2026-12-23 with a save whose race names were changed: header and report showed them); *verified* in 8 different greeting wordings of the captures. The greeting is the pick of
the fourth draw after the state the audience opens with (*verified* with one save; the opening itself draws, see the exchange lines in
`diplomacy-actions.md`); the remake looks that state up without touching the game's generator (`AudienceView::greeting_wording`).
Every command hands the state in front of its message's draw to the scene (`CommandResult::reply_wording`, `offer_wording`,
`farewell_wording`).

## The menu (verified)

Flags per entry (the original's flag routine, static, checked against all captures):

| Entry | Usable when |
|---|---|
| propose a treaty | any of the five kinds (pact 1, alliance 2, peace 3, trade 7, research 8) passes `diplomacy_can_change` |
| break a treaty | the viewer has a trade treaty, a research treaty, pays tribute (`tribute > 0`) or the treaty byte is 1 or 2 |
| demand, declare war | no war runs (treaty byte below 4) |
| offer a gift | always |
| exchange technology | no war runs and the exchange lists built at the opening are not empty (0x17847 with 0x26D19; the lists: [`diplomacy-actions.md`](diplomacy-actions.md) "Exchange technology", *verified* with the original's memory 2026-12-17) |
| surrender | the council-free test: the other empire does not vote for the viewer and the viewer votes for nobody (+0xE72 of both) |
| good bye | always |

Dim entries are drawn but do nothing. **The highlighted entry** is the last usable entry the pointer was over; before any move it
is the **first usable entry** (*verified*: with "propose" dim the second entry starts highlighted; the highlight stays when the pointer
leaves or moves over a dim entry). The field of entry i is x 10..255, y 138 + 21 i .. 159 + 21 i, whatever the length of its text, so the entries touch each other and share a row, which the upper one has (*verified* DOSBox 2026-12-24 and 2026-12-25, field table). All pages, the pickers
and the two answer lines of an empire's question have the same fields; the money page has y 134 + 17 i .. 151 + 17 i, the line over the small map x 15..157, y 139..162. In the map picker every star of the galaxy is a field of 6 x 6 pixels
(9 + (x * 1000 / S) * 10 / 2812 - 2, 170 + (y * 1000 / S) * 10 / 3637 - 2), the first of the table counts. The remake does the same in Classic; the Remake takes the nearest star that can be chosen
within 4 pixels.

**The restricted menu** (*verified*, one save): when either empire has the race pick +0x8B2 (the pick that also drops most
diplomatic messages, `diplomacy.md`) the menu has **four entries**: JIMTEXT message 43 (a peace treaty, usable only while a war runs),
36 (declare war, usable only while none runs), 37 (surrender, as above), 38 (good bye). The question and the greeting are the same.

**Refusals** (*verified* with one capture 2026-12-19): when the worst relation component of the pair is below -99 (or the game's diplomacy
mode is 2 or 3) the empire does not talk: the message is DIPLOMS entry `0x7E + (treaty byte < 4)` and the scene has no menu. The room
stays as its entrance starts (the entrance's first picture, no hologram, no movement) with the header and the message, whose outline is
complete; the remake's picture equals the capture. The remake draws it from `AudienceView::talks` (`AudienceState::empty_room`). **After a council ruling the player refused** (mode 3, [`council.md`](council.md)) no
empire talks to him any more, not even one with a peace treaty (*verified* DOSBox 2026-12-24: the word 0x1920E2 set to 3 gives message 0x7F, with 0 the same empire greets with 0x80; again
2026-12-25 with the word in a loaded save, three draws at the opening, picture recorded). The remake: `sim::empire_talks` (#969). A campaign whose council does not end the game sets the word back to 1 (#963). An attitude
of -100 alone did not trigger it (a capture with a war and attitude -100 shows the normal menu).

## Draws of an audience the player opens (#458)

*Verified* 2026-12-23 (1.31 English, every `rnd` call recorded with its argument, a save with four met computer players and two edited
copies; the first four rows also in a war):

| Scene | Draws when it opens |
|---|---|
| full menu (four empires and a war) | `rnd(3)` (music), `rnd(w)` (greeting, prepared), `rnd(150)` (lists of the exchange), `rnd(w)` (greeting, shown) |
| restricted menu (the pick at either empire) | `rnd(3)`, `rnd(w)`, `rnd(w)` |
| the empire refuses to talk | `rnd(3)`, `rnd(w)`, `rnd(w)` |

`w` = number of wordings of the message. **Nothing else draws:** opening and cancelling the pages (propose, demand, gift, the technology
pickers, the exchange and "forget it", the war question), good bye and the clicks that end a refusal. Answers draw as described in
[`diplomacy-actions.md`](diplomacy-actions.md). The remake makes the opening draws with `sim::TalkScene`, given by the scene when it opens
(both modes); the views only look ahead at the generator.

## Statements: an empire comes by itself (*verified* 2026-12-19, two messages pixel equal)

Check 11 of the windows after a turn ([`turn-reports.md`](turn-reports.md) section 1). Byte +0x657 + (the human's number) in the record of the
**other** empire is the number of the message (`DIPLOMS?`, first contact = 1); 0 = none. Empires are asked from the lowest number up; ignored
ones (+0xE60 of the human, one bit each) and eliminated ones are passed over. The scene is the one above without the menu: a click
skips the entrance, the next one ends it, and the byte is cleared.

**Draws** (*verified* 2026-12-19, #269, every call of the generator recorded with its caller): when the scene opens, `rnd(3)` (one of the three
general tunes; drawn for every message, also when the race's own tune plays because the first byte of the message's entry is not 0, *static*), then the text is built twice,
each time with `rnd(w)`, w = number of wordings of the message (second byte of its `DIPLOMS?` entry). **The second draw is the wording on the
screen.** Nothing is drawn while the scene is open or when it closes; what the message does (war, the end of a treaty) comes after. The remake
draws the same three numbers with the order that marks the message as read (`sim::draw_message_scene`); the order carries w, because the
simulation does not know the player's texts. The codes in
the text are those of [`formats/lbx-text.md`](formats/lbx-text.md) "Diplomacy decoder"; the header over the scene uses
code 0x86 for the race name. Some messages take their text from
another entry: "Text entries" below.

**In an audience** the answers go through the same decoder (*verified* 2026-12-29, 1.31): the refusal 0x92 names the star of +0x67F, one wording of the agreement to peace (0x87) the stardate. In all five languages the only
messages with a star are those of kind 5 (0x17, 0x20, 0x2B, 0x34, 0x3D, 0x92) and kind 10 (0x50, 0x97); those of the kinds 6, 7, 11 and 15 name none. The star is the one
the word holds at that moment, and any event since the quarrel may have written over it (R251). In the remake the answer carries the star (`CommandResult::offer_star`, #2401), so a person at another computer
learns it with the answer only. **All marks of the answers 0x82 to 0xAF** in the
five languages of 1.31 (*verified* in the data files, 2026-12-31, #2662): besides the names of the two empires and their leaders only the star (0x92, 0x97), the date (one wording of 0x87), the
offer (0xAA), the word for a gift (0x89, which nobody ever says, #831) and, in English only, the article before the speaker's race (one of 16 wordings of 0x82). No refusal names a treaty, a third
empire or a building, and the offer of a joint war (0x7D) names nobody. `ambassador_terms_data_test.cpp` checks it. The Remake shows a refusal for an unanswered demand and
keeps repeated acceptances. Classic repeats the previous message for the former and shows a refusal for the latter
([details](diplomacy-actions.md), #2659, #2660).

## Before an attack planned in secret (#870, *verified* 2026-12-24 in the running original, 1.31 English)

A computer empire that carries out a plan against the human (player +0x7C7, [`diplomacy.md`](diplomacy.md) `ai_ask_human`,
[`ai-fleet-planner.md`](ai-fleet-planner.md) "Invasion plan") speaks before the battle: 0xE7343 opens the scene of a statement (0x1AFA0) with the
message in +0x7C9, then the popup that names the attacker, then the battle. Not in a network game, and not for an eliminated empire.

- **Which attack:** the one at the star of the planned planet, when the target the computer chose belongs to the empire in +0x7CA (0xE7DCA).
  **Quirk:** nothing ever writes this number. It is 0 from the start of a game and -1 after the first plan (*static*, and 0 or -1 in all recorded
  games). So the scene comes **at most once per computer empire and game, and only for empire 0**, the player of a game for one.
- **When it can happen** (#1105, 2026-12-25): a planet for a plan is only looked for from difficulty 2 on (0xDBB9F). In whole games of the original (*verified (oracle)*, the person gives no orders) none of 19 at levels 0 and 1 had a plan, 15 at levels 2 to 4 had 17, and 16 of them were used.
- **Attack without a war:** the war is declared in step 14 when the fleet arrives in the next movement; the table it looks at was made in step 5. When plan, order and arrival fall into one turn (the fleet stands a turn away or nearer) the scene comes and the battle is fought, but **nobody declares war** and the treaty stays as it was. *Verified (oracle)*
  2026-12-25: 11 attacks in whole games, 10 with the war in the same turn, one of this kind (plan and attack in turn 35).
- **OpenMOO2:** Classic keeps all of this. `fix.ai.secret_attacks` (on in new games of the Remake, S135, #985) writes the human a plan is against into +0x7CA wherever a plan is made (0x53EDB, 0x4F59B, the refused demand 0x6A), so later plans can send a fleet, too,
  and each of several people can see the scene. An attack without a war stays as it is, and there is room for one plan: a refused demand or a counter message replaces a plan whose fleet is
  under way (*static*). Computer players never plan against each other: a target is only noted where the other one is a human.
- **How often** (#985, 2026-12-26, whole games of the remake with the original's rules, levels 2 to 4, up to 300 turns; not played in the original): one person among six empires
  0.22 attacks per 100 turns, none in 65 of 120 games, the earliest in turn 17, half after about turn 160. With several people only the first one is attacked (143 attacks, none on another);
  with four people 362 of 417 plans carried another empire's number when they were made, and 61 fleets set out.
- **Reasons** a plan can have (*static*): 0x43, 0x47..0x4F, 0x6D, 0x70, 0x72, 0x73, 0x75, 0x77, 0x79, 0xB0, 0xB1, 0xB2.
- **No consequence:** none of these messages is one that does something. The war was declared in step 14 of the same turn, when the fleet was one
  turn away (the exception above). The empire table is the same, byte for byte, while the scene is open and after it, and the war stands in it already.
- **Draws:** as for every statement, `rnd(3)` and twice `rnd(w)`, before the battle's own. Seen with w = 1 (0x73) and w = 3 (0x70); everything drawn in
  the turn up to there equals the oracle's recording of the same save.

The remake: `TurnHooks::battle_speech` (step 25), `attack_speech_screen` (`app/src/turn_windows.cpp`). A turn that nobody watches (`--turns`)
shows and draws nothing, like the other statements there.

**Seen one by one** (*verified* 2026-12-29, English 1.31, #2102): the messages 0x01 to 0x7C, statements and requests, each request answered with yes and with no, the replies
0x25, 0x26, 0x57 and 0x58 with them: 209 pictures and 29 saves equal those of the remake (`audience-play-5` of the reference suite). Written into the empires' records while the last
window of a turn was open; the original shows them at once, one after the other. Not among them: the exchange 0x65 (seen before, below) and 0x7D.
The map asks for the windows of a turn anew, from the top, after each of them has closed (*verified* 2026-12-28): so a message that is written into an empire's record (+0x657; pointer to the records at 0x18FF98) while
the last window is open comes up as a scene. Clearing the byte 0x1A350D ("windows done") on the map brings nothing back.

## An empire asks (#270, *verified* 2026-12-19 unless marked)

Instead of a statement the message can be a **request** (0x1C..0x24, 0x53..0x56, 0x61..0x6A, 0x7D; list and effects in
[`diplomacy-actions.md`](diplomacy-actions.md) "Requests of other empires"). The same scene then has three steps:

1. the greeting of an ordinary audience (DIPLOMS entry 0x80, or 0x81 below attitude -12), no menu, until a click of the left button, which counts when it is let go and never answers the request
   (*verified* 2026-12-29, [`input-fields.md`](input-fields.md) "How a click works", #2406);
2. the request at the bottom and at the left the question JIMTEXT 0x4A with two lines: 0x4F (yes) at row 0 and 0x50 (no) at row 1. **No is
   highlighted first.** The exchange (0x65) shows the heading 0x51 and the technologies the player may choose, then the refusal line of
   the counter-offers. 0x7D shows only the text, a click ends it and counts as no;
3. for demands and calls for help the empire's reply, until a click. All other requests end with the answer.

**Draws** of a request (*verified* 2026-12-19, every draw of the running original recorded with its caller): `rnd(3)` (the music of the
room), the wording of the request (prepared, not shown yet), the wording of the greeting, the wording of the request, and one for the reply
if there is one. The remake draws them in the command `AnswerEmpire`, so the generator does not depend on the program's screens.

**Text entries** (0x1D565, *static*; 0x6A *verified*): messages 0x14, 0x16, 0x1D, 0x1F, 0x28, 0x2A, 0x31, 0x33, 0x3A, 0x3C, 0x48, 0x4A, 0x8F and 0x91
(a spy or saboteur someone else was framed for) use the entry **before** them and append JIMTEXT2 message 69; the threat 0x6A uses the entry of
0x69 as it is. Their own entries hold only a note of the developers. Remake: `ui::load_diplomacy_message`.

## Layout notes

Opening and leaving (*static* 2026-12-19, 0x16C4E and 0x1A5A0): the screen before fades out, then the scene starts without a fade in;
at its end (good bye, the last click, a refusal) the scene fades out and the diplomacy screen draws again from the changed records. The
entrance is skipped when the empire refuses to talk. The remake does the same.

**After a surrender** (*verified* 2026-12-19): the scene closes without a message. As soon as the galaxy map is open again, it presses TURN
by itself (*static*: the map's loop, 0x86188, does so while the player's own byte +0xE72 names another empire). The turn hands the
empire over, no human is left and the losing film plays. The remake: `GalaxyMapScreen::set_turn_demand`.

## Verification

13 captures of three edited saves (`local/tmp/audience/`, the saves of the diplomacy screen work: d1, d2, d3) compared with
`tests/ui/audience_screen_data_test.cpp` (`OPENMOO2_AUDIENCE_CASES`, `MOO2_LBX_DIR`): the test finds the frame and the greeting
wording that fit best and requires every pixel to be equal except the pointer rectangle and a few pixels (below).

| Save | Capture | Shows | Result |
|---|---|---|---|
| d2 | 2 entrance frames | race 9, no text | 0 pixels differ |
| d2 | 6 loop frames | races 9, 0, 2, 3, 12; peace + trade, none, alliance, limited war; both greeting kinds | 8..35 pixels differ |
| d1 | 2 loop frames | races 2, 12; peace + research + trade, war with attitude -100 | 9..16 differ |
| d3 | 3 loop frames | race 6 (exchange technology usable, "propose" dim) and race 10 (restricted menu) | 20..31 differ |

**Solved 2026-12-19 (#249, #270):** the pixels above were missing parts of the message's black outline.

### What is copied to the screen

The scene is drawn to a work buffer; a second buffer holds the background, and only marked parts go to the screen (*static*, 0x124ECB, 0x138CEE,
0x12CD2D; the results *verified* with the captures). One pass, about nine a second:

1. The hologram's next picture is drawn to both buffers. Its pictures have holes: pixels that did not change are not drawn. Then the texts and the
   pointer are drawn to the work buffer.
2. Every drawing is marked **per row as one span** in groups of four pixels; marks in the same row grow together, the gap between them included. There
   are two lists: "copy to the screen" and "take back from the background". A picture of the hologram goes only to the first one, but **the last
   picture of the round (31) and of the entrance (37)** to both, like the texts and the pointer.
3. The copy spans go to the screen. Then the take-back spans are restored from the background, and they become the first copy spans of the next pass.

A text marks the rectangle from the left edge of its box (x 80) and from its first row on, the pointer 27 x 25 pixels at its place (the old and the
new one). The outline reaches one row higher and is in no mark of its own, so for the row above the first line:

- the outline left of x 80 never appears;
- the rest appears only where the hologram, an older text or the pointer marked something while the message was shown. A pointer that crosses the row
  uncovers everything between itself and the hologram;
- when a message replaces one that began higher, its whole outline row appears, because the old text's rows are restored and copied;
- the outline row of an earlier, lower message is never cleared as such: it stays until the hologram draws over a pixel or the round's last picture
  takes its span back. Outside that span it stays for good.

`ui::audience_outline` (`src/ui/src/audience_outline.cpp`) replays these passes for a row. Not in the remake: the pointer's marks while playing
(`AudienceState::pointer` is only filled for captures).

**Replayed audiences (#249):** `tests/app/audience_play_data_test.cpp` (`OPENMOO2_AUDIENCE_PLAY_CASES`) opens an audience on a save, makes
the clicks that were made in the original and compares every picture, the number of draws, the saved game right after the audience and
the saved game after the next turn. DOSBox draws a picture in four parts, so the upper parts of a capture
can show the hologram picture before; the test allows that.
