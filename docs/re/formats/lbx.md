# LBX archives (and the video LBX)

Status 2026-12-13. Tool: [`original/tools/lbx.py`](../../../original/tools/lbx.py), tests: `original/tools/tests/test_lbx.py`
(synthetic archives only). Own wording; no game data here. "Verified" = checked by the tool on the real files of the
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

## Entry type survey (hypothesis: from headers and sizes only)

Guessed by `guess_entry_type()`; nothing was decoded, so a match only means the header is self-consistent.
Totals, reference set / digital-a: image 4591 / 4588, image-anim 1946 / 1944, text-table 4274 / 3775, wav 96 / 96,
font-glyphs? 69 / 17, empty 38 / 38, text 28 / 28, record-table 10 / 7, eleblst2 1 / 1, other 8 / 4.

Entry forms recognised:

- **Image** (hypothesis, strong: 6537 entries match, header self-consistent): u16 width, u16 height, u16 0, u16 frame
  count `f`, u16 ?, u16 flags (seen 0x0000 and 0x1000, meaning unknown; hypothesis: embedded palette), then u32 offsets
  `[f+1]` from the entry start, the last one = entry size. `f` = 1 is "image", `f` > 1 "image-anim". Pixel coding
  and palette not yet analysed.
- **Text/record table** (hypothesis, strong): u16 `count`, u16 `record size`, then exactly `count * size` bytes
  (`4 + count*size == entry size`). "text-table" if >= 90 % of the payload is printable ASCII/NUL, else "record-table"
  (binary records, e.g. `HERODATA`, `NDATA`, `FIREPTS`, parts of `PLAYSPEC`/`RACESTUF`/`FILEDATA`).
- **WAV**: ordinary RIFF/WAVE header (verified by header). 68 in `SOUND`, 8 in `STREAM`, 20 in `STREAMHD` (1.9 to 5.5 MB
  entries; `STREAM.LBX` is 29 MB).
- **ELEBLST2**: entry 0 of `SOUND.LBX` starts with the ASCII tag `ELEBLST2`; meaning unknown (hypothesis: index of the
  sound entries).
- **text** (free text without table header): a few small entries (22-byte line in entry 0 of `STREAM`/`STREAMHD`,
  parts of `CUSTMSTR`, `RACESTUF`, `PLAYSPEC`, `TECHNAME`).
- **font-glyphs?**: entries of exactly 12544 bytes in the font files (13 per font file, 4 in `IFONTS`); entry 0 of each
  font file (47-50 KB) is "other" (hypothesis: font header/metrics). Weak guess from the size only.
- No XMIDI/MIDI/VOC/standalone palette entries found in any LBX (music is in separate `.MDI` files, not LBX).

Per file (reference set; entry counts in brackets):

| LBX file(s) | Content guess |
|---|---|
| `SHIPS`(449), `BLDG0-4`(360/324), `CMBTSHP`(360), `PLANETS`(30), `STARBG`(54), `MAINMENU`(44), `OFFICER`(344), `RACEICON`(171), `COLROADS`, `COLVEGGI`, `COLONY2`, `APP_PICS`, `SYSDISP`, `SCORE`, `FLTICONS`, ... (about 60 more) | images / animations only |
| `SR_R0..RC_{SC,SP,TR}` (39 files, 1 entry each) | one animation each |
| `TANM_001..TANM_213` (213 files, 1 entry each) | one animation each |
| `BILLTEXT`, `BILLTEX2`, `JIMTEXT`, `JIMTEXT2`, `KENTEXT`, `KENTEXT1`, `DIPLOMS{E,F,G,I,S}`, `EVENTMS{E,F,G,I,S}`, `COUNCMSG`, `ANTARMSG`, `MAIN{TEXT,FREN,GERM,ITAL,SPAN}`, `*_HELP`/`HELP` (17), `*TECD`, `*SKLLS`, `*CRDTS`, `*STRNGS`, `ESTR*`, `RSTRING0-4`, `RSTRINGS`, `MSGENG`, `ENGMSG`, `TECHDESC`, `SKILDESC`, `SHIPNAME`, `STARNAME`, `RACENAME` | text tables (language sets E/F/G/I/S; Polish only as `ESTRPOLI`) |
| `HERODAT{A,F,G,I,S}`, `NDATA`, `FIREPTS`, `FILEDATA` | one record or text table each |
| `FONTS`, `FONTS{F,G,I,S}`, `IFONTS` | font files (1 header-like + 13 glyph blocks; `IFONTS` 1 + 4) |
| `SOUND` (69), `STREAM` (11), `STREAMHD` (21) | WAV (+ the tag entry and short text lines) |
| `CUSTMSTR`, `PLAYSPEC`, `RACESTUF`, `TECHNAME` | small texts mixed with records |
| `BLDG5`, `PATCH13`, `WARNING`, `NEXTPLYR` | tiny files (`BLDG5`: one empty entry) |

Full per-file output: `py -3 -I original/tools/lbx.py survey <dir>` (columns: file, `lbx`/`video`, entries,
type=count).

## Open questions

- Meaning of the u16 at archive offset 6 and of the image header fields at 8 and 10 (flags 0x1000, delay?).
- Where palettes live (embedded in images, flag 0x1000?, or separate entries) and the image/animation pixel coding.
- Structure of text-table records (string packing, per-record header) and of the record tables.
- Font file layout, the `ELEBLST2` entry, `TANM`/`SR_*` animation semantics, what the 38 empty slots stand for.
- How the EXE maps names to files and entries (static IDs or loader tables); whether the loader reads the padding.
- Do the 54 files that differ between 1.30 and 1.31, and other editions, keep these conventions? (Only 1.31 and
  digital-a were analysed.)

## Findings for README/skill

- LBX header (verified, 770 archives): u16 count, u32 `0xFEAD`, u16 0, u32 offset table [n+1], zero-or-stale padding
  up to 0x800, entries contiguous, last offset = file size; the rewrite is byte-identical only if the padding is kept.
- The 11 (reference) / 10 (digital-a) "video LBX" are Smacker `SMK2` files, not archives; no other foreign format.
- Entry types (hypothesis): ~6.5k image entries with a self-describing header (w, h, 0, frames, ?, flags, frame offset
  table), ~4.3k text/record tables (u16 count, u16 record size, payload), 96 WAV, fonts as 12544-byte blocks.
- Tool: `original/tools/lbx.py` (`list`, `survey`, `roundtrip`, `extract`), tests in `original/tools/tests/`.
- Generic technique for `dos-game-re`: prove a container parser by rewriting it with recomputed offsets and
  byte-comparing over the whole data set; hidden header padding must be stored.
