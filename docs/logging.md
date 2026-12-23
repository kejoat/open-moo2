# Logs and bug reports (#317)

For players: what the program writes down, how to get a detailed log, and what to attach to a bug report. Nothing is ever
sent anywhere by the program itself.

## Where the files are

In the folder `logs` beside the configuration file `openmoo2.ini` ([`configuration.md`](configuration.md)), so usually in
the program's own folder.

| File | When | Contents | Size |
|---|---|---|---|
| `openmoo2.log` | always | every start (version, system, mode, edition of the game data, configuration file, changed settings), every end with its code and duration, problems in the configuration file, errors | 1 MB x 3 files |
| `openmoo2-detail.log` | on request | every step with its values | 10 MB x 5 files |
| `crash/crash-<time>.txt`, `.dmp` | after a crash | where it happened, the last steps, the state of the program | one per crash |

A full file is renamed (`openmoo2.1.log`, `openmoo2.2.log`, ...) and a new one begins; the oldest is deleted. The sizes and
numbers can be changed in the section `[log]` of `openmoo2.ini`.

A line reads: time (UTC), level, `[part]`, thread, `function (file.cpp:line)`, text.

## Reporting a bug

1. Close the program. In `openmoo2.ini` set `log_detailed = true`. Leave `log_level = debug` as it is; `trace` is only
   needed when somebody asks for it (it is large and slower).
2. Start the program, load a save from **before** the bug and repeat the steps until it happens. Close the program.
3. Attach to the report:
   - the folder `logs` (`openmoo2.log`, `openmoo2-detail*.log`, and `crash` if there is one),
   - the save from step 2, with its companion file if there is one,
   - in your words: what you did, what you expected, what happened, and in which turn.
4. Set `log_detailed = false` again.

For one run only, without the file: `openmoo2 --log-file C:\Temp\bug.log`.

**What is in there about you:** the folder of your user account is written as `~`. The logs hold numbers (ids) instead of
names of stars, leaders and technologies. File names and folders outside your user folder are written as they are. A
`.dmp` file is a copy of parts of the program's memory: send it only if you do not mind that.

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
device), `formats`, `core`; `start` and `config` are the lines of the small log.

On the command line: `--log debug,sim=trace` (also the environment variable `OPENMOO2_LOG`) sets the levels and shows the lines
in the console, `--log-file FILE` writes the detailed log to that file. The command line wins over the file.

For developers: which level for what is in [`coding-style.md`](coding-style.md), the design in
[ADR 0011](decisions/0011-logging-and-crash-reports.md).
