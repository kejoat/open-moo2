# Sound entries in LBX archives

Status 2026-12-13 (issue #51). Tool: [`original/tools/lbxtext.py`](../../../original/tools/lbxtext.py) (`sound`,
`sound-extract`), tests `original/tools/tests/test_lbxtext.py` (synthetic WAVs). Container: [`lbx.md`](lbx.md). Own
wording, no sound data here. Marks as in [`lbx-text.md`](lbx-text.md).

C++ port (issue #54): `src/formats/src/text.cpp`, `sound.cpp`, tool commands in [`docs/tools/text.md`](../../tools/text.md) and [`docs/tools/sound.md`](../../tools/sound.md); the data-gated test compares every entry with `lbxtext.py digest`.

## What is where (verified)

| Archive | Entries | Content |
|---|---|---|
| `SOUND.LBX` | 69 | entry 0 = list of sound names, entries 1-68 = sound effects as complete WAV files |
| `STREAM.LBX` | 11 | 8 WAV music tracks (entries 1-6, 8, 10) + 3 placeholder text entries (0, 7, 9: a 22-byte line) |
| `STREAMHD.LBX` | 21 | 20 WAV music tracks (entries 1-20) + placeholder entry 0 |

All 96 WAV entries (68 + 8 + 20) are ordinary RIFF/WAVE files, PCM, **8 bit unsigned**, and every one is read by an
independent decoder (Python's `wave` module): 96 of 96 open, 21.4 minutes in total (tool, 1.31 English install;
the Spanish, French, German and Italian 1.31 installs carry the same 96). The RIFF length equals the entry size minus 8
in every file; some files have an odd data length without a pad byte. Formats of the English install (count of files):
stereo 22,050 Hz 57, mono 22,050 Hz 35, mono 10,989 Hz 2, stereo 11,000 Hz 1, stereo 44,100 Hz 1. Extra chunks (`LIST`
with creation date and authoring tool, `cue `/`adtl` region lists from a sound editor) are present in most files and
carry no information the game uses (the sound library hands the whole entry to the audio driver, see below).

## `SOUND.LBX` name list (verified)

Entry 0 is 30,720 bytes: 20-byte NUL padded names. Name `i` (counting from 0) belongs to WAV entry `i + 1`: the first
68 slots are names, then an empty slot; later bytes are stale leftovers of an earlier name list (a second, longer list
at slot 512). The first name's sound is entry 1, and so on up to entry 68 (this is the order in which the
game numbers its sounds; the "tag" `ELEBLST2` of the old survey is just the first name). The entry sizes seen in the
game's sound cache (below) match entries 40, 41, 53 and 54, whose names are button and screen-transition sounds,
which fits the screens where they were triggered.

## How the game plays them (static + verified)

- **Sound effects:** the game calls one routine with the **entry number** in `SOUND.LBX` (about 50 call sites use 26
  different constants between 3 and 68). The sound library keeps its own small LBX reader (separate from the picture
  loader): it looks the entry up by length, allocates a block in a cache of 33 slots, reads the entry and passes the
  whole WAV to the Miles audio driver (the `.DIG` drivers next to the EXE), which parses the RIFF header itself.
  Verified 2026-12-13 (headless DOSBox, English install, sound and music flags on): after clicking "New Game" and then
  "Cancel" the sound cache held four entries whose lengths equal the lengths of `SOUND.LBX` entries 53, 54, 41 and 40
  (second click added 40); the cache record is 40 bytes with the entry number at +0x14.
- **Music:** background music is a streamed WAV, not MIDI. A "play music" routine takes a track number: **tracks below
  101 are entries of `STREAM.LBX`, tracks from 101 up are entry `track - 100` of `STREAMHD.LBX`**; a second argument
  chooses looping and a follow-up track; the stream player is told the archive name (a file name with its
  extension stripped) and an entry number and reads the WAV straight from the file (the 29 MB `STREAM.LBX` is not loaded
  as a whole) (*static*).
  - Background music: random pick of `STREAM` entries 1, 2 or 3 (verified: main menu playing entry 2).
  - Combat music: random pick of entries 4, 5 or 6.
  - Fixed tracks used by screens: `STREAM` 8 and 10 and `STREAMHD` 17 to 20 (tracks 117 to 120); `STREAMHD` 1 to 13 are the themes of the 13 races in an audience, 14 to 16 the hostile ones. Which screen, when, and what
    is *verified*: [`../game-audio.md`](../game-audio.md).
  - `STREAM` entries 7 and 9 and the entry 0 of both archives hold a 22-byte placeholder line and no audio.
- **FM/MIDI music:** the `.MDI` files next to the EXE (`ADLIB`, `MPU401`, `SBLASTER`, ...) are Miles sound-card
  *drivers*, not music: the `DIG` files do the same for digital sound (list in `FILEDATA.LBX`, see
  [`lbx-text.md`](lbx-text.md)). There are no MIDI or XMIDI tracks in any LBX; this replaces the older survey note
  that music lived in `.MDI` files.

Which track plays on which screen and which effect on which action: [`../game-audio.md`](../game-audio.md) (#206).

## Remake hints

- Decode with any WAV reader; take the sound by entry number; read the music from the streamed archives by track number
  as above. Volumes, panning and pitch belong to the game code (the sound library has volume, pan, loop, fade and pitch
  bend functions; values are not read from the files).
- Do not ship the extracted WAV files: they are game data (`sound-extract` writes only under the git-ignored `local/`).
