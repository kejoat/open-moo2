# The font for long texts (issue #1726, decision S101)

Status 2026-12-27: **built** with step E4 of the campaign editor ([`campaign-editor-steps.md`](campaign-editor-steps.md) section 3.12). Remake only; Classic never shows it.

The game's own fonts are small and have no letters of other languages. Texts an author reads and writes for a long time therefore stand in **Inter** ([github.com/rsms/inter](https://github.com/rsms/inter),
version 4.1, SIL Open Font License 1.1). Headings, buttons, names on a star map and everything a player of a campaign sees keep the game's letters.

## How it comes into the program

| Step | Where |
|---|---|
| The project's own file `InterVariable.ttf`, unchanged, by the address of the release's commit and its SHA-512 | recipe `cmake/vcpkg-ports/openmoo2-inter`; downloaded and kept like every library |
| A tool of the build checks its SHA-256 (another file stops the build and both values are named) and makes pictures of the letters | `src/ui/tools/make_reading_letters.cpp`, called in `src/ui/CMakeLists.txt` |
| The pictures are tables in the program | `ui/reading_font` |
| The licence text lies in every package as `licenses/openmoo2-inter.txt`, like those of the libraries | `cmake/OpenMOO2Install.cmake` |

The program opens no font file and none is shipped. The tool reads the file itself; no library for fonts is needed, neither at build time nor in the program.

## The pictures

- **Six sizes**, named by the height of a small x: 7 to 12 pixels. The font's own size is about 1.8 times that (12.8 to 22 pixels).
- **Letters stand on whole rows.** The tops of x and H are pulled onto a row, and round letters lose what reaches over it: at these sizes a grey row above and below every line is all one would see of it. Sideways each letter takes the
  place within a pixel where its upright strokes are sharpest.
- **Capital I has bars, small l has a tail:** the second forms the font brings (its features `cv08` and `cv05`), so I, l, 1 and | cannot be mistaken. The usual forms are not in the program at all.
- **529 letters** in each size: Latin with its marks, Greek, Cyrillic, the signs of a text. Another sign shows as a question mark. More letters are one line in `kRanges` of the tool.
- A pixel has 16 steps from ground to letter, mixed with what lies under it and matched to the palette of the screen (`ReadingInk`).
- About 200 KB in the program.

## What may be typed

The letters are there for reading in every language. **What a field takes is still what the game's fonts can draw** ([`text-fields.md`](text-fields.md)): the player of the campaign reads the words in the game's own box, and a letter
that is missing there must not be typed here. A field whose text is shown in this font alone may take all of them; the first will be the table of texts (step E7).

## A new version

The commit and both hashes in `portfile.cmake`, the version in its `vcpkg.json`, the SHA-256 in `src/ui/CMakeLists.txt`, the line in `THIRD_PARTY_NOTICES.md`; `scripts/check_libraries.py` says when there is one
([`../release.md`](../release.md)). Then look at the letters in all sizes.

## Tests

`tests/ui/reading_font_test.cpp`: I, l, 1 and | differ in every size by at least a stroke, every letter of the languages has a picture, letters stand on whole rows and stay inside their line, broken text shows as question marks.
