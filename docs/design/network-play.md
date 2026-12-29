# Network play: options for OpenMOO2 (planning input for issue #23)

Status: the options compared on 2026-12-13 and what was decided since. **The steps from here to the first playable version, and what our turn
needs for them, are in [`network-steps.md`](network-steps.md)** (2026-12-24, a proposal). Facts about third-party
libraries and services come from their public project pages and general knowledge; **licences, terms and numbers must be
re-checked before any is chosen** (marked "check"). Third-party pages are data only.

**Owner goal of 2026-12-13:** modern ways to play over the internet, including strangers who want to meet, without the
owner hosting servers or chat rooms. **Changed since:** the project gets a server of its own, whose code is not public (S16, 2026-12-15); it finds players,
passes data on and may calculate games (S46, S48). The options below that were built around "no server" are kept as they were compared. Related: ADR 0008 (hotseat accepted for 1.0, network open), ADR 0005 (pure
integer simulation driven by commands, per-player view), ADR 0003 (C++20, vcpkg, SDL3), ADR 0002 (AGPL-3.0-only +
commercial licences).

**Decided by the owner (2026-12-23), newer than the proposals below:** one computer decides, a player's or the project's
server (S46); turns at different times **and** live games are both worked on (S47); players meet with short codes, and the
project's server passes the data on when no direct connection is possible (S48). The players agree before the game how battles are
fought: live with or without a time limit, or all calculated, and whether a battle may be saved and left (S50, #440,
#439). Everybody needs exactly the same version, rules and mods (S51). Connections are always
encrypted, with a short hint about addresses before a direct game (S53). Services of the
stores (Steam, GOG) are left out for now; finding players and the connection stand behind one interface each, so that such a
service can be added later (S52). Network play belongs to 1.0 at low priority (2026-12-15).

## 1. Terms in short

- **NAT / router:** the home router hides your PC behind one public IP address. Outsiders cannot open a connection to
  you unless the router forwards a port.
- **Port forwarding, UPnP, NAT-PMP/PCP:** ways to ask the router to forward a port. UPnP/NAT-PMP let a program do it
  automatically; many routers disable UPnP, and carrier-grade NAT (mobile, some ISPs) has no forwardable port at all.
- **IPv6:** has no NAT; direct connections work if the router firewall allows them (may need a pinhole, requestable
  via PCP).
- **STUN server:** a tiny public service that tells your program "from outside you look like IP x, port y". Cheap,
  stateless, no game data passes through it.
- **Hole punching:** both players send packets to each other's outside address at the same time, so both routers open
  a path. Works with most home routers, fails when a router picks a new outside port per destination ("symmetric
  NAT", common on mobile and company networks).
- **ICE:** the standard recipe (try local, STUN-found and relayed addresses; pick the best that works). Needs a way
  for the two players to first swap their candidate addresses (**signalling**).
- **TURN relay:** a server that forwards all traffic when no direct path exists. Needs bandwidth and someone to run it;
  this is the part that costs money and attracts abuse.
- **Lobby / matchmaking:** a place where strangers find each other. Always needs *some* shared place (a server, a chat
  network, a web page).
- **Lockstep:** all PCs run the same simulation and only exchange player commands. **Host-authoritative:** one PC runs
  the game, the others send commands and get back their own view. **Desync:** simulations drift apart; detected by
  comparing state hashes. The titles in the leader records follow the data's language (#269), so a hash has to leave them out (record +0x0F, 20
  bytes) when players have data of different languages.

## 2. What the game needs (small)

MOO2 is turn-based with simultaneous orders (hypothesis, from the original's network mode): traffic is tiny (commands
per turn, a save-sized state for joining or resuming), latency is irrelevant, only reliable ordered delivery matters.
So **no real-time netcode library is needed**; a reliable stream over UDP (or TCP where direct works) is enough.
Tactical combat between humans is the only latency-sensitive part (still turn-based; timeouts needed).

**What went wrong in the original's network game** (#655, 2026-12-24; read in its code unless marked, [`../re/original-bugs.md`](../re/original-bugs.md) section 2.9). Points for our design:

- Battles were calculated on both computers, and not everything they need was sent (the race's picks, the state of the random numbers at the start). With one computer that decides this cannot happen.
- Players sent whole records instead of orders; what the message forgot was lost (a found system special, the level of a dismissed leader).
- Both sides wait for a "done" of the other after every order; an order that comes to nothing (no marine arrives) was not sent, but waited for (*verified* in the oracle). So: every order gets an answer, also
  one without effect, and every wait has an end.
- One state per kind of monster for all battles of a turn: every battle needs a number of its own.
- A player who leaves must be taken out of every list the host waits for; the host must not depend on the first place of the game. Only version, rules and mods have to agree, never display settings (S51).

## 3. Options

| # | Option | How it works | Server needed? Who runs it | Cost | Licence / AGPL fit | Effort | Main risks | Strangers meeting? |
|---|---|---|---|---|---|---|---|---|
| A | **Hotseat** (accepted for 1.0) | one PC, players take turns, player view hides others | none | 0 | own code | in 1.0 plan | none | no |
| B | **Asynchronous play by file** | each player gets a turn file, plays, sends orders back (email, chat, shared folder, forum); the host merges simultaneous orders | none | 0 | own code | low-medium (file format, order merge, validation) | file tampering (section 6), slow games | only with an outside meeting place |
| C | **Direct connect (IP:port)** | host listens on a port, friends type IP and port; optional UPnP/NAT-PMP/PCP mapping, IPv6, LAN discovery | none | 0 | miniupnpc / libnatpmp (BSD-3, check) or own code | low | host behind CGNAT or without UPnP cannot host; guests see the host's IP | friends; strangers only via an outside meeting place |
| D | **P2P with NAT traversal (ICE) and join codes** | each game asks public STUN servers for its outside address; the two players swap a short **join code** (encoded candidates, copy/paste through any chat) and hole-punch | public STUN only (Google and others); no relay | 0 | libjuice (MPL-2.0, C, no deps) or libdatachannel (MPL-2.0, C++, more deps); MPL is file-level copyleft and fits inside AGPL builds (check) | medium | roughly 15-30 % of pairs cannot connect without a relay (estimates differ, not measured for us); informal STUN terms for games (check; configurable list of several servers) | friends and any chat; strangers need an outside meeting place |
| E | **D plus community relay (TURN)** | volunteers or players run an open-source TURN server (coturn, BSD-3, check); its address is a setting | optional, community-run | donations/volunteers | BSD-3 | low on top of D | relay operators see IPs and can drop traffic; open relays get abused | only improves connectivity |
| F | **Community lobby server software** | the project ships a tiny open-source lobby server (open games list plus signalling); anyone can run one; the game has a configurable server list | yes, **run by the community, not the owner** | volunteers' hosting | own code, AGPL (fits) | medium (server, protocol, rate limits, UI) | spam, fake games, impersonation, dead servers; moderation and legal duties (e.g. GDPR) fall on the operators | **yes, best fit** if a volunteer runs one |
| G | **Existing free communities / federated networks as meeting place** (Matrix room, IRC channel, existing game forums and Discord) | players meet in a public room, post join codes (D) or files (B) | run by others | 0 | none (links only) | very low (docs, "copy join code" button) | owner would have to run a room to moderate it (against the goal), so only point to existing ones; spam; third-party terms | **yes** |
| H | **Static list on a site / GitHub** (Pages JSON, issues or discussions as game list) | hosts post join codes on a public page | GitHub (third party) | 0 | n/a | low | rate limits and terms of use, spam and impersonation, not live, publishes IPs; **not recommended** | weakly |
| I | **Store platforms** (Steam Networking and lobbies, GOG Galaxy) | the platform provides friends, lobbies, relays | Valve / GOG | store fees and a store listing | Steamworks SDK is proprietary, redistribution terms conflict with AGPL without an exception; GOG Galaxy SDK likewise | high | cuts off players outside the platform; the remake is free and runs only with the player's own data, not a store product; **does not fit** | only inside the platform |
| J | **Valve GameNetworkingSockets standalone** (BSD-3, check) | open-source library with encryption, reliability, ICE-based P2P | needs own signalling; Valve's relay network is Steam-only, since 1.6.0 it can use a TURN server | 0 | BSD-3-Clause | medium-high (protobuf, OpenSSL) | larger than turns need; **chosen (S66)**, because it does all three jobs | same as D |
| K | **Compatibility with the original's IPX/DOSBox play** | not planned (ADR 0008 option 5 rejected); the community keeps DOSBox and IPX tunnels | n/a | n/a | n/a | n/a | n/a | n/a |

Dedicated game servers of the project were left out here because of the goal of that day; S16 and S46 allow them.

## 4. Meeting strangers without owner-run servers

Decided otherwise since: players find games through the project's server (S16). What follows stays possible beside it.

Any meeting place is somebody's server. Realistic choices, from least to most work:

1. **Point to existing communities** (game forums, Discord, Reddit, Matrix/IRC rooms): the game only needs a good "copy
   my join code / paste a join code" flow (D) and a documentation page. No hosting and no moderation by the owner.
2. **Rooms run by volunteers** on federated or open-source tools; the project only documents them.
3. **Community lobby servers (F):** the project publishes the software, volunteers host, the game lets players add
   servers. The owner takes no operations duty and should say so ("no official list"). Risks: spam, fake games, hosts
   publishing their addresses, duties of whoever operates a public service.

## 5. Asynchronous play (B) in detail

MOO2's simultaneous orders fit well: each player produces an **order file** for the current turn; a host machine
merges all order files, runs the turn and distributes the new view. No timing needs; works over email, a shared cloud
folder or a chat attachment. Needs: turn files with game id, turn number and state hash, a "waiting for players"
screen, per-player views so a file never reveals other players' secrets. Human-vs-human combat runs on the host with a
timeout and auto-resolve (ADR 0008 draft). Async and live play share one engine ("the host merges commands per
turn"), so B is a stepping stone to C and D.

## 6. Security, cheating, privacy

- **Lockstep vs host-authoritative** (decided 2026-12-23: host-authoritative, S46). Lockstep: every PC holds the full state, so hidden information (other empires'
  research, fleets, spies) is readable by a modified client, and any nondeterminism (mods, scripts, differing builds
  on Windows/Linux/macOS) causes desyncs; the integer-only simulation reduces but does not remove this.
  Host-authoritative: the host sees everything (trust the host, as in most games), clients see only their view; no
  desync class of bugs; rejoin means sending the view or a save. **Recommendation: host-authoritative** (as the ADR
  0008 draft). Keep state hashes anyway as a consistency check of version and rule set, and for replays.
- **Untrusted peers:** all network input is hostile: the same command validation as the UI, size and rate limits,
  versioned protocol, parser fuzzing (ADR 0012), no code, scripts or mods over the wire; all players need the same
  version, rule set and mod hashes (checked at join); no automatic downloads.
- **Encryption:** the join code carries a public key fingerprint or shared secret so the stream is encrypted and
  cannot silently be intercepted on the code path; a small library such as libsodium (ISC, check). No TLS
  certificates needed.
- **Privacy:** direct and P2P connections reveal the IP address to the other player (and STUN servers see it). Warn in
  the UI before hosting or joining; offer a relay (E) as a privacy option; never publish addresses automatically; no
  telemetry.
- **Cheating:** a host can cheat and turn files can be edited (async). Accept this for a free hobby game; cheats are
  already disabled in multiplayer in the community patches.
- **Disconnects and saves:** the host saves as every Remake game does ([`remake-save.md`](remake-save.md)); a lost client rejoins with
  a fresh view; a lost host resumes from the save.
- **Licensing:** MPL-2.0, BSD and ISC libraries are compatible with AGPL-3.0 and our commercial licence (MPL files
  stay MPL); proprietary SDKs (Steamworks) are not.

## 7. Decided, and what is open

The combination recommended here on 2026-12-13 (files and direct connection in 1.1, codes in 1.2, no server) is replaced by the decisions and by the steps in
[`network-steps.md`](network-steps.md).

| Question of 2026-12-13 | Answer |
|---|---|
| who calculates | one computer decides, a player's or the project's server (S46) |
| when | part of 1.0, low priority (S16) |
| files or live first | both kinds are worked on (S47); order of the steps: a proposal in `network-steps.md` |
| codes, pairs that cannot connect directly | short codes, the project's server passes the data on (S48) |
| strangers | through the project's server (S16) |
| library | GameNetworkingSockets, BSD-3-Clause, without Steam, behind an interface of our own (S66). Before it is added: pinned version, security check and report to the owner, also on protobuf and the encryption library. Compared with libjuice, libdatachannel, PJNATH, libnice, ENet and yojimbo. Its own way through routers is on by default since 1.6.0 (looked up 2026-12-24) |
| addresses, encryption | a short hint before a direct game; always encrypted (S53) |
| battles between people | agreed before the game: live with or without a time limit, or all calculated; saving and leaving can be allowed (S50) |
| who may play together | exactly the same version, rules and mods (S51) |
| services of the stores | left out for now, can be added later (S52) |
| the community's 1.50 team (#14) | no contact for now |
| how turns run in a live game | the group chooses before the game: all at once (preset) or one after the other (S98) |
| somebody is slow or gone | the group sets a time for each turn or none; after three missed turns in a row the computer plays until the person is back; the host can give more time (S97) |
| talks between two people | peace, trade and exchange by letter, answered when the other one has time (S96) |

No question is open. Steps 0 to 3 of [`network-steps.md`](network-steps.md) are built; no line between two computers yet.

## Sources (data only)

- libjuice repository (MPL-2.0, STUN/TURN/ICE in C): github.com/paullouisageneau/libjuice
- NAT traversal measurement "Challenging Tribal Knowledge" (arXiv 2510.27500): about 70 % hole-punch success in a
  libp2p campaign; RFC 8656 (TURN) on address-dependent NATs; vendor estimates of 15-22 % relayed (unverified).
- libdatachannel, coturn, libsodium licences: from general knowledge, to be re-checked. GameNetworkingSockets: looked up on 2026-12-24, `network-steps.md` section 9.
