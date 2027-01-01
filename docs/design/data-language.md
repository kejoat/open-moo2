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

**Older texts of the other languages (#2504).** Only the language an edition was made for has the whole tables. In the German edition of 1.31 the other four are older; in the
other editions only their H strings are. `ui::Assets` brings both to the state of the whole ones when it reads them (`src/ui/src/late_words.cpp`), in Classic too:

| Table | Whole | Older | What was wrong until 30 December 2026 |
|---|---|---|---|
| H strings | 397 | 390 or 393 | the map asks for 392: no map opened with the German edition in English, French, Spanish or Italian. The setting "ship initiative" (391) and the facts of a planet (393 to 396) had no words |
| help pages | 707 | 704 | page 441 (ship initiative) is missing, so from there on a right click showed the page of the next field. The Italian help has one page too many at 603 and lacks 687 |

The missing words are our own, one set for each language. String 390 stays blank, as in most whole tables. All other tables and message archives count alike in every language and edition.
An H table shorter than any edition's is damaged and still named as a fault. What an edition older than 1.31 lacks in its own language is another matter and was not looked at here.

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

- **Saves** can be loaded in every language. Names written into them (empires, rulers, ships, designs, stars) keep their letters ("Names in a game" below); leaders' titles are taken anew at loading.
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
- **A save of the Remake says in which language's signs its names are** (#2149): the line `names <language> <stardate>` in `GAME` ([`remake-save.md`](remake-save.md)). Loading turns every
  name into the signs of the open data once, in memory: title, stars, rulers, races, designs, ships (also those of the section `gone`), leaders. So `Müll` stays `Müll` on the map, in the
  search and in the lists of saves. Only shown there, a save is not changed; it says the new language when the game is saved the next time.
- **No letter is lost.** One byte stays one byte (`render::turned_name`). A letter the fonts lack stands on its Latin-1 code, and every font set of ours draws the plain letter there
  (`with_plain_letters`: `é` is drawn as e with English data); copying and searching still give the letter, and back with the first data the name is byte for byte the old one. A sign that
  shows a letter in the new fonts goes to a free code (`with_own_signs`): a `#` typed with English data stays a `#` on the map with German data. Ten of these codes were others until 2026-12-29 (`kOlderSigns`); they are still read and drawn. In a list or box of our own it is drawn
  as the umlaut there, as every such sign in a German text of ours.
- **A save without that line** (older versions, or one of them has played on since: then the date beside it is another one) is asked by its recording. It proves the language when the game
  began in the Remake, the recording begins with it on the first day, and all its parts were made with one language. For a map of a campaign only on the first try of the first map: every other one has its ruler and race from before.
- **Nobody knows:** a save of the original, a game taken over from one, an older game with parts in several languages, without a recording or with one that was switched on later, and the next
  map of such a campaign game. Nothing is ever turned over there. The next save says `names unknown <stardate>`, which holds for good and for every date: with a language of its own it would
  turn the names over wrongly for ever. So such a game shows the wrong letters with other data and the right ones again with the first. A person at another computer gets it as unknown, too.
- **The lists of saves** ask only the line, never the recording (reading it for every file would be slow): an older save without the line shows its names there in the signs of the open data,
  although loading turns them over.
- **Beside the game** the marks of the exploring ships (made of the ship's name), the windows that wait, the unread news of somebody at another computer and the recording follow: it begins a new part, whose picture of the game has the
  turned names (in Classic the old ones, as the game); the replay turns the names over there, too, before it compares. Two saves are the same game whatever languages they are in: the comparison takes every sign that is a letter somewhere for the same one (`kept_games.cpp`).
- **A person at another computer** gets the copy with the language of the host's names, turns it over, and sends his orders, his star's name and the marks of his ships back in the host's signs
  (`door_far.cpp`). The journal is ASCII: a star's name with another letter is the order `name-star-signs` ([`commands.md`](commands.md)).
- **The file of a run through a campaign** (`.omrun`) says it for its own names ([`campaign.md`](campaign.md) section 24).
- **The last own race** (`last-race.txt`) has a fifth line `letters <language>`, which older versions do not read.
- **Classic** and every save in the original's format keep each byte; a Remake game that Classic opens keeps its signs and says so in its next save. `save convert` gives the original no code
  above 0x7E: the sign of the letter in the language of the names, else the plain letter. A game that came from the original and whose language nobody knows gets back every byte as it is.
- **Not turned over:** the hall of fame, whose file is the original's; the message log and the notes are UTF-8 already.

## Letters

The fonts of each language show its letters in the place of ASCII signs ([`../re/formats/lbx-text.md`](../re/formats/lbx-text.md) "Letters beyond ASCII").
`render::font_letters()` is the one table; searching, sorting and our own sentences turn names into UTF-8 with it. The French, Spanish and Italian fonts have no picture for
`& < = >` and others any more, which our own windows write: `render::with_own_signs()` brings them back from the English fonts on free codes, and `utf8_to_font_text()` takes
those while such data are open. A text of the help archive loses these codes when the Remake reads it (`ui::Assets::shown_help`, #2447): the Spanish file of 1.30 has one
of them in two words, where the original draws nothing. A letter with an accent typed into a text of our own windows (note, search, build list) becomes its plain letter; searching finds it either way.
In a text of ours, `utf8_to_font_text()` writes a letter of the open data's fonts as the sign that shows it (`render::use_data_letters()`, set by `ui::Assets`) and any other accented letter as the plain one (#1839).

Tests: `tests/content/data_language_test.cpp`, `tests/app/import_screen_test.cpp`, `tests/app/settings_host_test.cpp`, `tests/render/text_test.cpp`, `tests/app/name_letters_test.cpp`, `tests/ui/late_words_test.cpp`; with the player's data `tests/ui/languages_data_test.cpp`, `tests/app/languages_map_data_test.cpp`.
