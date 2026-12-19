# The council screens (issue #207)

Status 2026-12-17, 1.31 English `ORION2.EXE`. Rules and the numbers of the vote: [`council.md`](council.md). Marks:
*static* = read from the screen routines (set-up 0x156D4, draw 0x15421, wait 0x153A0, state text 0x15BE9, human vote
0x1633C, answer 0x1660B, ceremony 0x169C9); *verified* = compared pixel by pixel with captures of the running original
(headless, 2026-12-17, one meeting of five empires: opening, statements, an abstaining and a voting empire, the human's
menu, his vote, the no-result message; the same save in the remake). No game texts below: they are messages of the
player's data, named by number.

## 0. The screen's layout (*verified*, text pixel-equal)

* Head line, font 2 with the full outline (outline style 4), at y 30: the first candidate's text at x 30, the second's at
  x 451, the total centred at x 320. The candidate text is message 0x0B (no votes), 0x0C (one vote) or 0x0D (more) with
  the leader and the votes counted so far; the total is the number and message 0x0E. The leader name is the empire's own
  also for the human (only the menu has an own entry text for him).
* Message at the bottom, font 4 with outline style 4: lines centred at x 330, wrapped in 550 pixels (a line of 546 pixels fits, one of about 570 does not; *verified* 2026-12-18 on seven messages), **bottom-anchored**
  (the last line's top at y 455, line pitch 17, so a single line sits where the last of two lines does). No panel.
* Menus (the human's vote, the answer), font 4 **without outline**: left edge x 214, pitch 21, the last row's top at
  y 451, the title one pitch above the first row; the rows are the player's messages with their leading blanks and the
  leader names formatted with two leading blanks; the selected row (the first one until the pointer moves) is bright.
* Colours: every text uses the same set of the council palette: the glyph body normal orange (59, 40, 3 on the 6-bit
  scale), its highlight pixels (font colour slot 2) bright (63, 44, 2) and its shadow pixels (slot 0) dark brown (17, 11,
  1); the selected menu row has the bright colour for the body (slot 1).
* **The answer menu** (*verified* 2026-12-18): the same layout as the vote menu with an empty third row: the title one
  pitch above the first row, the rows at the same places (the first row's top at y 409), so a two-row menu does not move
  down. The result message before it (the winner's message) is an ordinary bottom message. A click ends the result
  message and the menu appears.
* **Click zones** (*verified* 2026-12-18, by moving the pointer over both menus and reading which row turns bright): row
  k answers to y from 417 + 21 k to 437 + 21 k (eight pixels below the row's text), x from 217 (216 is outside) to about
  401 (400 is inside, 402 outside; the exact right edge is a guess). A pointer outside every zone leaves the bright row
  as it was; the first row is bright until the pointer enters a zone. A click outside the zones does nothing (a click at
  (600, 300) with the second row bright did not choose it); a click inside chooses that row. The answer menu's empty
  third row was not probed (the remake gives it no zone). In the Remake the zones lie on the texts (#235): a click on a row's
  own text chooses that row; Classic keeps the original's zones.
* **The refusal's reply** (*verified* 2026-12-18): after "no" one message at the bottom, a click returns to the map. It is
  the first sentence of message 0x15; when the human was the elected candidate, message 0x16 (it starts with a blank)
  follows in the same paragraph with the leader of the other candidate, who becomes the new high master.
* The votes are counted as the voters speak: the head line shows 0 at the opening and the statements, then each vote of
  a voter or candidate is added when its message appears; the human's menu comes after all of them; his vote is added
  when his message appears.

## 1. Pictures (COUNCIL.LBX, static)

Entry 0 = palette (24 x 24), entry 1 = the chamber (640 x 480, 10 frames). Per race r (0 .. 12) and seat k (0 .. 5):
the speaking head `r * 6 + 2 + k` (77 x 94, 10 frames), the idle head `r * 6 + 0x50 + k` (77 x 94). Per candidate
side s: the banner `0x9E + 2 r + s` (206 x 255, 10 frames) at x 115 + 205 s, y 225. Entries 184 .. 196 are 640 x 480
pictures (one per race; the winner's ceremony, 0x169C9, ported: section 5). The seats (x, y): (44, 96), (520, 100), (143, 148),
(444, 149), (215, 169), (377, 168); the voters take them in the vote order (most votes first), at most six.

## 2. The meeting (static; the remake reproduces the flow)

States (`council.md` section 1 screen state): 0 opens, a click; 1 the statements, a click; then the AI votes, the human's
vote and the count run (`council_ai_votes`, `council_human_vote`, `council_count_votes`) and `council_answer` shows the
result. Messages of `JIMTEXT.LBX` (six languages interleaved, message n = entry 6 n + language): 0x0F opening, 0x10
statements, 0x11 / 0x12 after a vote for a candidate / an abstention, 0x13 a candidate has two thirds, 0x14 no result,
0x15 (+ 0x16 when the human was elected) the refusal, 0x17 the vote menu's title, 0x18 the word for the human
himself in the menu, 0x19 abstain, 0x1A the answer menu's title, 0x1B accept, 0x1C refuse. Menu of the vote: the first
candidate's leader name, the second's, abstain; the human is named by 0x18 when he is a candidate. Menu of the answer:
accept (the ruling is recorded, the council-win flag set; when the human is the winner his ceremony, section 4, and then
the winner's clips WININFIN and GENWINFN play), refuse (every other AI empire that may surrenders to the chosen candidate, absorption, the chosen
candidate ends trade / research / tribute / pact with the human and declares war: `council.md` section 5).

## 3. The remake (`ui::CouncilScreen`, `app::preview_council`, issue #207)

The council's session needs the human in the middle of the turn, so the remake splits it:

1. The TURN button first runs the turn end on a **copy** of the game with `TurnState::council_preview` set: the council
   trigger runs, and when a council convenes the set-up and the AI votes run (the same random draws as in the real turn) and a
   snapshot of the council state is kept (`TurnState::council_snapshot`); the copy is thrown away. No council = the turn
   runs as before.
2. The council screen (`sim::council_view`) shows the candidates, the seats and the votes as the other empires cast them
   one after the other (a click for each); the human's choice
   (`sim::council_outcome` on a copy of the snapshot) shows the count at once and decides whether the answer menu follows.
3. His vote and answer go into `Session::council_plan` and the real turn runs with `TurnState::council_plan`: the
   council session runs completely (`Council::hold_council`) and counts what the screen showed (data-gated test
   `tests/sim/council_view_test.cpp`: preview and planned run of a save agree for all six combinations).
4. When the answer accepted a ruling, the end-of-game check of the same turn hits: the winner's clips, the score screen
   and the hall of fame follow ([`hall-of-fame.md`](hall-of-fame.md)).

Without a plan (the scripted `--turns` runs) a convened council is skipped with a note, as before. A refused ruling
records the surrender, hand-over and war effects, and the turn runs the bodies behind them ([`council.md`](council.md)
sections 5 and 9b, `apply_council_bodies`): absorbed empires and handed-over stars give their colonies to the new owner,
absorbed ships change owner (officers back to the pool), technologies go to the master, the empire is eliminated.
**Texts (#209):** the messages carry placeholder codes the original's text decoder fills: 0x82 a number, 0x80 / 0x86 the
leader and race of the first empire, 0x84 / 0x87 of the second (the race name of the empire's record, so a save of another language
keeps its own names; *verified* 2026-12-19 with German data, #272), 0x88 the year (stardate / 10, a separator and the last
digit; the separator is a comma in the other languages, *hypothesis*). Vote title: the human's votes; statements: the two
candidates; vote message: the empire voted for and the votes; abstain message: the human's race and votes; result: the
winner and the year. The answer menu uses message 0x1C as the title and 0x1A / 0x1B as rows (accept, refuse).

**Not exact / open:** the chamber's 10 frames, the speaking heads' and the banners' animation are not played (frame 0 is
drawn, so a few background pixels differ from a capture; the speaking voter shows the speaking head's first frame); the
What each empire votes depends on the generator state, so a remake run shows other votes than a capture of the original
from another state.

## 4. The winner's ceremony (`ceremony` stage; routine 0x169C9, *verified* 2026-12-18)

Shown when the human was elected and answers "yes" (before the winner's clips). The chamber without head line and
banners; the voters seated in their windows (idle heads, frame 0) as before; in the middle one **figure** (COUNCIL.LBX
entry 184 + the race of the speaker, 640 x 480, 10 frames, drawn alone over the chamber) and one of the 14
congratulations of `COUNCMSG.LBX` (messages 0..13, language l = entries 14 l + n, no placeholders) at the bottom
(same layout as the other messages). A click goes on. **Order:** the first figure is the *other* candidate (the one
not elected: the routine takes the candidate of the other index), then the voters in slot order (the order of their
windows); the window of a voter goes dark when its own figure speaks, so the slots below the current step are dark. The
count of figures is the number of seated voters + 1; the messages are drawn at random without repetition (the original
with the game's generator, the remake with a private one: the simulation's stream stays out of a screen). The remake
loads the pictures and texts only when the human is a candidate; data-gated test against a capture of the first
figure (`tests/ui/council_screen_data_test.cpp`: text pixels equal; the figure itself equals frame 0 of the entry).

## 5. Animation (*verified* for the pace and the speaking head, 2026-12-18; the rest *hypothesis*)

The waiting loops of the screen (opening, statements, the votes, the result, the ceremony) draw the screen, switch the
video page and wait for **two ticks of the 18.2 Hz BIOS timer** (about 110 ms), so every animated picture advances
one frame per loop, 9.1 frames a second, and wraps from its last frame (9) to 0. Measured: 28 headless snapshots
of a speaking voter with the timer read before and after each (intervals from 24 to 97 timer ticks): the speaking
head's frame is `(ticks / 2) mod 10` within the error of the snapshot instant; a rate of one frame per 10 ticks is ruled
out by the different intervals. **Which pictures move** (the draw routine advances a sprite when it draws it, and puts
a banner's counter back unless that candidate votes): the speaking voter's head (10 frames; the idle heads have one
frame), the banner of the candidate who votes now (verified: while the human's menu is up his banner runs through
its frames and the other one stands still; after the votes both stand on the frame they reached), the chamber (10 frames,
delta frames that the original draws onto its two alternating video pages, so a snapshot shows a mixture of two
compositions; the remake composes frames 0..f in order, *hypothesis* for the exact look), and the ceremony's figure (10
frames). The counters start at frame 0 and keep their value when their picture stops moving (*hypothesis* for the
start; the first snapshot of a speaker already showed a later frame). `ui::CouncilScreen::tick` runs it from the
60 Hz screen clock with the same clock arithmetic as the audience scene.
