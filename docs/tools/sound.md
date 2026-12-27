# openmoo2-tool sound

Lists and exports the sounds and music tracks of the sound archives of your own copy (`SOUND.LBX`, `STREAM.LBX`,
`STREAMHD.LBX`). Implementation: `src/formats/src/sound.cpp` and `src/cli/src/text_commands.cpp`; format:
[`../re/formats/lbx-sound.md`](../re/formats/lbx-sound.md). Conventions: [`README.md`](README.md).

**Copyright:** the sounds and music are game data: never commit, publish or share them. The tool writes only into
`--out` (never the folder of the source file) and never modifies its input.

```
usage: openmoo2-tool [--json] sound list FILE
usage: openmoo2-tool [--json] sound export FILE [ENTRY] --out DIR [--force] [--dry-run]
usage: openmoo2-tool [--json] sound track TRACK
```

- **list**: every entry that is a RIFF/WAVE file with channels, sample rate, bits, length in seconds and chunk facts.
  `SOUND.LBX` entries show their name from the name list (entry 0); `STREAM.LBX` / `STREAMHD.LBX` entries show the music
  track number the game uses.
- **export**: writes the WAV entries (or one entry) unchanged as `DIR/<NAME>_<entry:03>[_<sound name>].wav` (the entry number with at least three digits; the entries
  already are complete 8 bit PCM WAV files). Existing files are an error unless `--force`; `--dry-run` lists the files.
- **track**: the archive and entry that a music track number plays: tracks 1-100 are `STREAM.LBX` entry TRACK, tracks
  101-200 are `STREAMHD.LBX` entry TRACK - 100.

Examples:

```
openmoo2-tool sound list SOUND.LBX
openmoo2-tool --json sound list STREAM.LBX
openmoo2-tool sound export SOUND.LBX --out out/sound
openmoo2-tool sound export STREAM.LBX 2 --out out/music
openmoo2-tool sound track 117
```

Exit codes: 0 ok; 1 missing file, not an archive, entry is no WAV or track out of range (`bad-index`), output exists
(`output-exists`) or in the source folder (`output-in-source-folder`); 2 invalid command line.
JSON of `list`: `{"file", "entries", "seconds", "sounds": [{"entry", "bytes", "channels", "rate", "bits", "pcm",
"data_bytes", "seconds", "name" (or null), "track" (or null), "riff_size_ok"}]}`; of `export` as in
[`palette.md`](palette.md); of `track`: `{"track", "archive", "entry"}` (strings).

## Library

`openmoo2/formats/sound.hpp`: `parse_wav()` (header fields and the chunk list; errors `not-a-wav`), `sound_names()` (the
20-byte name list of `SOUND.LBX` entry 0), `music_source(track)` (archive and entry; error `bad-index` for track 0 and
above 200). No audio is decoded or played in `formats`. Tests: shared with [`text.md`](text.md) (`text_test.cpp`,
`text_tool_test.cpp`, `text_fuzz.cpp`, `text_data_test.cpp`; the WAV header fields, names and chunk lists of all 96 WAV
entries are compared with the Python reference).
