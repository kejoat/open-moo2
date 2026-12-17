# The council screens (issue #207)

Status 2026-12-17, 1.31 English `ORION2.EXE`. Rules and the numbers of the vote: [`council.md`](council.md). Marks:
*static* = read from the screen routines (set-up 0x156D4, draw 0x15421, wait 0x153A0, state text 0x15BE9, human vote
0x1633C, answer 0x1660B, ceremony 0x169C9); *live* = seen in the remake's headless run of a save. The original's
layout was **not compared with captures** here (the layout is read from the code; the remake's screen is approximate).
No game texts below: they are messages of the player's data, named by number.

## 1. Pictures (COUNCIL.LBX, static)

Entry 0 = palette (24 x 24), entry 1 = the chamber (640 x 480, 10 frames). Per race r (0 .. 12) and seat k (0 .. 5):
the speaking head `r * 6 + 2 + k` (77 x 94, 10 frames), the idle head `r * 6 + 0x50 + k` (77 x 94). Per candidate
side s: the banner `0x9E + 2 r + s` (206 x 255, 10 frames) at x 115 + 205 s, y 225. Entries 184 .. 196 are 640 x 480
pictures (one per race; the winner's ceremony, 0x169C9, not ported). The seats (x, y): (44, 96), (520, 100), (143, 148),
(444, 149), (215, 169), (377, 168); the voters take them in the vote order (most votes first), at most six.

## 2. The meeting (static; the remake reproduces the flow)

States (`council.md` section 1 screen state): 0 opens, a click; 1 the statements, a click; then the AI votes, the human's
vote and the count run (`council_ai_votes`, `council_human_vote`, `council_count_votes`) and `council_answer` shows the
result. Messages of `JIMTEXT.LBX` (six languages interleaved, message n = entry 6 n + language): 0x0F opening, 0x10
statements, 0x11 / 0x12 after a vote for a candidate / an abstention, 0x13 a candidate has two thirds, 0x14 no result,
0x15 (+ 0x16 when the human was elected) the refusal, 0x17 the vote menu's title, 0x18 the word for the human
himself in the menu, 0x19 abstain, 0x1A the answer menu's title, 0x1B accept, 0x1C refuse. Menu of the vote: the first
candidate's leader name, the second's, abstain; the human is named by 0x18 when he is a candidate. Menu of the answer:
accept (the ruling is recorded, the council-win flag set, the winner's clips WININFIN and GENWINFN play when the human
is the winner), refuse (every other AI empire that may surrenders to the chosen candidate, absorption, the chosen
candidate ends trade / research / tribute / pact with the human and declares war: `council.md` section 5).

## 3. The remake (`ui::CouncilScreen`, `app::preview_council`, issue #207)

The council's session needs the human in the middle of the turn, so the remake splits it:

1. The TURN button first runs the turn end on a **copy** of the game with `TurnState::council_preview` set: the council
   trigger runs, and when a council convenes the set-up and the AI votes run (the same random draws as in the real turn) and a
   snapshot of the council state is kept (`TurnState::council_snapshot`); the copy is thrown away. No council = the turn
   runs as before.
2. The council screen (`sim::council_view`) shows the candidates, the seats and the counted votes; the human's choice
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
leader and race of the first empire, 0x84 / 0x87 of the second, 0x88 the year (stardate / 10, a separator and the last
digit; the separator is a comma in the other languages, *hypothesis*). Vote title: the human's votes; statements: the two
candidates; vote message: the empire voted for and the votes; abstain message: the human's race and votes; result: the
winner and the year. The answer menu uses message 0x1C as the title and 0x1A / 0x1B as rows (accept, refuse).

**Not exact / open:** the layout is not compared with captures; the voters' speaking animation, the banners' animation and
the chamber's 10 frames are not played; the menus are plain panels, not the original's menu pictures; the winner's
ceremony (0x169C9) is not shown.
