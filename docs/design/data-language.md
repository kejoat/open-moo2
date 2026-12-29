# The language of the game's texts (#1565)

One copy of the original can hold its texts in up to five languages: English, German, French, Spanish, Italian. The original's program is built for one of them
([`../re/setup.md`](../re/setup.md) "Language"); OpenMOO2 reads all of them and shows one. Until #1565 it was always the first one there in the order German, French,
Spanish, Italian, so nobody with a box CD could play in another language than German.

This is a choice about the **data**, not about the look, so Classic has it too. The language of our own windows is another setting (`language`): German with German
texts, English with all others, unless the player has chosen one.

## Which one is taken

`content/data_language.*`, asked through `DataFiles::language()` (once per open folder, the answer stays while it is open):

1. **the player's choice** (`data_language` in the configuration file, `--data-language` over it), when the data have it;
2. **what the original of this copy starts in**: an installed copy says it itself, `language_of_installed_copy()`: the number in the code of `ORION2.EXE`, else the
   digit in `LANGUAGE.INI`, which the installer writes after its own question. The importer notes it in the manifest (`original_language`). A CD or a manifest without
   it: the edition says it (`language_hint` of the edition table: the French box starts in French);
3. **the language of the computer**, when the data have it; not when it lacks a file every game needs and another language is whole, then the first whole one of the old order (a font file does not count, the English letters stand in);
4. the old order: German, French, Spanish, Italian, English.

A language that lacks a file every game needs is not offered (`languages_to_choose`). Chosen all the same, or found by rule 2, the program names the missing file and does not
go on in another language. Files of a language that is not played do not matter.

## Where the player meets it

- **After an import** a button **Texts of the game** (key T) goes round the languages of the copy; a sentence says which one it is and why. Only when nobody can tell (an unknown
  copy; an older one with an official patch, whose program is that of the patch) the sentence asks. The answer goes into the configuration file.
- **Settings, page Interface, "Texts of the game"** (Remake): automatic with the language it finds, and those of the data. With one language the row is dimmed and says so.
- **After an update** whoever gets another language than before without having chosen one is told once, at the first start: which language now, why, and where to change it
  (`changed_texts_notice`, `data_language_told` in the configuration file; also in Classic). A new player learns it from the page after the import.
- **A language the new copy has only in part** cannot stay the choice: the page after the import says so and goes back to automatic.
- **Classic** has no page of ours: the import screen (`--import-screen`) and the configuration file, as the original has its installer.

It counts **from the next start on**: names, pictures and fonts are read once.

## What it does to games

- **Saves** can be loaded in every language. Names written into them (empires, rulers, ships, designs, stars) stay as they are; leaders' titles are taken anew at loading.
- **Recordings** carry the language of every part. Turns calculated in another language are not played, the player is told (`ReplayPlayer::foreign`,
  [`replay.md`](replay.md)); a game that goes on in another language begins a new part.

## Polish

The data have a file for Polish, but its sentences are English: the original was never translated. A player whose computer speaks Polish is told so after the import
and on the settings page, and chooses another language there. `--data-language pl` says the same.

## Sentences the original gets wrong

Some Spanish and Italian sentences name other things than the English ones, but the original gives them the same values. That is a fault of the original, so it stays in Classic without
`fix.ui.values_in_sentences` ([`rule-options.md`](rule-options.md)); what only our program did wrong needed no switch.

## Names in a game

**The rule:** every name in a running game (star, ship, design, ruler, race, leader) is stored in the signs of the fonts of the data that are open, as the original stores it, one byte
a letter. What is typed goes into these signs, what is drawn, copied and searched comes out of them. The Remake (#2147):

- **Typing:** a letter the fonts have is taken as the sign that shows it (`é` with French data is `#`); that sign itself is not taken, because it would show the letter (`&` with
  French data shows `à`). Another letter with an accent becomes the plain one. Not taken are the sharp s when the fonts lack it, and umlauts with English data. Spanish data also refuse `&`: their fonts draw an i there. `ui::name_signs(data)` is the one place that decides it, for keys, pasting and copying.
- **Classic** takes what the original takes: 0x20 to 0x7E without `_`, so `&` shows `à` there.
- **A save** holds these bytes unchanged, so the original can read an exported game. It does not say yet in which language they were written.
- **Open:** a game that goes on with data of another language shows the same bytes with other letters: a star named `Müll` with German data is `M#ll` with English ones, on the map and
  in the search; the same for a person at another computer with other data. The save has to say its language, and loading has to turn the names over once, in memory; the
  recording, the comparison of two games by their rulers and the marks of exploring ships look at the same bytes and have to follow. The plan is in #2149.

## Letters

The fonts of each language show its letters in the place of ASCII signs ([`../re/formats/lbx-text.md`](../re/formats/lbx-text.md) "Letters beyond ASCII").
`render::font_letters()` is the one table; searching, sorting and our own sentences turn names into UTF-8 with it. The French, Spanish and Italian fonts have no picture for
`& < = >` and others any more, which our own windows write: `render::with_own_signs()` brings them back from the English fonts on free codes, and `utf8_to_font_text()` takes
those while such data are open. A letter with an accent typed into a text of our own windows (note, search, build list) becomes its plain letter; searching finds it either way.
In a text of ours, `utf8_to_font_text()` writes a letter of the open data's fonts as the sign that shows it (`render::use_data_letters()`, set by `ui::Assets`) and any other accented letter as the plain one (#1839).

Tests: `tests/content/data_language_test.cpp`, `tests/app/import_screen_test.cpp`, `tests/app/settings_host_test.cpp`, `tests/render/text_test.cpp`.
