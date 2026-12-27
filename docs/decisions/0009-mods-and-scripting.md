# 0009: Mods: rule options, data mods and sandboxed Lua 5.5; no native plugins

- Date: 2026-12-13
- Status: proposed (partly decided 2026-12-13: Lua scripting is in 1.0; a4's Lua port is adapted, see [`../design/scripting.md`](../design/scripting.md));
  data mods with numbers are built (#158), names, sounds, pictures and scripts are not
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 6
- Plan of the work, with what is built: [`../design/mods.md`](../design/mods.md)
- Design of the scripts, first for campaigns: [`../design/scripting.md`](../design/scripting.md)

## Context

The community patch 1.50 brought config files, mod bundles and an experimental, modified integer-only Lua 5.3 with
fixed script points (pregame, new galaxy, key press, combat) (community claims,
[`../re/community-tools.md`](../re/community-tools.md) section 2). a4 built a mod system with data mods and a
deterministic, sandboxed Lua 5.5 (a4 ADRs 0002, 0008, 0019; design `mod-api.md`, security review `mod-security.md`).

## Options considered

- Scripting language: **Lua 5.5** (a4's deterministic port, reused); Luau (MIT, sandbox-first with an interrupt
  hook, but another dialect and no reuse); JavaScript (OpenRCT2 style); Python (FreeOrion; hard to sandbox, heavy); an
  own small language (OXCE); no scripting.
- Compatibility with 1.50 Lua scripts: a compatibility layer, or none.
- Native code plugins (DLL/SO): cannot be sandboxed and break determinism.

## Proposed decision

Decided (owner, 2026-12-13): **Lua scripting is part of 1.0**, not 1.1. Mods and scripts exist only in
Modern/Remake mode; Classic (1.31 only) loads none (ADR 0006).

1. **Rule options** built in (ADR 0006).
2. **Data mods:** a `.zip` (players) or folder (authors) with `mod.json` (id, semver version, author, licence,
   dependencies, conflicts, contents); rule patches in JSON validated against a published schema; replaced or added
   pictures, sounds and texts; map generator settings. The program checks whether a mod is safe, not whose pictures
   are in it (decided 2026-12-24, Q66); our own mods hold nothing of the game. Mod browser in the original's style;
   changed rules count from the next new game, looks at once.
3. **Sandboxed Lua 5.5** (a4's port: fixed hash seed, no `io`/`os`/`debug`/`load`, instruction budget per call,
   memory cap) at fixed hook points (candidates: before race selection, after galaxy generation, turn start/end,
   colony production, research completed, combat start/round, reports and UI panels in a separate UI context that may
   only issue commands). Vanilla has no active hooks. A versioned API.
4. **No native plugins.** **No 1.50 script compatibility in 1.0**; later only with the 1.50 team's agreement.
5. The map generator is a pipeline of passes; each community map switch can become an optional pass.

## Reasons

- Reuse of a tested sandbox and package system; Lua is what MOO2 modders know from 1.50; deterministic scripts keep
  saves, replays and parity reproducible.

## Consequences

- The simulation exposes a `ModHooks` seam from the start (one bit test per call point when unused).
- Player documentation in `docs/modding/` once mods exist.

## Open questions for the owner

1. ~~Lua in 1.0 or 1.1?~~ In 1.0, decided 2026-12-13 (data mods first, Lua later: not chosen).
