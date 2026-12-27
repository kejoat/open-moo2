# openmoo2-tool text

Lists and prints the texts of the text and record archives of your own copy (`ESTRINGS`, `HESTRNGS`, `RSTRING*`,
`JIMTEXT`, `DIPLOMS*`, `EVENTMS*`, `RACENAME`, `HELP`, ...). Implementation: `src/formats/src/text.cpp` and
`src/cli/src/text_commands.cpp`; format: [`../re/formats/lbx-text.md`](../re/formats/lbx-text.md). Conventions:
[`README.md`](README.md).

**Copyright:** the texts are game data: never commit, publish or share them. With `--out` the tool writes only into that
folder (never the folder of the source file) and it never modifies its input.

```
usage: openmoo2-tool [--json] text list FILE
usage: openmoo2-tool [--json] text dump FILE [ENTRY] [--string N] [--out DIR] [--force] [--dry-run]
```

- **list**: every entry of the archive that holds text or records, with its layout kind (`packed` string table,
  `message`, `diplomacy`, `records-text`, `records-mixed`, `packed-noheader`, `binary`), record count and size
  (`count`/`size` 0 for entries without a table header) and the number of strings. An archive that holds no text lists
  nothing.
- **dump**: with `ENTRY` the strings of that entry are printed, numbered from 0 in the order of the entry (string tables:
  the n-th NUL terminated string is string number n, the number the game uses; records: the first string of each record;
  diplomacy: the non-empty alternative wordings). `--string N` prints one string. Control bytes and the placeholder
  codes 0x80-0x95 (replaced by the game before printing) show as `\xNN`, a backslash as `\\`. With `--out DIR` (and no
  `ENTRY`: all text entries) the files `<NAME>_<entry:03>.txt` are written (the entry number with at least three digits, `ESTRINGS_005.txt`), one line `number<TAB>text` per string.
  Existing files are an error unless `--force`; `--dry-run` lists the files without writing.

Examples:

```
openmoo2-tool text list ESTRINGS.LBX
openmoo2-tool text dump ESTRINGS.LBX 0 --string 545
openmoo2-tool --json text dump DIPLOMSE.LBX 3
openmoo2-tool text dump HESTRNGS.LBX --out out/text
```

Exit codes: 0 ok; 1 missing file, not an archive, string or entry out of range (`bad-index`), output exists
(`output-exists`) or in the source folder (`output-in-source-folder`); 2 invalid command line (no `ENTRY` and no `--out`,
`--string` without `ENTRY`, bad numbers).
JSON of `list`: `{"file", "entries", "strings", "text_entries": [{"entry", "bytes", "kind", "count", "record_size",
"strings"}]}`. JSON of `dump` without `--out`: `{"file", "entry", "kind", "strings", "items": [{"number", "text",
"codes"}], "game_data": true}` (`text` is the escaped text, `codes` the number of control and placeholder bytes); with
`--out` as the export result of [`palette.md`](palette.md) (`file`, `what`, `out`, `dry_run`, `files`, `bytes`,
`game_data`).

## Library

`openmoo2/formats/text.hpp` (errors are `Expected<T, TextError>` values; messages name the entry, the offset and the
values; codes `too-short`, `not-a-table`, `bad-layout`, `bad-index`, `bad-name`):

- `parse_text_table()` (u16 count, u16 record size, exact size), `record_strings()`, `packed_strings()` (the stale bytes
  after a NUL are kept in the entry and ignored by readers);
- the three global string tables by number: `string_archive_name(kind, language)` (E, H, R; the language byte 0-5 as in
  the game, Polish H strings fall back to English), `parse_string_table()` and `StringTable::at(number)`;
- `parse_message()`, `parse_diplomacy()` (flag, used-slot count, all 26 slots), `parse_named_records()` (`MSGENG`);
- `classify_entry()` / `entry_strings()` (layout kinds as in `original/tools/lbxtext.py`);
- `tokenize()` names the control codes (below 0x20), the placeholders (0x80-0x95) and literal runs. The substitution
  (leader, race and star names, numbers, ...) is game logic and not part of `formats`.

Tests: `tests/formats/text_test.cpp` (synthetic entries, damaged-entry robustness), `tests/cli/text_tool_test.cpp`, the
libFuzzer target `tests/fuzz/text_fuzz.cpp` (ctest `fuzz-smoke.fuzz_text`, seeds from `tests/fuzz/make_text_seeds.py`)
and the data-gated `tests/formats/text_data_test.cpp`: set `MOO2_LBX_DIR` to your game folder (and `MOO2_TEXT_DIGESTS` to
the output of `py -3 -I original/tools/lbxtext.py digest <dir>` to compare every entry with the Python reference) and run
`openmoo2_tests "[text][data]"`.
