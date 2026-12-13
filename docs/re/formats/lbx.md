# LBX archives (and the video LBX)

Status 2026-12-13. Tool: [`original/tools/lbx.py`](../../../original/tools/lbx.py), tests: `original/tools/tests/test_lbx.py`
(synthetic archives only). **C++ implementation** (the remake and the fan tool): `src/formats/lbx.*`, command
`openmoo2-tool lbx list|info|extract` ([`docs/tools/lbx.md`](../../tools/lbx.md)); its output matches `lbx.py` on all 363
archives and 10 videos of the 1.31 English install (verified 2026-12-13: round trip byte-identical, `list` identical
line by line). Own wording; no game data here. "Verified" = checked by the tool on the real files of the
1.31 reference set (`v1.31-fr`, 418 `*.LBX`) and the installed `digital-a` set (373 `*.LBX`), static file analysis only
(nothing observed in the running game yet). Everything else is *hypothesis*.

## Archive layout (verified)

All little-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | u16 | entry count `n` |
| 2 | u32 | magic `0x0000FEAD` (bytes `AD FE 00 00`) |
| 6 | u16 | version/flags, 0 in every file (role unknown) |
| 8 | u32 x (n+1) | offset table; entry `i` is `[off[i], off[i+1])`; `off[n]` = file size |
| 8+4(n+1) | pad | padding up to `off[0]` |
| `off[0]` | | entry data, back to back, no gaps, no alignment between entries |

- `off[0]` is 2048 (0x800) in all 407 + 363 archives, i.e. the header region is padded to one 2 KiB block. Up to 509
  entries fit (8 + 4*510 = 2048). The largest known archive has 449 entries (`SHIPS.LBX`).
- **The padding is not always zero** (zero in only 75 of 407 reference files, 39 of 363 in digital-a): stale bytes from
  the original tool chain. A faithful writer must keep the padding bytes (the tool stores them), otherwise the output is
  not byte-identical. The padding contents were not examined (hypothesis: leftover memory of the packer).
- Empty entries exist (equal consecutive offsets): 38 in the reference set (e.g. unused slots in `COLONY.LBX`,
  `CMBTMISL.LBX`). The entry index is the identity of an asset, so empty slots must be kept.
- Entry names/IDs are not stored in the archive; code presumably addresses entries by file + index (hypothesis, to
  confirm from the EXE).
- No compression or checksum at archive level (verified: entries are contiguous raw slices and the rewrite is
  byte-identical).

## Variants

| Variant | Identification | Count (reference / digital-a) |
|---|---|---|
| Archive | magic `0x0000FEAD` at offset 2 | 407 / 363 |
| Video "LBX" | file starts with ASCII `SMK2` (Smacker video; width u32 @4, height u32 @8, frames u32 @12); not an archive, only the extension is `.LBX` | 11 / 10 |

Video files: `AMEBAFIN ANATKFIN ANWINFIN DIMTVFIN GENWINFN INTRO LOSERFIN ORIONFIN PLNTDFIN WININFIN` (both sets) and
`SIMTEX` (reference set only). Verified: header fields read by the tool (e.g. `INTRO` 480x160, 1407 frames; `SIMTEX`
640x480, 220 frames). They are Smacker v2 streams (verified by magic only; decoding is a separate task). The tool
lists them and reports "video", never an error.

Other formats among the `.LBX` names: none (0 files with a different magic).

## Round trip (verified 2026-12-13)

`py -3 -I original/tools/lbx.py roundtrip <dir>` parses, rebuilds (offsets recomputed from entry sizes, padding kept)
and byte-compares.

| Set | Archives OK | Differing | Video | Other format |
|---|---|---|---|---|
| reference 1.31 (`v1.31-fr`, 418 files) | 407 | 0 | 11 | 0 |
| `digital-a-installed` (373 files) | 363 | 0 | 10 | 0 |

Total entries: 11061 (reference), 10498 (digital-a). Version field is 0 in all. digital-a lacks 45 files of the
reference set (extra language sets and `SIMTEX`); not examined further.

## Entry type survey (header guess; the graphics entries are now decoded)

Guessed by `guess_entry_type()` from headers and sizes. **The picture, palette and font entries are decoded and
verified since #45:** [`lbx-images.md`](lbx-images.md), [`lbx-palettes.md`](lbx-palettes.md),
[`lbx-fonts.md`](lbx-fonts.md) (tool `original/tools/lbxgfx.py`; every `image`/`image-anim` entry decodes). The
other types below are still header guesses.
Totals, reference set / digital-a: image 4591 / 4588, image-anim 1946 / 1944, text-table 4274 / 3775, wav 96 / 96,
palette 69 / 17, empty 38 / 38, text 28 / 28, record-table 10 / 7, eleblst2 1 / 1, other 8 / 4.

Entry forms recognised:

- **Image** (verified, [`lbx-images.md`](lbx-images.md)): u16 width, u16 height, u16 current frame (0), u16 frame
  count `f`, u8 loop frame, u8 key-frame interval, u8 0, u8 flags (coding, complete frames, translucent, palette part), then u32
  offsets `[f+1]` from the entry start, the last one = entry size. `f` = 1 is "image", `f` > 1 "image-anim".
- **Text/record table** (verified since #51, [`lbx-text.md`](lbx-text.md)): u16 `count`, u16 `record size`, then exactly
  `count * size` bytes (`4 + count*size == entry size`). "text-table" if >= 90 % of the payload is printable ASCII/NUL,
  else "record-table" (binary records, e.g. `HERODATA`, `NDATA`, `FIREPTS`, parts of `PLAYSPEC`/`RACESTUF`/`FILEDATA`).
  The type guess of `lbx.py` also hits raw bitmaps (`u16 w, u16 h, w*h` bytes) of the picture archives; `lbxtext.py`
  classifies by archive name and gives the real layouts (packed string blocks, message entries, diplomacy entries, named
  records).
- **WAV** (verified, [`lbx-sound.md`](lbx-sound.md)): ordinary RIFF/WAVE, 8 bit PCM, all 96 open in an independent decoder.
  68 sound effects in `SOUND` (indexed by entry number), 8 music tracks in `STREAM` and 20 in `STREAMHD` (1.9 to 5.5 MB
  entries; `STREAM.LBX` is 29 MB): the music is streamed WAV, track < 101 = `STREAM`, else `STREAMHD` entry track - 100.
- **ELEBLST2**: not a tag: entry 0 of `SOUND.LBX` is a list of 20-byte sound names; `ELEBLST2` is the first name (name
  `i` belongs to WAV entry `i + 1`).
- **text** (free text without table header): a few small entries (22-byte line in entry 0 of `STREAM`/`STREAMHD`,
  parts of `CUSTMSTR`, `RACESTUF`, `PLAYSPEC`, `TECHNAME`).
- **palette** (label of `lbx list` in both tools since #49, formerly "font-glyphs?"): the entries of exactly 12544 bytes in the font
  files (13 per font file, 4 in `IFONTS`) are **palettes** (256 x 4 colour bytes + 20 mouse cursors,
  [`lbx-palettes.md`](lbx-palettes.md)); entry 0 of each font file (47-50 KB, "other") holds the six fonts
  ([`lbx-fonts.md`](lbx-fonts.md)). Verified 2026-12-13.
- No XMIDI/MIDI/VOC entries and no 768-byte palette entries in any LBX. The `.MDI` files next to the EXE are Miles
  sound-card drivers, not music (the music is the streamed WAV above).

Per file (reference set; entry counts in brackets):

| LBX file(s) | Content guess |
|---|---|
| `SHIPS`(449), `BLDG0-4`(360/324), `CMBTSHP`(360), `PLANETS`(30), `STARBG`(54), `MAINMENU`(44), `OFFICER`(344), `RACEICON`(171), `COLROADS`, `COLVEGGI`, `COLONY2`, `APP_PICS`, `SYSDISP`, `SCORE`, `FLTICONS`, ... (about 60 more) | images / animations only |
| `SR_R0..RC_{SC,SP,TR}` (39 files, 1 entry each) | one animation each |
| `TANM_001..TANM_213` (213 files, 1 entry each) | one animation each |
| `BILLTEXT`, `BILLTEX2`, `JIMTEXT`, `JIMTEXT2`, `KENTEXT`, `KENTEXT1`, `DIPLOMS{E,F,G,I,S}`, `EVENTMS{E,F,G,I,S}`, `COUNCMSG`, `ANTARMSG`, `MAIN{TEXT,FREN,GERM,ITAL,SPAN}`, `*_HELP`/`HELP` (17), `*TECD`, `*SKLLS`, `*CRDTS`, `*STRNGS`, `ESTR*`, `RSTRING0-4`, `RSTRINGS`, `MSGENG`, `ENGMSG`, `TECHDESC`, `SKILDESC`, `SHIPNAME`, `STARNAME`, `RACENAME` | text tables (language sets E/F/G/I/S; Polish only as `ESTRPOLI`) |
| `HERODAT{A,F,G,I,S}`, `NDATA`, `FIREPTS`, `FILEDATA` | one record or text table each |
| `FONTS`, `FONTS{F,G,I,S}`, `IFONTS` | font archives: entry 0 = six fonts + blend colours, then 13 palettes (`IFONTS` 4) |
| `SOUND` (69), `STREAM` (11), `STREAMHD` (21) | WAV (+ the tag entry and short text lines) |
| `CUSTMSTR`, `PLAYSPEC`, `RACESTUF`, `TECHNAME` | small texts mixed with records |
| `BLDG5`, `PATCH13`, `WARNING`, `NEXTPLYR` | tiny files (`BLDG5`: one empty entry) |

Full per-file output: `py -3 -I original/tools/lbx.py survey <dir>` (columns: file, `lbx`/`video`, entries,
type=count).

## Open questions

- Meaning of the u16 at archive offset 6. (Image header, palettes, pixel coding and fonts: answered by #45, see the
  three graphics pages.)
- Field meanings of the numeric record tables (`lbx-text.md`, open points); text layouts, control codes and sound are
  answered by #51.
- How the game sequences the `TANM`/`SR_*` animations, what the 38 empty slots stand for.
- How the EXE maps names to files and entries: answered for text and sound (#51): constant archive names and entry numbers in the
  code, string tables by number; whether the loader reads the padding.
- Do the 54 files that differ between 1.30 and 1.31, and other editions, keep these conventions? (Only 1.31 and
  digital-a were analysed.)

## Findings for README/skill

- LBX header (verified, 770 archives): u16 count, u32 `0xFEAD`, u16 0, u32 offset table [n+1], zero-or-stale padding
  up to 0x800, entries contiguous, last offset = file size; the rewrite is byte-identical only if the padding is kept.
- The 11 (reference) / 10 (digital-a) "video LBX" are Smacker `SMK2` files, not archives; no other foreign format.
- Entry types (hypothesis): ~6.5k image entries with a self-describing header (w, h, 0, frames, ?, flags, frame offset
  table), ~4.3k text/record tables (u16 count, u16 record size, payload), 96 WAV, fonts as 12544-byte blocks.
- Tool: `original/tools/lbx.py` (`list`, `survey`, `roundtrip`, `extract`), tests in `original/tools/tests/`; text and sound:
  `original/tools/lbxtext.py` ([`lbx-text.md`](lbx-text.md), [`lbx-sound.md`](lbx-sound.md)).
- Generic technique for `dos-game-re`: prove a container parser by rewriting it with recomputed offsets and
  byte-comparing over the whole data set; hidden header padding must be stored.

## Entry contents according to third-party tools (research 2026-12-13, refs #17)

Everything in this section is a **third-party claim, hypothesis**; nothing was run or verified. Sources and licences:
[`community-tools.md`](../community-tools.md) section 5.

**Result of the source search (important):** none of the public tools we could find decodes the *inside* of an
entry. The three LBX repositories of the author MarcoKull (`liblbx`, `lbx-tool`; the "fmoo2-tool" and the "LBX
graphics viewer" named in the task do **not** exist under that account, which has only these two LBX repos and an
unrelated IoT project) only read and write the container and treat every entry as an opaque byte blob. The same holds
for the other two LBX extractors found by searching GitHub (`LbxExtractor`, `lbxplode`). The savegame-editor page of
sohryuasuka.de offers closed-source binaries only and documents nothing. So for the points below the third-party
sources give **no claim at all**; they are listed so nobody searches for them again.

| Topic | What the sources say | Our own state (header survey above) | Verification plan |
|---|---|---|---|
| Image/animation header fields | nothing (entries are blobs) | header guess: w, h, 0, frames, ?, flags, `f+1` offsets | decode with own code; hypotheses H-I1..3 below |
| Pixel coding, RLE, transparency, frame deltas | nothing | not analysed | find the draw routine in the EXE (Ghidra) or analyse a small known image: pixel-compare own decoder output with a DOSBox screenshot of the same image |
| Palettes (location, format, selection) | nothing | flag 0x1000 only a guess (embedded palette) | check whether the byte count between the offset table and the first frame fits `n * 3` (VGA 6-bit RGB triples would be hypothesis); find palette-load calls in the EXE; compare with the screen palette read through the DOSBox API |
| Fonts | nothing | 13 blocks of 12544 bytes per font file (guess) | decode with own code, render a string, compare with a screenshot |
| Text and record tables | nothing | `u16 count, u16 size, count*size` bytes fits exactly (strong) | find the text loader in the EXE (Ghidra), then compare table strings with the in-game texts |
| Other entry types | liblbx describes only the container; says some `.LBX` files in the games are not containers | we found exactly this: 11 `SMK2` videos | already verified for MOO2 |
| Per-file contents | nothing | per-file table above | stays a header-based guess until decoded |

**Container claims that match our survey** (third-party claim, cross-checked by us on 770 archives, so effectively
verified by our own tool): count u16, signature 0xFEAD as u32 (the liblbx notes call it 65197), u16 unknown (always 0
in MOO2, other Simtex games reportedly use other values, suggested "version" but unproven), `n+1` u32 offsets, last
offset = file size, data start at 2048 in MOO2 and the bytes between the offset table and the data have no meaning.
liblbx adds that for the *other* Simtex games (Master of Magic, Master of Orion 1, 1830) the data start is usually
`32n + 512` and the padding may carry information; that is outside MOO2 and not used by us.
liblbx's reference tool treats the padding as one opaque area that can be extracted and re-inserted, the same
conclusion as ours (keep it for byte-identical output).

**Hypotheses to test with our own decoder (own proposals, not third-party):**

- H-I1 The 12-byte image header (w, h, 0, f, ?, flags) is followed by `f+1` offsets; each frame starts at its offset
  (we can check the monotonic offsets for all 6537 image entries: already consistent).
- H-I2 A frame is run-length coded with transparent runs (most sprites have a transparent background). Test:
  decode three small sprites by trial against their on-screen look.
- H-I3 Later frames of an animation may store only differences to the previous frame. Test: compare decoded frame 1
  with frame 0 for a `TANM` file.
- H-I4 The palette is not in every image: a screen palette is installed by the program. Test: capture the VGA palette
  via DOSBox and render the decoded image with it.

Own decoders must be written independently from the game's own code and our own tests; the GPL-3 sources above must
not be used as code.
