# Which video clip the game plays when (issue #62)

Status 2026-12-13. Follow-up of the clip survey in `docs/design/videos.md` (#57: the 11 clips as files). Source: the 1.31
`ORION2.EXE` (Ghidra, own names in [`labels.csv`](labels.csv)) and the running 1.31 English install (headless DOSBox,
no sound). Own wording, no frames, no audio. Marks: *verified* = seen in the running game (how in brackets);
*static* = read from the code only; *hypothesis* = guess from names or context.

## The play routine

One routine (`video_play`, 0x14df7) plays every clip; it has **9 call sites** and no other video code. It takes the file
name, a fade mode (0 or 1) and an open flags word that the Smacker library receives. It opens the clip, clears and
fades the screen (mode 1 also fades the screen out again at the end), centres the picture and plays frame by frame
until **the last frame, a click with the left or right mouse button or any key press** (*verified*: a key stops the intro; keys and both
buttons stop the endings, 2026-12-23; moving the mouse does not). A clip started with fade mode 0 does not touch the
palette fades. **Only `INTRO`, `WININFIN` and `GENWINFN` have mode 1** (*read* 2026-12-27 at all nine places): the screen before goes to black,
the clip comes up from black and goes to black at its end, in steps of 10 percent. Classic does the same (#1676). There is no "play again" or pause. The currently open stream is a global (`var_smack_handle`, 0x17c5f0,
`+0xc` frame count, `+0x370` current frame): handy to tell which clip runs (*verified*: frame counts 387, 323 and 483
read during the endings, 13 frames per second).

Clip names come from two places: the EXE holds three of them as plain strings (`AMEBAFIN`, `DIMTVFIN`, `PLNTDFIN`)
and the other six are strings of the language string table (`ESTRINGS.LBX` / `ESTR*.LBX`, entry 0; the pointer table
is filled by the routine at 0xcdf65 and read by `text_table_entry`, 0xcdf5c). The numbers below are 0-based string
numbers; the strings are the same file names in the English, French, German, Italian, Spanish and 1.40b23 string
tables (*verified* with the tool: all `ESTR*.LBX` of the five 1.31 language installs and the 1.40b23 install).

| String no. | Clip file | Frames |
|---|---|---|
| 172 (also a plain string in the EXE) | `AMEBAFIN` | 176 |
| 174 (`0xae`) | `ANATKFIN` | 133 |
| 183 (`0xb7`) | `ANWINFIN` | 323 |
| 266 (also a plain string) | `DIMTVFIN` | 350 |
| 310 (`0x136`) | `GENWINFN` | 483 |
| 363 (`0x16b`) | `LOSERFIN` | 387 |
| 404 (`0x194`) | `ORIONFIN` | 173 |
| 422 (also a plain string) | `PLNTDFIN` | 214 |
| 556 (`0x22c`) | `WININFIN` | 503 |

(`INTRO` and `SIMTEX` are plain strings in the start-up code.)

## Start-up sequence (`startup_sequence`, 0x24ed3)

Called once from the program start, after the sound and video set-up and before the main menu.

1. If the file `SIMTEX.LBX` exists in the game folder, or in the CD folder of the install (the folder string used by
   all file opens), it is played as a clip (fade mode 0). Otherwise the first picture of `LOGO.LBX` is shown
   instead: an animated logo (vertical lines building up) that fades in and out *verified (English 1.31 install has
   no `SIMTEX`; the lines logo ran first)*. Present in the reference set only (`docs/design/videos.md`); the
   check is by file existence, so a player copy with `SIMTEX` just gets it, a copy without simply does not.
2. Then the second picture of `LOGO.LBX` (the MicroProse wordmark, with a short animation) *verified*. It has no fade-in: the fade up
   runs only while the screen is still dark from before, and nothing has darkened it (*static*, timed 2026-12-27); it goes with a fade.
3. Then `INTRO` (108 s, fade mode 1) *verified* (played at 13 frames per second; first frames seen about 9 s after
   the DOSBox start).
4. Then the music starts and the main menu appears.

The first logo comes up in steps of 1 percent and goes in steps of 10; it stays 15 passes after its last frame (*read* 2026-12-27, 0x24ed3, 0x251ef,
0x2518f). OpenMOO2 shows both, in either mode (#1675).

**Skip rules (verified, English 1.31, 2026-12-13):**

| Input | Effect |
|---|---|
| any key, or a click, during the **first logo picture** | skips everything, straight to the main menu (one ESC at ~6 s after DOSBox start gave the menu 2 s later) |
| any key during the second logo | skips the intro, too (*static*, 0x250E2 to 0x25174) |
| any key or click during the **intro** | ends the intro, main menu follows (ESC at ~17 s) |
| any key or click during the Simtex clip | ends only that clip; the MicroProse logo and the intro still follow (*static*) |
| start parameter `/skipintro` (letters as typed, case-insensitive) | nothing of the above is played, the main menu comes up within seconds (*verified*: `orion2 /skipintro` reached the menu in under 6 s). The switch sets the byte at 0x192004 (`var_skip_intro`) in the argument parser. The other parameters the parser knows (`nolog`, `/net=`, `/quickstart`, `/monsters=`, `/date`) do not touch the intro *static* |

The earlier note "two ESC are needed (logo + intro)" in `original/tools/headless/README.md` is a timing artefact:
a key before the game reads input is lost; once the first logo runs, one key is enough *verified*.
Edition: the code path is the same in every EXE examined here (1.31 per language installs share it); 1.40b23 was not
checked in this task *hypothesis* (its patches are listed in `exe-diff-131-140b23.md` and do not mention the start-up).

## Endings (end of game, per player)

Checked at the end of every turn (the turn-advance routine, 0x13870) **only when the game mode byte 0x191f3a is not 2 or 3
(2 network, 3 modem) and when the end-of-game suppression byte 0x1a4e74 is 0**. In that block, in this
order *(static; each branch marked verified below was triggered in the running game by writing the state)*:

| Condition | Clips played, then | Status |
|---|---|---|
| No human player is left alive (human = player type byte 100, not eliminated) | `LOSERFIN` (387 frames, 30 s) | *verified*: set the only human's "eliminated" byte (+0x24) |
| Else, at most one player (any kind) alive | `GENWINFN` (483, 37 s) for the winner | *verified*: eliminated the four rivals; the clip ran once (2026-12-23) |
| Else a council winner is set (`var_council_winner`, 0x1920e0, -1 = none) and it is **not** the current player | `LOSERFIN` | *verified*: wrote another player's number |
| Else a council winner is set and it **is** the current player | **no clip** in this routine, only the score | *verified* (no clip within 100 s); the winner's clips were already played when the council announced the vote, see below |
| Else any player has the "defeated the race 13 homeworld" flag (player +0x1f0) | `ANWINFIN` (323, 25 s), then `GENWINFN` | *verified*: set the flag; 323 frames, then 483. For every flagged empire, last to first, each time followed by its score page and the table; a computer empire's flag too (2026-12-23) |

After every branch the game computes the Hall of Fame score for that player (routine 0x9f712) and
shows the score screen (*verified*: time in turns, population icons, players eliminated, captured colonists, technology,
captured Orion, defeating the race 13 homeworld, total).

**Council victory announcement** (rules of the vote and its answer: [`council.md`](council.md); the loser clip after an accepted AI election was *verified live* 2026-12-15, 387 frames): the council vote routine (0x1660b) selects the winner, records it
and, if the winner is the current (human) player, plays `WININFIN` (503, 39 s) then `GENWINFN` (`video_end_council_win`,
0xc66bd), then sets the "won by council" flag (player +0x1f1). So the council winner sees `WININFIN` + `GENWINFN` at the
vote, the others see `LOSERFIN` at their next turn end.

**Eliminated while others play** (*static*): the turn routine of network games (0xfc470, called at 0x10753; *read* 2026-12-27) plays `LOSERFIN` for the
current human when his own eliminated byte is set (with several humans at one computer nothing plays, 2026-12-23); the usual single-player case is the turn-end check above.

The clip does not depend on race or leader: no race table is read anywhere on these paths (*static*; the clip file
is picked by the condition alone). The two clips of the race 13 homeworld also play for a flagged computer empire (*verified* 2026-12-23).

## Event clips (not endings)

All *static*; each runs only for a human player.

| Clip | When | Context |
|---|---|---|
| `ORIONFIN` | after the battle report of a won battle against side 9 (the guardian of the special star) a human gets the clip, then a message box that names the technologies gained (box text 0x26 with the officer, 0x25 without, only when at least one technology came). The flag +0x1ef is set. *Verified* 2026-12-19 (1.31 EN, headless, prepared saves, Tactical Combat off): the battle may start as an attack of the guardian on the fleet; the guardian's ship record becomes a battleship of the winner with officer record 65 (with four ship officers it comes without him, leader status 6), then technology #47 and up to three random ones of field 0x4A. A computer empire gets the same and its flag, without clip and box (*verified*). Routine 0x980db | counts in the score screen ("captured Orion"); #260 |
| `DIMTVFIN` | at the start of the tactical combat routine (0x47939, the compare at 0x47977) when the star number equals the star count (the extra star), through the event routine 0xC657B and before the battle screen; there is no test for the attacker in the routine itself, but tactical battles only run with a human side (static, #229). *Verified* 2026-12-23 (1.31 EN, headless, a prepared fleet, #235): in the window over the galaxy map like the other films, then the battle screen. The remake does the same (`BattleFilm::Kind::invaders_home`) | hypothesis for the name: the tech #135 at the race 13 homeworld |
| `ANATKFIN` | the turn after a wave of race 13 was launched, once per human player (bit mask 0x1911b5): always when the wave does not head for a star with a colony of the player, otherwise in six of ten cases; in the other four their room with a line of text appears instead (`turn-reports.md` section 3, *verified* 2026-12-19) | shown in a window over the galaxy map, as all films of this table (*static*: the same set-up routine 0xC6313, frame `MAINPUPS.LBX` 0x53); the remake does that for this clip |
| `AMEBAFIN` | side 10 beats a human colony and bombs it: the battle report, the clip, then the bombing report box (0xB4D02: colony, people, infantry, buildings, destroyed). Not for a computer empire's colony. The monsters are gone after the turn (ship mode 5). *Verified* 2026-12-19 (same set-up as above). The clip also plays with the animations switch off (no film code reads the switch, *static*) | the planet is then set to type 0 with no food when the bombing leaves nothing (*static*; not seen live); #260 |
| `PLNTDFIN` | right after the choice "destroy" in the colony popup of a human attacker. Not when a computer empire destroys the human's planet: the turn summary reports it. *Verified* 2026-12-19 | #260 |

All three: Escape ends a film and so does the left button, but the film loop polls the button (a 0.1 s click was missed in the slow emulation, 0.6 s worked). A film draws no random number (*verified*). The map under the film is drawn anew with the state of the battle step (command points, star names after the officer joined). With Tactical Combat off the battle only counts hull class, number of ships and the empire's technology count, not the weapons (*verified*).

## How to read the table in a remake

- Clip choice depends on the **game-end condition and the human player** only; no race, leader or difficulty is read.
- `SIMTEX` is optional (existence check); every other clip is required and the game assumes it is present (a missing
  file ends in the game's generic file error).
- The skip rule for a remake: any key or either mouse button ends the current clip; first logo skip ends all start-up clips; a
  `--skip-intro` option equals the original `/skipintro`.
- Reproduce with the headless tools: `original/tools/headless` for the start-up, the scripts of the session
  (written under `local/tmp/video-usage/`, not committed) poke the player table (players_ptr + n * 0xea9) of a loaded
  start save through the REST API and end the turn; the open clip is read from `var_smack_handle`.

## Open points

- All endings ran live on 2026-12-23 ([`hall-of-fame.md`](hall-of-fame.md) section 1), the one over the race 13 homeworld with the mark set in the save, since 2026-12-24 also after a real battle with Tactical Combat off; with it on only the film before the battle was seen (2026-12-28, #2102), the battle was not played to its end. The three
  battle events (#260) were run live in 1.31 EN only; German data: remake side only, the original's German side is open.
- The planet that survives a side 10 bombing turns barren: not seen live (every colony prepared for it was destroyed).
- 1.40b23 start-up sequence and its `SIMTEX` handling not compared; edition differences for the clips themselves:
  none found, the string tables are identical in all examined installs.
- Which of the two logo pictures of `LOGO.LBX` is the Simtex one is read from the order seen live (lines logo first).
