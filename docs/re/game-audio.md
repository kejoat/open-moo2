# In-game music and sound effects

Status 2026-12-17 (issue #206). Formats: [`formats/lbx-sound.md`](formats/lbx-sound.md). Own wording, no audio data.
Marks: **verified** = observed in the running original 1.31 (English install, headless DOSBox, memory read over the
REST API); **static** = read from the disassembly (call sites, constants), not yet observed running; **hypothesis** =
guess from names of the calling routines or from the pattern. Code: `src/audio/` (decisions), `src/app/src/game_sound.*`
(playback), tests `tests/audio/game_audio_test.cpp`.

## The original's music player

One music routine takes a track number and a follow-up code. Tracks 1-100 are entries of the streamed archive,
101 and up are entry `track - 100` of the HD streamed archive (*static*, also [`lbx-sound.md`](formats/lbx-sound.md)).

- Track state (data): current track number (0xFFFF = none), requested track, follow-up code and a small state machine
  (*static*). When the requested track differs from the one playing, the old one fades out (a 30 unit fade), the new
  one starts. Follow-up code **-1** = the track loops; **-2** = the track plays once, then a random background track
  (1 + random 3) starts; any other value = a second track that starts when the first ended (unused by the call sites
  seen).
- **Background music** (separate routine): fades out, picks a random track 1-3 of the streamed archive, loops it. It is
  not restarted when a background track (1-3) is already playing (*static*). **Verified** 2026-12-17: at the main menu
  the current-track variable holds 3 (the choice is random per start; an earlier run showed 2).
- **Combat music**: random track 4-6, looped (*static*).
- **Stop**: fade out and clear the track variable (used when the music is switched off).
- **Music on/off**: the options hold a music volume 0..155 (stored as 0..100 % after scaling) and an on/off flag; a
  value of **5 % or less is off** (music stopped, flag cleared); above 5 % the music starts if it was off and the
  volume is applied (*static*; defaults after a fresh start **verified**: music flag 1, volume 50, effects flag 1,
  volume 50 on the 0..100 scale). The effects have the same pair (volume <= 5 = off).

## Which music plays where

| Situation | Track | Loop | After | Mark |
|---|---|---|---|---|
| Start of the program, main menu, new-game screens, galaxy map, colony, lists: the everyday screens | random 1-3 | yes | - | *static*, main menu **verified** |
| After every video clip (intro, ending, the small films of events) | background (random 1-3) | yes | - | **verified** 2026-12-24 with the original's own routine in the emulator (0x14DF7: music faded at 0x14E14, stopped at 0x14E8F, background at 0x1505D; 0xC65E3 plays its film through it); before, *static* 2026-12-17: the video player stops the music first and, as its last step, resets the track variable and starts the random background track (its last calls are the background routine); so the score screen and hall of fame after the ending clips play background music; the remake follows (the chain of the end screens reports the running stage's name, `score` and `hall-of-fame` ask for background) |
| Tactical combat | random 4-6 | yes | background again on leaving | *static* |
| Ship design screen | 8 | yes | background | *static* |
| Ground combat (an invasion) | 10 | yes | background | *static*; `cue_for_screen("ground-combat")` (#229) |
| Technology / science screen (tech chosen, tech stolen or captured); the advisor dialog that asks for new research, not the research box over the map (#253) | HD 17 (117) | no | random background | *static* |
| Random event screen | HD 18 (118) | yes | background after | *static* |
| Galactic council screen | HD 19 (119) | yes | background after | *static* |
| Antaran room screen | HD 20 (120) | yes | background after | **verified** 2026-12-24 with the original's own routine in the emulator (0x14AAC: track 120, looped, at 0x14AE9; background at 0x14BC9) |
| Diplomacy screen | HD 1-16: theme of the other empire | yes | background after | *static* |

Diplomacy theme (*static*): when a diplomacy session is prepared the game stores `race index + 1` of the other empire
(HD tracks 1-13 for the 13 standard races) and a random generic theme `13 + random(3)` (HD 14-16, hypothesis: the
random value is 1..3). Which of the two plays is chosen by a flag of the contact (hypothesis: the generic one for an
empire without a standard race). The theme starts when the diplomacy screen draws its first frame and is the same for
the whole conversation; leaving the screen starts background music again.

The council screen asks for its cue (`council`, HD 19), the room of the invaders for `antaran_room` (HD 20); the everyday
screens bring the background music back after them. The small films of events are silent like the full-screen clips (#793, #794).
When a film ends the background music starts again at once, also under a box that asks for no music of its own (the reward
of the beaten guardian); the remake does the same with the first screen after the film (`GameAudio::follow_screen`, #872).

## Sound effects

One play routine takes the SOUND archive **entry number** and starts the whole WAV on a free voice of the sound
library; the library keeps a 33 slot cache of read entries (*verified* 2026-12-13, see lbx-sound.md). The game-level
wrapper skips the sound when the effects flag is off. The field system plays a sound whenever a screen field is
clicked: every field record carries its own sound number, given when the field is created (*static*; of the field
creation calls with a constant: 41 on about 100 of them (area fields), 40 on the button fields, 0 = none on about 60).

| Entry | Role | Mark |
|---|---|---|
| 41 | default field click; also selecting a ship or a star on the galaxy map | *static* |
| 40 | button field click | *static* |
| 51 | *hypothesis* once: start of a turn. **Not played** at the end of a turn, with one, two or three humans, nor when a battle report or a colony screen opens (*verified* 2026-12-24: every call of the play routines recorded); where it is used is open. The Remake plays it at the end of a turn, Classic does not | see left |
| 53, 54 | the opening of the main menu: 53 while the monitor moves in, 54 when it stops or is skipped ([`new-game.md`](new-game.md)) | *static* |
| 24, 29, 30 + 43 | a ship breaks up: hull class + rnd(3) - 1 picks one ([tactical-animations](tactical-animations.md)); 24 also the bomb drop and its hits | *verified* (the original's own code, #252) |
| 62, 63, 64, 65, 66 | a monster of the sides 14, 10, 13, 12 and 11 breaks up | *verified* for 10, 12 and 14, the others *static* (#252) |
| 38 (and 42) | beam or missile hits a shield (42 when a flag is set), 2500 samples a second slower for each hull class; 38 also a hit on a reflecting defence | *verified* (#252); 42 *static* |
| 28, 29 | a beam hits a missile or fighter stack (28) or a ship behind its shield (29); 28 also a hit on the ground combat screen, 30 there a lost tank | *static* |
| 1, 9, 12, 13, 19 | ground combat screen: the rifles of the technologies 101, 73, 145, 138, 128; each fades ten passes after its shot began (0x112C96, 10 timer ticks) | *static* (#229); `audio::Effect::rifle_<entry>` |
| 12, 15, 1, 23, 9, 14, 11, 22, 19, 2, 21, 13 | beam weapons 1 to 12 in this order when they fire on the tactical screen; 5 the weapons 27, 40 and 43, 18 the stored energy (number 46); each fades at the end of its beam ([tactical-animations](tactical-animations.md)) | *verified* (the original's own code) |
| 32 | missile launch, at four speeds by weapon; also bomb hit | *verified* (#252); bomb *static* |
| 61, 60, 59 | launch of the weapons 18, 19 and 20 | *verified* (#252) |
| 4 | the field of special 0x13 catches missiles | *verified* (#252) |
| 47 + 8, 25 + 8, 20 | blasts: a destroyed drive, a ship that destroys itself, the weapons 13, 36 and 44 | *verified* (#252); self-destruction *static* |
| 31 | ship engine start; on the ground combat screen the engine of a walking tank, fades when it stops | *static* |
| 55 | teleporting ship | *static* |
| 67 | boarding / capture resolution | *static* |
| 52 | retreating ship, once for each | *verified* 2026-12-24 (#291) |
| 58, 57 | colony landing screen: 58 the two landers' descent (frames 1 and 2), 57 each touchdown (frames 57, 62; the descent voice fades first) | *static* (#205); `audio::Effect::colony_landing` / `colony_touchdown` |
| 3, 10, 11, 27, 68 | special combat effects (some different ship specials) | *static*, per-special mapping not worked out |

Entries in `audio::Effect` are the ones with a known role. A sound is **not** tied to a language: all five 1.31
installs hold the same 68 entries.

## Voices

There are no spoken lines: SOUND.LBX holds only effects, the streamed archives only music, and no other routine loads a
sound archive (*static*). The speech of the game lives in the video clips (played with the clip's own sound by the video
player, volume setting "effects"). The comfort setting `voice_volume` therefore stays without effect until a voice
source exists.

## The remake

- `audio::GameAudio` decides, `audio::AudioBackend` plays: `GameSound` (app) loads the entry from the player's data
  (`STREAM`, `STREAMHD`, `SOUND` archives; a missing archive or entry only logs at debug level), feeds a
  `VolumeSink` per voice and keeps the music one second ahead; four effect voices, a free one is taken first.
- A screen gives its sounds as `audio::EffectOrder`: play, fade the newest one of an entry (over half a second), stop all.
- Volumes: the music sink follows `music_volume`, the four effect sinks follow `effects_volume`, both live from the
  settings screen. Music volume 0 = off (the original's 5 % cut-off is not copied; the request is remembered and
  applied when the volume rises).
- `--mute`, headless runs and the tests' `OPENMOO2_MUTE` use silent sinks; the music clock is simulated from the
  screen ticks so that a one-shot track still ends and its follow-up starts. Every decision is logged at info level
  (`audio` module: `music: cue ... -> track N`, `effect: ... (entry N)`), which is what headless checks read.
- Screens choose the music by their name (`audio::cue_for_screen`); popups keep the current music; the diplomacy screen
  gives the other empire's theme through `ui::Screen::music_theme`. A left click on any screen except a video plays the
  field click (entry 41); ending a turn plays entry 51 in the Remake only.
- Classic and Remake alike. Not done yet: per-field sounds (only the default click), the combat effects of
  missiles, fighters, explosions and boarding, loading the archives lazily by entry (an archive is read whole on first use: about
  29 MB for the first music, 22 MB for the HD tracks).
