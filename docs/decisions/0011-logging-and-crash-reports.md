# 0011: Logging and crash reports as in a4

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13)

## Context

CLAUDE.md rule 7 asks for a logging and crash concept like a4's ADR 0003, decided in the planning session. a4's
implementation (`core/log.hpp`, `core/crash.hpp`, spdlog + cpptrace) contains nothing game-specific.

## Options considered

1. **Adopt a4 ADR 0003 unchanged and copy its code.**
2. Design a new concept.

## Decision

Option 1:

- spdlog behind a thin own `log` module; levels TRACE..FATAL (release INFO, development DEBUG); per-module levels
  changeable at run time (config file, command line, in-game diagnostics menu).
- Every line with time, level, module, thread and source location; every error logs the values involved (file and
  offset, ids, turn, amounts), never just "failed".
- RAII breadcrumbs (`LOG_SCOPE`) on a per-thread ring buffer; the last log lines kept in memory.
- Crash handler (exceptions, `std::terminate`, SEH/signals): stack trace, breadcrumbs, last log lines and a game state
  summary (**turn/stardate, players, galaxy seed, options, mods, save hash, edition**), plus a minidump on Windows.
- Support bundle: logs, crash reports, config and mod list in one zip (saves only on request, never game data).
- Errors as values in parsers and the simulation; exceptions caught at module boundaries; never swallowed silently.
- Logging never changes simulation results; hot-loop logging guarded by a cheap level check.

**Addition (owner, 2026-12-23, #317):** by default only a small file is written (starts, exits, configuration problems, errors)
beside the configuration file; the detailed log is switched on in `openmoo2.ini` or on the command line. Both rotate always.
See [`../logging.md`](../logging.md).

## Reasons

- Proven in a4; problems on other PCs must be diagnosable from the log alone.

## Consequences

- Part of milestone M0; code reviews check error logging with location and values.
