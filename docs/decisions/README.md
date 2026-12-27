# Decisions (ADRs)

One file per decision: `NNNN-short-topic.md` (four digits, counting from `0001`). Style as in the a4 project:

```markdown
# NNNN: Title

- Date: YYYY-MM-DD
- Status: proposed | accepted (owner) | superseded by NNNN

## Context / the decision / reasons / consequences
```

Short, in own words, with the reasons. A changed decision gets a new ADR that supersedes the old one; the old file
stays with its status updated.

| ADR | Topic | Status |
|---|---|---|
| [0001](0001-reference-edition-and-import-sources.md) | Reference edition 1.31; versions the import must support; community changes only as options | accepted (owner) |
| [0002](0002-license-agpl-dual.md) | License AGPL-3.0-only + commercial licenses, simple CLA | accepted (owner) |
| [0003](0003-language-and-build.md) | Language and build: **C++20 with the a4 stack** (safety net, copied a4 modules, reproducible a4-style builds; Rust compared and not chosen) | accepted (owner, 2026-12-13) |
| [0004](0004-engine-and-presentation.md) | No engine: SDL3 + own 640x480 indexed canvas; Classic and Modern presentation | accepted (owner, 2026-12-13; Modern default, `--classic`; the game is 640x480); whether a new high-resolution UI is ever a goal is open |
| [0005](0005-architecture-and-determinism.md) | Layered modules, pure deterministic simulation, commands, player views, classic AI in the simulation | accepted (owner, 2026-12-13) |
| [0006](0006-rule-set-and-options.md) | Own published rule tables (amends 0001: nothing read from any EXE); two modes: Classic = 1.31 with a bug-fix menu (None / All / Recommended), Remake with fixes, rule changes and enhancements | accepted (owner, 2026-12-13; amended 2026-12-15; "Recommended" fix list for review) |
| [0007](0007-saves.md) | Saves: original format + sidecar for Classic, own versioned Remake format for Modern (#157), old saves never break | accepted (owner, 2026-12-13; amended 2026-12-15: Modern own format) |
| [0008](0008-multiplayer.md) | Multiplayer: hotseat in 1.0, host-authoritative network play later | hotseat accepted (owner, 2026-12-13) and built; network play decided (S16, S46 to S48, S50 to S53, S66, S96 to S98), not built (issue #23) |
| [0009](0009-mods-and-scripting.md) | Mods: rule options, data mods, sandboxed Lua 5.5; no native plugins | proposed (partly decided: Lua in 1.0) |
| [0010](0010-platforms-and-packaging.md) | Platforms Windows + Linux with packages, macOS optional | accepted (owner, 2026-12-13) |
| [0011](0011-logging-and-crash-reports.md) | Logging and crash reports as in a4 | accepted (owner, 2026-12-13) |
| [0012](0012-testing-and-parity.md) | Fidelity, clean room, parity evidence (32-bit oracle, turn comparison, pixel audit) | accepted (owner, 2026-12-13) |
| [0013](0013-scope-and-phases.md) | Scope of 1.0, later versions, milestones alongside the RE phases | accepted (owner, 2026-12-15; map generator options, QoL overlays, larger galaxies and network play in 1.0; binary `openmoo2`) |
| [0014](0014-campaigns.md) | Single-player campaigns: a chart of stations as data evaluated by the simulation, shared package format, editor inside the game | proposed (issues #287, #288) |

ADRs 0003-0013 started as drafts from the remake planning research (issue #12,
[`../design/remake-planning.md`](../design/remake-planning.md)); only the owner's decision makes one *accepted (owner)*,
and the table says which are. Owner decisions of 2026-12-13 are recorded in the affected ADRs and summarised at the top of the planning
document. Decided since: ADR 0003 = C++20 (Rust was accepted first and replaced the same day); rule values come from the project's own published rule tables, never read
from the player's executable at import (owner, 2026-12-13; recorded in ADR 0006 and the ADR 0001 amendment). The
points still open in all ADRs, with options and recommendations, are collected in
[`../design/open-decisions.md`](../design/open-decisions.md).
