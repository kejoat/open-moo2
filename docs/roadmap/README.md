# Roadmap

Phases of a classic DOS reverse-engineering project. Each phase is tracked as GitHub issues (milestone `1.0`); a
dependency map (`dependencies.md`) is added when work runs in parallel.

| Phase | Goal | Exit check | State |
|---|---|---|---|
| 0 Setup | own copy installed reproducibly, DOSBox play + test configs, hashes recorded | same install twice gives identical files | done: editions inventoried, reference 1.31 (ADR 0001), reproducible install incl. exact English 1.31 (#1, #18, #21), headless runner (#2) |
| 1 Identify | EXE format, compiler, extender, launch chain, data area | entry point and data area known, strings located | in progress: EXE layout known statically (MZ + DOS/4G + LE) |
| 2 Live memory | key variables via DOSBox REST scans, first trainer | changing a value changes the game | open |
| 3 Static map | Ghidra project, names in `docs/re/labels.csv`, main loop and turn processing | every main-loop step named | open |
| 4 Formats | every LBX entry type and the saves decoded, round-trip readers/writers | byte-identical rewrite of all files | open |
| 5 Rules | spec per subsystem with verified/hypothesis marks | evidence per rule | open |
| 6 Planning | remake decisions (language, engine, scope) as ADRs | owner OK | in progress: research and proposed ADRs 0003-0013 ([`../design/remake-planning.md`](../design/remake-planning.md), #12), waiting for the owner |
| 7 Parity | oracle per routine, lock-step, pixel compare | 0 differences or each accepted | later |
