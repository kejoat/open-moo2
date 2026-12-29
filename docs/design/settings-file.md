# The settings file shows what the player changed (#1060, #1134)

Status 2026-12-26: **built and played**, not in a release yet. Decided by the owner: S126. For players: [`../configuration.md`](../configuration.md); the
settings themselves: [`settings.md`](settings.md); files another program holds: [`held-files.md`](held-files.md).

## What the file looks like

| Line | Means | Who writes it |
|---|---|---|
| `## text` | explanation, heading, default | the program, anew each time |
| `#key = value` | not changed; `value` is the default of this version | the program |
| `key = value` | the player's | the player or the program |
| `; text`, `# text` | a note of the player | the player; it stays |

`##` for the explanations is new. It tells them from settings that are switched off, and it tells the program's lines from the player's
without a list of every sentence an older version ever wrote. So a changed explanation reaches every file (#1134).

Every explanation names the default, also below a changed setting: `Default: 100.` It comes from the table of settings, like the value
behind the `#`. The top of the file (`kFileHead`, at most 20 lines) explains how it works to somebody who has never seen such a file: the
two kinds of lines, how to change a setting by hand and how to go back, whose the comments are, and the copies of older files.

## When a setting counts as not changed

1. **In a file of this form:** when it has no line without `#`. Nothing else has to be stored.
2. **Set to the default in the game:** not changed. "Default" on a page does the same, and the button can be pressed when a default typed by hand
   is the only thing to take back (`typed_defaults`). The page of the own keys does not do that.
3. **`key = value` written by hand with the value of the default:** the player's, it stays without `#`. Somebody took the `#` away on purpose,
   and a later default must not change that. Only "Default" or another choice in the game takes the line back.
4. **`last_rules_classic = recommended` stays a choice.** In Classic "never chosen" is something else: until the first new game the list of
   saves for several players is the original's. In the Remake both mean the same, so there it counts as not changed.
5. **`#key = 40` where the default is 100:** somebody forgot to take the `#` away, or switched the line off. The line stays, the default counts,
   and the notice after the start (#1092) says so once. Beside a line without `#` of the same setting it is just a note.

## A file of an older version

Every setting stands there without `#`. The explanation above a line names the default of the version that wrote it (`Default: ...`). The same
value: not changed. Another value: the player's. Nobody has to know which version it was.

- `settings.ini` has no such words. Its first line tells it, and its defaults are known.
- No explanation there, because the player took it out: today's default counts as not changed, everything else is the player's.
- A file that was put into today's sections before (#601) got new explanations and kept its values. An old default that differs from
  today's looks like a choice there and stays. In doubt a value is the player's.

The file is written anew at the first start, and the old one stays beside it as `openmoo2-old.ini`. A file of that name is never written over: the
first one stays, the next ones are `-old-2`, `-old-3` and so on (`keep_old_copy`). A copy is made only when something of the old file is not in the new one.

**For new players only.** Such a decision keeps the old default for everybody who has a file already, without `#`. The list stands in one table
of the code:

| Decision | Setting | A file of before |
|---|---|---|
| #1588 | `data_language_told`: true instead of false | keeps `false`, so the player is told once that the game's texts have changed language |
| S122 (#1055) | `widescreen`: `fill` instead of `crisp` | keeps `widescreen = crisp`, also when it has no such line |
| #1677 | `music_volume` and `effects_volume`: auto instead of 100 | keeps 100 |
| S146 (#1060) | `run_turns` and `battle_wait_all`: off instead of on (S132) | keeps `run_turns = true` and `battle_wait_all = true`, also when it has no such lines |

They are the only ones in the decisions. S37 (`turn_warning`, `tooltips`) and #520 (`video_letterbox`) also changed a default from off to on. Their
decisions do not leave older files out, so S126 holds: who never changed them gets the new default.

A file of this form with the program's head that has neither a line of `data_language_told`, not even one behind a `#`, nor its explanation, was written before that setting came (#1588): its player has not been told yet, so it counts as `false`.

## What happens to everything else in the file

- **Notes and lines nobody knows** stay with the setting they stand at, sections of the player at the end, as before (#601). A note that begins with `##`
  in an older file gets a `#` and a blank before it. In a file of this form `##` belongs to the program.
- **A note with `##` in a file of this form:** the program knows its own explanations. When the file has every one of them, each other line
  with `##` is the player's and gets `# ` before it. In a file of another version nobody can tell a changed explanation from words of the
  player inside of one; there the lines that stand on their own, below a setting or in a section of the player stay, and everywhere
  `##name = value` without a blank. Words inside an explanation go in this case, and so does a changed explanation; the head of the
  file says not to write there.
- **Order:** the program's. Until now a line moved by hand stayed where it was; from now on it goes back to its section when the file is written.
- **A wrong value** stays as it is, and its default counts.
- **A setting of a newer version:** its line without `#` stays and counts again there. Its explanation and its line with `#` go; the
  newer version writes them again.

## Who writes, and when

| Moment | What is written |
|---|---|
| start, no file | a new one, or the settings of an older place (`create_config`) |
| start, file not up to date | the same settings with today's defaults and explanations (`refresh_file`) |
| a page accepted, the end of the program with a page open | what the player changed (`SettingsKeeper`) |
| rules, build lists, page of a new game, slot, battle switches, volume in the game menu, tutorial, first start | that value (`SettingsFile::save`) |
| Classic | the same file: the original's own switches, slot, volume, rules |
| monitor, resolution, full screen on the page Graphics | only a line that names a value; the rest is `window.ini`, a file of its own that stays as it is |

Every one of them goes the same way: read the file as it is now, put in what this run has changed, write everything else anew. A file that is
up to date and unchanged is not written.

**Safe:** the new text is checked before it is used. Every setting has to mean what it should, and every line of the player has to be there.
If not, the start leaves the file alone, and a save keeps it as `openmoo2-old.ini` and writes the values alone. The new file is written beside
the old one and takes its place in one step; what cannot be read is never written over ([`held-files.md`](held-files.md)).

**An older program and the new file:** for it both kinds of `#` are comments. It reads the changed settings and takes its own defaults for the rest.
When it saves, it adds every setting it does not find without `#`, below its own explanation with one `#`. This version knows such lines by that and takes
them out again, unless their value was chosen there: it is none if it is the default named above the line, what that program takes a missing line for
(`widescreen = crisp`), or what another line sets (`access_signs` by `access_colour_sight`). A battle window that only the version of 2026-12-24 has and that was
switched off there keeps its line and hides its tile here (#1015). So of the player nothing is lost: values, notes, unknown
lines and their own sections are as before, and what they changed in the older program counts. Two things are different: while the older program
runs it plays with its own defaults, and a setting put back to its default there stands without `#` afterwards. The test
(`tests/core/settings_file_test.cpp`) lets the rules of three older versions (`tests/core/older_program.hpp`) work on a file in between.

**A line deleted while the program runs** stays deleted, for the head of the file says that this is the way back to the default. Only a file that
was emptied as a whole gets everything back that the program knows (#1113). **A line written by hand** counts, not the one an older program has added
above it. A line of an older program that is taken out although its value is not today's default is named in the small log.

**A file without any explanation** (tidied up, or made by hand) counts as one of an older version, so without the line it means `widescreen = crisp`: it
cannot be told from a file of before, and S122 protects the picture of those players.

**Two programs at once:** each writes only what it has changed itself, so changes of the other stay. The same setting changed in both: the last
one counts. From the look at the file to the new one a program holds the folder (`core/folder_lock.hpp`, #1122), so two that write in the same
moment do it one after the other, also two starts that find a file of an older version. The folder is that of the file which is written: a
program that names a link and one that names its target hold the same one. Still held by another after three seconds, nothing is written and
the next change tries again (#2223). Where the system can give no lock at all, the program writes without it. Programs of before do not know
that lock.

**Line ends:** Windows, Unix and old Mac ones count, also mixed in one file: a carriage return alone ends a line (#2223).

## Where it stands in the code

- `core/src/config_lines.cpp`: whose line is it (`read_lines`), the default an explanation names, the table of defaults for new players only.
- `core/src/config_write.cpp`: the player's lines, the new text, the check (`write_config`, `refresh_config`).
- `core/src/config_file.cpp`: the table of all settings. The default is only the first value of the member in its struct; the line behind the `#`
  and the words `Default: ...` are made from it.
- `app/settings_store.*`: `refresh_file` at the start, `SettingsFile::save`; "Default" on a page: `SettingsKeeper::release`.

**To change a default:** change the first value in the struct, nothing else. **For new players only:** also a line with the old default in
`kForNewPlayersOnly`. Explanations can be changed freely. Only texts that versions before #1060 wrote stay in `config_old_texts.cpp`.
