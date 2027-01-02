# Own music and sounds (issues #1883, #2091, #2123)

Status 2026-12-28: WAV, FLAC and OGG files of mods and of the player in place of the game's music and sounds (S171, S174). Remake only; Classic looks into no
folder. For authors and players: [`../modding/sounds.md`](../modding/sounds.md). The rest of the sound: [`sound.md`](sound.md).

## Who does what

| Part | Task |
|---|---|
| `formats/own_sound.*` | our own name for each of the 28 pieces and 51 sounds, with one line in both languages; `read_sound_shape` looks at the content, not at the ending: it reads the head of a WAV, FLAC or OGG file and says what it is and where the sound lies |
| `formats/sound_decoder.*`, `formats/src/flac_sound.cpp`, `ogg_sound.cpp`, `vorbis_reader.c` | the samples of a FLAC or OGG file from its beginning to its end, with the limits looked at after every piece |
| `package::Archive::look_into`, `place`, `open_packed` | a file of a mod to look into while the mod is read, and again later without the mod in memory |
| `mods::Mod::sounds` | the files that count, each checked while the mod is read; a bad one is a mistake as a wrong number is, one with an unknown name only a note |
| `app/own_sounds.*` | the list that counts: the switched-on mods in their order, then `own-sounds/music` and `own-sounds/sounds` beside the folder of the saves. The folder in between is ours alone: beside a save folder of the player's choice, `music` could be his collection, and Windows does not tell `Music` from it |
| `audio::OwnSound`, `audio::gain_for` | samples as floating point, whatever the file is; loudness; the look at a whole file that is decoded |
| `app::GameSound` | plays them: `find_track` and `own_effect` ask the list first |

The names are a promise to authors: a name never changes its meaning, new ones may come. The numbers of tracks and entries stay inside the program.

## How they are played

- **In the program's own thread.** The thread of the sound only gets finished samples from SDL's queue; it never reads or converts a file.
- **Music from the disk, piece by piece:** two seconds at each pass until a minute lies in the queue, as for the game's own music. That needs samples that lie in the file as they are:
  a file in a folder, or an entry of a zip archive that is only stored, as `mod pack` writes it.
- **An entry that another program has packed** is unpacked when the piece begins, for 6 ms at each pass (`formats::EntrySource`, `GameSound::prepare_own`). Until it is there and its check sum is
  right, the piece is silent and its way up waits. Unpacked pieces stay in memory, 64 MB in all, so it is done once. One that is left before it is ready is let go, for its file is open that long.
- **FLAC and OGG** are described below.
- **Sounds** are read whole when they are first needed (at most 15 seconds) and kept, 32 MB for all of them together. Packed ones, in an archive or as FLAC or OGG, are made ready beforehand, at the same 6 ms; one that is played earlier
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
- The list is made at the start, when the window Mods closes, when the switch `own_sounds` changes, and when the player opens the list of his files ([`own-files.md`](own-files.md)). A piece that plays and now has another file changes to it with the usual fade.

## Files from outside

| Check | Limit |
|---|---|
| content | RIFF WAVE, PCM (also in the longer form), 8 or 16 bit, FLAC, 8 to 24 bit, or OGG Vorbis; 1 or 2 channels, 8,000 to 48,000 Hz, whatever its ending says |
| whole | the samples lie wholly in the file, the size of a frame fits the form; a file that ends too early is refused, never played in part |
| length | music 1 to 600 seconds, sounds up to 15 |
| parts of the file | at most 1000 are looked at, and the sound begins within the first 1 MiB |
| in a mod | the limits of the package: 32 MiB for a piece of music, 4 for a sound, 64 for the mod. The check sum of a packed one counts before it is played; that of a stored one only in `mod check` |
| folder | the first 1000 entries |
| later | the head is read again each time a file is opened, because it may have changed since |

The window Mods names the sounds of a mod that were refused when they were read to their end in this run (`app::found_wrong`, #2605): a head may say nothing of the length.
What fails leaves the game's own sound: with a line in the small log, and for the first one of a run a box with the reason and what helps. If a file vanishes while it plays (a drive
that is pulled out), the game's own piece begins. A file that another
program holds is waited for, one second for all of them together, then looked for again every ten seconds without waiting ([`held-files.md`](held-files.md)). So is a file
of the player that was written less than ten seconds ago and is not whole. A file or mod that was replaced since the look is never called damaged.

Tests: `tests/formats/own_sound_test.cpp`, `tests/audio/own_sound_test.cpp`, `tests/app/own_sounds_test.cpp`; fuzz target `fuzz_sound` with seeds of our own making
(`tests/fuzz/make_sound_seeds.py`). All tones are made by the tests.

## How a FLAC file is played

**The library** is libFLAC 1.5.0 of the makers of the format (BSD licence), only its reader and unchanged. The recipe `cmake/vcpkg-ports/openmoo2-flac` puts ten of its source files in place and
`src/formats` compiles them, so the memory check and the fuzzer see every line. Not in it: the writer and the part that changes notes (both had open security notices in December 2026), Ogg, the code for
single processors, and every way to open a file: it gets bytes from us. We call seven of its functions and none that jumps.

**What reaches it:** our own code walks over the parts before the sound (`read_head`). The library gets the 34 bytes that say how the sound is packed, marked as the last part, and then the sound.
Pictures, notes and marks for jumps never reach it.

**One look at the whole, then forward only.** Nothing jumps inside a file, so:

| Question | Answer |
|---|---|
| Is it whole, how long, how loud? | The way through the whole file that measures the loudness of every own sound (`OwnSound::prepare`) answers all three. It is done once; the next start of the piece is immediate. Length and loudness are kept for the run |
| The loop | A new reader begins at the first sample while the last ones still lie in the queue. The piece is never in memory: at most one block of the file, some hundred kilobytes |
| Another device while it plays | The piece is decoded again up to the place that was heard, in the same steps of 6 ms, and is silent until then (`OwnSound::go_to`) |
| Effects | Decoded once, kept as samples like those of WAV files |

A decoded piece in memory was the other way: simpler, but ten minutes are up to 230 MB, twice that while two pieces overlap.

**Measured** (2026-12-28, the owner's PC, optimised build, 16 bit stereo, packed by the makers' own writer):

| Piece | The first look | At 60 pictures a second | Two seconds of sound, from the beginning |
|---|---|---|---|
| 3 minutes, 44,100 Hz, 20 MB | 0.3 seconds of work, 43 to 50 steps | silent for less than a second, once | 3 ms |
| 10 minutes, 48,000 Hz, 86 MB (only in the player's own folder) | 1.1 to 1.3 seconds, 176 to 189 steps | about 3 seconds, once | 4 ms |

**Limits while it is decoded** (`SoundDecoder::next`, for every packed kind): never more sound than the head says, never more than the game takes, and at the end not less than the head says. A head may leave
its length open; then the end of the file tells. The first fault the library reports ends the reading and its work: it would go on with silence in its place. The work of one step is limited. A block with another speed, form or number of channels than the
head is a fault, too. So the time for a file is bounded by its size and by ten minutes of sound, the memory by one block.

**Two files for one sound** (`click.wav` and `click.flac`): a mistake in a mod; in the player's folder the first one whose head is good, by the order of the names in small letters: FLAC, OGG, WAV. If that proves damaged inside, the
game's own sound is heard, not the other file.

Tests: `tests/formats/flac_sound_test.cpp` (every way to pack, each cut, each byte changed, heads that lie), `tests/audio/own_sound_test.cpp`, `tests/app/own_sounds_test.cpp`. The files are made by a writer of
our own from the published description (`tests/formats/flac_builder.hpp`). Fuzz targets: `fuzz_sound`, and `fuzz_flac`, in which the library does not look at check sums, so that made-up blocks get further.

## How an OGG file is played

Everything above about the look at the whole, loops, another device, effects and limits holds for OGG, too: the same code does it. Its head never says how long it is, only its end does.

**The library** is the reader of libvorbis, by the makers of the format (BSD licence). Their last release is of 2020 and lacks repairs, so the recipe `cmake/vcpkg-ports/openmoo2-vorbis` takes one fixed state of
their repository (2026-08-04), with four small repairs of our own that the project knows of and has not taken in yet (the recipe names its reports). Left out: the writer, and `vorbisfile`, which walks through
files and jumps in them. Of libogg only the reader of bits is used.

**The pages of the file** we read ourselves (`ogg_sound.cpp`), from the first to the last: one stream, every page with its right number and check sum, the last one marked as the last. Two streams at once or one
behind the other, a gap, or a kind of sound other than Vorbis are refused, each with a sentence. Notes and pictures never reach the library.

**Its memory is counted** (`vorbis_reader.c`), for a small file can ask for a great deal:

| Limit | Value | What the makers' own writer needs |
|---|---|---|
| tables, added up from the header **before** anything of them is built | 1 MiB | below 0.2 MB with everything else (36 files: 8,000 to 48,000 Hz, one and two channels, lowest to highest quality) |
| all memory of one reader, looked at with each wish | 4 MiB | the same |
| header with the tables; a packet of sound | 64 KiB each | 4 KB; about 1 KB |
| the older kind of curve (floor 0) | 64 steps, 1024 points | it cannot write this kind |
| pages or packets in a row that bring no sound | 16 | one |

So the work of one step is limited, too. At the limit the library stops at once, everything it had is given back, and the file is refused. The same happens if it ever reached a function that only a writer needs.

**Measured** (as above): 3 minutes at 44,100 Hz 0.3 to 0.5 seconds of work for the first look, 10 minutes at 48,000 Hz 2.2 to 2.9; two seconds of sound from the beginning 3 to 7 ms.

Tests: `tests/formats/ogg_sound_test.cpp`; each of the four repairs has one that fails without it. The files are tones of our own (`tests/fuzz/sound-seeds/ogg-*`). `fuzz_sound` and `fuzz_flac` read OGG, too, and
put the check sums of its pages right, so that changed ones get further.

## Limits

- No points inside a file at which its loop begins: the whole piece repeats.
- The sound of the films cannot be replaced.
- More pieces than the game has cannot be added.
