# 0008: Multiplayer: hotseat in 1.0, host-authoritative network play later

- Date: 2026-12-13
- Status: partly accepted (owner, 2026-12-13): hotseat for 1.0 accepted; the network part is **deferred** to its own planning session (issue #23)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 5

## Context

The original offered hotseat (up to 8 players), modem/serial (2) and IPX network (up to 8); network games probably
use simultaneous orders (hypothesis). Today's community plays 1.40b23/1.50 over IPX tunnels in DOSBox. Comparable
projects use deterministic lockstep (OpenRA, OpenTTD), a host or server that owns the state (Freeciv, VCMI; VCMI
runs even single-player games through its server), or asynchronous turn exchange (Unciv).

## Options considered

1. **Hotseat only.** Cheap with a command-driven simulation (ADR 0005).
2. **Deterministic lockstep:** every PC simulates; only commands travel; state hashes detect desyncs. Little traffic,
   but every PC holds all secrets and every source of nondeterminism (mods, scripts, compilers) desyncs the game.
3. **Host-authoritative:** the host runs the game; clients send commands and receive their player view. Hidden
   information stays hidden, no desyncs, mods run only on the host, rejoining is easy, the same executable can run
   as a dedicated server; costs a serialized player view (which exists anyway).
4. **Asynchronous turns** through a server or files (play-by-email style) for long games.
5. Compatibility with the original's network protocol: rejected (ties the remake to the original's protocol and
   bugs; the community can keep DOSBox for that).

## Decision

- **Owner, 2026-12-13: hotseat stays as proposed for 1.0. Network multiplayer gets its own planning session later
  (issue #23); everything about network play below is a non-binding draft for that session.**

## Draft (hotseat accepted, network deferred)

- **1.0: hotseat** (option 1), with the architecture network-ready: commands, player views, serializable state.
- **After 1.0: host-authoritative LAN and Internet play** (option 3), direct connect first, relay or lobby later;
  interactive tactical combat between humans runs on the host with a timeout that falls back to automatic
  resolution; then **asynchronous long games** (option 4) on the same host code.
- Network input is untrusted: the same command validation as the UI, size limits, no code or mods sent over the
  network (all players need the same mods, checked by hash; no automatic downloads).

## Reasons

- Hotseat is the original's local mode and nearly free; network play is a large separate project best started once
  the rules are complete.
- For a turn-based game lockstep's only advantage (traffic) does not matter, while its costs (secrets on every PC,
  desync hunting) do.

## Consequences

- The player view (ADR 0005) is built in 1.0 and used by hotseat (no peeking at the previous player's screens).
- A `net` module and a server mode of the executable come after 1.0 with their own design document and ADR.

- Hotseat is made (2026-12-20, #291): what the original does and what the Remake hides is in [`../re/hotseat.md`](../re/hotseat.md).

## Open questions for the owner

1. ~~Hotseat only for 1.0?~~ Yes, decided 2026-12-13.
2. Host-authoritative or lockstep: **host-authoritative** (owner, 2026-12-23, decision S46, issue #23).
