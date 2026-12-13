# openmoo2-tool

The command-line tool for fans and modders, shipped with the releases (issue #31). Built from the `cli` layer; it needs
no window and no game data for the commands below. The LBX commands follow with issue #29.

```
openmoo2-tool [--json] <area> <action> [arguments]
openmoo2-tool --help | --version
openmoo2-tool <area> --help          # list the actions of an area
openmoo2-tool <area> <action> --help # description and examples
```

## Conventions (every command follows them)

- **No interactive prompts.** Everything comes from the command line; the tool never waits for input.
- **`--help` with examples** at every level.
- **`--json`** (global, accepted before or after the command): the result on stdout is one JSON object with a stable
  schema: `{"ok": true, "data": {"<field>": "<value>", ...}}` on success or
  `{"ok": false, "error": {"code": "<stable identifier>", "message": "<text with the values involved>"}}`. Field names
  and error codes are part of the interface and only change with a major version. Without `--json`, results are
  `key: value` lines and errors go to stderr.
- Results go to stdout, diagnostics and progress to stderr (log level via `OPENMOO2_LOG`).

## Exit codes

| Code | Meaning |
|---|---|
| 0 | ok |
| 1 | the command ran and failed (bad data, missing file, ...) |
| 2 | invalid command line (unknown area/action, missing or bad argument) |
| 3 | a required resource is missing (e.g. the game data is not imported yet) |
| 70 | internal error (a bug: please report it) |

## Commands

| Command | Does |
|---|---|
| `version show` | the version of this build |
| `about show` | name, licence and the note that no game data is included |

New commands are added with `Tool::add()` (`src/cli/include/openmoo2/cli/tool.hpp`): area, action, one-line summary,
examples text and a function returning a `CommandResult`.
