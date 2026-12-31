# In-game music and sound effects

Status 2026-12-17 (issue #206). Formats: [`formats/lbx-sound.md`](formats/lbx-sound.md). Own wording, no audio data.
Marks: **verified** = observed in the running original 1.31 (English install, headless DOSBox, memory read over the
REST API); **static** = read from the disassembly (call sites, constants), not yet observed running; **hypothesis** =
guess from names of the calling routines or from the pattern. Code: `src/audio/` (decisions), `src/app/src/game_sound.*`
(playback), tests `tests/audio/game_audio_test.cpp`.

## The original's music player

One music routine takes a track number and a follow-up code. Tracks 1-100 are entries of the streamed archive,
101 and up are entry `track - 100` of the HD streamed archive (*static*, also [`lbx-sound.md`](formats/lbx-sound.md)).

*Verified* 2026-12-24 below means: a recorder in the running English 1.31 (headless DOSBox) wrote down every call of the music and sound routines with its numbers and its caller while saved games were played
(#922). Nobody listened; what a number sounds like is not part of it. All places of the program that start a sound or a track were also counted (53 and 37).

- Track state (data): current track number (0xFFFF = none), requested track, follow-up code and a small state machine
  (*static*). When the requested track differs from the one playing, the old one fades out and only then the new
  one starts, at volume 0, and fades in (*verified* 2026-12-24; the steps: "How the music fades"). Follow-up code **-1** = the track loops; **-2** = the track plays once, then a random background track
  (1 + random 3) starts; any other value = a second track that starts when the first ended (unused by the call sites
  seen).
- **Background music** (separate routine): fades out, picks a random track 1-3 of the streamed archive, loops it. It is
  not restarted when a background track (1-3) is already playing (*static*). The number comes from the program's clock, not from the game's generator (0x2484F, 0x2496C), so this music never changes a game (the hostile theme of an audience is a draw of the game's generator, below). **Verified** 2026-12-17: at the main menu
  the current-track variable holds 3 (the choice is random per start; an earlier run showed 2).
- **Combat music**: random track 4-6, looped (*static*; the number from the clock, too).
- **Stop**: fade out and clear the track variable (used when the music is switched off).
- **Music on/off**: the options hold a music volume 0..155 (stored as 0..100 % after scaling) and an on/off flag; a
  value of **5 % or less is off** (music stopped, flag cleared); above 5 % the music starts if it was off and the
  volume is applied (*verified* 2026-12-24, [`game-menu.md`](game-menu.md) "Volumes"; defaults after a fresh start **verified**: music flag 1, volume 50, effects flag 1,
  volume 50 on the 0..100 scale). The effects have the same pair (volume <= 5 = off).

### How the music fades

*Read* 2026-12-27 (0x24677, 0x2484F, 0x2490D, 0x2496C; the step itself 0x1131F0). The sound routine changes the volume by the step of the running fade. **On the way down the
step counts on the library's scale 0..127, on the way up in percent.** One pass is **one tick of the 18.2 Hz clock, 55 ms** (*verified* 2026-12-27, volume and clock read in the running game: 39 steps in 38 ticks on the map, 16 in 16 on the colonies list). Percent x 127 / 100 there, x 100 / 127 back, both rounded down.

| Change | Old track, each pass | New track, each pass |
|---|---|---|
| a screen asks for its track | 30 down, the game goes on meanwhile | 30 up to the volume set |
| background music, battle music | 1 down, the game waits for silence | 30 up |
| music off | 1 down, the game waits | - |
| a film starts (0x14DF7) | 25 down, not waited for | - |

*Verified* 2026-12-27 for the ship design at volume 50: 63, 33, 3, 0 of 127 on the way down, then about five ticks of silence while the original loads the file, then 30 and 50 percent: about 0.6 s in all.
The remake has the same steps in both modes (#1674), without that silence: it is the time of the drive, no step of the game.

## Which music plays where

| Situation | Track | Loop | After | Mark |
|---|---|---|---|---|
| Start of the program, main menu, new-game screens, galaxy map, colony, lists: the everyday screens | random 1-3 | yes | - | **verified** 2026-12-24: one track went on from the main menu through a new game, the map and the lists; none of these screens asks for music |
| After every video clip (intro, ending, the small films of events) | background (random 1-3) | yes | - | **verified** 2026-12-24 with the original's own routine in the emulator (0x14DF7: music faded at 0x14E14, stopped at 0x14E8F, background at 0x1505D; 0xC65E3 plays its film through it); before, *static* 2026-12-17: the video player stops the music first and, as its last step, resets the track variable and starts the random background track (its last calls are the background routine); so the score screen and hall of fame after the ending clips play background music; the remake follows (the chain of the end screens reports the running stage's name, `score` and `hall-of-fame` ask for background) |
| Tactical combat | random 4-6 | yes | background again on leaving | **verified** 2026-12-24 (one battle played from the same save twice: once track 4, once 6; background when it ended) |
| Ship design screen | 8 | yes | background | **verified** 2026-12-24 |
| Ground combat (an invasion) | 10 | yes | background | **verified** 2026-12-24 (two invasions); all sounds stop when it opens and when it closes; `cue_for_screen("ground-combat")` (#229) |
| Technology / science screen (tech chosen, tech stolen or captured); the advisor dialog that asks for new research, not the research box over the map (#253) | HD 17 (117) | no | random background when it closes | **verified** 2026-12-24 for the advisor dialog and a finished field (follow-up -2), 2026-12-26 for a theft; captured ones *static*. The scene and the advisor dialog after it ask **once**: read until the jingle has ended, the dialog opens with the background music (2026-12-26). Every further scene (a theft, then a finished field) asks for the background when the one before closes and then for the jingle again |
| News broadcast of an event | HD 18 (118) | yes | background after | **verified** 2026-12-24 (two broadcasts) |
| Galactic council screen | HD 19 (119) | yes | background after | **verified** 2026-12-24 (one meeting; the background after it *static*) |
| Antaran room screen | HD 20 (120) | yes | background after | **verified** 2026-12-24 in the running game (one visit) and with the original's own routine in the emulator (0x14AAC: track 120, looped, at 0x14AE9; background at 0x14BC9) |
| Diplomacy screen | HD 1-13 friendly, 14-16 hostile (below) | yes | background after | **verified** 2026-12-24 for the tracks 103 and 114 |

Diplomacy theme: when a diplomacy session is prepared the game stores two themes (0x1BD34): `race index + 1` of the other empire (HD tracks 1-13), the **friendly** one, and `13 + rnd(3)` with a draw of the game's
generator (HD 14-16), the **hostile** one. Every message carries a mark (byte 4 of its entry in the archive: 1 friendly, 47 of the 180; 0 hostile), which chooses the theme (0x1DDE6, 0x1D0D5).
*Verified* 2026-12-24 with two states of one game: a friendly greeting of race 2 played track 103, the greeting of the same empire at war 114. **The music changes in the middle of a conversation:** with the
friendly empire 103 went on through the greeting and an accepted treaty, and the answer that refused a demand started 114 at once. The theme starts when the diplomacy screen draws its first frame; leaving the screen fades it and starts background music again (*verified* 2026-12-24).
Remake, both modes: `AudienceScreen::music_theme` follows the mark of the empire's last message (`AudienceArt::friendly`), `AudienceView::hostile_theme` is the draw (#1004). Other texts of the scene (menus, the
sentences of a talk of two humans) carry no mark and leave the music alone: while the other human answers, the track goes on (*verified* 2026-12-24, one talk recorded). Every change of the sides draws the hostile theme anew.

The council screen asks for its cue (`council`, HD 19), the room of the invaders for `antaran_room` (HD 20); the everyday
screens bring the background music back after them. The small films of events are silent like the full-screen clips (#793, #794).
When a film ends the background music starts again at once, also under a box that asks for no music of its own (the reward
of the beaten guardian); the remake does the same with the first screen after the film (`GameAudio::follow_screen`, #872).

## Sound effects

One play routine takes the SOUND archive **entry number** and starts the whole WAV on a free voice of the sound
library; the library keeps a 33 slot cache of read entries (*verified* 2026-12-13, see lbx-sound.md). The game-level
wrapper skips the sound when the effects flag is off. The field system plays a sound whenever a screen field is
clicked: every field record carries its own sound number, given when the field is created (*verified* 2026-12-24: the call comes from the input routine 0x11724B with the field's number, 0 = none; of the field
creation calls with a constant: 41 on about 100 of them (area fields), 40 on the button fields, 0 = none on about 60).

| Entry | Role | Mark |
|---|---|---|
| 41 | fields without a picture: the items of the main menu, choices and switches of the options, planets, stars and fleets on the map, the value boxes of the map, the answers of questions; any click that closes a notice (reports of the spies), a help box, the warning that names an attacker, the combat report and the list after a bombing | *verified* 2026-12-24, the boxes 2026-12-26 |
| 40 | buttons with a picture: ACCEPT and CANCEL of the options, TURN, the buttons over a beaten colony, the headers of the research box and of the advisor dialog | *verified* 2026-12-24, the headers 2026-12-26 |
| none | Escape where no button and no box has it as its key; the news, the science room, the whole turn summary (rows, arrows, CLOSE), the box of a leader's new level, the report of an arrival; the fields of research (box and advisor dialog) and a click beside the open list there; the empty space of the map; the volume bars while they move | *verified* 2026-12-24, all but the first two and the bars 2026-12-26 |
| 33 | the sample when the sound bar of the GAME menu is let go | *verified* 2026-12-24 |
| 51 | **only in network games:** a new turn has come (0xFC65F), a battle of the player begins or its result opens (0xE859D, 0xEA3A0, 0xEA4B1); besides that a cheat of the colony screen (0xC013E). Not played in a game at one computer: not at the end of a turn, with one, two or three humans, nor when a battle report or a colony screen opens (*verified* 2026-12-24: every call recorded). Only the Remake plays it after a single turn or the turn that stops a run | the network places *static* (all five calls of the program) |
| 53, 54 | the opening of the main menu: 53 while the monitor moves in, 54 when it stops or is skipped ([`new-game.md`](new-game.md)) | *verified* 2026-12-24 |
| 24, 29, 30 + 43 | a ship breaks up: hull class + rnd(3) - 1 picks one ([tactical-animations](tactical-animations.md)); 24 also the bomb drop and its hits | *verified* (the original's own code, #252) |
| 62, 63, 64, 65, 66 | a monster of the sides 14, 10, 13, 12 and 11 breaks up | *verified* for 10, 12 and 14, the others *static* (#252) |
| 38, 42 | beam or missile hits a shield, 2500 samples a second slower for each hull class; 38 also a hit on a reflecting defence. **42 instead of 38 while a beam is thrown back** (0x17A48B not 0: awaited or on its way), so at the shield of the ship that fired; neither when 38 of the same volley still sounds | *verified* (#252); 42 *verified* 2026-12-27 with the original's own code (4 volleys; Classic plays 38: #1678) |
| 28, 29 | a beam hits a missile or fighter stack (28) or a ship behind its shield (29); 28 also a hit on the ground combat screen, 30 there a lost tank | *verified* for the ground combat's 28 (2026-12-24: 5 ticks after the shot) and the battle's two ([tactical-animations](tactical-animations.md)); 30 on the ground *static* |
| 1, 9, 12, 13, 19 | ground combat screen: the rifles of the technologies 101, 73, 145, 138, 128; each fades ten passes after its shot began (0x112C96, 10 timer ticks) | *verified* 2026-12-24 for 1 (ten shots, the fade 10 ticks after each), 2026-12-28 for the others (four fights, every call recorded, #2102); `audio::Effect::rifle_<entry>` |
| 12, 15, 1, 23, 9, 14, 11, 22, 19, 2, 21, 13 | beam weapons 1 to 12 in this order when they fire on the tactical screen; 5 the weapons 27, 40 and 43, 18 the stored energy (number 46); each fades at the end of its beam ([tactical-animations](tactical-animations.md)) | *verified* (the original's own code) |
| 32 | missile launch, at four speeds by weapon (the hit of a bomb is 24, above) | *verified* (#252) |
| 61, 60, 59 | launch of the weapons 18, 19 and 20 | *verified* (#252) |
| 4 | the field of special 0x13 catches missiles | *verified* (#252) |
| 47 + 8, 25 + 8, 20 | blasts: a destroyed drive, a ship that destroys itself, the weapons 13, 36 and 44 | *verified* (#252); self-destruction *static* |
| 31 | ship engine start; on the ground combat screen the engine of a walking tank, fades when it stops | *verified* for ships ([tactical-animations](tactical-animations.md)), 2026-12-28 for the tank (22 calls in one fight) |
| 55 | teleporting ship | *verified* ([tactical-animations](tactical-animations.md)) |
| 67 | the box after a raid and after a boarding, fades when it closes | *verified* ([tactical-boarding](tactical-boarding.md)) |
| 52 | retreating ship, once for each | *verified* 2026-12-24 (#291) |
| 58, 57 | colony landing screen: 58 the two landers' descent (frames 1 and 2), 57 each touchdown (frames 57, 62; the descent voice fades first) | 58 *verified* 2026-12-28 (two calls 6 ticks apart, #2102), 57 *static* (#205: the click ended the scene before); `audio::Effect::colony_landing` / `colony_touchdown` |
| 10; 11 and 3; 27 and 68 | the holding field, the black hole and the cloak; the gyro; the web | *verified*, table "Weapon, pictures, sounds" in [tactical-animations](tactical-animations.md) |

Entries in `audio::Effect` are the ones with a known role. A sound is **not** tied to a language: all five 1.31
installs hold the same 68 entries.

### The fields of the main screens and their sounds

*Verified* 2026-12-26 (English 1.31, five saves): read from the table of the click fields ([`input-fields.md`](input-fields.md)), whose records hold the key at +0x34 and the sound at +0x35. Many clicks recorded the same
day agree. Our program plays the same (`Screen::click_sound`), in both modes; `tests/app/clicks_data_test.cpp` compares field by field (#1419, #1422). What only the Remake has sounds like its neighbours, also the strip that hangs on the fleet panel or the star box (#1559).

| Screen | 40 (button) | 41 (field) | none |
|---|---|---|---|
| Galaxy map | TURN, both zoom buttons, the six buttons of the bottom bar | GAME, the five value boxes; stars and fleets | the rest of the map |
| Colonies list | the scroll arrows, RETURN | the seven sort buttons | every cell of the rows (names, colonists, building, BUY), the scroll bar, the small map |
| Planets list | the scroll arrows, RETURN | the three sort buttons, the five filters, the button for a colony ship, the rows, the stars of the small map | the scroll bar |
| Fleets | the arrows of the map, LEADERS, RETURN; ALL while orders are given to an own fleet, SCRAP with a marked ship | RELOCATE, the two filters, ships of an own fleet, stars, fleets | dim buttons, the scroll arrows of a fleet that fits the grid, another empire's ships, the rest (*verified* 2026-12-28, #1976) |
| Leaders | the arrows of the system and of the ships, RETURN | POOL, DISMISS (HIRE was not lit), the two tabs in every mode (a click there while hiring only sounds), the leaders, planets, ships and stars | the rest |
| Races | RETURN, AUDIENCE, DECLARE WAR, REPORT, IGNORE | the three spy modes of each empire | panels, spies, moods; every panel while an empire is chosen |
| Race report | RETURN, the four tabs, an arrow with another page | - | the lines of the list |
| Information | RETURN, the four graphs of the history, the four tabs of the technologies, an arrow with another page | the five choices at the left | the lines of the lists |
| Colony | RETURN, LEADERS, CHANGE, BUY | the switch of the auto build | colonists, buildings, planets, the lists at the left, the rest |
| Build screen | CANCEL, OK, REFIT, DESIGN, REPEAT | the switch of the auto build, the seven rows of the queue, the lines of both lists | the rest |
| Fleet panel | ALL, CLOSE and the button for settling | ships | the title, the rest of the panel |
| Tax rate | ACCEPT | the six rates (*verified* 2026-12-28) | the rest |
| Star box | CLOSE | planets and the fleet pictures; in an unexplored system one small field where a planet lies | belts, gates, the title, the rest of the box |

| GAME menu, page of the settings (*verified* 2026-12-28, #1976) | the box of each switch, 23 x 13; ACCEPT | the text beside it, 195 x 13; beside the page | between two lines, the rest of the page |
| Battle (*verified* 2026-12-28, #1976) | the seven buttons, the two of the options panel | the two tabs, the eight lines of the weapons, the portrait, the switches of the options panel | the map, the radar, the rest; everything while AUTO plays |

With a star box or the fleet panel open the map keeps its own fields beside the box, with the same sounds: TURN, zoom and the bottom bar 40 (COLONIES also clicked, with both boxes), a star 41 and empty
space silent (both clicked beside the star box; *verified* 2026-12-26). The sound of a star or a fleet comes from the map's own code (0x82D69, 0x82C9E), since the map is one field without a sound.
The main menu, a new game and a talk (*verified* 2026-12-27, English 1.31, read the same way, #1827):

| Screen | 40 (button) | 41 (field) | none |
|---|---|---|---|
| Main menu | - | the five lines | the rest |
| Options of a new game | CANCEL, ACCEPT | the three switches | the five pictures and their plates |
| Choice of the race, choice of a picture | the buttons | - | the rest |
| Race sheet | clear, ACCEPT | every option; any click on the box that refuses | the name |
| Name of the ruler, name of a star | ACCEPT | the text field | beside them |
| Banner | - | the eight banners | the rest |
| Talk | the lines that can be chosen | - | dim lines, the room, clicks that end a sentence |

**A click sounds when the button is let go**, never at the press (*verified* 2026-12-27, every call of the sound routine recorded, 20 presses held for a second): for what lies under the pointer then. Pressed on COLONIES
and let go beside it: silent; the other way round: 40. The same for a sort button, RETURN, a fleet, a star, and a ship of the fleet panel, which is marked at the press and still sounds at the release. Moving the
panel by its title is silent. Classic does the same, the Remake sounds at the press (`app::ClickSounds`).

**A key that presses a field sounds as the field** (*verified* 2026-12-27): N in the main menu 41; on the map G 41 and T, C, P, F, L, R, I, `+`, `-` 40; the letters of the GAME menu and of the race sheet 40. Escape sounds where it is the key
of a button (RETURN, CLOSE, CANCEL: 40; the banners and the GAME menu's pages: 41) and is silent on the colonies list and in the options and the choice of the race. Enter sounds as the field under the pointer. **A field that is not there has no key, and no sound**: the four buttons of the races
screen while nobody is known, SCRAP (`S`, 40) without a marked ship, the arrows of a fleet (`+` `-`, 40) that fits the grid, POOL and DISMISS (`P` `D`, 41) without a leader on the page or while hiring, HIRE (`H`, 40) without an offer, CANCEL (`X`, 40)
outside hiring; the button for an outpost ship (`O`, 41) comes when the fields are made anew. The two tabs of the leaders (`S` `C`, 41) and the arrows `,` `.` (40) keep their fields in every mode (all *verified* 2026-12-28). A box that is one field over the
whole screen (help, notices, the summary of the command points) has 41 for a click and Escape; the freighter box 40 for `+` `-` and Escape, the race report 40 for Escape, an officer's offer 40 for its four letters,
the build screen 40 for `R` `D` `E`, none for `<` `>` `B` and Escape. The letters with 41 are those of the fields with 41 above (sort buttons, filters,
tabs, the switch of the auto build), YES and NO of a question and the tax rates. Classic does the same (`ui::original_key_sound`), the Remake's keys are silent.
*Verified* 2026-12-28 (#1976): the ship design 40 for `L` `B` and Escape, in the box of a weapon 40 for `A` and Escape, 41 for `B` `M` `O` `S`, in the box of the systems 40 for Escape; the page of the settings 40 for `A`, 41 for
Escape; a battle 40 for `A` `S` `B` `R` `W` `D` `O` and for Escape with the options panel open, 41 for `C`. The hidden fields of `T` and `Z` in a battle and of `<` `>` `B` in the build screen get no sound of their own: they keep the
byte of the field that stood in that record before (40 in a fresh battle, 41 after the options panel; 0, later 41 in the build screen). Classic plays 40 for `T` and `Z` and none in the build screen.

## Voices

There are no spoken lines: SOUND.LBX holds only effects, the streamed archives only music, and no other routine loads a
sound archive (*static*). The speech of the game lives in the video clips (played with the clip's own sound by the video
player, volume setting "effects"). The comfort setting `voice_volume` therefore stays without effect until a voice
source exists.

## The remake

- `audio::GameAudio` decides, `audio::AudioBackend` plays: `GameSound` (app) loads the entry from the player's data
  (`STREAM`, `STREAMHD`, `SOUND` archives; a missing archive or entry only logs at debug level), feeds a
  `VolumeSink` per voice and keeps the music a minute ahead (it goes on while the window is dragged; the volume is the device's own, so it changes at once). Effects take a free voice first.
- Voices (#1876): Classic has four, each a stream with the default device for itself, and cuts the next in turn when all sound. The Remake has 32 on one device
  (`platform::SoundOutput`) and cuts the one that has sounded longest. SDL adds them up, and `audio::Limiter` in front of the card makes the sum quieter before it would be cut
  off: it looks 5 ms ahead, is back after about a tenth of a second, and lets everything that is not too loud pass unchanged. It is the sound thread's alone: no lock, no memory, no log.
- A sound has ended when `AudioSink::queued_bytes()` is 0: the background music after a jingle, the next free voice and the clock of a film wait for that. The sound library keeps
  the last seven frames of a sound back while it converts the rate, so `platform::AudioStream` asks whether it still has something to give (#1646, measured with its silent driver).
- A screen gives its sounds as `audio::EffectOrder`: play, fade the newest one of an entry (over half a second), stop all.
- The choice among several tracks comes from the clock, as in the original; runs by a machine always take the same. A sound device that is plugged in later
  starts the music that could not start before.
- Linux: a sound server that restarts leaves SDL with a dead connection, and SDL does not connect again. `SoundWatch` notices it (sound that
  lies in a queue and does not get less for 3 seconds in which the program ran, or a device that has gone). SDL waits without an end for a server that
  hangs, so a second process tries it first (`SoundTrial`, `openmoo2 --sound-check KIND`, 3 seconds). Only when a sound opens there, `GameSound` ends the connection of
  all streams, begins a new one and plays the music on where it was; else it asks again, more and more seldom, and opens nothing meanwhile (#1579).
  SDL does not say whether the server ended or a device was pulled out, so each device that goes away, also one the game does not use, leads to
  one new connection: running effects end, the music has a short gap.
- A change of the music (`app::GameSound`, #1674, both modes): the running track goes down in steps of 30 percent, then the next one comes up in steps of 30; before
  a film and where a screen has no music it goes down in steps of 25. A step lasts a tick of the 18.2 Hz timer, as in the original
  ("How the music fades"), nothing waits for it. The original goes down in steps of 1 before background and battle music while the game stands still; here that is the same short way.
- Volumes: the music sink follows `music_volume`, an effect voice `effects_volume` or, in the Remake, `clicks_volume` when it plays entry 40 or 41 (#1873), all live from the
  settings screen. Music volume 0 = off (the original's 5 % cut-off is not copied; the request is remembered and
  applied when the volume rises).
- `--mute`, headless runs and the tests' `OPENMOO2_MUTE` use silent sinks; the music clock is simulated from the
  screen ticks so that a one-shot track still ends and its follow-up starts. Every decision is logged at info level
  (`audio` module: `music: cue ... -> track N`, `effect: ... (entry N)`), which is what headless checks read.
- Screens choose the music by their name (`audio::cue_for_screen`); popups keep the current music. A screen that is in front only until its next clock tick counts too
  (`app::tick_screens`, `GameAudio::pass_screen`): the window that opens right after a battle, a landing, a talk or the invaders' room has the background music, as in the original. The diplomacy screen
  gives the other empire's theme through `ui::Screen::music_theme`. A left click on any screen except a video plays the
  field click (entry 41) unless the screen says otherwise (`Screen::click_sound`: silent and button fields). In the Remake the tutorial question blocks
  the menu's clicks. Presses ignored to give the player time to read a window or question are silent.
- The Remake plays entry 51 after a single turn or the turn that stops a run. See [sound in the Remake](../design/sound.md) for the differences from Classic.
- Not done yet: the sounds of single fields on the screens without an own `click_sound`, the combat effects of
  missiles, fighters, explosions and boarding, loading the archives lazily by entry (an archive is read whole on first use: about
  29 MB for the first music, 22 MB for the HD tracks).
