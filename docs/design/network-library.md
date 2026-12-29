# The library for the connection: check and trial (issue #2457, network play step 4)

Status 2026-12-29: **read and tried out; whether it becomes part of the game is a question to the owner.** The library is no part of the game, and `vcpkg.json` does not name it. What was decided: GameNetworkingSockets behind an interface of our own,
tried out first (S66); always encrypted, the encryption library is asked about by name (S53). "Read" below means: in the source of exactly this version, or on the project's own page. "Tried" means: seen in our trial (section 10).

## 1. In short

- The library is alive, small enough and freely licensed. It has no known open hole.
- **Its open version cannot prove who is at the other end** (section 4). It encrypts, but somebody in the middle could read along. A second, small layer of ours has to close that, with the standard functions of the
  encryption library.
- Tried: two programs played whole games over it, on good and bad lines, and the game stayed the same byte for byte. Somebody in the middle read everything with the library alone and nothing with our layer.
- For a short code word that layer needs functions that libsodium has and OpenSSL and Windows' own BCrypt lack. That decides the choice: **libsodium**.
- Without its part for routers (`ice` off) it sends nothing by itself.

## 2. The version that was looked at

| | |
|---|---|
| Version | 1.6.1 of 2026-10-03, tag `v1.6.1`, commit `d534c19aa760df3fb75fd20db13ba1932b8a5463`. The tag is not signed |
| Archive | SHA-256 `4091ddcb5285134d5d0e97385ae4792b828e5b103c8ae2c79652dc7d177366d9`; its SHA-512 is the one in vcpkg's recipe (compared) |
| Recipe | vcpkg at our baseline `bfef7b78`, `ports/gamenetworkingsockets`: builds with OpenSSL only, `ice` on by default |
| Brings along there | OpenSSL 3.5.10, protobuf 7.36.2, abseil 20260107.1; libsodium would be 1.0.22 |

**Who looks after it:** Valve; in practice one person, who wrote 296 of 346 commits of the last twelve months. Nothing was released between June 2022 and April 2026, then four versions in 2026. The same code runs inside Steam, so
holes in the common part concern Valve, too. 49 open issues and proposals. The main branch has about 20 repairs since 1.6.1; one concerns a direct connection: 1.6.1 tells a guest whose host has restarted
nothing he understands, so he waits for his own time limit (`99d725bf6`). Our 15 seconds without a sign of life cover that.

## 3. Holes

| Library | Known | Concerns us |
|---|---|---|
| GameNetworkingSockets | CVE-2020-6016, -6017, -6018, -6019 (up to 9.8), all closed in 1.2.0. NVD, the project's page and a web search have nothing newer. 1.5.0 says "security fixes"; in the list of changes these are a check of Valve's data centres that always said yes, limits for hostile senders and several checks of lengths | no open one known. **CVE-2020-6018 was only in the variant with libsodium**, so that variant had been looked at less; today the project tests it in every run |
| OpenSSL 3.5 | 76 published in 2026 that touch 3.5 (3 high, 9 moderate, 64 low); 6 of them, of December, wait for 3.5.11. By their titles all are in TLS, DTLS, QUIC, certificates, CMS and rare ciphers | by title none is in what this library calls (AES-256-GCM, X25519, Ed25519, SHA-256). Each still has to be read. Support for 3.5 until 2030-04-08 |
| libsodium | one: CVE-2025-69277 (check of a point on a curve), closed in 1.0.21 | our 1.0.22 has the repair |
| protobuf | for C++ two: CVE-2022-1941, CVE-2024-2410 (reader of JSON) | closed long ago; JSON is not used |
| abseil | one: CVE-2025-0838, closed in 2025 | no |

**What a stranger can reach:** our open port gives his packets to the reader of the handshake, which is protobuf's, before he has proved anything. The library makes him answer from his address first. It has no limit for the number of packets
(their issue 17, open since 2018); ours in `Channel` and `NetHost` come behind it.

## 4. Who is at the other end

**What the library offers (read):**

- Both sides make fresh keys (X25519), sign them (Ed25519) and derive AES-256-GCM keys from them. That is sound against somebody who only listens.
- The signing key is meant to come with a certificate from an authority. The open version trusts one authority only, Valve's, and that key is fixed in the source. A function to add one exists inside but nobody can call it, and
  the number of the game that a certificate has to match is always 0. A proposal to repair this (their number 427) has waited since August.
- So by default it accepts everybody (`IP_AllowWithoutAuth` = 2), and refusing the others means that nobody can connect.
- Its header names "a shared secret" as a way out. There is **no** function that takes one, and none that gives a number of the connection that both sides could compare.

Tried: a small program between two ends, an ordinary user of the library, read a message in plain bytes. Both ends saw an encrypted, healthy connection.

So the code word cannot be proved "with means of the library", as [`network-steps.md`](network-steps.md) had hoped. Sending the word through the connection does not help: whoever is in the middle passes it on.

**What closes the gap:** both sides turn the short code word into a strong common key, without sending the word or anything it could be guessed from, and encrypt every packet with that key once more. The method has a name and a public
description: a password-authenticated key exchange, here [CPace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/) (draft 21 of the research group of the internet's standards body, waiting to be published as an RFC; it comes with test numbers).
Whoever is in the middle has one guess at each end for each connection, and nothing to try out at home later. A word of eight letters out of 24, **made at random by the program**, is one of 110 billion; a word that a person thinks up is far weaker. The number of tries has to be limited as well: section 11 says what of this is built.
Only standard functions are put together: libsodium's ristretto255, SHA-512 and XChaCha20-Poly1305. It is still our own code in a delicate place: small, tested with the published numbers, and to be checked by somebody who has not written it.

## 5. Which encryption library

| | libsodium | OpenSSL | BCrypt (part of Windows) |
|---|---|---|---|
| Windows and Linux | both | both | Windows only; Linux would need a second one, and both ends would run different code |
| Functions for the code word (section 4) | **yes** | no public ones | no |
| Published holes in 2026 | 0 | 76 | repaired by Windows itself; the curves would come from old code inside the network library |
| Versions in 2026 | 3 | 6 of the 3.5 row | none for us |
| Support by the network library | yes, tested in every run; not in vcpkg's recipe, so we need one of our own (we have six) | the preset one | yes, newer and less used |
| Size with the network library, Windows (packed) | 2.2 MB (1.0 MB) | 6.2 MB (2.4 MB) | not built |
| The same, Linux | 4.1 MB (1.8 MB) | 9.6 MB (3.7 MB) | - |
| Needs | a processor with AES, PCLMUL and AVX (read in both sources), else no connection is possible: nearly all since 2011, but some Pentium and Celeron until about 2020 have no AVX (general knowledge, not looked up) | any | any |
| Looked after by | one person, very well known | a foundation | Microsoft |

**Recommendation: libsodium.** A short word needs libsodium, also beside OpenSSL. With a long code that is copied and pasted (16 random bytes) OpenSSL alone would do, with TLS 1.3 and a shared key (general knowledge, not tried). The sizes are those of a program of a few lines, stripped, with everything linked into it.

## 6. Licences

| Library | Licence | Beside AGPL-3.0-only and our commercial licence |
|---|---|---|
| GameNetworkingSockets | BSD-3-Clause | yes; copyright and text go into the packages |
| libsodium | ISC | yes, the same |
| protobuf | BSD-3-Clause | yes, the same |
| abseil | Apache-2.0 | yes (it fits version 3 of the GPL family); its text goes along, too |
| (OpenSSL 3) | Apache-2.0 | yes |

One trap: with libsodium the network library also compiles a SHA-1 of the project wpa_supplicant (BSD, Jouni Malinen). vcpkg copies only the main licence, so our recipe has to add that line. This is read from the
texts, no legal advice.

## 7. What it sends by itself

Read in the source of 1.6.1, without `ice`: it opens no port before somebody listens or connects, asks no name server, knows no address of Steam or Valve, writes no file and sends no statistics but to the other end of the connection (how good
the line is). On Windows it offers its events to the system's own event log for developers, which stays on the computer.

Tried on Linux: every network call of both programs was written down during a game of four turns. There was one UDP socket each and no other address than 127.0.0.1; the same game ran in a room of the system that has no network but the computer
itself. The guest's socket is open on all addresses of his computer (`0.0.0.0`, a free port), because the library gives no choice there; the host's was on 127.0.0.1 alone. On Windows the calls were not written down.

With `ice` (the way through routers, step 10) it asks the servers for addresses **we** name; its own list is empty. That part stays off until step 10.

## 8. What an update costs us

- GameNetworkingSockets: a new number and hash in our recipe, the tests of the net group on both systems. About four times a year at the pace of 2026.
- protobuf and abseil come with vcpkg's baseline and must fit each other exactly; the network library is compiled anew with them. protobuf has a new main version every year and drops the old one a year later. That is the part
  most likely to break a build.
- libsodium: a new number, few changes.
- A hole in the network library or protobuf that strangers can reach means a release of ours within days. That is new for this project: until now nothing in the game listened to the internet.

## 9. If it fails: the other ways

Looked up on 2026-12-29.

| | Good | Missing |
|---|---|---|
| **Our own UDP line and libsodium** | the smallest: no protobuf, no abseil, any processor. `Channel` already repeats, sorts and joins packets | not built. The layer of section 4 needs a line that brings each packet once and in order: on UDP it would have to repeat its proof and allow for lost, doubled and late packets. The way through routers (then libjuice: MPL-2.0, C, needs nothing else, 1.7.6 of 2026-11-29) |
| libdatachannel 0.25.0, MPL-2.0 | compares fingerprints of both ends, so the gap is smaller; goes through routers | the largest of all, with OpenSSL or GnuTLS |
| yojimbo 1.17.1, BSD-3 | made for games, uses libsodium | wants a server that hands out tickets; no way through routers; one security notice |
| ENet, MIT | tiny, old | no encryption at all |
| msquic 2.6.5, MIT | encryption as in browsers | large, 16 security notices, no way through routers |

The first row is a real choice, not only a way out: section 4 makes the library's own encryption the second one, and `Channel` does a part of the rest. The library has no brake for a full line either: it sends at a fixed rate that we name (256 KiB in a second if we name none; its header says that measuring the line may come one day). What is
left for the library is the way through routers (step 10), sending again what was lost, and years of use in many games.

## 10. The trial

It lies in `tests/trial/`, outside of the game and of its tests: a `net::Connector` over the library (`library_line`), the layer of the code word (`code_word`), somebody in the middle, and two programs that play. It ran on GitHub's machines (Ubuntu 24.04 with gcc,
`windows-latest` with MSVC), only over 127.0.0.1. `net::Connector` stayed as it is.

| What | Line | Result |
|---|---|---|
| The code word's numbers | - | equal to those of the draft (section B.3); the neutral point and one that is none are refused |
| 24 messages of up to 200 KB, both ways | good | 1 s on both systems |
| the same | 5 of 100 packets lost, 5 twice, 10 late, 50 ms | 6 to 7 s |
| 24 messages of up to 60 KB | 20 of 100 lost, 1000 ms | 67 to 69 s |
| Somebody in the middle | library alone | he reads everything, both ends see an encrypted line |
| Somebody in the middle | with the code word | he sees neither the message nor the word; one changed bit ends the line |
| Another code word | - | the host sees the wrong try, nothing passes |
| Nonsense at the host's port, about 150,000 packets in 20 s | good | ten guests one after the other get all their messages; on Linux also with AddressSanitizer in all libraries: no finding |

A whole game: the host plays it alone first; then the two programs play it, and the SHA-256 of the game is compared after every seat and every turn. **They were equal each time.** One percent means one of a hundred packets that each program sends, the delay is for each way.

| Line | Turns | Time | |
|---|---|---|---|
| good | 33 (then one of the two has lost his empire) | 51 s | 11 questions of battles answered |
| 5 % lost, 5 % twice, 10 % late, 50 ms | 12 | 3 min | |
| 2 % lost, 10 ms, cut after every 300 packets | 12 | 35 s | he came back five times |
| 20 % lost, 500 ms | 1 | 3 min 20 s | |
| 1 % lost, 1000 ms | 1 | 2 min 45 s | |
| 1 % lost, 2000 ms | - | - | **nobody gets in:** the library, the code word and our own first messages need about seven ways there and back, and our 15 seconds end before that |
| nonsense at the port meanwhile | 8 | 17 s | |

The guest gives more than a hundred orders in a turn and waits for each answer; that is why a slow line takes minutes. A line with 4 seconds there and back is none that people have, so the 15 seconds can stay.

## 11. What step 5 gets from it, and what it has to know

- `library_line.*` and `code_word.*` can become part of `net` after the owner's yes, with a review by somebody who has not written them, random data for the reader of the proof, and an entry in `THIRD_PARTY_NOTICES.md`.
- The code word goes under the hello, not behind it: `ProvenConnection` is itself a `net::Connection`. **Not built yet** (a second reader, 2026-12-29): nothing counts wrong words, a wrong word looks like a cut line above it, and the word is used again at every new connection.
- The rate has to be named. 1 MiB in a second was used here.
- With static libraries on Windows the build needs `Protobuf_USE_STATIC_LIBS`; vcpkg's own recipe does not set it.
- Whether Windows asks about the network when a guest connects (his socket is open on all addresses) was not seen: GitHub's machines show no windows. To be looked at in step 5 on a machine for tests.

**Not checked:** a real network, routers and two computers; macOS; processors without AVX; the time a whole build takes longer on our own machines; the library's `ice`; the code word by an outside expert. The library's own code was read in the places named
here, not as a whole (36,000 lines).
