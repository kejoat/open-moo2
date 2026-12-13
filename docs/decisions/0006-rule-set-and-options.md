# 0006: Rule set from the player's files, community changes as named options

- Date: 2026-12-13
- Status: proposed (partly decided 2026-12-13: Classic is 1.31 only, patch changes are optional and Modern-only; reading rule tables from the player's executable is still open)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 4.4; amends ADR [0001](0001-reference-edition-and-import-sources.md) if accepted

## Context

ADR 0001: official 1.31 rules are the default; community fixes only as options. The community catalogue has 167
changes, and the 1.50 patch exposes several hundred rule parameters with classic defaults (community claims,
[`../re/community-patches.md`](../re/community-patches.md) sections 4 and 7). No game data may be committed
(CLAUDE.md rule 1), so vanilla values must come from the player's copy. Where those values live is not known yet:
some probably in LBX record tables, others only in the executable (hypothesis). ADR 0001 currently says the importer
must not depend on the executable, because community patches replace it. Yet every supported source holds an
official executable: the digital versions ship the official 1.31 Win95 build beside the 1.40b23 DOS EXE, 1.50
installs keep the original `ORION2.EXE`, retail CDs carry their own DOS and Win95 builds (static inspection,
hypothesis for all retail variants).

## Options considered

- Source of vanilla values: (A) the player's data files plus any known official executable in the source, read
  through per-build offset tables; documented 1.3 changes applied for sources that only have a 1.1/1.2 executable;
  (B) values shipped with the remake (conflicts with rule 1); (C) require a 1.31 executable (DOS or Win95) and refuse
  other sources.
- Options model: (a) named switches per change with presets; (b) whole rule sets only ("1.31", "1.40", "1.50-like").
  (a) is finer and avoids copying the community's bundles; presets give (b)'s convenience. (b) as the basis is not
  chosen; bundles are only presets of (a). Classic offers no options at all.

## Proposed decision

- **Rule set:** every number an option or mod may change is a named value; vanilla values come from the player's
  files through option **(A)**. ADR 0001's consequence "must not depend on the executable" becomes "must not
  *require* a particular executable; known official executables found in the source are read for rule tables".
- **Decided (owner, 2026-12-13): Classic mode is the original's latest official version (1.31) only**, never
  fan-patch behaviour: no fixes, tweaks or mods in Classic. The **Remake (Modern) mode** may offer changes derived
  from the fan patches, **each one optional and off by default** unless the owner decides otherwise per change.
- **Options (Modern only):** `fix.<area>.<name>` (bug fixes) and `opt.<area>.<name>` (design changes), all off by
  default; presets such as "all fixes", later more bundles built from facts only. Chosen per new game, stored in the
  save sidecar, shown as "modified rules"; in multiplayer the host's options apply.
- An option is implemented only after the Classic behaviour it changes is verified, so "off" is exact.
- **Vanilla guarantee test:** Classic mode, and Modern with all options off, give the vanilla rule-set hash.

## Reasons

- (A) keeps the repository free of game data and works for every ADR 0001 source; (C) would lock out players of
  plain 1.1 CDs; (B) breaks the copyright rule.
- Per-change switches let players combine fixes as they like and keep 1.31 the untouched default.

## Consequences

- RE must locate every rule table (LBX or EXE) and map its offsets for each supported build, including the Win95
  1.31 build; the importer stores which executable supplied the tables.
- Text, parameter tables and scripts of the community patches are never copied; facts are re-derived and verified.

## Open questions for the owner

1. **Still open:** accept (A) and the amendment of ADR 0001 (may the importer read rule tables from the player's
   executable)?
2. Presets beyond "all fixes" (for example a 1.40-like bundle) wanted for 1.0?
