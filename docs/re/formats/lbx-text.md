# Text and record tables in LBX archives

Status 2026-12-13 (issues #51, #56). Tool: [`original/tools/lbxtext.py`](../../../original/tools/lbxtext.py) (`tables`,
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
accented letters, the font supplies the glyphs (*verified*, table of codes below).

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
  Only the language an edition was made for has all 397. The other languages' files of the German 1.31 edition have 390
  strings, those of the other editions 393 (counted in the files 2026-12-30, #2504); what the original shows for a
  missing one was not looked at.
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
  used slots (1 to 24 here), header byte 0 chooses the music of the audience while the message stands: 1 the theme of the other race, 0 a hostile one ([`../game-audio.md`](../game-audio.md)); the used slots are contiguous from slot 0
  (verified for all 180 entries by the tool). The game draws one slot at random with its random number generator
  (random(n) minus 1 times 200, [`rng.md`](../rng.md); *verified* by the recorded draws of audiences, [`../diplomacy-audience.md`](../diplomacy-audience.md)).

## Named-message tables

- `MSGENG` (384 records of 1063 bytes) and `ENGMSG` (20 records, an older shorter copy): record = 63-byte
  identifier (an upper case code name, 375 of 384 records have text) + 1000-byte text. The tool shows 375 non-empty
  names.
- `HELP`: entry 0 holds 707 help records of 1403 bytes (layout in "Help records" below; 704 in the other languages of the
  German 1.31 edition: without 441, 705 and 706, the Italian one also without 687 and with one more at 603, #2504). Entries 1 to 16 are
  category lists: records of 84 bytes = 80-byte title + `u32` index of the help record (ascending lists; together they
  name records 1 to 240, the tech list). The help is shown through a "help field" per screen element (the EXE has
  one routine per screen that registers the fields).
- `TECHNAME`: 560 names per language (headerless). `TECHDESC`: 4 entries = two sets, names (38 bytes) and short descriptions
  (100 bytes), 39 and 40 records. `SKILDESC`: 27 officer skills, names (38 bytes) and descriptions (255 bytes).
- `RACENAME` 104 x 20 (race and leader names), `STARNAME` entry 0 13 x 15 and entry 1 829 x 15 (star names), `SHIPNAME`
  672 x 16 (default ship names), `CREDITS` 115 x 127 (the first record is a header, 59 non-empty lines).

## Rule data versus texts

The LBX files hold **few rule numbers**; the big rule tables (tech, buildings, weapons, ...) are in the EXE. Numeric tables
in LBX: `HERODATA` family (67 records of 59 bytes: 15-byte name, 20-byte title, 24 bytes of numbers, two `0xFFFF`
fields among them; one file per language), `RACESTUF` entry 7 and `PLAYSPEC` entry 0 (13 records of 31 bytes: signed picks per race;
`PLAYSPEC` is an older unused copy: its entries 2 and 3 hold half-stale text), `NDATA` (4 x 333, `u16` values and
`0xFFFF` fillers), `FIREPTS` (9 x 784, `u16` pairs: fire positions of ship/hull images, hypothesis), `CUSTMSTR` entry 3
(56 bytes) and `RACESTUF` entry 6 (57 bytes), and `FILEDATA`: a list of 85 game file names (15 bytes + two flag bytes
of 1) next to a 10-byte entry (two equal `u32` values and the count 85, probably a check key). Field meanings:
`HERODATA` see "Leader records", `FIREPTS` see "Fire points", `NDATA` see "NDATA"; `RACESTUF` entries 6 and 7, `PLAYSPEC`
entry 0 and `CUSTMSTR` entry 3 are the race pick costs and stock races named in [`../rule-tables.md`](../rule-tables.md)
section 2.2 (the game reads the `RACESTUF` copies; the `PLAYSPEC` and `CUSTMSTR` entries are older unused copies).

## Leader records (`HERODATA*`, static)

Entry 0 = 67 records of 59 bytes. At game start the **whole record block is copied into the leader array of the game
state** (67 x 59 bytes, the same layout; it is part of savegames); the language files differ only in the title strings (one exception: the
unused `HERODATA` of the German 1.31 has ten kinds of 1.30, [`../rule-tables.md`](../rule-tables.md) section 4.5).
Field meanings, from the code that reads the array (hire, combat bonus, officer screen, hire-gift code), own names:

| Offset | Size | Field | Notes |
|---|---|---|---|
| 0 | 15 | name | NUL terminated |
| 15 | 20 | title | NUL terminated; two records (34 and 41) have an empty title |
| 35 | u8 | kind | 0 = ship officer (31 records), 1 = colony leader (36). A kind 0 leader uses the officer-only skills, kind 1 the colony-only skills |
| 36 | u16 | start experience | 0 (19 records), 60 (26), 150 (13), 300 (7), 1000 (the last two, ids 65 and 66) |
| 38 | u32 | common skill mask | two bits per common skill (normal and improved level) |
| 42 | u32 | kind skill mask | the same for the skills of the leader's kind |
| 46 | 3 x u8 | tech gifts | tech application ids (0 = none) the employing empire receives on hire (records 17, 29, 32, 39, 43, 55, 57; record 65 gets two random ids at game start) |
| 49 | u8 | portrait | picture entry in `OFFICER.LBX` (equals the record index; the three picture sizes use entry bases 21, 210 and 277) |
| 50 | u16 | hire value | 0 in the file, computed at game start from the skill point values plus 1, 3 or 4 per tech gift (by its research cost: below 1000, below 5000, more) |
| 52 | u8 | unused | 0 |
| 53 | s16 | assigned | ship (officer) or colony (leader) the leader serves on, -1 = none |
| 55 | u8 | pool turns | turns a leader has waited in the hire offer pool (the offer text shows 30 minus this); 0 in the file |
| 56 | u8 | flag | 0; set when the leader has reached a new level ([`save.md`](save.md) "Leaders", *verified*) |
| 57 | u8 | status | 0xFF in the file (not yet appeared); 4 = offered for hire; 0 = employed; all values: [`save.md`](save.md) "Leaders" (*verified*) |
| 58 | u8 | owner | employing player, 0xFF = none |

**Skill table (in the EXE, own description):** 54 entries of 18 bytes, one per skill bit: index byte, `u32` bit mask,
kind (0 common, 1 officer-only, 2 colony-only), a `u16` and a `u8` of unknown meaning (hypothesis: cost weights), the
point value of the bit (1 to 8) and a few more small fields. Per kind the bits come in pairs: 20 common bits (10 skills),
16 officer bits (8 skills) and 18 colony bits (9 skills) = **27 skills of two levels**, which equals the 27 entries of
`SKILDESC`. A kind 0 leader tests its `kind skill mask` against the kind 1 entries, a kind 1 leader against the kind 2
entries; the common mask is tested against the kind 0 entries. Bit numbers repeat between the kinds (the masks are kept
apart by kind). `lbxtext.py leaders` shows the masks as hex.

## Fire points (`FIREPTS`, static)

Entry 0 = 9 records of 784 bytes, each 49 groups of 4 points of two `s16` (x, y): pixel positions inside a ship sprite
(52 x 48; the game subtracts the centre 26, 24) from which beam and missile fire starts. The game loads **records 0 to 7
only** (record 8 stays unused) into 8 sets; the set comes from byte 0x11 of the player's race record (0 to 7; players
from 8 up use set 0), the group from a byte of the ship record (offset 0x20, the ship image index, hypothesis), the
point from `(shot number + ship number) mod 4`; the offset is rotated by the ship heading (16 directions). The number
of fire points used grows with the stack size: 1 up to 10 ships (or when a flag is set), 2 up to 29, 3 up to 59, 4 up
to 98, 5 at exactly 99; with an odd count the last shot slot gets no offset. Values: x 6 to 46, y 6 to 43
(`lbxtext.py firepts`).

## NDATA (static)

`NDATA.LBX` (4 records of 333 bytes: one byte plus 166 `u16`, so records 1 and 3 are byte-shifted) is referenced by
**one routine that nothing calls** (a default nebula table setter of the map generator: it would copy 12 pieces of 5
bytes from the entry). No live code path loads the file: treat it as an unused leftover. Its numbers look like per-nebula
shape coordinates (hypothesis only).

## Help records (`HELP` entry 0)

Static, plus the printing path used in the running game. One record = 1403 bytes:

| Offset | Size | Field |
|---|---|---|
| 0 | 80 | title; a **first byte 0x14** means "no heading line" (18 records) |
| 80 | 14 | picture archive name (empty = no picture; 119 records have one) |
| 94 | u16 | picture entry in that archive |
| 96 | u8 | picture frame (0 or 1) |
| 97 | u8 | unused (0) |
| 98 | u8 | category 1 to 16 (the category list that names the record), 0 = none |
| 99 | s32 | next page: 0 = last page, -1 = the following record, else a record number; **at most 9 pages** per help entry (chains here are 1 to 6 pages) |
| 103 | 1300 | help text of the page, NUL terminated; printed through the paragraph printer |

The help box ([`../help-areas.md`](../help-areas.md)) loads every page of the chain, sizes the box from the text height and the pictures, and shows the pages
one after another with a title line per page (unless the title starts with 0x14). A plain text lookup of a help
record reads only offset 103 on. Tool: `lbxtext.py help`, `lbxtext.help_pages`.

**Records by subject** (*read* in the files, 2026-12-31, five languages of 1.31): the category lists 1 to 14 hold 211 technologies, 15 the 16 topics, 16 the 13 modifications of weapons (one of
them, 228, is a placeholder no player should see). 630 to 642 are the pages of the 13 races, in the order of the E strings 645 to 657; 643 is the custom race. **A heading is not always the name used elsewhere:** of the 13 races the
heading differs from the E string in 9 cases in English, 10 in Spanish, 1 in French, none in German and Italian; of 57 technologies looked at it differs from `TECHNAME` in 2 (English), 3 (German), 11 (French), 6 (Spanish) and 1
(Italian). So look a page up by its number, never by its heading.

## Paragraph printer (static; one line break observed in the running game)

Used by help boxes, text boxes, diplomacy speech, event messages and descriptions. It is a separate module from the
font renderer (the font renderer only knows 13 and 20 as "new line" for single strings, [`lbx-fonts.md`](lbx-fonts.md)).

- Input: x, y, maximum width (10 to 640), text, alignment, colour set. Everything outside the 640 x 480 screen is refused.
- Walks the text byte by byte. **TAB counts as a space; space and 0x08 are break candidates** (0x08 only when the
  width so far plus the hyphen glyph still fits); **CR (13) and LF (10) force a line break** (an empty line is kept for CR
  only); every other byte below 0x20 is skipped.
- Width: sum of the glyph widths of the current font plus the letter spacing per glyph. A glyph that would pass the
  maximum width (a space never does) breaks the line at the last candidate; a break at 0x08 appends a hyphen to the
  line (when not even the first character after the 0x08 fitted, the hyphen stands one hyphen width further right: the pen restored at the break,
  0x1041BB, already includes it; *verified* with a capture of a German building description, #264); without a candidate the line breaks inside the word. Trailing spaces are removed (one character always stays).
- Alignment values 0 left, 1 centred, 2 right, 3 justified (the last line of a justified paragraph is printed left). A
  measure-only mode only records the widest line.
- Printing stops when the next line would pass the bottom of the screen; the height used is remembered.
- A second entry, the **squeeze printer**, takes a maximum height: while the measured height is larger it reduces the
  letter spacing (down to 3) and the font size step by step, then falls back to the next smaller font, and prints.
- `lbxtext.wrap_paragraph(text, width, glyph_width, spacing, hyphen_width)` reproduces the line breaking (tested with
  synthetic widths). Observed in the running game: a long centred diplomacy answer broke before its last word, so that
  word stood alone on the second line, as the rule predicts.

## Letters beyond ASCII: the language fonts (issue #72)

The strings are single bytes without a code page: the letters of a language that ASCII lacks use codes of the printable
range that ASCII uses for symbols, and the **language's own font file** (`FONTS` + language letter `G F I S`, entry 0, see
[`lbx-fonts.md`](lbx-fonts.md)) holds the matching glyphs at those codes; the English `FONTS.LBX` has other glyphs there.
A viewer that draws the bytes with ASCII shapes therefore shows brackets, `#`, `$` and `|` inside words.
*Observed 2026-12-15 in the 1.31 German install (frequency of the codes in the string tables, context in the words, and
the glyphs drawn by the viewer from `FONTSG.LBX`):*

| Code | Shows as (German font) |
|---|---|
| 0x5B `[` | a-umlaut (lower case) |
| 0x5D `]` | A-umlaut (capital) |
| 0x7B `{` | O-umlaut (capital) |
| 0x7D `}` | o-umlaut (lower case) |
| 0x23 `#` | u-umlaut (lower case) |
| 0x24 `$` | U-umlaut (capital) |
| 0x7C `\|` | sharp s |

The other bytes 0x20-0x7F keep their ASCII look (0x5C and 0x7E occur rarely and were not identified). The game selects the font
archive with the language byte (static); that the German strings are printed with `FONTSG.LBX` is *verified* (2026-12-18,
#220: the German 1.31 original draws the colony build screen's item names and the colonies list with the umlauts and the
sharp s; the remake takes the fonts, blend colours and palettes of the data's language file, `ui::Assets::font_archive_name`). The French, Spanish and Italian sets work the same way
(*verified* 2026-12-27 in the glyphs of `FONTSF`, `FONTSS` and `FONTSI` and in the words of all their texts, #1565; `render::font_letters`):

| Code | French | Spanish | Italian |
|---|---|---|---|
| `#` | e acute | inverted exclamation mark | e acute |
| `$` | a circumflex | inverted question mark | |
| `&` | a grave | (an i, in no word) | a grave |
| `<` | c cedilla | a acute | |
| `=` | e circumflex | U acute | |
| `>` | e grave | A acute | e grave |
| `[` | i diaeresis | E acute | |
| `]` | i circumflex | e acute | |
| `` ` `` | | u acute | |
| `{` | o circumflex | i acute | i grave |
| `\|` | u circumflex | n tilde | o grave |
| `}` | u grave | o acute | u grave |

Three pictures of the Spanish set are wrong (*read* in the glyphs, 2026-12-31, #2833): in the smallest font the o acute is empty and one dot wide
and the e acute no letter one can read, and in the two smallest the capital E acute is an O. The Remake draws them from the plain letters
(`render::with_whole_letters`), Classic shows them as they are. In the smallest fonts other letters stand without their accent, too.

An empty place keeps its ASCII look: in fonts 2, 3 and 4 no other code from 0x21 to 0x7E differs from the English set (*verified* 2026-12-29, glyph by glyph). The viewer
(issue #72) draws a text archive with the font of its language (`ESTRGERM`, `HGSTRNGS`, `DIPLOMSG`, `GER_HELP` and the like
-> `FONTSG.LBX`, else `FONTS.LBX`), font number 1, and shows the codes below 0x20, 0x80 and up as tokens in its own font.

## String control codes (partly verified)

Bytes below 0x20 and from 0x80 up are codes. Counts in the 1.31 English files (tool `codes`): 0x08 x129 (all in
`TECHNAME`: a hyphenation point inside long German words; in the English file too, hypothesis), 0x09 x7, 0x0A x134 (line
break; in `KENTEXT`, `ESTRINGS`, `HESTRNGS`, `RSTRING0`; hypothesis), 0x0C x1, 0x0D x8, 0x14 x18 (in `HELP`), 0x1B x1. Of
these the font renderer treats 13 and 20 as "new line" (verified, [`lbx-fonts.md`](lbx-fonts.md)); the paragraph
printer (section above) uses 0x08 as a soft hyphen (static: the 129 uses in `TECHNAME` are hyphenation points), 0x0A and
0x0D as line breaks, 0x09 as a space and ignores the rest; 0x14 as the first byte of a help title means "no heading".

**Placeholders 0x80 to 0x95** are replaced by the game before printing; the substitution routine depends on the message
family, so the same code can mean different things:

| Family | Codes used | Substitution (static, from the three decoders) |
|---|---|---|
| `BILLTEXT`, `JIMTEXT*`, `COUNCMSG` and others read through the common decoder | 0x80-0x8a | 0x80 leader (emperor) name of player A; 0x81 star name; 0x82 a number; 0x83 and 0x85 a tech application name; 0x84 leader name of player B; 0x86/0x87 race name of A/B; 0x88 a "n.m" value (year); 0x89 a tech field name; 0x8a planet name |
| `EVENTMS?` | 0x80-0x92 | 0x80 planet name of the event colony; 0x81/0x82 numbers; 0x83/0x84 a plural ending (English only) chosen by a count; 0x85/0x8a race names; 0x86/0x87 and 0x8c-0x8e names from string lists; 0x88 leader name; 0x89/0x8b star names; 0x8f-0x92 a possessive or "the" prefix text plus race name, or the word for the human player |
| `DIPLOMS?` | 0x80-0x95 | see the table below |

Decoded text is limited to 200 characters, and an over-long result stops the game with a message.

**Diplomacy decoder (static; 0x80, 0x81 and 0x83 verified live 2026-12-13).** The decoder is called with the message
number, the speaker (the AI empire) and the addressed empire (the human); the other values come from the speaker's
relation arrays about the addressed empire (offsets in the player record, own description). It picks one of the used
slots of the entry at random, replaces the codes and writes the result into a caller buffer.

| Code | Replaced by |
|---|---|
| 0x80 | leader name of the **addressed** empire (verified) |
| 0x81 | race name of the addressed empire (verified) |
| 0x82 | race name of the speaker |
| 0x83 | leader name of the speaker (verified) |
| 0x84, 0x85 | the article "a" / "an" chosen by the first letter of a text (English only; other languages a fixed text) |
| 0x86, 0x93 | name of the star stored in relation slot 0x67f (the star the message is about); used by the messages 0x17, 0x20, 0x2B, 0x34, 0x3D, 0x50, 0x92 and 0x97 only, the same in the five languages of 1.31 (*static*) |
| 0x87, 0x88, 0x91 | race name of the third party (relation slot 0x787: war target, alliance partner, ...) |
| 0x89 | tech application name of the tech stored by the caller |
| 0x8a | treaty name taken from the relation slots 0x627 (values 1 and 2), 0x62f or 0x637 |
| 0x8b | leader name of the third party |
| 0x8c | attitude word chosen from slot 0x6e7 (values 1 to 4: four entries of `JIMTEXT2`, else a stub) |
| 0x8d | name from a 19-byte-stride name list indexed by slot 0x66f |
| 0x8e | stardate as "n.m" (counter divided by 10, remainder) |
| 0x8f | nothing |
| 0x90, 0x95 | the traded item: a gold amount "n BC" (slot 0x777), a star system (0x7b7), a tech name or a stat word |
| 0x92 | treaty/relation name from slot 0x6df (values 0 to 6 from the name list, 7 and 8 two fixed words) |
| 0x94 | race name of the player in slot 0x7f6 |

The header **flag byte** of a `DIPLOMS?` entry selects which of two values is copied into the speaker's mood/animation
state after the message (the selection is static; the purpose is hypothesis). 14 message numbers show the
text of the entry **before** theirs and append JIMTEXT2 message 69 (*static*, 0x1D565; list in
[`../diplomacy-audience.md`](../diplomacy-audience.md) "An empire asks"), and 0x6A shows entry 0x69; the other numbers are plain. `lbxtext.DIPLOMACY_PLACEHOLDERS`
holds the table.

*Verified live (2026-12-13, headless, English install):* with a contact forced in memory, the greeting of the race 2
ambassador on the diplomacy screen was found as one NUL terminated string in the decoder buffer (data linear 0x3B0654)
and equalled the template with 0x80 and 0x83 replaced by the human's and the ambassador's leader names (template in
`DIPLOMSE` entry 128, slot 12: header flag 1, 17 used slots); a trade-treaty answer (entry 133, slot 6) showed 0x81
replaced by the addressed race name, and a refusal and an accepted-gift answer again 0x80 and 0x83. The hire offer
popup of a leader uses printf formats of the E strings, not these codes.

## Open points

- The binding table that connects the string numbers to game variables (a remake needs the number to use mapping per
  string; it can be derived from the binding routine).
- Glyph widths per font for an exact wrap check against the screen.
- Leader record bytes 52 and 56, status values other than 4, 0 and 0xFF; the unknown `u16`/`u8` fields of the skill table;
  the live check of the codes 0x82 and 0x84-0x95 (the diplomacy screen can be
  reached headless: force the contact bytes in memory, click AUDIENCE, then the race portrait).
