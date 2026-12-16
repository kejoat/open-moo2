# Roadmap

Phases of a classic DOS reverse-engineering project, and the remake milestones that run alongside them (ADR 0013,
[`../design/remake-planning.md`](../design/remake-planning.md) section 8.3). Everything is tracked as GitHub issues
(milestone `1.0`). State of 2026-12-16; the live state is in `STATUS.md` and the issue list.

## Reverse-engineering phases

| Phase | Goal | Exit check | State |
|---|---|---|---|
| 0 Setup | own copy installed reproducibly, DOSBox play + test configs, hashes recorded | same install twice gives identical files | **done**: editions inventoried, reference 1.31 (ADR 0001), reproducible installs incl. exact English and German 1.31 (#1, #8, #18, #21, #22), headless runner (#2) |
| 1 Identify | EXE format, compiler, extender, launch chain, data area | entry point and data area known, strings located | **done**: LE layout, Watcom, startup chain, LBX loader, RNG (#3, #24), debug info applied in Ghidra (#38, #42), 1.31 vs 1.40b23 diff (#5) |
| 2 Live memory | key variables via DOSBox REST scans, first trainer | changing a value changes the game | **done**: RNG hooked live (#24), rule tables read live (#25, #27, #41), one-action experiments (#40) |
| 3 Static map | Ghidra project, names in `docs/re/labels.csv`, main loop and turn processing | every main-loop step named | **mostly done**: turn sequence with all end-of-turn steps (#134, #152); open: remaining recordings and hypothesis checks (#172), body mismatches of the Ghidra pipeline partly (#47 done) |
| 4 Formats | every LBX entry type and the saves decoded, round-trip readers/writers | byte-identical rewrite of all files | **mostly done**: LBX container, images, palettes, fonts, text, sound (#4, #45, #51, #56), save fields parts 1-5 (#40, #44, #67, #77, #100), videos (#57, #62), 1.31 vs 1.40b23 save layout identical (#157); open: 1.50-line saves (#76 partly) |
| 5 Rules | spec per subsystem with verified/hypothesis marks | evidence per rule | **mostly done**: rule tables across versions (#25, #48), economy (#68, #78), research (#73, #80), galaxy generator (#70), combat (#71, #82, #89, #105, #119), ship design (#131), fleet movement (#132, #136, #137), diplomacy (#90, #101, #110), espionage (#102), events (#109), leaders (#112), council and end of game (#115, #123), AI colony and building (#122, #127, #147), community patches (#6, #13, #16, #66, #76); open: the Classic bug list and undefined values (#165, #166), 1.50 ideas (#15, deferred #14) |
| 6 Planning | remake decisions (language, engine, scope) as ADRs | owner OK | **done except open parts**: ADRs 0003-0007, 0010-0013 accepted, licence/CLA rework (#9, #168); open: planning session #12, network plan (#23, prio:low), Modern save format (#157), rules window (#156) |
| 7 Parity | oracle per routine, lock-step, pixel compare | 0 differences or each accepted | **partly done**: turn harness (#36), routine oracle (#46), Python models with save-based cases, C++ parity per subsystem (see M4-M8); open: parity list and coverage runs (#162), whole-turn comparison (#141) |

## Remake milestones

| Milestone | Content | State |
|---|---|---|
| M0 Skeleton | a4 infrastructure, LBX reader, importer core, `openmoo2-tool` | **done** (#28, #29, #30; importer extensions #32, #33, #34, #39, #53, #63, #83, #95 done; tool help #37 done; fan/modding tool umbrella #31 open) |
| M1 Comparison tooling | RNG in C++, turn comparison harness, routine oracle | **done** (#35, #36, #46) |
| M2 Asset viewer | images, palettes, fonts, texts, sounds, videos | **done** (#49, #54, #55, #59, #69, #72, #79, #97, #98); GUI polish only |
| M3 Read-only game from a save | galaxy map, fonts, pointer, colony screen, star popup, fleets, lists and screens | **mostly done**: galaxy map (#61, #65, #91, #92), fonts (#74), pointer (#84), colony screen (#86, #93, #94, #106), star popup (#88, #104, #116, #117), fleets (#108, #113, #130), colonies/planets/research/leaders/fleets screens (#114, #126, #133, #146, #151, #153); open: popup tooltips (#138), leaders part 2 (#154), planets list marks (#155), ship design screen (#175) |
| M4 Economy slice | colony and empire economy in C++ with rule tables | **done** (#96); research rules too (#121) |
| M5 Saves | named save layer, writer, sidecar | **done for 1.31 saves** (#50, #103, #118, #124); open: Modern save format that loads original and community saves (#157) |
| M6 New game and galaxy generator | rule tables, generator, new-game screens | **mostly done**: tables and generator (#85), flow and screens (#135, #142, #143, #144, #145); open: advanced start (#149), screens part 3 (#171), map generator options (#169) |
| M7 Ships and combat | ship design, fleet movement, strategic combat | **partly done**: strategic combat (#120), ship design rules (#148), movement (#139); open: ship design screen (#175), tactical combat in the remake |
| M8 Remaining rules | diplomacy, espionage, leaders, events, council, end of game | **done in C++** (#128, #129); screens and AI offers in the UI open |
| M9 Classic AI | AI colony planner and building choice, other AI parts | **partly done**: colony planner and building choice in C++ (#140), helpers (#147, #150); open: remaining AI parts (fleets, research use, diplomacy in play) |
| M10 Release work, 1.0 | playable loop, options, website, release criteria | **open**: first playable (end a turn, write back; #174 prio:high), whole turn loop (#141), rules window and presets (#156, #165, #166), comfort settings (#161), larger galaxies and more players (#163), map generator options (#169), QoL overlays (#170), parity list and release criteria (#162), website and wiki (#64), ruleset review/CLA check (#173); Lua, mods and sample mods (#158-#160, prio:low); network play (#23, prio:low, milestone 1.0); high-resolution UI (#164, deferred) |

ADR 0013 (accepted 2026-12-15) puts map generator options, quality-of-life overlays and larger galaxies into 1.0.
