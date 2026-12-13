# Text and record tables in LBX archives

Status 2026-12-13 (issue #51). Tool: [`original/tools/lbxtext.py`](../../../original/tools/lbxtext.py) (`tables`,
`survey`, `dump`, `codes`), tests `original/tools/tests/test_lbxtext.py` (synthetic data only). Container and
entry survey: [`lbx.md`](lbx.md); string control codes of the font renderer: [`lbx-fonts.md`](lbx-fonts.md). Own wording; no
game texts in this page, only layouts, counts and a few control-code bytes. Marks: *verified* = observed in the running
1.31 English install (headless DOSBox, 2026-12-13) or checked over all five 1.31 language installs with the tool;
*static* = read from the EXE (Ghidra) and the files, not observed running; everything else *hypothesis*.

C++ port (issue #54): `src/formats/src/text.cpp`, `sound.cpp`, tool commands in [`docs/tools/text.md`](../../tools/text.md) and [`docs/tools/sound.md`](../../tools/sound.md); the data-gated test compares every entry with `lbxtext.py digest`.

## Table entry (verified)

An entry of a text or record archive is

| Offset | Size | Field |
|---|---|---|
| 0 | u16 | record count `c` |
| 2 | u16 | record size `s` |
| 4 | `c * s` | records, back to back |

and `4 + c*s` equals the entry size exactly for every table in the data archives (tool `lbxtext.py tables`; the
entries that are not tables are listed below). The EXE reads such an entry through one loader routine that is told the
record size it expects and stops with an "incorrect record size" error when the stored size differs (*static*; also
how the language string tables are rejected when they belong to another build). The loader can also read a part of
a table (first record, record count; -1 = to the end) (*static*).

Not every archive with a table-shaped entry holds text: some picture archives store raw bitmaps with the same shape
(`u16 width, u16 height, w*h` bytes; e.g. small icons in `RACEICON`, `PLNTSUM`, `COLONY2`). The tool therefore classifies
only the archives named in the table below.

Text inside records is plain bytes up to the first NUL. **The bytes after the NUL are not cleaned**: they are leftovers
of the tool that built the archive (parts of longer earlier strings), so a faithful reader must stop at the first NUL and
a faithful writer has to keep the record size. Characters: ASCII; the language sets use some ASCII slots (`{ | }`) for
accented letters, the font supplies the glyphs (*hypothesis*, from word shapes).

## Layout kinds (verified by tool over the 1.31 installs, en/de/es/fr/it)

| Kind | Shape | Archives |
|---|---|---|
| packed string block | `count = 1`, one big record, NUL separated strings back to back, zero padding at the end | `H?STRNGS`, `ESTRINGS`, `ESTR{FREN,GERM,ITAL,POLI,SPAN}`, `RSTRING0..5` |
| message entry | `count = 1`, record = one NUL terminated string (fixed size per archive); one message per entry, entry index = message number | `JIMTEXT`, `JIMTEXT2` (100), `BILLTEXT`, `BILLTEX2` (100), `KENTEXT`, `KENTEXT1` (100), `COUNCMSG`, `ANTARMSG` (200), `EVENTMS?` (300), `MAINTEXT`, `MAIN{FREN,GERM,ITAL,SPAN}` (600) |
| diplomacy entry | `count = 1`, record 5202 = 2 header bytes + 26 slots of 200 bytes | `DIPLOMS?` (180 entries) |
| text records | `count` records of one size, first string of each record | `RACENAME`, `SHIPNAME`, `STARNAME`, `SKILDESC`, `TECHDESC`, `CREDITS`, `MSGENG`, `ENGMSG`, `HELP` and the `*_HELP` language sets |
| mixed records | text fields plus binary numbers | `HERODATA/F/G/I/S`, `NDATA`, `FIREPTS`, `FILEDATA`, `RACESTUF` entry 7, `PLAYSPEC` entry 0 |
| headerless packed strings | no table header: the whole entry is NUL separated strings; one entry per language | `TECHNAME`, `CUSTMSTR` 0-2, `RACESTUF` 0-5 and 8-13, `PLAYSPEC` 1-2 |
| small binary | numbers only | `CUSTMSTR` 3, `RACESTUF` 6, parts of `PLAYSPEC` |

Totals (tool `survey`, 1.31 English install; strings counted as in the layout kind): 37 data archives, 15,036 strings;
entries by kind: message 3,022; diplomacy 720 (4 identical-shaped language files of 180); packed block 3; headerless
packed 23; text records 30; mixed records 7; small binary 3. The 1.31 German install adds the language sets (64 files,
26,121 strings, 16 packed blocks); the Spanish/French/Italian installs have the same shape (64 files, 26,145 strings).
The four `DIPLOMS?` and four `EVENTMS?` files of the English install carry identical English text (the game opens the
file of the selected language; the other languages come with the language installs).

## Language selection (static + verified)

The program keeps one language byte (0 = English, 1 = German, 2 = French, 3 = Spanish, 4 = Italian, 5 = Polish) and
builds the archive names from it: `H` + letter + `STRNGS` (E, G, F, S, I; any other value falls back to English),
`rstring<N>` with the language number, `EVENTMS`/`DIPLOMS` + letter, `MAIN*` and the `ESTR*` set. Entry 0 of each is the
whole table. The per-entry language tables (`TECHNAME`, `RACESTUF`, ...) are indexed by the language number
(entry 5 repeats the English text: there is no Polish text in the 1.31 files).

## The three global string tables

All three are loaded once at start (and on a language change) into memory; the code addresses a string by its **number**
(index), never by name. *Verified 2026-12-13 in the running game (English install, main menu / new game screen):*

| Table | Entry | Content | Number of strings |
|---|---|---|---|
| E strings (`ESTRINGS`) | `count 1, size 21000` | UI texts and printf formats (many are used as format strings) | 812 (the rest of the 21,000 bytes is zero padding) |
| H strings (`HESTRNGS`) | `count 1, size 13521` (English; the size is checked per language, the German file has 15,617, the French 16,525) | game-rule texts: messages, tech requirements, tooltips | 397 |
| R strings (`RSTRING0..5`) | `count 1, size 6500` | extra strings, bound to variables by several screens | 177 (1,500 bytes padding) |

- E strings: the payload is copied byte for byte (verified: all but 3 bytes equal the file; the game lower-cases a file
  name inside the block at run time, so the block is writable) and a table of 812 four-byte pointers is built by
  scanning for NULs. String number `n` = the n-th NUL terminated string. Verified with the "difficulty" label of the
  new-game screen (string number 545) found at the pointer of entry 545.
- H strings: the payload is copied to a buffer of 16,500 bytes and a table of 397 `u16` offsets is built; the
  load routine reports a too long string ("String ... Too Long") when one exceeds a per-language maximum (385 for English).
  Verified: the offset table in memory equals the offsets computed from the file for all 397 strings, buffer identical.
- After loading, a long routine binds several hundred strings by number to named variables (labels, month names, race
  report formats, ...); that is the interface the remake needs: **a string table by number, not by name**.

## Message archives

`lbx_text_copy(archive, entry, buffer, max_length)` (own name) copies the first string of entry `entry` of the named
archive into a caller buffer and fails with a message naming the entry, the archive and the length when the string is
too long (*static*). The callers pass fixed archive names and constant entry numbers, for example the diplomacy and
council screens read their labels from entries of `JIMTEXT`/`JIMTEXT2` (maximum lengths 30, 40, 20, 50), the officer
screens use `KENTEXT` for numbers below 80 and `KENTEXT1` for the rest (number minus 80).

- `MAINTEXT` entries are 600-byte descriptions (race pick and planet special descriptions); the text is one run of
  characters that the paragraph printer wraps. 14 entries per language.
- `EVENTMS?` entry = one event message (152 entries, 99 with text in the English file; 300 bytes max).
- `DIPLOMS?`: **each entry is a set of alternative wordings** of one diplomacy message: header byte 1 is the number of
  used slots (1 to 24 here), header byte 0 is a 0/1 flag (meaning unknown); the used slots are contiguous from slot 0
  (verified for all 180 entries by the tool). The game draws one slot at random with its random number generator
  (static: random(n) minus 1 times 200, [`rng.md`](../rng.md)).

## Named-message tables

- `MSGENG` (384 records of 1063 bytes) and `ENGMSG` (20 records, an older shorter copy): record = 63-byte
  identifier (an upper case code name, 375 of 384 records have text) + 1000-byte text. The tool shows 375 non-empty
  names.
- `HELP`: entry 0 holds 707 help records of 1403 bytes (title, an optional picture archive name, small numbers, then a
  1300-byte help text starting at record offset 103). The title is at offset 0 (80 bytes). Entries 1 to 16 are
  category lists: records of 84 bytes = 80-byte title + `u32` index of the help record (ascending lists; together they
  name records 1 to 240, the tech list). The help is shown through a "help field" per screen element (the EXE has
  one routine per screen that registers the fields).
- `TECHNAME`: 560 names per language (headerless). `TECHDESC`: 4 entries = two sets, names (38 bytes) and short descriptions
  (100 bytes), 39 and 40 records. `SKILDESC`: 27 officer skills, names (38 bytes) and descriptions (255 bytes).
- `RACENAME` 104 x 20 (race and leader names), `STARNAME` entry 0 13 x 15 and entry 1 829 x 15 (star names), `SHIPNAME`
  672 x 16 (default ship names), `CREDITS` 115 x 127 (the first record is a header, 59 non-empty lines).

## Rule data versus texts

The LBX files hold **few rule numbers**; the big rule tables (tech, buildings, weapons, ...) are in the EXE. Numeric tables
in LBX: `HERODATA` family (67 records of 59 bytes: 15-byte name, 28-byte title, 16 bytes of numbers and two `0xFFFF`
fields; one file per language), `RACESTUF` entry 7 and `PLAYSPEC` entry 0 (13 records of 31 bytes: signed picks per race;
`PLAYSPEC` is an older unused copy: its entries 2 and 3 hold half-stale text), `NDATA` (4 x 333, `u16` values and
`0xFFFF` fillers), `FIREPTS` (9 x 784, `u16` pairs: fire positions of ship/hull images, hypothesis), `CUSTMSTR` entry 3
(56 bytes) and `RACESTUF` entry 6 (57 bytes), and `FILEDATA`: a list of 85 game file names (15 bytes + two flag bytes
of 1) next to a 10-byte entry (two equal `u32` values and the count 85, probably a check key). Field meanings of the
numeric tables are not decoded yet; they overlap the rule-table work (#41, #48).

## String control codes (partly verified)

Bytes below 0x20 and from 0x80 up are codes. Counts in the 1.31 English files (tool `codes`): 0x08 x129 (all in
`TECHNAME`: a hyphenation point inside long German words; in the English file too, hypothesis), 0x09 x7, 0x0A x134 (line
break; in `KENTEXT`, `ESTRINGS`, `HESTRNGS`, `RSTRING0`; hypothesis), 0x0C x1, 0x0D x8, 0x14 x18 (in `HELP`), 0x1B x1. Of
these the font renderer treats 13 and 20 as "new line" (verified, [`lbx-fonts.md`](lbx-fonts.md)); the paragraph
printer is a separate module (not analysed).

**Placeholders 0x80 to 0x95** are replaced by the game before printing; the substitution routine depends on the message
family, so the same code can mean different things:

| Family | Codes used | Substitution (static, from the three decoders) |
|---|---|---|
| `BILLTEXT`, `JIMTEXT*`, `COUNCMSG` and others read through the common decoder | 0x80-0x8a | 0x80 leader (emperor) name of player A; 0x81 star name; 0x82 a number; 0x83 and 0x85 a tech application name; 0x84 leader name of player B; 0x86/0x87 race name of A/B; 0x88 a "n.m" value (year); 0x89 a tech field name; 0x8a planet name |
| `EVENTMS?` | 0x80-0x92 | 0x80 planet name of the event colony; 0x81/0x82 numbers; 0x83/0x84 a plural ending (English only) chosen by a count; 0x85/0x8a race names; 0x86/0x87 and 0x8c-0x8e names from string lists; 0x88 leader name; 0x89/0x8b star names; 0x8f-0x92 a possessive or "the" prefix text plus race name, or the word for the human player |
| `DIPLOMS?` | 0x80-0x95 | player and race names of the speaker/recipient/third party, a tech name, a treaty text, an amount ("n BC"), a year; the exact slot meaning is hypothesis |

Decoded text is limited to 200 characters, and an over-long result stops the game with a message.

## Open points

- Exact field meanings of the numeric tables (`HERODATA`, `NDATA`, `FIREPTS`, `RACESTUF` 6/7, `CUSTMSTR` 3) and of the help
  record fields between offset 80 and 102.
- The paragraph printer (word wrap, line break codes) and the language font slots for accented letters.
- The binding table that connects the string numbers to game variables (a remake needs the number to use mapping per
  string; it can be derived from the binding routine).
- The 0x80-0x95 meanings of the diplomacy family beyond the grouping above, the header flag byte of `DIPLOMS?`.
