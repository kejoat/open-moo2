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

In the Remake a player can put a painting of his own behind the meeting, with a seat for every voter: [`../design/own-pictures.md`](../design/own-pictures.md).

## 1. Pictures (COUNCIL.LBX, verified with section 5)

Entry 0 = palette (24 x 24), entry 1 = the chamber (640 x 480, 10 frames). Per race r (0 .. 12) and seat k (0 .. 5):
the speaking head `r * 6 + 2 + k` (77 x 94, 10 frames), the idle head `r * 6 + 0x50 + k` (77 x 94). Per candidate
side s: the banner `0x9E + 2 r + s` (206 x 255, 10 frames) at x 115 + 205 s, y 225. Entries 184 .. 196 are 640 x 480
pictures (one per race; the winner's ceremony, 0x169C9, ported: section 5). The seats (x, y): (44, 96), (520, 100), (143, 148),
(444, 149), (215, 169), (377, 168); the voters take them in the vote order (most votes first), at most six.

**The candidates and the ceremony's figures hold a part of the chamber** (*static*, measured on the pictures of all 13 races, 2026-12-24): their pixels are
opaque, but the artist mixed them with the chamber behind them. The slope between the chamber's edges and the same edges inside a figure gives its share:
about 0.35 in the upper rows of the candidates (0.4 for the ceremony's figures), from row 347 of the screen growing evenly to 1 at about row 445, where only the
floor is left. So such a picture fits only before this chamber; the Remake takes the share out for another hall ([`../design/own-pictures.md`](../design/own-pictures.md)).

## 2. The meeting (verified: whole meetings compared picture by picture, section 5)

States (`council.md` section 1 screen state): 0 opens, a click; 1 the statements, a click; then the AI votes, the human's
vote and the count run (`council_ai_votes`, `council_human_vote`, `council_count_votes`) and `council_answer` shows the
result. Messages of `JIMTEXT.LBX` (six languages interleaved, message n = entry 6 n + language): 0x0F opening, 0x10
statements, 0x11 / 0x12 after a vote for a candidate / an abstention, 0x13 a candidate has two thirds, 0x14 no result,
0x15 (+ 0x16 when the human was elected) the refusal, 0x17 the vote menu's title, 0x18 the word for the human
himself in the menu, 0x19 abstain, 0x1A accept, 0x1B refuse, 0x1C the answer menu's title. Menu of the vote: the first
candidate's leader name, the second's, abstain; the human is named by 0x18 when he is a candidate. Menu of the answer:
accept (the ruling is recorded, the council-win flag set; when the human is the winner his ceremony, section 4, and then
the winner's clips WININFIN and GENWINFN play), refuse (every other AI empire that may surrenders to the chosen candidate, absorption, the chosen
candidate ends trade / research / tribute / pact with the human and declares war: `council.md` section 5).

## 3. The remake (`ui::CouncilScreen`, `TurnHooks::council_vote`, issues #207 and #481)

The council meets **inside the turn**, at the step at which the original holds it (46, after the battles of step 25). The turn
runs on a thread of its own and waits there, as it does for a battle or a question of the battle step (`turn_run.cpp`):

1. When a council convenes, the set-up and the AI votes run (`Council::open`), then the hook `TurnHooks::council_vote` gets a
   copy of the council as it stands and the turn waits for the human's vote and answer.
2. The council screen (`sim::council_view`) shows the candidates, the seats and the votes as the other empires cast them
   one after the other (a click for each); the human's choice
   (`sim::council_outcome` on a copy of the snapshot) shows the count at once and decides whether the answer menu follows.
3. His vote and answer go back to the turn, which goes on from there (`Council::finish`): the count, the result and all
   later steps. It counts what the screen showed because it is the same meeting (tests: `turn_links_test.cpp`,
   `council_view_test.cpp`, `council_turn_data_test.cpp`).
4. When the answer accepted a ruling, the end-of-game check of the same turn hits: the winner's clips, the score screen
   and the hall of fame follow ([`hall-of-fame.md`](hall-of-fame.md)).

**Why this way (#481):** until 2026-12-23 the program played the turn up to the council on a copy first, without the human's
battles, showed that meeting and then ran the real turn. Every draw of a battle moves the random numbers, so after a battle the AIs
voted otherwise than shown, or a council met that nobody had seen. Repeating the copy with recorded battles would need every
answer of the player twice; waiting inside the turn needs nothing new and also saves playing the turn twice.

* **Checked (2026-12-23):** nine recorded turns of the original with a meeting (`human_cmp.py`), four of them after windows of the battle
  step: eight equal every compared byte. The ninth equals when one unset byte of the original is given
  ([`ai-fleet-planner.md`](ai-fleet-planner.md), first cover); without it one ship leaves and the votes are drawn otherwise.
* **Several humans at one computer:** no council, as in the original (game mode 1, [`hotseat.md`](hotseat.md)).
* **A human whose last colony fell in this turn's battles** is not asked; he counts as abstaining and refusing (`sim::kCouncilNobody`). The game
  ends after the turn. The same answer stands in when the program is closed during the meeting.
* **Saving:** closing the window during the meeting saves the game: in Classic as it was before the turn, in the Remake so that it opens
  at the meeting again ([`../design/battle-save.md`](../design/battle-save.md)).
* **Watching a game again:** a turn with a council counts as one in which the player decided something and is taken as it was
  ([`replay.md`](../design/replay.md)). **Running turns** stops at the council ([`message-log.md`](../design/message-log.md)).

In the scripted `--turns` runs the human abstains and refuses a ruling. Without the hook a convened council is skipped with a note. A refused ruling
records the surrender, hand-over and war effects, and the turn runs the bodies behind them ([`council.md`](council.md)
sections 5 and 9b, `apply_council_bodies`): absorbed empires and handed-over stars give their colonies to the new owner,
absorbed ships change owner (officers back to the pool), technologies go to the master, the empire is eliminated.
**Texts (#209):** the messages carry placeholder codes the original's text decoder fills: 0x82 a number, 0x80 / 0x86 the
leader and race of the first empire, 0x84 / 0x87 of the second (the race name of the empire's record, so a save of another language
keeps its own names; *verified* 2026-12-19 with German data, #272), 0x88 the year (stardate / 10, a separator and the last
digit; the separator is a point in English data and a comma in all others: the program has just these two formats and asks for the language of the data, as for the date of the map, whose German comma is *verified*,
[`galaxy-map.md`](galaxy-map.md)). Vote title: the human's votes; statements: the two
candidates; vote message: the empire voted for and the votes; abstain message: the human's race and votes; result: the
winner and the year. The answer menu uses message 0x1C as the title and 0x1A / 0x1B as rows (accept, refuse).

What each empire votes depends on the generator state, so a remake run shows other votes than a capture of the original
from another state. The animation: section 5.

## 4. The winner's ceremony (`ceremony` stage; routine 0x169C9, *verified* 2026-12-18)

Shown when the human was elected and answers "yes" (before the winner's clips). The chamber without head line and
banners; the voters seated in their windows (idle heads, frame 0) as before; in the middle one **figure** (COUNCIL.LBX
entry 184 + the race of the speaker, 640 x 480, 10 frames, drawn alone over the chamber) and one of the 14
congratulations of `COUNCMSG.LBX` (messages 0..13, language l = entries 14 l + n, no placeholders) at the bottom
(same layout as the other messages). A click goes on. **Order:** the first figure is the *other* candidate (the one
not elected: the routine takes the candidate of the other index), then the voters in slot order (the order of their
windows); the window of a voter goes dark when its own figure speaks, so the slots below the current step are dark. The
count of figures is the number of seated voters + 1. **The messages are drawn with the game's generator** (0x16BFC: rnd(14) again until
one comes that nobody has said), before the rest of the turn, so they shift every later draw of that turn (*verified* 2026-12-23: message of
the first figure and the generator's state at the score page). `sim::council_ceremony` draws them in the turn and, on the copy of the
snapshot, for the screen (`CouncilOutcome::ceremony`). The remake
loads the pictures and texts only when the human is a candidate; data-gated test against a capture of the first
figure (`tests/ui/council_screen_data_test.cpp`: text pixels equal; the figure itself equals frame 0 of the entry).

**Keys of the meeting** (*live* 2026-12-23): a message goes on with Enter or the left button; Escape, the space bar, letters and the right button
do nothing. In the two menus Enter takes the row the pointer stands on
(beside the rows it does nothing), and a function key abstains or leaves the council (*verified* 2026-12-27, 1.31 English, headless; until then this said that they take no key: it was tried
with the pointer beside the rows; [`input-fields.md`](input-fields.md) "Keys pressed one by one"; what follows then: section 6). The Remake goes on with any key and takes the
digits and Enter in the menus (`CouncilScreen::set_remake`).

## 5. Animation (*verified* 2026-12-20, every pixel)

The waiting loops of the screen (opening, statements, the votes, the result, the ceremony) draw the screen, switch the
video page and wait for **two ticks of the 18.2 Hz BIOS timer** (about 110 ms), so every animated picture advances
one frame per loop, 9.1 frames a second. Every picture has its own counter; drawing a picture steps it on.

| Picture | Frames | When it moves | Set back |
|---|---|---|---|
| chamber | frame 0 is the ground, **every other frame holds its changes against frame 0** (not against the frame before). The first picture shows frame 1; then 1 .. 9 go round, 0 never comes back | always (not with the animations switched off: frame 0) | per meeting |
| head of a voter | 0 .. 9; the idle head is another picture with one frame | while he speaks. **The human's own head** (when he is no candidate) speaks from his menu until the count | never, it keeps its frame |
| banner of a candidate | 0 .. 9 | while he votes for himself; the human candidate's from his menu **until the count** (also under the message with his vote) | never |
| figure of the ceremony | 0 .. 9 alone over the chamber | while it speaks | per figure |

How it was checked: two meetings of five and eight empires (the human a candidate in one, the third voter in the other) and two
forced rulings (accepted and refused). Votes, totals, the voters' order and all counters were read from the memory of the running
original right before and after every picture (the counters: file animation slot 0 at the pointer 0x1A86FC, word +4; heads at the
pointers 0x192060, banners at 0x192058, word +4 each; the next frame to draw, so the picture shows one less for what moves).
A meeting of three empires (one voter, no majority) and one of five that convened by the rules (votes 14 : 1 and 15 : 1 of 18 and 19) were compared
on 2026-12-23 the same way. 454 earlier pictures with every stage, chamber frame and head, banner and figure frame: **0 of 307,200 pixels differ** outside the mouse pointer. 59
more pictures were caught in the middle of the switch to the next one (upper part new, lower part old). The older captures fit at exactly one frame
of the chamber, too. `ui::CouncilScreen::tick` runs the steps from the 60 Hz screen clock.

## 6. A function key at the question about the ruling (*verified* 2026-12-29, 1.31 English, headless, #2310)

The way out is no answer, and the original leaves it at that. Seen in two games, one where another empire was elected (F1 and F10, the same
result to the last draw) and one where the human was (F1). The start saves were recorded games in which only treaties had been changed, so that the vote was
sure; the program itself was not touched.

* **At once:** the chamber closes without another message and the turn goes on. `session` stays at 3 (somebody else) or 2 (the human), `winner` at -1. Nobody joins
  the ruler, no treaty changes and the human gets no war with the elected empire; the game is not over. The next meeting is due 25 turns later, as after every one.
* **It is not asked again,** not in the next turn and not later. The save holds `session` and `next_turn` (0x32840, 0x32842); that a question was left open stands nowhere in it.
* **Another empire elected:** in the next turn's diplomacy step **every pair of empires is at total war** (treaty 6, attitude -100), also allies, the elected empire
  and those who voted for it, and it stays so every turn. So the key saves the human nothing: all others fight each other as well, but nobody has been absorbed.
* **The human elected:** nothing more happens (13 turns seen). Treaties and alliances stay and allies still come with their questions; the title has no effect. That a call of the
  human's own is refused with this value is in [`council.md`](council.md) section 7; it was not tried again here.
* **The next meeting** opens after 25 turns with a new vote and sets `session` to 1. The treaties of the total war stay as they are (seen three turns on), but no
  rule renews them any more. Seen in the first game: turn 62 after a meeting at turn 37; all at war with each other, so nobody voted for anybody else and there was no result.
  In the second game that meeting was seen too, with its turn moved forward in the save of turn 129: a new vote, `session` 1, no result.

**Classic does the same,** compared with the saves of the original: the whole turn with the meeting (first game: every byte; second game: all but marks of the
screens) and 27 turns after it in the first game, each from the original's save, the later meeting among them (all but marks of the screens). The Remake has no such exit. Test without data: `turn_links_test.cpp` (#2310).
