---
title: Supported versions
description: Which copies of Master of Orion II the OpenMOO2 import recognises, from the box CDs to the GOG and Steam versions, and what to know about each.
sidebar:
  order: 2
---

OpenMOO2 needs your own copy of the game. The import recognises the version of your copy by checking every data file
against a table of known files (by their SHA-256 hash), so it does not matter where the files are or which store
installed them. OpenMOO2's Classic mode is built to play like the last official version, 1.31. Its rules come from
OpenMOO2's own rule tables, never from the game's program file, so the game will not depend on which supported copy
you have.

## Recognised copies

| Your copy | Recognised as | What to know |
| --- | --- | --- |
| GOG or Steam version, English | `digital-1.40b-en` | the 1.31 data with seven revised data files |
| GOG or Steam version, German | `digital-1.31-de` | the official German 1.31 |
| Box CD 1.31 (copied to a folder or as a disc image) | `cd-1.31` | all text languages; the English texts on this CD are still those of 1.30 (see below) |
| English 1.31 installation, also with the community 1.50 patch | `installed-1.31-en` | the 1.50 patch adds its own files and changes none of the original data files, so the import reads the original data |
| Box CD 1.30 or 1.1, installation 1.2 | `cd-1.30`, `cd-1.1`, `installed-1.2-en` | older than 1.31: add the official 1.31 patch and it becomes 1.31 (see below). 1.30 also works without it; 1.1 and 1.2 need it |

Disc images can be given directly: ISO, BIN/CUE, IMG/CCD and MDF/MDS. A copy that matches none of these well enough is
not imported unless you ask for it with `--allow-unknown`.

## Languages of the texts

A box CD and the German versions of GOG and Steam hold the texts in English, German, French, Spanish and Italian. OpenMOO2
starts in the language in which the original of your copy starts: the French box in French, the German ones in German.

- **To change it:** the last page of the import has a button "Texts of the game" (key T). Later: settings (F10), page "Interface",
  row "Texts of the game". It takes effect at the next start. In Classic, open the import once more with `--import-screen`, or
  write `data_language = fr` (or `en`, `de`, `es`, `it`) into the configuration file.
- **Your saves still work.** Names that are written in them keep their language. Recorded turns can be watched only in the
  language in which they were played.
- **Only one language on your copy:** then there is nothing to choose, as with the English versions of GOG and Steam.
- **Polish:** the original was never translated into Polish. Choose English or another language of your copy.
- The windows that OpenMOO2 adds speak German with German texts and English with all others. The row "Language" on the same
  page changes that.

## Older copies and the official 1.31 patch

OpenMOO2 is made for version 1.31, the last official one. If your copy is older, give the import two things: your copy
(the CD in the drive, a disc image or a folder) and the official 1.31 patch (its archive or the unpacked folder). The
import puts the files of the patch in place of the older ones, and your game is version 1.31. You do not have to install
anything, and your copy itself is never changed.

- **The import screen asks for the patch by itself** when it finds an older copy (button "Patch 1.31..."). On the command
  line, name both with `--source`, in any order.
- **The patch comes in English and German.** The English one fits every older copy. The German one is for a copy with
  German texts; the 1.30 box CD can take both. French, Italian and Spanish texts stay as they are on your copy, since
  the official patch does not have them.
- **Versions 1.1 and 1.2 need the patch.** They lack files that came with later versions, so no game can be started or loaded from them. The import takes
  them and tells you; the program says it again at every start until you add the patch. Use the English patch: these versions
  have English texts only. There is no main menu and no settings until then; start the program with `--import-screen`. If you
  have named an installed game of 1.1 or 1.2 as the data folder, name an empty folder and import the game and the patch into it.
- **Version 1.30 without the patch** imports as it is. You can add the patch later: open "Other copy of the game..." on the page
  "Interface" of the settings (F10). The CD is not needed again.
- **Only the unchanged patch is used.** The import checks each of its files. If something is missing or different, or the
  patch does not fit your copy, it says so and leaves the patch out.

OpenMOO2 does not contain the patch, and this project does not offer it: its files belong to the publisher of the game.

## Facts about the GOG and Steam versions

Checked by comparing the files of both versions (2026-12-13):

- **Both carry the same game files**, bit for bit. They differ only in the DOSBox package around the game (DOSBox
  version, sound settings, where saves are kept).
- **GOG's version choice "1.31" has the same game files as its choice "1.40b".** Only the DOSBox package differs. For
  the import the choice therefore makes no difference; only the language does.
- The English versions start a community update of the DOS program (1.40b23), the German versions the official German
  1.31 program. OpenMOO2 plays with the data files only, so this does not change the game. From the program file
  it reads a single number: the language in which the original starts.

## Finding your copy

Without a folder given, the import looks for the GOG version (Windows: GOG's registry entry; Linux: the usual Heroic,
Lutris and Wine places) and the Steam version (Steam's list of libraries on Windows and Linux). Any other copy (a
folder, a disc image) is given with `--source`. Several sources can be given at once; the first game among them is the main source.

## English 1.31 texts

The 1.31 box CDs still carry the English texts of version 1.30, and so does the German GOG and Steam version. If your main
source is such a copy, add an English 1.31 installation (for example the English GOG or Steam version) as a second `--source`: the import then takes the six
English text files from it, each checked against the hash of the official 1.31 file. The official English 1.31 patch
archive is also accepted as a source, but it only contains two of the six files. Without an English 1.31 source the
import keeps the 1.30 texts and says so once.
