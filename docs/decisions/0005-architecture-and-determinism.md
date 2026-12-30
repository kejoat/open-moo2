# 0005: Architecture: layered modules, a pure deterministic simulation, commands, player views

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 4

## Context

Parity with 1.31 must be provable (turn-by-turn state comparison with the original), saves must be read and written
in the original format, and hotseat and later network play need the same game logic without the UI. Community
claims (hypotheses): the rules are integer arithmetic, the save is a set of fixed-size record tables addressed by
index, and the random generator is a 32-bit LCG (multiplier 1103515245, increment 12345) with rejection sampling,
seeded from the clock at a new game.

## Options considered

- Simulation state: (a) plain records mirroring the original's layout and capacities; (b) an own object model with
  conversion at load/save. (a) makes save I/O and diffs trivial; (b) is freer but needs a mapping layer everywhere.
- Player actions: (a) commands through one validated entry point; (b) the UI changes state directly. Only (a) gives
  replays, hotseat, network play and scripted tests.
- Computer players: (a) the original AI ported into the simulation, at its place in the turn, bit-exact; (b) a new
  AI from the start. Only (a) is faithful (the AI is part of the rules and draws random numbers).

## Decision

- **Layers** (names as in a4): `core` < `formats` < `sim`, `package` (#158: files of strangers) < `content`, `save`, `campaign` (#620), `mods`, `scripting` < `editor` (#1498), `render`, `ui`,
  `audio` < `app`, `cli`, `viewer`; `platform` alone talks to SDL3 and OpenAL Soft; `net` (messages of a network game, #1971) below
  `app`, and it alone talks to GameNetworkingSockets and libsodium (#2483). Lower layers never
  link higher ones (checked in CI).
  Implementation note (#61, 2026-12-13): `ui` draws into `render`'s canvas, so in the checked layer table it sits one
  step above `render`, beside `platform` (as `ui` uses `render` in a4); see
  [`../design/ui-screens.md`](../design/ui-screens.md).
- **Simulation (`sim`):** no I/O, no clock, no threads, no floats (unless the original uses them, then exact),
  integer types matching the original with explicit wrap helpers, no iteration over unordered containers in rules.
  State = plain records with the original's fields and capacities. Turn processing in the original's order.
- **Commands** for every player action, validated by the simulation; the UI, hotseat, AI controllers, tests,
  replays and the network all use them.
- **Random numbers:** the original generator ported bit-exact; the seed is picked at a new game (visible and
  enterable as a "galaxy seed"); the generator state travels with the save (original field if it exists, else the
  sidecar). Draws are counted in parity runs.
- **Player view:** a per-player knowledge layer (explored systems, known techs, intelligence) from the start; the UI
  and all non-classic AIs read through it.
- **Classic = the original 1.31 and nothing else** (owner, 2026-12-13): the simulation in Classic mode never contains
  fan-patch behaviour; such changes live only in Modern mode (ADR 0006).
- **Classic AI** inside `sim`, bit-exact; later AIs are controllers on the player view that issue commands.

## Reasons

- Mirrored records and commands are what made a4's lock-step comparisons and save compatibility cheap.
- A player view is needed for fair AIs, hotseat privacy and any network model; adding it late is expensive.
- MOO2's turn structure gives a natural comparison point after every turn.

## Consequences

- RE phase 3 must name the turn steps in order and find every random draw site; phase 4 must decode the whole save.
- RE check early: x87 floating point in rule code, clock or input reads that feed the rules.
- Larger galaxies or more players than the original's capacities need a remake-only save format: the Remake save of
  [`../design/remake-save.md`](../design/remake-save.md) (free slot counts per table); the steps are in
  [`../design/large-galaxies.md`](../design/large-galaxies.md) (#163, step 1 implemented 2026-12-17: more star and
  planet slots at run time, the record layouts unchanged).
