# openmoo2-tool video

Reads the Smacker 2 clips of your own game copy (the intro and ending videos, files with the extension `.LBX`) and
writes frames and audio for inspection. Implementation: `src/formats/src/smk.cpp` and `src/cli/src/video_commands.cpp`;
format: [`../re/formats/smacker.md`](../re/formats/smacker.md). Conventions: [`README.md`](README.md).

**Copyright:** frames and audio are game data: never commit, publish or share them. The tool writes only into `--out`
and never modifies its input.

```
usage: openmoo2-tool [--json] video info FILE
usage: openmoo2-tool [--json] video frame FILE N --out DIR [--force] [--dry-run]
usage: openmoo2-tool [--json] video export FILE --out DIR [--from N] [--to N] [--every K] [--no-frames] [--audio]
                              [--track T] [--force] [--dry-run]
```

- **info**: size, frame count, frame time and rate, duration, number of palette records and every audio track (rate,
  channels, 8 bit, packed or raw). JSON: `{"file", "width", "height", "frames", "frame_micros", "duration_micros",
  "palette_records", "tracks": [{"track", "rate", "channels", "bits", "packed"}]}`.
- **frame**: writes frame N as `DIR/<NAME>_<N:05>.png` (8-bit RGBA with the palette of that frame). Frames build on
  the previous ones, so the clip is decoded from the start.
- **export**: frames as `<NAME>_<frame:05>.png` (all by default; `--from`, `--to`, `--every K` select; `--no-frames`
  skips them) and with `--audio` the track (`--track T`, default 0) as `<NAME>_track<T>.wav` (unsigned 8-bit PCM).
  A whole clip is many large files: use `--every` or a range. `--dry-run` lists what would be written.

Examples:

```
openmoo2-tool video info INTRO.LBX
openmoo2-tool --json video info INTRO.LBX
openmoo2-tool video frame INTRO.LBX 100 --out out/intro
openmoo2-tool video export LOSERFIN.LBX --out out/loser --every 13
openmoo2-tool video export INTRO.LBX --out out/intro --no-frames --audio
```

Exit codes: 0 ok; 1 file not found, not a Smacker 2 clip or damaged (`not-smk`, `truncated`, `unsupported`,
`bad-header`, `bad-tree`, `bad-frame`, `bad-palette`, `bad-audio`), frame beyond the clip (`bad-index`, also for
`--from`), no such audio track (`no-audio`), output exists (`output-exists`; use `--force`) or in the folder of the
clip (`output-in-source-folder`); 2 invalid command line (also `--from` after `--to`). `export` JSON lists the written files as in
[`palette.md`](palette.md).

## Library

`openmoo2/formats/smk.hpp`: `SmkDecoder::open(bytes, name)` (the decoder keeps a view of `bytes`), `info()`,
`decode_next()` (one frame: palette indices, palette, audio per track as unsigned 8-bit PCM), `rewind()`.
Tests: `smk_test.cpp` (synthetic clips), `smk_data_test.cpp` (data-gated, optional reference comparison),
`fuzz/smk_fuzz.cpp`.
