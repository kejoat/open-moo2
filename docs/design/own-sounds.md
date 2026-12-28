# Own music and sounds (issue #1883)

Status 2026-12-28: WAV files of mods and of the player in place of the game's music and sounds. Remake only; Classic looks into no folder. OGG and FLAC are
decided (S171) and not built yet: "Where FLAC and OGG come in" below. For authors and players: [`../modding/sounds.md`](../modding/sounds.md). The rest of the sound: [`sound.md`](sound.md).

## Who does what

| Part | Task |
|---|---|
| `formats/own_sound.*` | our own name for each of the 28 pieces and 51 sounds, with one line in both languages; `read_wav_shape` reads the heads of a WAV file and says where the samples lie |
| `package::Archive::look_into`, `place`, `open_packed` | a file of a mod to look into while the mod is read, and again later without the mod in memory |
| `mods::Mod::sounds` | the files that count, each checked while the mod is read; a bad one is a mistake as a wrong number is, one with an unknown name only a note |
| `app/own_sounds.*` | the list that counts: the switched-on mods in their order, then `own-sounds/music` and `own-sounds/sounds` beside the folder of the saves. The folder in between is ours alone: beside a save folder of the player's choice, `music` could be his collection, and Windows does not tell `Music` from it |
| `audio::OwnSound`, `audio::gain_for` | samples as floating point, loudness |
| `app::GameSound` | plays them: `find_track` and `own_effect` ask the list first |

The names are a promise to authors: a name never changes its meaning, new ones may come. The numbers of tracks and entries stay inside the program.

## How they are played

- **In the program's own thread.** The thread of the sound only gets finished samples from SDL's queue; it never reads or converts a file.
- **Music from the disk, piece by piece:** two seconds at each pass until a minute lies in the queue, as for the game's own music. That needs samples that lie in the file as they are:
  a file in a folder, or an entry of a zip archive that is only stored, as `mod pack` writes it.
- **An entry that another program has packed** is unpacked when the piece begins, for 6 ms at each pass (`formats::EntrySource`, `GameSound::prepare_own`). Until it is there and its check sum is
  right, the piece is silent and its way up waits. Unpacked pieces stay in memory, 64 MB in all, so it is done once. One that is left before it is ready is let go, for its file is open that long.
- **Sounds** are read whole when they are first needed (at most 15 seconds) and kept, 32 MB for all of them together. Packed ones are made ready beforehand, at the same 6 ms; one that is played earlier
  sounds as the game's own that time.
- **The look at the mods** reads no more of a sound than its head, and nothing of a mod that is switched off but its `mod.json`. The window Mods looks at the heads of those that are off
  (`ModLook::heads`) and works out their check numbers while it is open; a mod is read to its end before it is switched on. What was read of an archive is kept while its size and time stay
  (`read_file` in `app/src/mod_choice.cpp`), so the window Mods and a new game do not read all of them again. `mod check` looks at every byte.
- **Speed:** the stream is opened with the rate of the file. An effect that the game plays lower or higher is so by the same share of its rate.
- **Place:** in a battle an effect of a file comes from where it happens, by the same rule as the game's own (#1979): two channels become one there. Music and clicks have no place.
- **Loudness:** every file is heard once from its beginning to its end before it is played, in parts of 50 ms, for 6 ms at each pass (`OwnSound::prepare`), while the piece before it goes down. Parts below
  a tenth of the strongest one's power do not count, and the mean of the rest is the loudness. The factor makes it that of the sound it replaces, at most 2. So a piece is as loud at one start as at
  the next, and a short loud place cannot hide. What was measured is kept for the run. A CD piece of ten minutes takes about a second, once. What gets louder than full scale is held by the
  limiter of the mix.
- **Fades, loops, steps back, silence in the background, change of the device** are the same code as for the game's own tracks: a track is counted in bytes, whoever holds them.
- "Less hiss" is only for the game's own 8 bit sounds.
- The list is made at the start, when the window Mods closes, and when the switch `own_sounds` changes. A piece that plays and now has another file changes to it with the usual fade.

## Files from outside

| Check | Limit |
|---|---|
| content | RIFF WAVE, PCM (also in the longer form), 8 or 16 bit, 1 or 2 channels, 8,000 to 48,000 Hz, whatever its ending says |
| whole | the samples lie wholly in the file, the size of a frame fits the form; a file that ends too early is refused, never played in part |
| length | music 1 to 600 seconds, sounds up to 15 |
| parts of the file | at most 1000 are looked at, and the sound begins within the first 1 MiB |
| in a mod | the limits of the package: 32 MiB for a piece of music, 4 for a sound, 64 for the mod. The check sum of a packed one counts before it is played; that of a stored one only in `mod check` |
| folder | the first 1000 entries |
| later | the head is read again each time a file is opened, because it may have changed since |

What fails leaves the game's own sound: with a line in the small log, and for the first one of a run a box with the reason and what helps. If a file vanishes while it plays (a drive
that is pulled out), the game's own piece begins. A file that another
program holds is waited for, one second for all of them together, then looked for again every ten seconds without waiting ([`held-files.md`](held-files.md)). So is a file
of the player that was written less than ten seconds ago and is not whole. A file or mod that was replaced since the look is never called damaged.

Tests: `tests/formats/own_sound_test.cpp`, `tests/audio/own_sound_test.cpp`, `tests/app/own_sounds_test.cpp`; fuzz target `fuzz_sound` with seeds of our own making
(`tests/fuzz/make_sound_seeds.py`). All tones are made by the tests.

## Where FLAC and OGG come in

The libraries belong into `formats`, privately, as Wuffs does. These places know today that a sound is a WAV file:

| Place | What changes |
|---|---|
| `mods::mod_format()` in `mods/src/mod.cpp` | the places `sounds/` and `music/` allow `.wav` alone; each further ending is one more line |
| `sound_file()` in the same file | cuts the four letters of the ending off, asks `sound_place` for the name and `read_wav_shape` for the content. It has to choose by the content, and say which file counts when two have one name |
| `formats::read_wav_shape` | a reader for each format that gives rate, channels and frames from the head, with the same limits and `SoundFault` |
| `audio::OwnSound` (`open`, `read`) | the only one that opens and reads samples: `read(first, count)` gives any piece as floating point. It is read twice from its beginning to its end: once to measure it, in `prepare`, and once to play it, two seconds at each pass. Only a loop and a change of the device jump |
| `sounds_of_folder()` and `kOtherKinds` in `app/src/own_sounds.cpp` | the endings of the player's folders, and those that are told as "only WAV" |
| `sound_fault_text` in `app/src/file_notices.cpp`, the pages for authors | say WAV only |
| `track_size`, `track_frame` in `app/src/game_sound.hpp` | count a track in bytes of its WAV samples; a packed file has to give the number they would have |

Files are opened by `package::open_packed` alone, as a `formats::ByteSource`; a decoder reads through it and never from a path. The length has to be limited by what comes out, not by the size of
the file, and again while it is decoded: the head may lie. Everything runs in the program's own thread today, two seconds of sound at each pass; decoding must fit into that or get a thread of its own. `OwnSound::state` and
`prepare` are the way for work that takes longer: a decoder can use the same, and the piece waits in silence.
The fuzz target `fuzz_sound` goes through `OwnSound::open` and `read`, so it sees a new format as soon as they know it.

## Limits

- No points inside a file at which its loop begins: the whole piece repeats.
- The sound of the films cannot be replaced.
- More pieces than the game has cannot be added.
