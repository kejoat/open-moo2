# The sound of the Remake

Status 2026-12-28 (#1873, #1874, #1876, #1878, #1879, #1880). What the original does: [`../re/game-audio.md`](../re/game-audio.md); the settings: [`settings.md`](settings.md);
the page Sound: [`menus.md`](menus.md). Classic sounds as before in everything below.

## Who does what

| Part | Task |
|---|---|
| `audio::GameAudio` | decides which track and which effect; knows no sound card |
| `audio::AudioBackend`, in the program `app::GameSound` | loads the player's own data, voices, fades, volumes, silence in the background |
| `app::SoundSystem` (`sound_of_player`) | what differs between the modes: where a stream comes from, how many voices |
| `audio::AudioSink`: `platform::AudioStream`, `NullSink` | one stream of samples |
| `platform::SoundOutput` | the one device of the Remake; `audio::Limiter` works on the finished mix |
| `platform::SpatialMixer` | OpenAL Soft: the sounds with a place, as one more stream of that device |
| `audio::RearMusic` | the soft copy of the music for the speakers behind |

## Volumes

What is heard = the volume of the kind (music, effects, clicks, films) within the volume of everything (`Volumes::within`). Clicks are the entries 40 and 41
(`group_of_entry`). Clicks and films stand on `auto` until the player sets them: as loud as the effects, which held all three before. So an old file sounds as it did.

## When effects sound (#2670 to #2673)

- A press during the short wait for a new window is silent. So is a second click that would answer a question opened by the first.
  At the [tutorial question](tutorial.md#the-question-of-the-first-start-306-1068) only the box sounds, with the field click (41).
- A [run of turns](message-log.md#run-turns-294) skips the new turn sound (51) while it continues, so this call lowers the music only on the last turn if that option is on. One that a key stops between two turns
  sounds then (#2832).
- In a battle, a closing fade starts when the last picture ends, even if the ship waits for another order. A sound that has yet to start still waits for its picture.

## Places

Steps 1 to 4 of `spatial-sound.md`. An order of a sound (`EffectOrder`) says where in its scene it happens (`spot`): the muzzle, the ship, the target,
the planet, the soldier. `TacticalPlayer::place_sounds` works it out from the event of the battle; nothing goes back into the rules. When its picture is shown, the screen makes a `place`
of it: across from -100 (left edge) to 100 (right edge), and how far beyond an edge. So it counts from the middle of what is shown, in a wide window too. `audio::gains_at` makes the
loudness of the two sides: at the edge 60 percent of the way to one side, both together equally loud everywhere; beyond the edge quieter, half a picture away about 55 percent, never below 35.

- No place, so in the middle: clicks, boxes (raid, boarding), landings, music, films, and everything about a cloaked ship the player does not see.
- A stereo effect becomes one point. An effect exactly in the middle of the view sounds as loud as without a place.
- A beam that is thrown back sounds the other way round: the shot at the field, the hit at the ship that fired.
- A sound keeps the place where it began: the engine of a ship that crosses the screen does not move with it.
- Classic: `GameAudio` hands no place on, so its backend gets the same calls as before.

## The library

OpenAL Soft works out what a place does to a sound (#1878). It is a file of its own (`OpenAL32.dll`, `libopenal.so.1`), never linked: `spatial_library.cpp` loads it by its
full path when the settings of the Remake first ask for places, so never in the middle of a battle. Classic, `--mute` and runs without a window never load it (`SoundSystem::listen` is unset there).

- **One way for all sounds.** The voices, volumes, fades and the device stay ours. `AudioSink::open_at` opens a voice at a place; for `AudioStream` that is a source of
  the library instead of an SDL stream, with the same position, volume and end. The library gives 48,000 samples a second for two, six or eight channels into memory; they are one SDL
  stream of the Remake's device, so SDL fits them to the sound card, and the limiter comes after the sum. The library's own limiter is off.
- **Two speakers:** exactly the two sides of `audio::gains_at`; the mixer works out the angle and the loudness from which the library makes them. A test compares both.
- **Headphones** (`speakers = headphones`): `audio::head_place` gives the direction. The edge of the picture is 50 degrees to the side; far beyond it a sound goes on to at
  most 110, a little to the back. What is only above or below the picture stays in front.
  The head data weaken deep tones by 11 dB more than those of 500 Hz (measured, below 60 Hz). So the mixer lifts them again behind the library (`lift_deep`: up to 3.4 times below about 80 Hz), the same for both ears, so the
  direction stays (#2293). A battle is as loud as with two speakers within 1.5 dB, its tones below 500 Hz too; from 500 Hz on the head gives a sound a colour of its own, up to 3 dB. Measured with
  whole battles and with noise that has their tones (`tests/platform/tone_bands.hpp`): white noise is nearly all high and hid that the deep tones were missing.
- **A change** of the setting counts at once, also for what plays: the stream leaves the device for that moment, the music goes on.
- **No file, a broken or a wrong one:** one line in the log, `open_at` says no, and `audio::placed_sound` makes the two sides as in step 1. It is not tried again until the next start. The same when
  the loaded library refuses a sound or a change of the setting: what it plays ends, and the next sound gets our own two sides. It never comes from the current folder.
- **Nothing from outside** reaches it: our patch takes out its setting files, the environment and head data from folders. Files of strangers (mods, campaigns) get to it only as samples
  that our reader has checked, always as one channel of floating point; no script and no mod has a word for its settings.

The recipe and its three patches: `cmake/vcpkg-ports/openmoo2-openal`. Exchanging the file: [`../installation.md`](../installation.md#the-sound-library).

## More speakers

5.1 and 7.1 (#1879), Remake only.

- **How many there are, the system says.** `SDL_GetAudioDeviceFormat` gives the channels of the device: 8 and more = 7.1, 6 and 7 = 5.1, fewer = two speakers. `audio::listening_on` makes of the player's wish
  what is played: the choice goes before, but never more speakers than there are. So a PC with two speakers sounds as before, whatever the file says.
- **They can change while the game runs:** another device is the default, the player chooses another one, or sets it up anew in the system. On Windows SDL says so (`EventType::sound_speakers`), and
  `SoundOutput::look_at_speakers` fits the library and the music to it. On Linux SDL goes to another default device by itself, but opens it with the channels our streams have, and the sound servers agree to that: neither the
  number nor an event would tell (read in SDL 3.4.22). So `GameSound` looks once a second whether the default has another name, and `SoundOutput::move` opens it anew. Two devices with the same name are not told apart. What plays goes on.
- **Places:** `audio::ring_place`. The edges of the picture are 40 degrees to each side, so a little beside the front speakers; what is beyond the edge goes on to the sides, at most 110 degrees. As loud together as
  with two speakers within 1.5 dB.
- **The speaker for deep sounds** gets the part below 110 Hz of what blows up (`audio::is_blast`, `audio::deep_part`), through the library's effect for that speaker. The other speakers play the blast as
  before. Half as strong as the sound itself, because amplifiers play this channel 10 dB louder. Nothing else goes there. Without that effect in an exchanged library only this part is missing.
- **Music from behind** (`music_rear`, off at first): in front it stays sample for sample what it is; the speakers behind (with 7.1 also those beside) get a copy 8 dB softer, 15 ms later and
  without the high treble, so the music still seems to stand in front. The queue of the track stays in stereo; the copy is made in the sound thread (`RearStream`), so a minute of music takes no more memory.
- Without it music, and always films, clicks and all sounds without a place, come from the two speakers in front: SDL leaves the others silent.
- 6 channels on a card with 8 (the player chose 5.1): SDL gives them to the front, the middle, the deep one and those behind.

## Rooms

The echo of the room (#1880, `room_sound`), Remake only, off at first.

| Room | Screens | Echo |
|---|---|---|
| bridge | battles, the map, the lists, everything with the music of those | 0.6 s, bright |
| hall | council, talks, the room of the invaders | 2.4 s, dark |
| planet | landings, battles on the ground | 1.3 s, faint, late and dull: open air |
| none | films | - |

- `audio::room_of_screen` decides, `GameAudio` tells the backend when the room changes; a box over a screen leaves it as it is. `audio::shape_of` holds the values, our own. Subtle is 0.4 of full.
- **Deep tones hardly come back** (a fifth below 100 Hz, `RoomShape::bass`): the first walls of the library's echo answer them in step with the sound on the right and against it on the left, so a whole battle leaned to the
  right by 2.5 dB (#2294). Now both sides change alike within half a dB.
- **What has an echo** (`audio::echoes`): effects everywhere. Clicks only in the hall: there is hardly another sound there, and on the bridge every click would ring. Music and films never.
- **The sound itself does not change.** A sound with a place goes to the library anyway and is sent to the room as well. One without a place (a click, the landers) plays in its own stream as always, and a voice of the
  library that is silent itself gives only its echo (`Voice::play_echo`). So there is an echo with `sound_places` off, too.
- **From room to room:** every room has an echo of its own, made when it is first entered. A sound keeps the room in which it began, and its echo dies away while the next one begins. One echo for all rooms, changed each time, cracked when
  two changes came within a moment (measured). An echo serves all sounds in it, so 32 of them cost little more than one.
- Two repairs that the project made after 1.25.2 are in our build (`rooms-with-headphones.patch`): a wrong filter (#1350) and a wrong direction of the head data (#1359), both with headphones. A third one (#1349, the loudness of an echo that is
  changed while it rings) is left out:
  we do that only when the player changes the setting between Subtle and Full, and the echo that rings at that moment may keep its loudness.
- **In the background** (`background_mute`) the whole stream of the library goes down with everything else, so what still rings is silent, too.
- A box that opens over a screen after a talk or a film has the room of that screen, as with the music.
- Without the library, or with an exchanged one that cannot do it, there is no echo; all sounds play as before.

## The mix

SDL adds the streams of the one device one after the other and cuts the sum off at full scale after each of them (read in SDL 3.4.22, and seen in the test). So every stream
of `SoundOutput` is 64 times quieter there, and the finished sum is made 64 times louder before `audio::Limiter` looks at it: 33 loud sounds have room, and as 64 is a power of two nothing is rounded.

## Own music and sounds

Files of mods and of the player can take the place of a piece or a sound: [`own-sounds.md`](own-sounds.md).

## The device

The Remake plays on the device the player has chosen by its name (`sound_device`). SDL moves only what stands on the default device by itself, so `GameSound` asks
`SoundOutput::move` when a device came or went: the streams go to the device that counts now, with all that is queued in them. A missing one is the default until it is
back. Where nothing can be opened, the streams are closed, the time of the track goes on in silence, and it is heard again when a device comes; a film takes its sound up
again the same way (`VideoPlayer::sound_device_came`). On Linux a device that goes leads to a new connection (`SoundWatch`), which opens the right one. Music that finds no device as the game starts, because the sound server
starts late, asks for the server in the same way (#2166); the tries are then at most 10 s apart, for clicks and effects wait for them, too. While a connection counts as dead nothing is asked of the device: rooms, speakers and files that changed count with the new one (#2170).

## Another piece

In the Remake, Next piece of music and the screens choose only among pieces that the player's data can play; without another one the running piece goes on (#2168).
Classic chooses as before and stays silent where its choice is missing. In the Remake a volume that is turned down while a piece
fades out is heard at once (#2167). The way to silence in the background goes by the time also
without music (#2169).

## Less hiss

`audio::CleanSound` makes 48,000 floating point samples a second out of the 8 bit ones, in memory only; no file is written. A band-limited filter (48 samples wide, passes 46 percent of
the old rate) works out what lies between two samples, so no mirrored treble is added. Then the part above 3,500 Hz is turned down to a quarter while it is no stronger than what the
rounding to 8 bits alone makes; from about one and a half steps of 8 bits on it passes whole. The music is worked out while it plays, a quarter of a second at each pass, a loop without a seam;
an effect once for each speed at which it is played. The sound is not later than before.

## The sound thread

Three things of ours run there, called by SDL: `audio::Limiter::process` with the finished mix, and before it `SpatialMixer::render` for the sounds with a place and `audio::RearMusic::process`. None takes a lock that waits, asks for
memory or writes a log; for the library a test counts it (`tests/platform/sound_thread`). SDL puts the samples of the second one into the queue of its stream, as it does with all others. Its state belongs to that thread
as long as the device is open; SDL waits for the end of the call before it closes the device.

## Tests

Nothing is heard: sinks that record, SDL's silent driver, and for the finished mix SDL's driver that writes into a file (`tests/platform/sound_output_test.cpp`).
