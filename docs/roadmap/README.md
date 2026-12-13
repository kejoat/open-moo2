# Roadmap

Phases of a classic DOS reverse-engineering project, and the remake milestones that run alongside them (ADR 0013,
[`../design/remake-planning.md`](../design/remake-planning.md) section 8.3). Everything is tracked as GitHub issues
(milestone `1.0`); a dependency map (`dependencies.md`) is added when work runs in parallel.

## Reverse-engineering phases

| Phase | Goal | Exit check | State |
|---|---|---|---|
| 0 Setup | own copy installed reproducibly, DOSBox play + test configs, hashes recorded | same install twice gives identical files | done: editions inventoried, reference 1.31 (ADR 0001), reproducible install incl. exact English and German 1.31 (#1, #18, #21, #22), headless runner (#2) |
| 1 Identify | EXE format, compiler, extender, launch chain, data area | entry point and data area known, strings located | mostly done: LE layout, Watcom, startup chain, LBX loader, RNG, data deltas in DOSBox (#3, #24) |
| 2 Live memory | key variables via DOSBox REST scans, first trainer | changing a value changes the game | started: RNG state read and hooked live (#24), rule tables read live (#25) |
| 3 Static map | Ghidra project, names in `docs/re/labels.csv`, main loop and turn processing | every main-loop step named | started: Ghidra projects for 1.31 and 1.40b23 (#3, #5) |
| 4 Formats | every LBX entry type and the saves decoded, round-trip readers/writers | byte-identical rewrite of all files | started: LBX container verified (#4, #29), save layout hypotheses (#17) |
| 5 Rules | spec per subsystem with verified/hypothesis marks | evidence per rule | started: RNG verified (#24), rule tables and version differences (#25), community patch catalogue (#6, #13) |
| 6 Planning | remake decisions (language, engine, scope) as ADRs | owner OK | done: ADRs 0003-0007, 0010-0012 accepted (#12); network deferred (#23) |
| 7 Parity | oracle per routine, lock-step, pixel compare | 0 differences or each accepted | later |

## Remake milestones

| Milestone | Content | State |
|---|---|---|
| M0 Skeleton | a4 infrastructure (build, CI, layers, logging/crash, SDL3 canvas), LBX reader in C++, importer core, `openmoo2-tool` | **done** 2026-12-13 (#28, #29, #30) |
| M1 Comparison tooling | RNG in C++ bit-exact (#35), turn comparison harness (#36), routine oracle | next |
| M2 Asset viewer | images, palettes, fonts, texts, sounds, videos | open |
| M3-M10 | read-only game from a save, economy, saves, new game/galaxy, ships and combat, ... (see ADR 0013) | open |
