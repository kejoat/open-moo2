# The sound of the Remake

Status 2026-12-28 (#1873, #1874, #1876). What the original does: [`../re/game-audio.md`](../re/game-audio.md); the settings: [`settings.md`](settings.md);
the page Sound: [`menus.md`](menus.md). Classic sounds as before in everything below.

## Who does what

| Part | Task |
|---|---|
| `audio::GameAudio` | decides which track and which effect; knows no sound card |
| `audio::AudioBackend`, in the program `app::GameSound` | loads the player's own data, voices, fades, volumes, silence in the background |
| `app::SoundSystem` (`sound_of_player`) | what differs between the modes: where a stream comes from, how many voices |
| `audio::AudioSink`: `platform::AudioStream`, `NullSink` | one stream of samples |
| `platform::SoundOutput` | the one device of the Remake; `audio::Limiter` works on the finished mix |

Another library for the sound is another `SoundSystem::stream` and a device of its own beside `SoundOutput`; the rest stays. It gets the place of an effect with
`AudioBackend::play_effect_at`.

## Volumes

What is heard = the volume of the kind (music, effects, clicks, films) within the volume of everything (`Volumes::within`). Clicks are the entries 40 and 41
(`group_of_entry`). Clicks and films stand on `auto` until the player sets them: as loud as the effects, which held all three before. So an old file sounds as it did.

## Places

Step 1 of `spatial-sound.md`, without a library. An order of a sound (`EffectOrder`) says where in its scene it happens (`spot`): the muzzle, the ship, the target,
the planet, the soldier. `TacticalPlayer::place_sounds` works it out from the event of the battle; nothing goes back into the rules. When its picture is shown, the screen makes a `place`
of it: across from -100 (left edge) to 100 (right edge), and how far beyond an edge. So it counts from the middle of what is shown, in a wide window too. `audio::gains_at` makes the
loudness of the two sides: at the edge 60 percent of the way to one side, both together equally loud everywhere; beyond the edge quieter, half a picture away about 55 percent, never below 35.

- No place, so in the middle: clicks, boxes (raid, boarding), landings, music, films, and everything about a cloaked ship the player does not see.
- A stereo effect becomes one point. An effect exactly in the middle of the view sounds as loud as without a place.
- A beam that is thrown back sounds the other way round: the shot at the field, the hit at the ship that fired.
- A sound keeps the place where it began: the engine of a ship that crosses the screen does not move with it.
- Classic: `GameAudio` hands no place on, so its backend gets the same calls as before.

## The mix

SDL adds the streams of the one device one after the other and cuts the sum off at full scale after each of them (read in SDL 3.4.22, and seen in the test). So every stream
of `SoundOutput` is 64 times quieter there, and the finished sum is made 64 times louder before `audio::Limiter` looks at it: 33 loud sounds have room, and as 64 is a power of two nothing is rounded.

## The device

The Remake plays on the device the player has chosen by its name (`sound_device`). SDL moves only what stands on the default device by itself, so `GameSound` asks
`SoundOutput::move` when a device came or went: the streams go to the device that counts now, with all that is queued in them. A missing one is the default until it is
back. Where nothing can be opened, the streams are closed, the time of the track goes on in silence, and it is heard again when a device comes; a film takes its sound up
again the same way (`VideoPlayer::sound_device_came`). On Linux a device that goes leads to a new connection (`SoundWatch`), which opens the right one.

## Less hiss

`audio::CleanSound` makes 48,000 floating point samples a second out of the 8 bit ones, in memory only; no file is written. A band-limited filter (48 samples wide, passes 46 percent of
the old rate) works out what lies between two samples, so no mirrored treble is added. Then the part above 3,500 Hz is turned down to a quarter while it is no stronger than what the
rounding to 8 bits alone makes; from about one and a half steps of 8 bits on it passes whole. The music is worked out while it plays, a quarter of a second at each pass, a loop without a seam;
an effect once for each speed at which it is played. The sound is not later than before.

## The sound thread

Only that and `audio::Limiter::process` run there, called by SDL with the finished mix. It takes no lock, allocates nothing and writes no log. Its state belongs to that thread
as long as the device is open; SDL waits for the end of the call before it closes the device.

## Tests

Nothing is heard: sinks that record, SDL's silent driver, and for the finished mix SDL's driver that writes into a file (`tests/platform/sound_output_test.cpp`).
