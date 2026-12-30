# Logs and bug reports (#317)

For players: what the program writes down, how to get a detailed log, and what to attach to a bug report. Nothing is ever
sent anywhere by the program itself.

## Where the files are

In the folder `logs` beside the configuration file `openmoo2.ini` ([`configuration.md`](configuration.md)), so usually in
the program's own folder.

| File | When | Contents | Size |
|---|---|---|---|
| `openmoo2.log` | always | every start (version with the number of the build, system, mode, edition of the game data, configuration file, rules that differ from their preset), every end with its code and duration, problems in the configuration file, data files that are missing, the player's own pictures (how many can be used, why one cannot, and which one was left out for another with the same name; each line once), errors | 1 MB x 3 files |
| `openmoo2-detail.log` | on request | every step with its values | 10 MB x 5 files |
| `crash/crash-<time>.txt`, `.dmp` | after a crash (after an error the program has caught without a `.dmp`) | where it happened, the last steps, the state of the program | one per crash |

Where the folder `logs` cannot be made or written to (a write-protected stick), a crash report goes to the folder
`openmoo2-crash` in the system's folder for temporary files (on Linux with the number of the user behind it). An error that ends the program without a crash writes a report as well,
and a player who started from the desktop sees a box with the reason, what to do, the file of the report and the folder of the log file. After a real crash no box
comes, only the report is written.

A full file is renamed (`openmoo2.1.log`, `openmoo2.2.log`, ...) and a new one begins; the oldest is deleted. The sizes and
numbers can be changed in the section `[log]` of `openmoo2.ini`.

A second copy of the program that runs at the same time with the same folder writes `openmoo2-2.log` (and `openmoo2-detail-2.log`), so that
neither empties the file of the other (#1856). A third one shares the second's files. A file named with `--log-file` in another folder keeps its name.

A line reads: time (UTC), level, `[part]`, thread, `function (file.cpp:line)`, text. A line that begins with `[preview ...]`,
`[replay]` or `[read for the message log, on a copy]` belongs to a calculation on a copy of the game: what it tells did not
happen in the game. A key or mouse button is written before the screen acts on it, with the screen that got it. Of a very
long text (more than 9 KB) the line holds the beginning only, and its length in bytes.

## Reporting a bug

1. Close the program. In `openmoo2.ini` find the line `#log_detailed = false`, take the `#` away and write
   `log_detailed = true`. Leave `log_level` as it is (`debug`); `trace` is only
   needed when somebody asks for it (it is large and slower).
2. Start the program, load a save from **before** the bug and repeat the steps until it happens. Close the program.
3. Attach to the report:
   - the folder `logs` (`openmoo2.log`, `openmoo2-detail*.log`, and `crash` if there is one),
   - the save from step 2, with its companion file if there is one,
   - in your words: what you did, what you expected, what happened, and in which turn.
4. Delete the line `log_detailed = true` again; the program writes the default there.

For one run only, without the file: `openmoo2 --log-file C:\Temp\bug.log`. A crash report of that run is then in the folder
`crash` beside that log file (here `C:\Temp\crash`): attach it too.

**What is in there about you:** the program's folder, the data folder and the folders of your saves are left out of the
lines (files stand with their name only), and the folder of your user account is written as `~`. What you type into a
name or search field is not written. A crash report names files without any folder, wherever they are, and of the game the open
screen, the rules, the stardate, the number of empires, whose turn it is and the state of the random numbers. The logs hold numbers (ids) with our own neutral words instead of names of stars,
leaders and technologies, and no texts of the game. A `.dmp` file is a copy of parts of the program's memory: send it
only if you do not mind that.

## Levels

| Level | Meaning |
|---|---|
| `error`, `fatal` | something failed; with the values involved. Always in the small log too |
| `warn` | something odd, the program goes on |
| `info` | steps you would recognise: game loaded, turn ended, battle fought |
| `debug` | every order, decision and result with its values |
| `trace` | every function with what it got and what came out |

`log_modules` sets other levels for single parts, for example `log_modules = sim=trace, ui=info`. The parts are the folders of
the source code: `sim` (rules and turns), `app`, `ui`, `save`, `content` (import, data), `audio`, `platform` (window, sound
device), `formats`, `core`; `start`, `config` and `data` (missing data files, own pictures) are the lines of the small log.

On the command line: `--log debug,sim=trace` (also the environment variable `OPENMOO2_LOG`) sets the levels and shows the lines
in the console, `--log-file FILE` writes the detailed log to that file. The command line wins over the file.

## Testing the crash report

For testers only: `openmoo2 --test-crash` starts the program and lets it crash on purpose in its first frame. Afterwards
`logs/crash` holds a report and `openmoo2.log` says that the option was given. `--test-error` ends it with an unexpected error
after the first picture instead. `--test-crash-in errand|turn|edition|stack` crashes in that thread (`errand` with
`--import-screen`, `stack` with `--real-time`), with `:overflow` behind it by a full stack (#2537). No menu, key or setting reaches them.

For developers: which level for what is in [`coding-style.md`](coding-style.md), the design in
[ADR 0011](decisions/0011-logging-and-crash-reports.md).
