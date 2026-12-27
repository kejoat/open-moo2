# Intro and ending videos: how OpenMOO2 plays them (research for #57)

Status 2026-12-14: option A (own decoder) is implemented and verified (decoder `formats/smk`, tool `openmoo2-tool video`, format as built: [`../re/formats/smacker.md`](../re/formats/smacker.md), tool: [`../tools/video.md`](../tools/video.md)); playback (section 5, step 4) is implemented (#79, section 5a). The text below is the research of 2026-12-13; note that the Huffman trees do **not** consume their block exactly (check (2) of section 3 A does not apply).
Scope: ADR 0013 puts the intro and ending videos into 1.0. They are Smacker 2 streams with the extension `.LBX`
([`lbx.md`](../re/formats/lbx.md), "Variants"). Facts about the files were read from the header and the frame tables
only (static analysis, hypotheses about game use below are not verified in the running game). No frames, no audio and
no game data are stored here.

## 1. Facts about our files

Measured 2026-12-13 on the English 1.31 install (10 files) plus `SIMTEX` from a second edition set (the 1.31 English
install has no `SIMTEX`; lbx.md: reference set 11 videos, digital-a 10). Every file: signature `SMK2`, **13 fps**
(frame-rate field -7692, i.e. 100000/7692), **flags 0** (no ring frame, no Y-interlace, no Y-doubling), exactly **one
audio track** (track 0, **Huffman-packed DPCM**, 8 bit), no other tracks, one palette record in nearly every file
(`INTRO` 15 palette records, the others 1 to 11), so palette changes inside a clip exist but are rare.

| File | Size on disk | Picture | Frames | Duration | Audio (track 0) | Palette records |
|---|---|---|---|---|---|---|
| `INTRO` | 12.6 MB | 480x160 | 1407 | 108 s | 11025 Hz stereo | 15 |
| `SIMTEX` (Simtex logo) | 1.8 MB | 640x480 | 220 | 17 s | 11025 Hz stereo | 1 |
| `AMEBAFIN` | 2.3 MB | 288x208 | 176 | 14 s | 22050 Hz mono | 1 |
| `ANATKFIN` | 1.3 MB | 288x208 | 133 | 10 s | 11025 Hz stereo | 1 |
| `ANWINFIN` | 2.6 MB | 480x160 | 323 | 25 s | 11025 Hz stereo | 4 |
| `DIMTVFIN` | 2.5 MB | 288x208 | 350 | 27 s | 11025 Hz stereo | 7 |
| `GENWINFN` | 4.5 MB | 480x160 | 483 | 37 s | 22050 Hz mono | 11 |
| `LOSERFIN` | 5.8 MB | 480x160 | 387 | 30 s | 11025 Hz stereo | 2 |
| `ORIONFIN` | 2.0 MB | 288x208 | 173 | 13 s | 11025 Hz stereo | 1 |
| `PLNTDFIN` | 0.9 MB | 288x208 | 214 | 16 s | 11025 Hz stereo | 1 |
| `WININFIN` | 6.0 MB | 480x160 | 503 | 39 s | 22050 Hz mono | 1 |

Further facts:

- Largest single frame: 38.6 KB (`ANWINFIN`), typical 14 to 30 KB; the largest Huffman tree block is 200 KB (`INTRO`).
  So a streaming decoder needs well under 1 MB of RAM per clip; the files never have to be loaded whole.
- Dimensions are multiples of 4 in every file (the format works on 4x4 blocks).
- Four files have a 288x208 picture, five 480x160 (letterbox-like), one 640x480. All are 8-bit indexed with a 256-colour
  palette of 6 bits per channel in the file, matching the game's indexed 640x480 canvas (ADR 0004): the clips can be
  drawn as indexed pictures with the stream's own palette, scaled by the existing presentation path.
- Features the format has but **our files do not use**: more than one audio track, 16-bit audio, Bink-style audio,
  Y-interlace/Y-double, the ring frame, `SMK4`. A decoder for 1.0 may reject these with a clear error (and a
  mod/community video using them is out of scope); this removes about a third of the format work.
- The importer copies every `*.LBX` of the source folder, so the videos are already imported with their SHA-256 in the
  manifest ([`import.md`](../tools/import.md), "What is copied"); no importer change is needed. `openmoo2-tool lbx
  list` already reports them as "video".
- Which clip plays when (intro at start, one clip per ending/victory path, `SIMTEX` before the intro) is **not yet
  analysed** (needs the EXE; separate RE task). Names suggest: `INTRO`, `SIMTEX`, win clips (`ANWINFIN`, `GENWINFN`,
  `WININFIN`), loss (`LOSERFIN`), race-specific endings (the rest), hypothesis only.

## 2. The Smacker 2 format in short (public descriptions)

Public description: the MultimediaWiki page "Smacker" (page dated 2007; it has no licence or patent text). The format
is a container plus a custom video and audio codec of RAD Game Tools. Little-endian throughout.

1. **Header, 104 bytes:** signature, width, height, frame count, frame rate, flags, per-track audio buffer size
   (7 tracks), tree size, four table sizes (MMap, MClr, Full, Type), per-track audio rate/flags (compressed, present,
   16-bit, stereo, 24-bit rate).
2. **Frame sizes** (u32 per frame, low 2 bits are flags), **frame types** (u8 per frame: bit 0 palette present, bits
   1 to 7 audio track i present), then the **Huffman tree block**, then the frames.
3. **Per frame:** optional palette record (copy-from-previous runs plus new 6-bit RGB entries), then per audio track
   a length-prefixed chunk, then the video data.
4. **Video:** the picture is cut into 4x4 blocks, scanned left to right, top to bottom. Four semi-dynamic Huffman
   trees (MMap, MClr, Full, Type; each a low-byte and a high-byte tree plus three "recent value" escape slots)
   deliver a block type per run (mono with two colours and a 16-bit pixel map, full with 16 pixels, void = copy from
   the previous frame, solid = one colour) and the payload. The decode state of the previous frame is kept.
5. **Audio (track 0 in our files):** Huffman-coded DPCM. One tree per output byte, a base value per channel, then
   coded deltas; stereo and 16-bit change the tree count.

Bounds are easy to check (every table has a stated size, every run is limited by the frame size), which is what makes a
safe decoder possible. Note the older SMK2 "Full" block mode is the plain one; the SMK4 extension is not needed.

## 3. Options

### A. Own decoder in `formats`, written from the public format description (recommended)

- **Licence fit:** best. Own code under AGPL-3.0-only; the commercial licence (ADR 0002) stays unencumbered. Condition
  to keep this true: write it **from the format description and our own files, not from the source of libsmacker,
  FFmpeg or ScummVM** (those are LGPL/GPL; copying or closely translating them would make the result a derived work).
  This is the clean-room approach a4 used for its formats; the MultimediaWiki text describes the format, it contains
  no code.
- **Effort:** about 600 to 900 lines of C++ (header and tables 100, tree reader 120, video blocks 200, palette 60,
  audio DPCM 150, glue and errors 100) plus tests; estimated 2 to 4 agent days including the data-gated test and the
  fuzz target. Only the features of section 1 need to be supported.
- **Security:** smallest surface (no unused features, every length checked against the declared sizes, fixed-width
  types, ASan/UBSan, a fuzz target like the graphics one from #49 with synthetic seeds). All input is the player's
  own file, but a swapped-in file must never crash or corrupt memory.
- **Maintenance:** ours; the format is frozen since 1997, nothing to follow upstream.
- **Risk:** correctness without a reference decoder in the repo. The decoder is verified by (1) every frame of every
  video decoding without error, (2) the trees consuming their declared bytes exactly, (3) the audio length equalling
  the frame count times the sample rate/fps, (4) a visual check by an agent reading a few PNG renders on the owner's
  PC (frames kept in `local/tmp/`, never committed). An optional stronger check: compare against FFmpeg once on the
  owner's PC as a throw-away oracle (a third-party tool, needs the owner's approval, never part of the repo or CI).

### B. libsmacker (vendored source)

- Small C library (one merged source file, v1.2.0 of 2021-06-02), by Greg Kennedy; it was Creative Commons
  non-commercial until January 2020 and is **LGPL-2.1** now (the upstream project page says so). It supports SMK2 and
  SMK4 and everything but Bink audio. Used vendored by other remakes (fheroes2 carries a copy, i76-webgpu too).
- **Licence fit:** workable but not clean. LGPL-2.1 is allowed with AGPL for the open build. For the commercial
  licence the buyer must be able to replace the library (dynamic linking or relinkable objects, notices; "THIRD_PARTY_NOTICES.md"
  would list it), which narrows what a commercial licensee may do. Whether the files say "2.1 or later" has to be
  checked (ADR 0002 requires AGPL compatibility; 2.1-only is compatible with GPL-2 but only via the LGPL-to-GPL
  conversion clause for GPL-3/AGPL; a legal review is advisable).
- **Effort:** low, 1 to 2 days (wrapper, build integration, tests).
- **Risk:** project is quiet since 2021 (its own README says the sample apps are not hardened; no published security
  advisories were found, no fuzzing record was found); a C library with its own allocation scheme inside our C++ safety
  net (our sanitizer builds would test it, but we would carry patches). Not packaged in vcpkg as far as the searches
  showed (not verified; a vendored copy or a private port would be needed).

### C. FFmpeg (libavcodec/libavformat), LGPL build

- Has a mature SMK decoder (`smacker.c`, also used by ScummVM-like projects) and is fuzzed heavily (OSS-Fuzz) but has
  a long CVE history across its many demuxers/decoders. vcpkg has an `ffmpeg` port; a minimal LGPL build is possible
  (avcodec, avformat, swresample; the `all-gpl` feature must stay off).
- **Licence fit:** LGPL-2.1+ for the minimal build, same dynamic-linking duties as B; any GPL-enabled build is
  incompatible with the commercial licence. Dependency size is large (many MB, long CI builds), and the LGPL
  conditions again fall on commercial licensees.
- **Effort:** low for decoding, medium for packaging on 3 platforms and in CI (a4 would not have accepted this weight).
- **Risk:** large attack surface for 10 trusted files; every update is a security-review task. The issue text already
  calls it far too large. **Not recommended.**

### D. ScummVM's decoder

GPL-2.0-or-later, tightly bound to the ScummVM framework. A copy would make the whole program GPL-bound and blocks the
commercial licence. **Rejected.**

### E. Pre-convert the videos at import (e.g. to WebM/OGG)

Needs an external encoder at import and a second decoder library; the converted copy is derived game data on disk. No
advantage over A. **Rejected.**

## 4. Recommendation

**Option A: an own, bounded Smacker 2 decoder in the `formats` layer** (`formats/smk.*`: parse header and tables, decode
frame by frame into an indexed 8-bit picture plus palette, decode the audio chunk to unsigned 8-bit PCM), clean-room
from the public format description and our files; features beyond section 1 rejected with a clear error.

Reasons: (1) licence: no LGPL duties, the commercial licence stays simple (ADR 0002); (2) security and size: 10 known
files, one codec path, fuzzable like the other parsers; (3) maintenance: frozen 1997 format, no upstream; (4) effort is
only about two days more than vendoring libsmacker and avoids a third-party approval and security review (CLAUDE.md rule
4). The one real cost is verification without a reference decoder; section 3 A lists the checks, and an optional
one-time FFmpeg oracle on the owner's PC removes the doubt if wanted.

Fallback if the own decoder stalls: option B, only after the owner approves it (name libsmacker, v1.2.0, source URL,
LGPL-2.1, result of a source security review).

## 5. Plan once the owner agrees (new issues, milestone 1.0, in this order)

1. `formats/smk`: header and table parser with strict bounds, tree reader, video and audio decoder, errors with the
   values involved; fuzz target with synthetic seeds (no game bytes in the repo); unit tests with synthetic streams.
2. `openmoo2-tool smk info|extract` (frame count, duration, audio format, `--json`; `extract` writes PNG frames and a
   WAV only to a scratch folder the user names), doc page `docs/tools/smk.md` (a "fan tool" like `lbx`).
3. Data-gated test (owner's PC only): decode every frame and the whole audio of all videos of the player's own copy,
   check counts and sizes of section 1.
4. Playback in `audio`/`render`/`app`: audio-clock-driven timing (frame i at i/13 s of the audio position), 8-bit
   stereo/mono audio through an SDL3 audio stream (one SDL3 use only in `platform`/`audio`, ADR 0004), the indexed
   picture and per-clip palette through the canvas (the 480x160 and 288x208 clips centred, `SIMTEX` full screen),
   skip with Esc or a click, `--mute` honoured, a viewer entry in the asset viewer (M2).
5. RE task: which game state plays which clip (EXE analysis); until then the clip list of section 1 is the catalogue.

## 5a. Playback as built (#79)

- `ui::VideoPlayer` (`src/ui/video.*`): owns the file bytes and the decoder; decodes six frames ahead and queues the
  sound of each frame into an `audio::AudioSink` (`audio/stream.hpp`; real device `platform::AudioStream`, SDL3 audio
  stream, 8-bit PCM; silent `audio::NullSink` for `--mute` and headless runs). Clock: the sink's played position when
  it is a device clock, else the screen clock (60 ticks per second); a frame is shown when its time `i * frame time` is
  reached, late frames are skipped. A device that stops consuming (no progress of the position for 1 s, e.g. the dummy driver)
  stops being the clock and the screen clock takes over; a clip also ends at most 2 s after its nominal length in screen
  time (#97).
- `ui::VideoSequenceScreen`: a list of clips, one after the other. Any key or the left or right mouse button (as in the original, seen 2026-12-23) ends the current clip (a
  step with `skip_rest` ends all later ones too); a clip that cannot be opened is logged and skipped.
- Start-up (`ui::startup_steps`, `app::open_startup_videos`): `SIMTEX` when the data has it, else the first picture of `LOGO.LBX`; its
  second picture (64 frames); then `INTRO`,
  before the screen the main menu will take over. `--skip-intro` plays none (as the original's `/skipintro`); a data
  folder without these files shows none. A key or click in a logo ends everything, the intro too (`skip_rest`), as in the original (#1675).
- Fades (`VideoStep::fade`, `ui::VideoPace`; #1676): the logos, `INTRO`, `WININFIN` and `GENWINFN` come up out of black and go to black in ten steps, the
  first logo comes up in a hundred, the second is there at once; a step is as long as that of a fade between two screens (two frames at 70 Hz; read, and timed in the
  running original on 2026-12-27: 2.8 seconds for the first logo). The picture before goes to black first. A film stands at its first picture meanwhile and its sound begins with the film. The speed of the
  fades counts here, too, and without fades there are none. **Skipping:** Classic goes to black first, as the original; in the Remake a key or click ends
  everything at once, also during a fade.
- Placement in Classic, and in the Remake with `video_letterbox = false`: unscaled, centred on the 640x480 screen, black
  bars (the first black colour of the clip's palette; index 0 is a key colour in the clips). The Remake's default is
  section 5b.
- Endings: `ui::ending_steps(EndingCase)` is the table of `docs/re/videos.md` ("Endings"); the end of a turn calls it
  (`src/app/src/app.cpp`), and the event clips play from `src/app/src/event_films.cpp`.
- Tests: `tests/ui/video_test.cpp` (synthetic clips, fake sink), data-gated `tests/ui/video_data_test.cpp`
  (`MOO2_LBX_DIR`: the first 60 frames and the sound of every clip found equal the decoder's output).
- `ui::Screen::tick()` now returns a `Transition` so that a screen can end by itself.

## 5b. Films as large as the window (#520, Remake)

The logo, the intro and the ending films use the window's own pixels: the largest size with their own proportions, so a
film touches the sides or the top and bottom, whatever the shape of the window. Nothing is cut off. The switch is
`video_letterbox` (F10, page Graphics, "Enlarge the films"), on by default; Classic never does it. The clips of
events play inside a frame of the game and stay as they are. The name stayed too: a letterbox is a film shown whole with
bars, which is what it does.

| Film | 1920x1080 | 3440x1440 | 5120x2160 |
|---|---|---|---|
| 480x160 | 1920x640 | 3440x1147 | 5120x1707 |
| 640x480 | 1440x1080 | 1920x1440 | 2880x2160 |

**Way of the picture:** `VideoSequenceScreen::film()` hands out the frame, `ui::ScreenStack::film()` passes it on when
nothing lies over it, `app::FilmStage` makes the window's picture once for every frame, `platform::Window::present_film`
shows it. `render/film.hpp` has the place (`film_place`) and the enlargement. `draw()` still puts a small version on the
640x480 screen, which only snapshots (`--snap`, `--snap-at`) show; the window itself is `--window-shot`.

**Enlargement:** two steps. First 2 to 4 times by the program with a soft cubic curve (Mitchell-Netravali, 4x4 pixels),
then the rest by the graphics card with its smooth filter. Compared on frames of the intro at 6.4 and 10.7 times:

| Way | What is seen |
|---|---|
| sharp pixels | blocks of 11x11 window pixels; round shapes are stairs, single stars are squares; in motion small bright shapes change their outline from frame to frame |
| next whole number, then smooth reduction (the way of the other screens) | the same: at this size only the rims of the blocks change |
| the card's smooth filter alone | no blocks, but a grid of small diamonds and stripes in bright areas |
| cubic, sharper curve (Catmull-Rom) | dark rims, and the colour noise of the 256-colour frames stands out |
| **cubic, Mitchell-Netravali** | even edges, no grid, no rims: chosen |
| cubic, softest curve (B-spline) | clean, but visibly blurred; small stars vanish |

Sharp pixels suit the game's screens, which were painted pixel by pixel; the films are reduced pictures of rendered scenes.

**The look of an old monitor** lies over the whole window ([`monitor-look.md`](monitor-look.md)).

**Change of scale:** after the last film the window is black for 8 ticks (0.13 s), then the next screen comes with its
own scale. Keys and clicks in this time do nothing, so a second press does not reach the menu.

**Cost** (2026-12-24, release build, Ryzen PC with an RTX 5090, median and 99 % of 300 pictures, milliseconds; a film
frame lasts 77 ms). A new frame is enlarged and uploaded once; in between the window is only drawn again.

| Window 5120x2160 | enlarge | upload and show | show again |
|---|---|---|---|
| 480x160, graphics card | 2.7 / 3.7 | 0.5 / 2.9 | 0.3 / 0.7 |
| 640x480, graphics card | 10.6 / 13.1 | 1.4 / 9.4 | 0.6 / 5.8 |
| 480x160, without a card (SDL's software renderer) | 2.5 / 3.4 | 30 / 38 | 30 / 39 |
| 640x480, without a card | 8.1 / 13.8 | 21 / 30 | 20 / 31 |

The times with a card end when the program has handed the picture over, not when the card is done. The sound is decoded
six frames ahead and stays the clock of the film. Measure again: `openmoo2_tests "[film-bench]"`, without a card with
`SDL_RENDER_DRIVER=software`, with the old monitor with `OPENMOO2_FILM_LOOK=strong`.

## 6. What the owner must decide

1. **Decoder:** own decoder (recommended) or a third-party library (B, needs approval + security check)? Or the FFmpeg
   oracle once on the owner's PC, to verify the own decoder (a third-party tool, needs approval)?
2. **Scope for 1.0:** all 11 clips including `SIMTEX` (present only in some editions; the viewer and the game then must
   cope with its absence)? Recommendation: yes, play whatever clip the player's own data has.
3. **Modern mode extras** (optional, later): audio resampling, subtitles
   (not in the data, would be our own text).
