# 0001: Reference edition 1.31 and the game versions the import must support

- Date: 2026-12-13
- Status: accepted (owner)

## Context

The game exists in several official patch levels (1.1, 1.2, 1.3, 1.31) and with two community patches (1.40b23,
1.50/1.51). From 1.3 on, one multilingual CD holds all text languages (English default, French, German, Italian,
Spanish, Polish). Static inspection of the owner's copies (see `original/README.md`, "Edition and hashes") shows one
base build: the data files of 1.31, of the current digital re-releases and of installs patched to 1.50 are identical
or differ only in text variants. Only the executables differ.

## Decision

- **Reference edition: official 1.31** (the owner's own complete 1.31 CD content, all text languages). All reverse
  engineering, offsets and "identical to the original" claims refer to its DOS executable first. Comparison builds:
  the community 1.40b23 executable (what most players own today) and 1.1 (the oldest build).
- **The import of the player's own game data must work at least with** (game assets can never be shipped):
  - the English and German retail CDs (any official version, 1.1 to 1.31), as a disc image or an installed folder;
  - the current GOG and Steam versions (DOS game in DOSBox: 1.31 data with the community 1.40b23 executable);
  - installed game folders updated with the community 1.50/1.51 patch.
  Other languages are a bonus: they come for free from the multilingual 1.3x data.
- **Community patch changes become options:** fixes and changes of the community patches may be implemented in the
  remake, but only as optional settings; the official 1.31 rules stay the default of the faithful mode.

## Reasons

- 1.31 is the last official build and the one the community patches start from; it is complete and contains every
  text language.
- Most players own the GOG or Steam version or an install upgraded with a community patch, so the import has to
  cover them, not only original discs.

## Consequences

- The importer reads the game data files only and must not depend on the executable (community patches replace it).
  It recognises a source by file hashes, accepts disc images (ISO and raw BIN/CUE) and installed folders, and maps
  the text variants of 1.30/1.31 and the language sets.
- The edition table with hashes lives in `original/README.md`; every newly supported version gets its hashes there.
- The community patches are analysed in `docs/re/community-patches.md`; which changes become options is decided per
  change later.

## Amendment (owner, 2026-12-13, ADR 0006)

Rule values are not imported at all: the remake ships its own published rule tables (Classic = official 1.31
values), so every player gets the same game whatever the installer. The import covers graphics, sounds, music and
texts from the player's data files only.

## Amendment (issue #34, #39, 2026-12-13): several sources, English 1.31 texts, older data

- **Disc images** (ISO, BIN/CUE, IMG/CCD) and installed folders are read directly (#32); the import may use several
  sources at once.
- **English texts:** a box CD of 1.31 carries the 1.30 English string tables. The importer takes all files from the
  *main* source (the first) and replaces only the six English-only text files (`HESTRNGS`, `HELP`, `IFONTS`,
  `WARNING`, `INSTALL`, `FILEDATA`) by files of another source whose SHA-256 is an official 1.31 English text file
  (English install, English GOG or Steam; the German ones supply only their two German text files, #628). The six files that share their name with the French, German and Spanish texts
  (`DIPLOMSF/G/S`, `EVENTMSF/G/S`) are never replaced, so a box language is never overwritten. Without an English
  1.31 source the CD's files are imported and the result says so (`english_texts` = `1.30`). Classic mode needs the
  exact 1.31 texts; whether the remake then refuses, warns or falls back is decided with the Classic mode work.
- **Older data** (1.1, 1.2, 1.30) is recognised and imported with a warning that lists how far it is from 1.31 (files
  that differ, files missing against an English 1.31 game); it is never refused, since it is the player's own copy.

## Amendment (owner, 2026-12-24, #584, S83): the official patch over an older copy

- An older copy (1.1, 1.2, 1.30) given together with the complete official 1.31 patch is imported as version 1.31: all
  files of the patch replace the older ones in the imported data. The import screen asks for the patch by itself when it
  finds an older copy, and the patch can be added after the import.
- Only patches known by the hashes of all their files are used, and only where the outcome is a 1.31 edition of the
  table; otherwise the older data is imported as before and the reason is said.
- The project does not host the patch and has no link to it: its files belong to the publisher.
