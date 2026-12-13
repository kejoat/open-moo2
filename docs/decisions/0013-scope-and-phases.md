# 0013: Scope of 1.0, later versions and the phase plan

- Date: 2026-12-13
- Status: proposed (partly decided 2026-12-13: 1.0 scope incl. Lua and videos, hotseat only, menu languages; product
  name **OpenMOO2**, repository `open-moo2`)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 8

## Context

The owner wants a faithful, modernised remake that runs with the player's own data (CLAUDE.md goals). RE is the
bottleneck; the computer opponents and tactical combat are the largest blocks. The RE roadmap
([`../roadmap/README.md`](../roadmap/README.md)) has phases 0-7, with phase 6 "Planning".

## Options considered

- 1.0 scope: (a) the complete single-player game + hotseat, faithful rules, fixes as options; (b) (a) plus network
  play; (c) a smaller 1.0 (for example without the classic AI, with a simple AI instead). (b) delays 1.0 by a whole
  subproject; (c) is not faithful.
- Order: (a) RE first, remake afterwards; (b) remake milestones alongside RE, one subsystem at a time (a4's way).

## Proposed decision

Decided (owner, 2026-12-13): **Lua scripting and the intro/ending videos are in 1.0.** Every issue and scope item
belongs to milestone 1.0 unless the owner says otherwise. Network play is out of 1.0 (own planning session, issue
#23, ADR 0008). Platforms as in ADR 0010 (Windows + Linux packages, macOS CI only). Remake menus: English and German
first.

- **1.0:** all 1.31 rules (races and custom races, techs, galaxy generation, colonies, ship design, movement,
  strategic, tactical and ground combat, spies, diplomacy, leaders, events, monsters, council, Antarans, Orion,
  all victory conditions), the classic computer opponents, hotseat, Classic and Modern presentation (levels 1-2,
  ADR 0004), sound and music, original-format saves, import of every ADR 0001 source, all text languages of the data,
  verified bug fixes as options with a "fix all" preset, data mods, Windows and Linux packages, logging and crash
  reports, the parity list closed. Intro and ending videos and Lua scripting (ADR 0009) are in.
- **After 1.0 (order by the owner):** network play and async games, balance and AI options,
  map generator options, quality-of-life overlays, an improved AI, a galaxy/scenario editor, larger galaxies, HD art, new UI screens, mobile.
- **Milestones alongside the RE phases** (details and exit checks in the research document, section 8.3): M0
  skeleton and importer (can start right after ADRs 0003-0004 are accepted), M1 comparison tooling, M2 asset viewer,
  M3 read-only game from a save, M4 economy slice, M5 saves, M6 new game and galaxy generator, M7 ships and combat, M8
  remaining rules, M9 classic AI, M10 release work → 1.0. Each subsystem: RE → spec → code → comparison test.
- **Name:** a neutral product and binary name without the trademark (as a4's "OpenA4"); the repository keeps
  `open-moo2`.
- **Remake menus** in English and German; the game's own texts in every language the data has.

## Reasons

- A playable, faithful game is the core promise; everything later builds on its simulation.
- Running remake milestones alongside RE gives early playable slices and catches RE errors through comparison tests.

## Consequences

- The RE roadmap's phase order follows the milestones (economy rules before combat, AI last); roadmap issues get the
  milestone labels once accepted.
- Project scope as in a4 ADR 0010 (personal project, documented build) unless the owner decides otherwise.

## Open questions for the owner

1. ~~1.0 scope, videos~~: decided 2026-12-13 (hotseat only, videos and Lua in 1.0).
2. **Still open:** product and binary name.
3. ~~Remake menu languages~~: English + German first, decided 2026-12-13.
