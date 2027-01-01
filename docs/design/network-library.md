# The library for the connection: check and trial (issue #2457, network play step 4)

Status 2026-12-30: **read and tried out; decided: it becomes part of the game, with libsodium (S189).** The libraries and the line are in the module `net` (#2483), and the program uses both for its network games (#2482, #2595). What was decided: GameNetworkingSockets behind an interface of our own,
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

**What closes the gap:** both sides turn the short code word into a strong common key, without sending the word or anything it could be guessed from, and seal every packet with that key once more. The method has a name and a public
description: a password-authenticated key exchange, here [CPace](https://datatracker.ietf.org/doc/draft-irtf-cfrg-cpace/) (draft 21 of the research group of the internet's standards body, waiting to be published as an RFC; it comes with test numbers).
Only functions of libsodium are put together: ristretto255, SHA-512 and its secret stream (XChaCha20-Poly1305, which counts by itself). It is still our own code in a delicate place. Three readers have gone through it (2026-12-30): no fault in the
method, and nobody could get in or read along; what they found around it is repaired.

**The rules around it** (`net/word_door.hpp`):

| Rule | Why |
|---|---|
| The program makes the word: eight letters out of 24, at random. Anything else is refused before connecting | a word that a person thinks up is far weaker |
| **Every seat has a word of its own.** The first letter is sent openly and says which seat is meant, so it differs for each open word; the other seven are one of 4.6 billion | with one word for all, a guest who knows it can stand between another guest and the host and take that seat later |
| It is good for the first proof only. From the common key both sides then make a random secret of the seat (32 bytes) and use that when they come back | whoever overhears the word comes too late |
| The guest proves first. **Whatever comes after his proof instead of the host's counts as a wrong word:** silence, a cut, "busy", nonsense, also when his own program closes the line or calls again. Then no program tries again by itself, the person types | the host sees every wrong try; a false host gets one guess for each time the person types |
| **A word never changes by itself.** One offer is one word with at most 2000 wrong tries in all; then the offer is **closed**, until the host offers the seat again | a stranger's chance is one in 2.3 million for each time the host offers a seat, however many addresses he has. A new word after a few tries would not make that smaller, but would let him spoil the word an honest guest has just heard |
| The number of wrong tries is there for the page, which warns from 20 on | the host sees that somebody is guessing, and can take the offer back |
| Five wrong words from one address (of IPv6 the first half, which names a home; in a home network, `fe80::/10` and `fc00::/7`, the whole address of the device, because all devices there share the first half): ten minutes no word is heard from there, and such lines do not count as tries. Only a proof with a word clears the count | else somebody who has a seat could go on guessing at the words of others in between |
| A secret that is none of this game counts apart from the words: 60 of them from one address, then ten minutes none that the host does not know | somebody with seats in several games at one address tries one after the other, and that is no guessing; each try costs the host a calculation |
| **Whoever comes back with the secret of his seat is let in, whatever others at his address have typed** | the secret cannot be guessed, and a home, a dormitory or a mobile network can have one address for many |
| Without a proof: 64 lines, no fixed number for each address. Who is there is heard first, then new ones come in. When all places are taken, a line of the address with the most lines goes; for each seat the two newest lines that have shown a proof or named its secret are safe. 5 seconds to the first packet, 10 for the whole proof; packets of at most 1 KiB | one address with many lines pushes out itself, not a guest, also when it is the guest's own. A stream from **many** addresses can still push out a guest with a word: he is safe only after two ways there and back, and 44 new lines from as many addresses in that time make it an even chance (calculated: about 200 a second at 100 ms) |
| Both sides give half of the session's name; the version stands in the first packet of each side and in the key | "another version" is said, not "line cut" |
| Word, keys and everything between are wiped after use | a crash report should not hold them. What the compiler leaves on the stack is not covered; no real dump was looked at |
| `can_take_part()` before the pages to open and to join | the sentence comes before the attempt, not after |

**Which function does what** (`src/net/src/code_word.cpp`, `word_door.cpp`; everything is a function of libsodium, nothing of it is our own):

| Step | Function | Why this one |
|---|---|---|
| makes the letters of a code; the name of a session; chooses who gives way at a full door | `randombytes_uniform`, `randombytes_buf` | the system's own chance; `uniform` prefers no letter |
| turns the code into a point of the curve | `crypto_hash_sha512`, `crypto_core_ristretto255_from_hash` | as the draft of CPace says; nobody can turn it back |
| a new secret number for each try, and the point that is sent | `crypto_core_ristretto255_scalar_random`, `crypto_scalarmult_ristretto255` | a point tells nothing about the code. The second one refuses points that are none and the neutral one |
| the common key out of both points | `crypto_scalarmult_ristretto255`, `crypto_hash_sha512` | both sides get the same only with the same code |
| the proof of each side, the keys for both directions, the secret of the seat | `crypto_auth_hmacsha512` | one value for each purpose, and none gives another away |
| compares a proof or a secret | `sodium_memcmp` | takes the same time wherever they differ |
| seals every packet behind the proof | `crypto_secretstream_xchacha20poly1305` | counts by itself: a packet that is changed, sent twice or left out ends the line |
| wipes what is no longer needed | `sodium_memzero` | a compiler does not leave it out |
| asks whether the processor can do it | `crypto_aead_aes256gcm_is_available` | the network library needs the same |

The line below is sealed by the network library as well (X25519, Ed25519, AES-256-GCM). The check number in the file of the seats (SHA-256) only finds damage and protects nothing.

**Which address the others use.** The room names the address of the deciding computer in the home network, never a global one, and as long as the game is not opened to others only lines from private addresses are taken ([`network-step-5.md`](network-step-5.md) section 5). So inside a home every device counts for itself. Global addresses come only with the switch in the room that opens the game to others. Then all devices of one home count as one, and five wrong words of one of them keep the others out for ten minutes if they come for the first time. That is intended: the half of an address that names the device costs a stranger nothing.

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

Read in the source of 1.6.1, without `ice`: it opens no port before somebody listens or connects, asks no name server, knows no address of Steam or Valve and sends no statistics but to the other end of the connection (how good
the line is). As it comes from the project it writes a log file with addresses when the environment names a level for it (`STEAMNETWORKINGSOCKETS_LOG_LEVEL`); our recipe switches that off with the library's own switch (tried). On Windows it offers its events to the system's own event log for developers, which stays on the computer.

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

It was made beside the game (#2457); since #2483 its files are in the module `net` and its tests in `tests/net`: a `net::Connector` over the library, the layer of the code word, and somebody in the middle. The two programs that played a whole game went when the game itself could be started as host and guest: the test `two_programs` does that now (#2489).
Since #2595 they use the code word, too, and a third program guesses at codes meanwhile. All of it ran on GitHub's machines (Ubuntu 24.04 with gcc, `windows-latest` with MSVC), only over 127.0.0.1. `net::Connector` stayed as it is.

| What | Line | Result |
|---|---|---|
| The code word's numbers | - | equal to those of the draft (section B.3) |
| A false host: a made-up proof, the guest's own packets back, silence, the draft's two bad points | without a network | he hears nothing sealed, the guest reads "wrong word" |
| Sealed packets sent twice, swapped, left out, changed, shortened, sent back | without a network | nothing false arrives, the line ends |
| The line breaks at each packet of the proof | without a network | the guest gets in at the next try |
| Wrong words, silent strangers, a stream of strangers, others at the same address, another version, nonsense at every step (4300 lines) | without a network | as the rules of section 4 say; no finding by AddressSanitizer and UBSan |
| 22 checks taken out, one after the other, and four of the line | without a network; over 127.0.0.1 | each time the tests turn red (`tests/net/without_checks.py`) |
| 24 messages of up to 200 KB, both ways | good | 1 s on both systems |
| the same | 5 of 100 packets lost, 5 twice, 10 late, 50 ms | 5 to 6 s |
| 24 messages of up to 60 KB | 20 of 100 lost, 500 ms | 55 s |
| Somebody in the middle | library alone | he reads everything, both ends see an encrypted line |
| Somebody in the middle | with the code word | he sees neither the message nor the word; one changed bit ends the line |
| Another code word | - | the host sees the wrong try, nothing passes |
| The host closes everything right after his goodbye; a line whose end nobody confirms; the host opens again while a guest plays | 50 ms; everything lost; good | the goodbye arrives; the line is gone after 3 s; it opens |
| Nonsense at the host's port, about 150,000 packets in 20 s | good | ten guests one after the other get all their messages; on Linux also with AddressSanitizer in all libraries: no finding |

The tests that stay (`tests/net`) are shorter than the trial in two places:

- The very bad line loses 20 of 100 packets as before, but has 100 ms instead of 500, and messages of up to 20 KB instead of 60. It proves that everything arrives whole, once and in order when much is lost, and that a guest gets in, if need be with the word typed again. It says nothing about long delays: those were tried only in the trial.
- Nonsense at the port runs for three guests instead of ten, about six seconds. ctest does it on Linux (`network_stranger`), not on Windows; there it ran only in the trial.

A whole game: the host plays it alone first; then the two programs play it, and the SHA-256 of the game is compared after every seat and every turn. **They were equal each time.** One percent means one of a hundred packets that each program sends, the delay is for each way.

| Line | Turns | Time | |
|---|---|---|---|
| good | 33 (then one of the two has lost his empire) | 51 s | 11 questions of battles answered |
| 5 % lost, 5 % twice, 10 % late, 50 ms | 12 | 3 min 10 s | |
| 2 % lost, 10 ms, cut after every 300 packets | 12 | 35 s | he came back five times |
| 20 % lost, 500 ms | 1 | 3 min 40 s | the guest needed two tries to get in |
| 1 % lost, 1000 ms | 1 | 2 min 45 s | two runs; in an earlier one the guest needed two tries |
| 1 % lost, 2000 ms (first version only) | - | - | **nobody gets in:** the library, the code word and our own first messages need about seven ways there and back, and our 15 seconds end before that |
| nonsense at the port meanwhile | 8 | 17 s | |

The host closes everything right after the last turn; the guest heard the goodbye in all nine games.

The guest gives more than a hundred orders in a turn and waits for each answer; that is why a slow line takes minutes. A line with 4 seconds there and back is none that people have, so the 15 seconds can stay.

## 11. What step 5 gets from it, and what it has to know

- The line stands in the module `net` (#2483): `net/word_door.hpp` (`WordHost`, `WordGuest`) and `net/library_line.hpp` (`LineLibrary`, `LibraryConnector`) are for everybody and show no type of the two libraries; `code_word.hpp` stays inside. `library_line.hpp` listens at one address and takes people from as far away as it is told (`net/address.hpp`); if nobody says more, that is this computer alone.
  In the game the proof belongs to the two ends themselves (#2595): `NetHost` has a `WordHost` and `NetGuest` a `WordGuest`, so that no line can go around it, and "seat" carries no secret.
- Its tests open ports on 127.0.0.1, and the guest's socket is open on all addresses. So they run only where `OPENMOO2_LINE_TESTS` is set: ctest sets it on Linux and on servers (`CI`). The test program by itself and ctest on somebody's Windows computer skip them, because the firewall could ask with a window.
- The code word goes under the hello, not behind it: `WordHost` and `WordGuest` are each a `net::Connector` over another one, so `Channel` does not change. `WordHost::accept()` gives only proven lines and says whose seat it is (`seat_of`).
  `NetHost` uses that seat, never the first free one: each offer has a number of its own (`Seat::door`).
- The page shows a word for each free seat; it stays the same as long as it is there. `wrong_tries()` counts, and from `kWarnFrom` (20) on the page says that somebody is guessing. When there is no word, `offer_of()` says why, and the page has to tell the two apart: **used** (the person has been in and
  may come back) or **closed** (too many wrong tries; a button offers the seat again).
- **One waiting line for each seat in `NetHost`,** the newer one takes the place of the older: else a guest with a seat could open many proven lines, say nothing, and keep the others out.
- **A code is used up with its proof.** Whoever has proved it has the seat, also when his program is turned away for other mods or when he never says a word; the host's NEW CODE or REMOVE ends that.
- **`accept()` goes on being called** after `stop_listening()` and while a turn is calculated, else new lines pile up inside the library. A guest's program calls `LineLibrary::look_after()` in every frame, as long as it has a line or had one: closed lines still send
  their last words there, for three seconds at most.
- A guest who comes back with a secret and is refused has typed nothing: the page offers "try again" (`try_again()`), keeps the secret, and says that the host can give a new word.
- **The secret of a seat** (32 bytes, made at the proof of its word):
  - *How long:* until the game ends, the host offers the seat anew, or takes it back. It is not renewed when somebody comes back.
  - *Where:* at each side in a file of its own beside the settings, readable only for the person's own account. Never in the save, the log, a crash report or a recording. The host needs the secret itself, a check number is not enough. A save that goes on
    at another computer therefore gives new words.
  - *What a thief gets:* with the guest's file, that one seat. With the host's file all seats, and he can play the host to every guest. What was said over earlier lines stays closed to him.
  - *What helps:* "new word for this seat" ends the old secret at once. The page says so where it shows that a seat was taken from another computer.
  - *When it goes:* both programs delete it when the game is over or its save is deleted.
  - *Loading:* `WordHost::keep()` and `WordGuest::use()` refuse what can be none (another size, all zeros as after a power cut, the name of a word, the same secret for two seats). Then the seat needs a new word.
- The layer needs a line that brings each packet once and in order. The library's reliable messages do.
- Closing the library's port ends every line that came through it at once, also a goodbye that is on its way. `stop_listening()` therefore only sends new ones away; the port closes when the last line has gone and said its last words, and `listen()` can open it again before that.
- What stays (calculated, not tried): about 200 new lines a second from as many addresses make it an even chance that a guest with a word is pushed out while he proves himself, at 100 ms there and back; from his own address it takes about 44 new lines in one way there and back. More than about a
  thousand a second can fill the library's 8191 places. For a game in the home network, and for one that friends join within a minute, that is accepted.
- In the same way (read, not tried) somebody in the home network who makes up addresses can keep new guests out on purpose: five wrong codes in the name of a guest's address lock that address out for ten minutes, and about 400 addresses with five tries each close an offer.
  Whoever has a seat notices nothing. The room shows how many wrong codes there were. Accepted, as the one before.
- **The sentence for "wrong word"** has to read "wrong word, or the line ended during the proof: type it again". A guest with the right word reads it when he was pushed out or the line broke at that moment, or when the offer has just closed.
- The rate has to be named. 1 MiB in a second was used here.
- With static libraries on Windows the build needs `Protobuf_USE_STATIC_LIBS`; vcpkg's own recipe does not set it.
- Whether Windows asks about the network when a guest connects (his socket is open on all addresses) was not seen: GitHub's machines show no windows. To be looked at in step 5 on a machine for tests.

**Not checked:** a real network, routers and two computers; macOS; processors without AVX; the time a whole build takes longer on our own machines; the library's `ice`; how long the steps of the proof really take, which could tell a stranger which first letters are open. The library's own code was read in the places named
here, not as a whole (36,000 lines).
