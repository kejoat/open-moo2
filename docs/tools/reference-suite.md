# Reference suite: the tests against the original, run before every merge

About 60 C++ tests compare the remake with the original (saves, DOSBox captures, results of the original's own routines
run in the routine oracle). They need the player's data and reference cases, so they skip themselves on every CI machine
and on any run without the variables set. `original/tools/reference_suite.py` sets all variables from one table and runs
them on the owner's PC (issue #230). It is part of the local checks before every merge to `main`.

```
py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-debug
py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-debug --only battles   # runs whose id contains the text
py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-debug --json            # report as JSON on stdout
py -3 -I original/tools/reference_suite.py --list                                                  # the table
py -3 -I original/tools/reference_suite.py --write-counts                                          # after new cases
```

**Which build** (#472, measured 2026-12-23, all with the same result: 428 tests, 781,470 assertions):

| Preset | Whole suite | Notices |
|---|---|---|
| `windows-checked` | 2.5 minutes | a wrong rule value, a wrong pixel, an index behind the end of a container: the build for every day |
| `windows-debug-fast` | 6 minutes | also an iterator into memory that was given back: once a day |
| `windows-debug` | 18 to 33 minutes | also variables read before they are set; for stepping through one failing case |

The first two with `--jobs 16`, the last with 8, on a busy PC. Since 2026-12-27 the group `same-view` (2 minutes with `windows-checked`) sets the time of the whole suite.

**Slow runs** (`"slow": true` in the table) are left out, with a line that says so, unless `--slow` or `--slow-only` is given: once a day, not before every merge. Today these are recorded games
(`recorded-game-*`, #1827, #1934, #2102; seven games, two of them not slow, take 4 minutes together with two jobs, the four long ones of `parity-player` about 25; the two of `player-rest-G`, the prepared events, finds and orders come on top), the three `same-view-whole-*` (#1470): two games that differ only in what a player must not know, looked at on every screen, and the three `campaign-*-long` (below).
**The daily run takes every one of them**, not a chosen part: until 2026-12-29 it took only `same-view-whole-*`, and a recorded game differed for a day before anybody saw it (#2349).

```
py -3 -I original/tools/reference_suite.py --build-dir local/build/windows-checked --slow-only --jobs 4
```

**The campaigns with French, Spanish and Italian data** (#2849): `campaign-fr`, `campaign-es`, `campaign-it` run before every merge (104 tests, about 2 minutes each with `windows-checked`,
measured 2026-12-31, six groups side by side); `campaign-fr-long`, `campaign-es-long`, `campaign-it-long` are slow runs with the other 44 (the tutorial, every crash, every branch; about 7.5 minutes each).
They have `"if_installed"` in the table: on a place without these data the report says `skipped`, the missing folder and why, and stays green. With the data the line of the run
says how many of its tests ran, and it is red when none did; a test that skips itself there passes in the run with English data, so nobody would see it otherwise.

**Runs that measure real time** (`"alone"` in the table, with the reason: `beside-run`, `pointer-clock`, `turn-line`, `turn-line-de`) start when all others are done, one after the other, so that their limits can stay strict: beside ten
others `beside-run` got 384 of the more than 400 pictures it wants, alone about 480. Red all the same, because somebody else keeps the PC busy: that run starts once more, alone, the second result counts, and `RAN TWICE` names what came out both times.

Run it through the memory wrapper of the owner's PC (`local/tmp/heavy.py --`). It starts 4 test processes side by side
(`--jobs N`; more than 16 gain nothing, the longest group alone sets the time; about 130 MB each), headless
(`SDL_VIDEODRIVER=offscreen`) and muted, each in its own scratch working folder (the crash tests write
there), and removes the scratch folder at the end.

## Output and exit code

`ran N, passed N, failed N, skipped N`, one line per run, every failure with its first lines and then every red check of
that test with its case, for each run by itself (at most 500), and every skip with its
reason. The parts of a test (sections) stand under names of their own, `test/part`. When a run ends without a result (a crash, the time limit), the red checks
until then stand below its `PROBLEM`. Whenever not every red check is known, the report says so.
A test counts as ran when at least one run executed it; a skip in one run (the test needs other variables) is
covered by a pass in another. Exit codes: 0 everything ran and passed; 1 a test failed or crashed, a test skipped that
is not on the table's `allowed_skips` (each with a reason), or a reference has fewer cases than noted (below); 2 setup
error (no test program, a reference missing, bad arguments). `--json`: keys `ran`, `passed`, `failed`, `skipped`, `unexpected_skips`, `assertions`, `seconds`, `runs`,
`failures` (with `runs`, every run the test failed in, and `finds`, all red checks of each run), `skips` (with `allowed`), `problems`, `repeats` (`run`, `first` and `second`: what came out at both tries of a run with `alone`).

## The table `original/tools/reference_suite.json`

- `runs`: `id`, `tests` (Catch2 filter: tags such as `[data]~[smk]` or test-name prefixes ending in `*`), `env`: variable
  to value. Values: `game` (the installed game, `original/install/1.31-en`), `install:NAME` (another install next to it),
  `refs:PATH` (under `local/refs`), `tmp:NAME` (a fresh output folder), `lit:TEXT`; `;` joins several.
  `slow`: only with `--slow` or `--slow-only`; `timeout`: seconds for this run instead of `--timeout`. A run that is stopped for its time shows what it has written to the standard error until then.
  `alone`: why this run measures real time and must have the PC for itself (above).
  `if_installed`: the run needs game data that not every place has, with the reason that the report shows (above).
  Several runs may use the same variable with different case folders; one test may run in several runs.
  A run with `recorded` in place of `tests` and `env` plays a recorded game with the game program of the same build: `tool` (`human_cmp.py` or `series_cmp.py` in [`turncmp`](../../original/tools/turncmp/README.md)), `series` (`refs:PATH`), `args`
  (`--known 6:orders,11:turn` names the differences that are explained; any other turns the run red). Most of them are slow runs.
- `excluded`: variables that only write dumps or select single cases or switch on extra output, each with the reason.
- `allowed_skips`: test-name prefix and reason. Empty since 2026-12-19 (the RNG recording
  was the last one).

`original/tools/tests/test_reference_suite.py` fails when a variable read in `tests/` is in neither `env` nor `excluded`
(and when the table names one that no test reads), so a new data-gated test cannot be forgotten.

## How many cases there must be: `original/tools/reference_cases.json`

A list that lost half of its cases would pass like a whole one. So this file holds a number for every reference of the
table (#1191): the lines of a list (no blank ones, no comments), the files of a folder (no `.txt` or `.md` notes, no
`pending-*` lists that wait to be joined), the bytes of a `.bin` file. A run whose reference has fewer ends as `PROBLEM`,
also when all its tests pass; its other cases are compared all the same. More than noted is only a warning.

The program writes the numbers, nobody by hand: `--write-counts` after new cases or a new run (it needs the references, no
test program). It refuses smaller numbers; when cases were taken away on purpose, `--write-counts --fewer`. The Python test
fails when a reference of the table has no number, or a number belongs to no reference. After a merge conflict in the file:
take either side and write the numbers again.

## The references (`local/refs`, git-ignored)

`local/refs/README.md` lists, for every variable, what it checks, which tool and command made the cases, from which
commit and how many cases there are. The folder is a copy of what the earlier parity runs left in `local/tmp/<task>/`, so
it survives a clean-up of temporary folders. Case files hold absolute paths into `local/refs`. Never commit anything from
it (game data). To make a reference again, run the tool named in the README; the case tools are in `original/tools/`
(`*_cases.py`, `oracle/*_ref.py`) and the DOSBox captures come from `original/tools/headless/`.

## Looking at one failing case

Variables that only help to look at a failure (they are on the table's `excluded` list):

- `OPENMOO2_SCREEN_DUMP=<folder>` (fleet panel, planets list, research box and audience screen tests): writes our picture
  (`<capture name>.ours.png`) and a map of the differing pixels (`.diff.png`, red where ours differs) for every case.
  The comparison of a Classic and a Remake save (`classic_same_screens_data_test.cpp`) keeps `.classic.png`,
  `.remake.png` and `.diff.png` of a difference there, without the variable in `local/tmp/red-screens`;
  the other screen tests have their own dump variables (`OPENMOO2_LEADERS_SCREEN_DUMP`, `OPENMOO2_LANDING_DUMP`, ...).
- `OPENMOO2_STACK_REPORT=1` (Windows): the test program prints which test case pushed the main thread's stack deeper
  and how much of the 1 MiB it had used then (issue #232).
