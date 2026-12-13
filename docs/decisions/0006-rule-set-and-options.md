# 0006: Own published rule tables, community changes as named options

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13) for the rule source and Classic/Modern; presets beyond "all fixes" still open
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 4.4; amends ADR
  [0001](0001-reference-edition-and-import-sources.md)

## Context

ADR 0001: official 1.31 rules are the default; community fixes only as options. The community catalogue has 171
changes, and the 1.50 patch exposes several hundred rule parameters with classic defaults (community claims,
[`../re/community-patches.md`](../re/community-patches.md) sections 4 and 7). Rule values live partly in LBX record
tables and partly in the executable ([`../re/rule-tables.md`](../re/rule-tables.md)). Reading them from the player's
executable at import would make the game depend on which installer the player used (owner, 2026-12-13).

## Options considered

- Source of the rule values: (A) read from the player's data files and executable through per-build offset tables;
  (B) **own published rule tables** shipped with the remake (own format and names; the values may equal the
  original's); (C) require a 1.31 executable and refuse other sources.
- Options model: (a) named switches per change with presets; (b) whole rule sets only ("1.31", "1.40", "1.50-like").
  (a) is finer and avoids copying the community's bundles; presets give (b)'s convenience.

## Decision

- **Rule source: (B), our own published rule tables** (owner, 2026-12-13). Every number an option or mod may change
  is a named value in our tables; the Classic values equal the official 1.31 values. Nothing is read from the
  player's executable, so every player gets the same game whatever the installer. Only numeric rule values are
  published this way; texts, graphics, sounds, music and code still come from the player's own data files (ADR 0001).
  [`rule-tables.md`](../re/rule-tables.md) documents where each value comes from and how the versions differ (only
  1.1 -> 1.30 changed tables).
- **Classic mode is the original's latest official version (1.31) only** (owner, 2026-12-13), never fan-patch
  behaviour: no fixes, tweaks or mods. The **Remake (Modern) mode** may offer changes derived from the fan patches,
  **each one optional and off by default** unless the owner decides otherwise per change.
- **Options (Modern only):** `fix.<area>.<name>` (bug fixes) and `opt.<area>.<name>` (design changes), all off by
  default; presets such as "all fixes". Chosen per new game, stored in the save sidecar (ADR 0007), shown as
  "modified rules"; in multiplayer the host's options apply.
- An option is implemented only after the Classic behaviour it changes is verified, so "off" is exact.
- **Vanilla guarantee test:** Classic mode, and Modern with all options off, give the vanilla rule-set hash.

## Reasons

- (B) makes the game independent of the player's installer and build; (A) would give different games for different
  installers; (C) would lock out many players.
- Numeric rule values are facts; publishing them in our own format, with our own names and documented derivation, is
  common practice for remakes (for example OpenXcom's rulesets). This is not legal advice.
- Per-change switches let players combine fixes as they like and keep 1.31 the untouched default.

## Consequences

- ADR 0001 is amended: the importer reads only data files (graphics, sounds, music, texts) and never rule tables
  from any executable.
- RE locates every rule table (#25, #27) and derives our tables from the official 1.31 values, verified in the
  running game.
- Text, parameter tables and scripts of the community patches are never copied; facts are re-derived and verified.

## Open questions for the owner

1. Presets beyond "all fixes" (for example a 1.40-like bundle) wanted for 1.0?
