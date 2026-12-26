# 0006: Own published rule tables, community changes as named options

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13); amended 2026-12-15 (two modes, Classic bug-fix menu, presets, 1.40b23
  changes)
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
- **Two modes only** (owner, 2026-12-15; replaces the 2026-12-13 wording "Classic: no fixes" and the idea of a third
  "Classic + fixes" version, #165):
  - **Classic mode** is the original's latest official version (1.31): its rules, values and behaviour, bugs
    included, never fan-patch tweaks or game changes. It has a **bug-fix menu**: each fix of an unintended bug can be
    switched on or off, with three presets **"None"** (exactly the original 1.31, also every bug), **"All"** (every
    Classic fix) and **"Recommended"** (only the fixes that do not change the gameplay). **"Recommended" is the
    default** of a new Classic game. Classic offers fixes only, never rule changes or enhancements.
  - **Remake (Modern) mode**, the default mode, offers the Classic fixes plus enhancements and rule changes. Its
    "Recommended" preset (the default) is every fix and enhancement, minus those the owner removes from the list.
- **Options:** `fix.<area>.<name>` (bug fixes; available in both modes) and `opt.<area>.<name>` (rule changes and
  enhancements; Remake only). Each fix carries a "recommended" flag (no gameplay change). Options are chosen
  before a game starts (2026-12-15, open-decisions A5); in a running game of the Remake those that do it no harm can be changed, too
  (S130, 2026-12-25, #1094). They are stored in the save sidecar (ADR 0007), shown as "modified
  rules"; in multiplayer the host's options apply.
- An option is implemented only after the Classic behaviour it changes is verified, so "off" is exact.
- **Vanilla guarantee test:** Classic with "None", and Remake with all options off, give the vanilla rule-set hash;
  parity tests against the original always run with "None".
- **1.40b23 changes** (owner, 2026-12-15, open-decisions 0.1): items 4-8 and 10 become fixes in Classic and Remake,
  items 1-2 optional Remake options, items 3 and 9 Remake options. The 1.50/1.51 line is not a source for now; its
  changes stay documented in [`../re/community-patches.md`](../re/community-patches.md) for later picks.
  Status 2026-12-17 (#15, #194): items 4-8 and 10 are implemented as `fix.*` options (items 5 and 10 mostly
  structural: the remake has no stale fleet list, VESA test or modem button, so their ids change nothing; item 7
  reorders the end-of-turn steps, item 8 tops the 1.31 home planet attempts up to 2 planets, item 6 refuses the order);
  item 1 is `opt.view.cloaked_ships_stay_hidden` (default off, in no preset); items 2 and 3 (2026-12-18, #228) are
  `opt.tech.cloak_expires_for_all_players` (default off, in no preset) and `opt.combat.special_destroys_with_initiative`
  (in Remake "Recommended"), both only with the ship initiative setting on; item 9 is
  `opt.newgame.extra_tech_age_and_cluster_size`.
  Details: [`../design/rule-options.md`](../design/rule-options.md) "Implemented fixes".

## Reasons

- (B) makes the game independent of the player's installer and build; (A) would give different games for different
  installers; (C) would lock out many players.
- Numeric rule values are facts; publishing them in our own format, with our own names and documented derivation, is
  common practice for remakes (for example OpenXcom's rulesets). This is not legal advice.
- Per-change switches let players combine fixes as they like; "None" keeps the untouched 1.31 game one click away,
  while new Classic players get the bug fixes that do not change how the game plays.

## Consequences

- ADR 0001 is amended: the importer reads only data files (graphics, sounds, music, texts) and never rule tables
  from any executable.
- RE locates every rule table (#25, #27) and derives our tables from the official 1.31 values, verified in the
  running game.
- Text, parameter tables and scripts of the community patches are never copied; facts are re-derived and verified.

## Open questions for the owner

1. ~~Which fixes count as "Recommended"~~: decided 2026-12-15 (Classic: every fix without gameplay change; Remake:
   everything minus the owner's removals). Each new fix is classified when it is added; the owner can move any.
