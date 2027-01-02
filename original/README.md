# The original game: Master of Orion II

Full reference for the original (edition, setup, formats, rules, memory, code addresses), kept current together with
the skill `moo2`. Every fact is marked *verified* (observed in the running original, with date and conditions) or
*hypothesis*. No game data in this file.

## What goes where

| Folder | Content | In git? |
|---|---|---|
| `cd/` | the owner's own game media as delivered (disc image, installer or game folder), **never modified** | no (ignored) |
| `editions/<neutral-name>/` | other editions/builds of the owner's own copies, for comparing EXEs | no (ignored) |
| `install/` | the installed, playable copy built from `cd/` by an install script, plus saves; patched EXEs keep `<name>.orig` | no (ignored) |
| `image/` | converted media (e.g. CUE/BIN) generated from `cd/` | no (ignored) |
| `capture/` | DOSBox screenshots and recordings | no (ignored) |
| `tools/` | own tools for the original: install script, format readers, trainer, DOSBox automation | yes |

Folder names stay neutral: never name the source of a copy (shop, site, collection, release group).

## Edition and hashes

*Static inspection 2026-12-13, not verified in the running game.* Source of all editions: own copy. IDs are the current
folder names under `original/editions/`; proposed neutral ids in the last column (not applied, nothing renamed).

| Edition (folder) | Language | Version | Medium | Main DOS EXE | Size | SHA-256 | Notes / proposed id |
|---|---|---|---|---|---|---|---|
| `digital-v1.40b` | en-US | 1.40b | installer EXE (Inno Setup 5.6.2, unicode; size 200693032, SHA-256 f1c55e93c6292f8246b96beb8ec9849d8e7e5146ce0c1486ad926fca02f1647d), contents not inspected | (inside installer) | | | extras zips: manual PDF, 26-track soundtrack MP3, wallpaper JPG (all intact). `en-digital-v1.40b` |
| `digital-a-installed` | en-US | 1.40b ("Ver 1.40b23" in EXE; README text is the 1.31 one) | installed folder, DOSBox 0.74-2 bundled | `Orion2.exe` | 2644842 | 7ae2ac2e5904ca330009af2827279d889906b0b9b7a8854c38eb707a56e955b5 | install of the same build as `digital-v1.40b` (matching build id); `en-installed-v1.40b` |
| `digital-b-installed` | en-US | 1.40b (same EXE as a) | installed folder, DOSBox 0.74 bundled, + OST/wallpaper | `Orion2.exe` | 2644842 | 7ae2ac2e5904ca330009af2827279d889906b0b9b7a8854c38eb707a56e955b5 | all 373 LBX identical to a; differs only in DOSBox, configs, extras. `en-installed-v1.40b-b` |
| `digital-a-de-installed` | de | official German 1.31 (the store calls it "1.40b"; `Orion2.exe` says "Version 1.31", is the size of the 1.31 EXE and has no fan-patch code) | installed folder (store language set to German; the store offers 1.31 and 1.40b and German), 491 files, DOSBox 0.74-2 bundled | `Orion2.exe` | 2612010 | e38efc2765caf45670f1574cab000c3700577d3f3fa5f73781563163a764a829 | own copy. Separately compiled German build, not the CD EXE with a language byte (1.6 MB differ, code shifted by 5/16/28 bytes plus real changes; LE entry EIP 0xffefc vs 0xfff18, same objects, language byte 1 at 615156). Data: 453 of the 457 DOS files; 408 equal the 1.31 CD, the rest are the German 1.31 string table `HGSTRNGS.LBX` (15617 B, matching the EXE), `GER_HELP`, `HESTRNGS`, `HELP` and the 1.30-box text sets for F/I/S. Source of the exact German install (`--german-data`). |
| `preinstalled-a` | en | disc content 1.1 (label "V1.0"), installed 1.31 + unofficial 1.50 patch (Alex and Rocco) | CD image (raw MODE1/2352 img/cue/ccd/sub) + installed game with DOSBox config | installed `ORION2.EXE` | 2612010 | 4e11be14217b4aafa1839f333bf5eba037f98b0c44e9e4752c96c464c260419f | differs from `v1.31-fr` EXE in 2 bytes; also `ORION150.EXE` 3323540 B 248eeb01b438cb17a68477dacbe1fa42d9285647efad90674b459aca76f0ad50; disc `ORION2.EXE` 2593723 B 88015c27...0f64f; disc STREAM.LBX has 3 damaged sectors. `en-installed-v1.31p150` (+ `en-cd-v1.1` image) |
| `v1.1` | en | 1.1 | partial install (RAR) | `ORION2.EXE` | 2593723 | 88015c2757b90546017051438bda6723168d51ad446eb30dc1013c230310f64f | COUNCIL.LBX 1 byte, SR_R4_SC.LBX 0 bytes, no videos/installer/Win95 EXE (incomplete copy). EXE = the 1.1 disc EXE. `en-installed-v1.1` |
| `v1.2` | en | 1.2 | reduced install (RAR) | `ORION2.EXE` | 2096845 | 2c37b7705d36c588ba971c59cf743c0e49bcda9c946923c5cdf8b061a0e85da9 | ~255 LBX shrunk (graphics cut), no STREAM/videos; EXE 496878 B smaller than 1.1 (tail missing, odd end). `en-installed-v1.2` |
| `v1.30-de` | all (E default, F/G/I/S/Pl text sets), German box | 1.30 | CD content (RAR), complete, 418 LBX | `ORION2.EXE` | 2606616 | cd74a426c915effefeef2dcb42bcc81f21a9c70f7bde9439894240cd1725b928 | Win95 `ORION95.EXE` 1560576 B c24b2fd7dbf6...0b56. `de-cd-v1.30` |
| `v1.31-fr` | all (as above), French box | 1.31 | CD content (RAR), complete, 418 LBX | `ORION2.EXE` | 2612010 | f9006a4e344ccdde1aa3e88c45e2ce95346129a840c4327cf89fd0fccae744f4 | final official build; `ORION95.EXE` 1564160 B 2a4b6b9d9a78...51c7. `fr-cd-v1.31` |

Executables (all DOS EXEs): MZ with the DOS/4G Rational stub (62580 B) + "BW" kernel (94176 B) + bound **LE** at file offset
168676 (386, 2 objects: code 0x2005 at base 0x10000, data 0x2003; 4096-byte pages; entry EIP differs per build: 1.1
0xf6bc0, 1.2 0xf7894, 1.30 0xff660, 1.31 and 1.40b 0xfff18). Win95 `ORION95.EXE`: PE32 i386, MSVC (linker 4.20), DirectDraw;
v1.1 disc 1521152 B (ba45a873...), 1.30 / 1.31 variants as in the table (a 1.31 build with hash 6e19afdc... is in
`preinstalled-a` and both digital installs). **One base build:** the LBX data are identical or text-variants across all
editions (67 of 418 LBX identical in all sets; 1.30 vs 1.31 differ in 54 text/variant files; equal except 7 LBX in the English digital data (1.40b-era revisions, see the Setup section)).
Full per-file hashes: local report only (`local/tmp/editions-inventory/`, git-ignored).
**Reference edition (owner decision 2026-12-13, ADR 0001):** `v1.31-fr` (last official DOS build 1.31, complete and
intact, all text languages, English default), copied unchanged to `cd/`. Comparison builds: 1.40b23 from the digital
copies (what most players own), the 1.1 EXE as the oldest baseline.

## Editions in the world

*Web research 2026-12-13: hypothesis unless a hash in the table above confirms it.*

- **Builds:** DOS (`ORION2.EXE`, LE + DOS/4G) and Windows 95 (`ORION95.EXE`, PE, DirectDraw) on the same CD, Nov
  1996; DOS and Win95 cannot play each other in multiplayer. A Mac port (MacSoft) followed ~1997. No official demo
  found.
- **Official patch levels:** 1.1 (first retail), 1.2 (crash fixes), 1.3 (Mar 1997; rule changes, e.g. the attacker
  moves first in combat, the Free-research pick costs 8, weapon and tech #128 tweaks), 1.31 (Apr 1997; optional ship
  initiative, off by default; diplomacy fix). The 1.31 patch covers DOS and Win95, released in English and German.
- **Languages of 1.31 compared** (#920, 2026-12-24): the French, Italian and Spanish programs differ from the English one in 2 or 3 bytes. The German one was compiled again;
  its 5,542 routines show no difference in a rule (147 of them compared by calls and numbers only; [`economy.md`](../docs/re/economy.md)).
- **Languages:** from 1.3 on, the CD holds all text sets (English default, French, German, Italian, Spanish, Polish;
  statically confirmed in `v1.30-de` and `v1.31-fr`); speech is probably English only. Also a Brazilian Portuguese
  1.31 retail release (1998) and a Russian fan translation. No other language version is widespread.
- **Current digital re-releases:** the DOS build in DOSBox with the **unofficial community patch 1.40b23** (based on
  English 1.31), plus the official 1.31 Win95 EXE (statically confirmed for both own digital copies: same
  `Orion2.exe` hash, string "Ver 1.40b23"). 1.40b changes behaviour against 1.31 (bug fixes, a post-warp tech age,
  cloak changes, extra command-line switches), so it is not a vanilla reference, but it is what most players have.
  The two current store versions carry identical game files and differ only in their DOSBox wrapper (DOSBox
  version, sound IRQ, save location, store metadata): [`docs/re/install-layouts.md`](../docs/re/install-layouts.md).
- **Community 1.50 series** (moo2mod.com, separate `ORION150.EXE`): "1.50 Standard" fixes bugs without balance
  changes, "1.51 improved" is a balance mod; today's multiplayer standard. Useful as a list of known rule bugs.
- **Community RE references** (read only, never copy code; mind the licences): ModdingWiki "LBX Format" page,
  OpenOrion2 (C++, GPL-2.0, savegame viewer), OpenMOO2 (Python, GPL-2.0, stale), 2ooM (GPL-3.0, old), lbxtract
  (Go), 1oom (MOO1 engine, structure analogy).
- **Coverage of the own copies:** every official DOS patch level (1.1, 1.2 truncated, 1.30, 1.31), Win95 1.1 / 1.30
  / 1.31, community 1.40b23 and 1.50, all six text languages. Missing: an intact 1.2 EXE (low value), the Mac and
  Brazilian versions (irrelevant for a DOS-faithful remake).

## Community patches

What 1.40b23 and 1.50/1.51 change against 1.31, how they are organised, a catalogue of 100 changes (bug fix vs.
design change, suggested remake default) and 21 RE hypotheses from their documentation:
[`docs/re/community-patches.md`](../docs/re/community-patches.md) (community claims, not verified by us). Their map
generator switches, Lua data model and install requirements: [`docs/re/community-tools.md`](../docs/re/community-tools.md)
(the community's EXE size rule, 1.2 = 2,598,945 bytes, suggests our short 1.2 EXE is a truncated copy; *hypothesis*).

**Importer profile for 1.2 (#39, 2026-12-13, *verified* by `openmoo2-tool import detect`):** the `v1.2` archive
extracts to 352 `.LBX` files (English only: no `H?STRNGS.LBX`, no `INSTALL.LBX`); the importer knows them as
`installed-1.2-en`. Against the 1.31 CD data 284 of them differ and 21 files of an English 1.31 game are missing
(1.30 CD: 54 differ, none missing; 1.1 CD content: 32 differ, 8 missing). See `docs/tools/import.md`.

**Official 1.31 patch archives as an import source (#63, *verified* 2026-12-13 by hashes):** the English archive holds
27 LBX plus the English 1.31 EXE, the German one 17 LBX plus the German 1.31 EXE; every LBX hash was already in the
edition table, compression is deflate only (own inflate, no zlib). The importer takes an archive only next to a full
source and takes the 1.31 English or German texts from it. Classic with only the 1.30 English texts shows a one-time
warning that points to the patch. MDS/MDF disc images are read too.

**An older edition with the patch over it (#584, *verified* 2026-12-24 by hashes):** the patch's files copied over the
own 1.1, 1.2 and 1.30 data give the editions `cd-1.1-patched-en` (27 files from the patch), `installed-1.2-patched-en`
(26), `cd-1.30-patched-en` (17), `cd-1.30-patched-de` (15) and `cd-1.30-patched-en-de` (20) of the importer's table. The
12 files that both patches hold are the same in both. The German 1.30 box CD has older English string and help files
than the English patch (an earlier note here said the opposite). The 1.1 data with the patch differs from the English
1.31 install in `STREAM.LBX` only: that file of the own 1.1 disc has damaged sectors (table above).

**1.50 patch internals (#66, *verified* live 2026-12-14 unless marked):** the patch loader reads its extension from a
fixed EXE offset and computes the code/data bases itself; it never reads the bytes it patches (all 1,277 hook sites
checked live). The configuration file rewrites the rule tables at program start, not at new game (food per farmer is
doubled: 1.50 counts food in half units; 62 instruction operands and 5 bytes of AI race tables change); a changed user
configuration showed up in memory value for value, so the file values are only defaults. Each LBX name maps to a file
path (no folder search). A 1.50 save is the 1.31 layout (208,000 bytes) plus an appended block (record 9 = a snapshot
of the active rule data and configuration strings); an unpatched 1.31 loaded a 1.50 turn-1 save (#76, live). The
importer reports the add-on build by the hash of its EXE (`community_patch_build`); the edition stays the 1.31 one,
since the add-on overwrites no original file. Configuration keyword per rewritten operand (about 45 of 62, static) and
an area map of the 273 in-place edits: [`docs/re/patch-150.md`](../docs/re/patch-150.md) sections 8.11-8.15,
[`docs/re/patch-150-edit-map.md`](../docs/re/patch-150-edit-map.md).

## File formats

- **LBX** (spec: [`docs/re/formats/lbx.md`](../docs/re/formats/lbx.md), tool `tools/lbx.py`). *Verified 2026-12-13
  by byte-identical rewrite of 770 archives (1.31 reference: 407, 1.40b23 data: 363):* u16 entry count, u32 magic
  `0xFEAD`, u16 0, u32 offset table of count+1 entries (last = file size), padding up to 0x800 that is not always zero
  (must be kept), entries back to back. 11 files with the `.LBX` extension are Smacker videos (`SMK2`), not archives.
  *Hypothesis (header survey):* ~4.3k text/record tables (u16 count, u16 record size), 96 WAV sounds.
- **Pictures, palettes, fonts** (#45, specs [`lbx-images.md`](../docs/re/formats/lbx-images.md),
  [`lbx-palettes.md`](../docs/re/formats/lbx-palettes.md), [`lbx-fonts.md`](../docs/re/formats/lbx-fonts.md), tool
  `tools/lbxgfx.py`, PNG output only under `local/`). *Verified 2026-12-13:* pictures have a 12-byte header and a
  frame offset table; frames are RLE sprites or raw bitmaps, animations store delta frames composed from the last key
  frame, an optional palette part overrides a colour range, a flag marks translucent pictures (blend tables built at
  run time). The 12,544-byte entries of `FONTS.LBX` are **palettes** (entry n+1 = palette n: 256 colours + 20 mouse
  cursors), one per screen; entry 0 holds 16 blend colours and six fonts (row-coded glyphs, outline styles). Every
  picture of 1.1, 1.30, 1.31 and the digital data decodes (1.31: 6,532 pictures, 30,929 frames, 0 failures). The
  main menu and the race selection rebuilt from decoded entries match the running game in all 307,200 pixels.
  DOSBox shows 6-bit colours as round(v x 255 / 63).
- **Game-name check (#81):** `tools/check_game_texts.py` reads the name tables of the installs under `original/install`
  (tech/item, race, star, ship, leader names of all languages) at run time and reports every game name found in the
  added lines of a diff, in a plain text or in files; it holds no game texts itself, tests in `tools/tests/test_check_game_texts.py`.
  Run before every push: `git diff origin/main | py -3 -I original/tools/check_game_texts.py` (exit 1 on hits). Commit messages and texts of issues go in as they are: input that does not begin like a diff is
  checked line by line (`--text` forces that, #474); an empty input or one that never ends is an error, exit 2 (#541). Replace
  names by the neutral id, e.g. `tech #N` = index in the tech name table, `hull class K`, `race K`; ordinary words that
  also are names go into `tools/check_game_texts_ignore.txt`). Since #179 it also reads the 22 custom-race pick, stat-group and government names from the player's own `RACESTUF` / `CUSTMSTR` entries and reports them in lower case and inside identifiers (words of the ignore file marked `exact:` only in the capitalised spelling). Not covered: dialog texts.
- **Texts, records, sound, music** (#51, specs [`lbx-text.md`](../docs/re/formats/lbx-text.md),
  [`lbx-sound.md`](../docs/re/formats/lbx-sound.md), tool `tools/lbxtext.py`, dumps only under `local/`). *Verified
  2026-12-13:* every text/record entry is a u16 count, a u16 record size and the records (the loader checks the size);
  text ends at the first NUL. Three global string tables are addressed by number (812, 397 and 177 strings; the
  in-memory copies equal the files), message files by archive name + entry number, diplomacy entries hold up to 26
  alternative wordings (one picked at random). Placeholders 0x80-0x95 are filled by per-family decoders (static).
  Sound: `SOUND.LBX` entry 0 is a name list, entries 1-68 are WAV; all 96 WAV entries are 8-bit PCM (21.4 minutes).
  **Music is streamed WAV** from `STREAM.LBX` / `STREAMHD.LBX` (main menu played STREAM 2); the `.MDI`/`.DIG` files
  are sound-card drivers, there is no MIDI. Big rule tables are in the EXE; the LBX rule data is small.
  **Letters beyond ASCII** (#72, *observed* 2026-12-15 in the German 1.31 install): strings have no code page; the
  language's own font file (`FONTSG.LBX` for German) holds the umlauts and sharp s at the ASCII symbol codes
  `[ ] { } # $ |`, so texts must be drawn with the font of their language (`lbx-text.md`, "Letters beyond ASCII"; that
  the game prints German strings with `FONTSG.LBX` is *hypothesis*). The viewer uses font 1 of that file.
- **Record details** (#56, `lbx-text.md`): the leader file is the template of the 67 leader records copied into the
  game state (kind, start experience, two skill masks, three tech gifts, portrait, hire value, assignment, status,
  owner); the EXE holds a 54-entry skill table (27 skills x 2 levels). Help records chain up to 9 pages and name a
  picture; the paragraph printer wraps at spaces and soft hyphens (0x08) with four alignments. The diplomacy
  placeholders 0x80-0x95 are tabled; leader and race of the addressed empire and the speaker's leader are *verified
  live* (substituted text read from memory on a forced audience). The fire-point records give 49 point groups per
  ship sprite; one record table (`NDATA`) is unused.
- **Which video plays when** (#62, [`docs/re/videos.md`](../docs/re/videos.md); research on decoding:
  [`docs/design/videos.md`](../docs/design/videos.md)). One play routine; any key or a left click ends a clip.
  *Verified 2026-12-13:* start-up = the company video if its file exists (otherwise the first logo picture), then a
  second logo, then the intro; a key on the first logo skips everything, a key during the intro skips it (in the second
  logo, too: *static*; that logo has no fade-in, read and timed 2026-12-27), and the
  `/skipintro` start option skips all. Endings at turn end: no human alive or another council winner -> defeat clip;
  one player left -> victory clip; race 13 homeworld defeated -> race 13 victory clip, then the victory clip. No
  race or leader dependence. The council-vote and five event clips are known statically. The clip being played can
  be read from the open video stream's frame count over the REST API.
- **Smacker decoding** (#57, spec [`docs/re/formats/smacker.md`](../docs/re/formats/smacker.md), tool
  [`docs/tools/video.md`](../docs/tools/video.md)): our own decoder (`src/formats/smk.cpp`). *Verified 2026-12-15:*
  all 11 clips in 21 files (1.31 English and German data, 8,518 frames) are pixel-identical and the audio is
  byte-identical to a one-time local FFmpeg reference run; stereo samples are interleaved left, right. Smacker widens
  6-bit palette colours as `v*4 + v/16` (15 -> 60), not with the game's rounded expansion (15 -> 61).
- **Saves** (spec: [`docs/re/formats/save.md`](../docs/re/formats/save.md); *verified 2026-12-13 against real 1.31
  saves with the turn harness `tools/turncmp/`, #36*): `SAVE<n>.GAM` is 208,000 bytes; colonies 250 x 0x169 from
  0x25D, planets 360 x 0x11 from 0x162E9 (u16 count at 0x162E7), stars 72 x 0x71 from 0x17AD3 (u16 count at
  0x17AD1), u16 player count 0x1AA0C, 8 players x 0xEA9 from 0x1AA0E (u16 ship count 0x21F56), then ~70 KB of further tables (ship designs etc.,
  hypothesis). Header: u16 stardate x 10 at 0x29, description at +4, a copy of `MOX.SET` from 0x2D, last slot at
  0x43; **the RNG state is saved as u32 at 0x257 and restored on load**. Treasury = u32 at player +0x32 (bases corrected by one byte 2026-12-13, #44; every table has a u16 count before it). Slot 10 is
  the autosave (not written every turn). A free colony slot has owner 0xFF and planet 0xFFFF.
- **Named save fields** (*verified 2026-12-13* by one-action experiments with the same RNG state, #40, details in
  `save.md`): colony: population +0x0A, one 4-byte job entry per inhabitant from +0x0C (farmer/worker/scientist and
  race), growth accumulator and growth per turn per race (+0xB4/+0xC8), age +0xDC, production sums food/industry/
  research/gross BC +0xE7..+0xED, production queue 8 x i16 at +0x115 (special values for Trade Goods, Housing, ship
  items). Player: treasury +0x32, population total +0xA6, empire sums +0xA8..+0xB4, research collected +0x1EB,
  research target +0x321, food-deficit counter +0x7EC. **Ship table: 500 x 0x81 bytes from 0x21F58** (ships incl.
  queued ones and monsters, not designs; owner +0x5D, mode +0x64, position +0x67/+0x69, trip turns +0x6C/+0x6D).
  u16 at 0x25B = highest used colony slot + 1 (not a count). A fleet move changes the turn's random draws (AI
  decisions differ); population, production and research changes do not.
- **Save fields part 2** (#44, *verified 2026-12-13*): ship designs = 6 slots of 99 bytes at player +0x326 (name,
  hull, shield +0x12, drive +0x13, parsecs a turn +0x14, computer, armour, specials bits, 8 weapon slots with count, arc, mods and ammo, cost, combat
  speed, picture +0x5C, build date; a ship record starts with the same 99 bytes; BUILD overwrites the opened slot). BUY writes the
  bought production into colony +0x12C and costs 4 BC per point from zero progress; production progress colony
  +0x125; tax rate player +0x31 (0..50 %), tax BC colony +0x127. The block 0x19A9B..0x1AA0C is the 67 leader records
  (59 bytes: name, title, kind, experience, skills, assignment, employer). Ship items in a production queue are
  -100 minus the ship table slot. The research target's first byte is the tech id. Turn number u16 at 0x31C06.
  Diplomatic relations were not reached (no contact in 22 turns).
- **Diplomacy in the player record** (#67, *verified 2026-12-14* with forced contact and one action at a time, `save.md`
  part 3): contact bytes +0x584 + other player (recomputed every turn end); per-pair u8 arrays +0x60F + 8 k + other:
  attitude (k 1, signed), treaty state (k 3: none, non-aggression pact, alliance, peace, limited war, war), trade and
  research treaty flags (k 4, 5); four i16 relation components +0x68F + 0x10 j + 2 other (a refused proposal -10,
  war -210, recovering about +18 to 20 per turn); war pending +0x897 + other (a war declared on the races screen starts
  at the next turn end, one declared in an audience at once); spy mode +0xE57 + other (top 2 bits: espionage,
  sabotage, hide); ignore mask +0xE60.
- **Galaxy block of the save and the galaxy map** (#61, specs [`save.md`](../docs/re/formats/save.md) "Galaxy block",
  [`galaxy-map.md`](../docs/re/galaxy-map.md)). *Verified 2026-12-13* by redrawing the map from the save pixel for
  pixel against DOSBox captures: after the ship table come the whole-galaxy map scale (u16 0x31BE4: 10/15/20/30 for
  20/36/54/72 stars), the zoom cap (0x31BE6), the galaxy extent (0x31BE9/0x31BEB: 759 x 600 for 36 stars), four
  nebula records of 5 bytes (0x31BEF: x, y = top-left corner, picture kind 0..11) and the nebula count (0x31C03);
  the map view at saving (0x32892) is ignored on load: **a loaded game always shows the whole galaxy**. Map window
  (22,22)-(527,421); screen = (galaxy - view) x 10 / scale + 21. Layers: starfield `STARBG` 0-2 (tiled, parallax
  offsets 0 after a load), frame `BUFFER0` 0 (palette part 0..191 over font palette 0), nebulae `STARBG` 6 + 4 kind +
  step, black holes `BUFFER0` 184 + step, stars `BUFFER0` 148 + 6 class + size + step centred at (w - 1) / 2; step =
  sprite size from the scale, capped by the zoom cap. Partly clipped pictures follow special blitter rules (0
  transparent, a run starting on the right limit is dropped; `lbx-images.md` "Drawing and clipping"). The stars of
  1.31 never twinkle: pictures and drawing exist, but nothing calls the routine that chooses a star (0x85F2F; *verified* 2026-12-24, #922).
  Nebula pictures: the three larger sizes are packed, the smallest is raw.
- **Star names on the galaxy map** (#74, [`galaxy-map.md`](../docs/re/galaxy-map.md) "Star names"; *verified
  2026-12-15* on 11 headless captures of edited saves): a name shows in the empire's colour when the star holds a colony
  of an empire the viewer has met (owner byte +0x14 and contact +0x584 + n), else in the plain colour when the viewer
  explored it (star +0x33 bit n), else not at all. Font by map scale 10/15/20/30 -> 3/2/2/1, spacing 1, outline style
  4; the outline of colour-slot-0 pixels uses palette index 1, the others 2; empire colour -> palette index pairs are in
  the doc. In the whole-galaxy view names stick to the window edges, zoomed in they are cut per pixel. Open: the
  highlighted name under the pointer, an upper-case rule. Wormhole lines (*verified* 2026-12-18, #222): solid, colour 4, between a
  star and its partner (star +0x29) when the viewer explored the star or sees everything; under the star names. The fleet whose
  panel is open shows its course and arrival time even when the line is hidden otherwise; a foreign fleet's ships are drawn in the
  owner's colours.
- **Fleets on the galaxy map** (#108, [`galaxy-map.md`](../docs/re/galaxy-map.md) "Fleets"; *verified 2026-12-15* on 24
  edited and 3 natural saves, 14 captures equal pixel for pixel with lines and panel masked): fleets are not stored in
  the save; the original rebuilds them from the ship table by position, owner and the trip field (star number in
  orbit, 500 + destination in transit, 1000 + destination when a move is ordered). Icons by owner colour and map
  scale, monsters have their own pictures; a star has icon slots (own fleet first, ordered fleets top left). Foreign
  fleets show only within scan range against their stealth; in 1.31 only *damaged* cloak bits hide a ship (a quirk),
  a monster that can fly is seen like any other ship, one that stands guard (no parsecs a turn, +0x14 = 0) only at an explored star, and a special
  player byte lets a viewer see everything.
  **Movement lines and arrival texts (#113, verified 2026-12-15 on 15 captures):** own fleets get a green, all others
  a red 8-entry dash pattern from the icon centre to the star centre, drawn before the icons and under the stars; the
  arrival text is a string from the player's tables plus the turns left, right-aligned at the icon. When any icon is in
  transit the original sorts its icon list with its unstable C library sort, which decides the top icon of crowded
  stars (#130, ported). Fleet icons stop star picking (#117). Open: selected-fleet lines and blink, star flags.
- **Colonies list** (#114, [`colonies-list.md`](../docs/re/colonies-list.md); *verified 2026-12-15*, 13 captures equal
  except the pointer and the star map box): rows, texts, sorting by 7 keys, scrolling, hover, BUY states, blockade,
  autobuild and squeezed pops. Colony byte +0x129 is the autobuild flag, u16 +0x12C the BC paid this turn. Open: the
  star map box, morale faces, colony event texts.
- **Star system popup** (#88, [`docs/re/star-system-popup.md`](../docs/re/star-system-popup.md); *verified
  2026-12-15*, the whole popup box equals two headless captures pixel for pixel, fleet icons ignored): a frame picture
  placed by a quadrant rule from the star's screen position; explored stars show the orbits, unexplored ones a title
  and a description paragraph from the player's string tables. Planet angles follow a deterministic formula of the
  star number, the stardate and the orbit; rings are cut around the planet sprite; planets are shaded through masks
  that darken towards the nearest palette colour. The planet palettes are merged into the screen palette by a
  quantiser that is not reproduced (the remake merges unique colours; exact while a system has at most 64 colours).
  Leaving a colony opened from the popup returns to the galaxy map (#106). **Hover texts and the pulse (#138,
  verified 2026-12-15):** fleet strip, monster fleet and gate tooltips equal 10 captures of edited saves; the bracket
  picture has 7 frames and the draw routine advances the frame after every draw, so the pulse is only the redraw count
  (colour k's ramp = base[k] + value - 73); a hovered fleet icon plays its 8 frames the same way. Original bug: the
  plural colony-ship line prints a leftover stack number (the remake prints the real count; Classic keeps the bug, the fix is a Classic bug-fix menu entry, owner decision 2026-12-15).
  Open: ~11 residual bracket pixels per hover case (pointer and frame counter in the captures).
- **Mouse pointer** (#84, [`docs/re/mouse-pointer.md`](../docs/re/mouse-pointer.md); *verified 2026-12-15* by pixel
  comparison with headless captures, 576/576 and 238/238 pixels): the game draws its own pointer as an overlay, image
  n - 1 of the screen palette's 20 cursor pictures (not the same shapes in every palette; palette 3 is the battle's set) with its top-left pixel at the mouse position, index 0 transparent,
  clipped at 640 x 480. The number n comes from the screen's mouse-field table (12-byte records: number and rectangle;
  the last matching record wins; 0 = no pointer). Main menu, galaxy map, planet list and star popup use number 1; number 6 is
  empty: no pointer over the map while a zoom is chosen (*verified* 2026-12-24, #922; the other numbers are in the doc). The remake shows it in Classic (`--pointer original|system`).
- **Save part 4** (#77, `save.md` part 4, *verified 2026-12-15* unless marked): the original's load routine reads the
  tail tables in a fixed order that fills the reserved last 1000 bytes exactly; after a load every tail table in memory
  equals the file except the nebula block. The settings block at 0x2E is the game's settings file; a load restores only
  the new-game parameters. Leader records with status, timer, employer and assignment (followed over 32 turns and a
  hire); 36 event slots of 9 bytes with a state machine (an injected event fired and paid out); race 13 state, council
  and event counters, message and report queues (static; race 13 values are zero in every save of the corpus). Open:
  unnamed bytes in colony/star/ship/player records, event effects, the report layout.
- **Save part 5** (#100, `save.md` part 5; *static + checked against 98 corpus saves*, not live): unnamed bytes per
  record went from colony 229 -> 10 (all constant 0), star 81 -> 27, ship 98 -> 0, player 1245 -> 958. The first 0x63
  bytes of a ship record are a copy of its design (equal to an owner design slot in 1,703 of 2,518 ships); wormhole
  partners are symmetric (692/692). Weak names are marked *hypothesis*. The C++ save reader still uses placeholder
  names for some fields; M5 adopts these names.
- **Save writer in the remake** (#103, *verified 2026-12-15*): the C++ save layer names every field of `savecmp.py`
  (tables generated by `scripts/gen_save_fields.py`, a test keeps them current) and writes the 1.31 layout with
  errors naming record, field and value; parity with `savecmp.py` on 288,244 field values; 179 real saves round-trip
  byte-identically; two saves written by the remake loaded in the original (headless, on copies) with the RNG state
  restored. Three text field widths were corrected (37, 16, 15 bytes). **Sidecar and write-back (#118):** a versioned
  text file `<save>.openmoo2` holds remake-only data (mode, rule set, overlays, options, rule-set hash, the save's
  SHA-256; design `docs/design/save-sidecar.md`); without it a save loads as Classic, a stale one is not trusted. The
  C++ economy writes its results back into the save (only changed bytes); a remake-written save after a C++ turn
  loaded in the original and played a further turn there. Open (#124): the app reading/writing the sidecar.
- **Determinism** (*verified 2026-12-13*): the same save + the same RNG state gives byte-identical saves after 1 and
  after 6 turns in two fresh DOSBox processes: a turn is a pure function of (save, RNG state). UI click positions for
  load/save/turn are in `tools/turncmp/turncmp.py`.

## Known facts

- Developer Simtex, publisher MicroProse, 1996, MS-DOS. Game data is packed in `.LBX` archives (static check 2026-12-13: all 418 LBX of the complete editions have the header magic and an offset table ending at the file size; the video LBX use a different magic).

## Hypotheses to verify

See skill `moo2`, section "Hypotheses to verify first" (status of each, incl. what static inspection 2026-12-13 already confirmed: EXE name `ORION2.EXE`, LE + DOS/4G, separate PE Win95 build, patched versions; still open: Ghidra loader, saves, music formats).

## Setup

Details: [`docs/re/setup.md`](../docs/re/setup.md). *Verified 2026-12-13 (headless DOSBox Staging 0.83.1):*

- Reference install: `py -3 -I original\tools\install\install_moo2.py` extracts the 1.31 CD content into
  `install/1.31/` (461 files incl. 4 generated config files), reproducible (manifest
  `tools/install/manifest-1.31.sha256`, names + SHA-256 only).
- CD check: the game only reads the CD path from `ORIONCD.INI`; `.\` (the install folder) boots without a CD or image.
- Headless runner `tools/headless/headless.ps1` (WSL + Xvfb, REST API): boot to the main menu ("Version 1.31") in
  ~29 s, byte-identical screenshots across cold boots; saves and settings go to a DOSBox overlay drive so the install
  stays hash-stable. Configs: `tools/dosbox/` (deterministic test config, play config).
- **Text language** (*verified 2026-12-13*, issue #18): a byte compiled into `ORION2.EXE` (two immediates of the same
  store, file offsets 615156 and 1048607: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian); `LANGUAGE.INI` has no
  effect. Each box shipped its own EXE: the French-box CD EXE has 2; setting both bytes to 0 gives exactly the
  English 1.31 EXE (same SHA-256 as an English install). The EXE also checks the record size of the language's
  string table (`H?STRNGS.LBX`); the French-box CD carries only the French 1.31 table (the others are 1.30).
- **Exact English 1.31 install** (*verified 2026-12-13*, #21): `install_moo2.py --language en --english-data <GOG or
  Steam folder>` takes 13 English 1.31 files from that source (each checked by SHA-256: `HESTRNGS`, `HELP`, `IFONTS`,
  `WARNING`, `INSTALL`, `FILEDATA`, `README.TXT`, `DIPLOMS?`/`EVENTMS?` for F/G/S, which hold English text in an
  English install), keeps the CD's files elsewhere and sets only the two language bytes: the EXE equals the English
  1.31 EXE (SHA-256 `4e11be14...`), 407 of 411 game files are byte-identical to an installed English 1.31 game (the
  rest: a generated INI, padding noise, two older 1.1 files there). Note: the digital versions' data is *not* fully
  1.31: 7 LBX (`ANWINFIN`, `CMBTSHP`, `COUNCIL`, `DIPLOMAT`, `LOSERFIN`, `STREAMHD`, `TANM_114`) are 1.40b-era revisions
  (the installed English 1.31 game, the 1.31 CD and the German store data all have the CD versions; only the English
  GOG/Steam data, the 1.40b23 build, differs).
  Without a source (en) or `--german-data` (de), the tool uses an interim size-check patch (`1.31-<lang>` for en/es/it, `1.31-de-interim`).
  Comparison table: [`docs/re/setup.md`](../docs/re/setup.md).
- **Exact German 1.31** (*verified 2026-12-13*, issue #22): `install_moo2.py --german-data <German store install folder>`
  builds `install/1.31-de/` (457 files) from that folder alone (no CD): its own `Orion2.exe` (official German 1.31
  build, unmodified, so no `ORION2.EXE.orig`) plus its 452 DOS data files, config files generated as for every
  install (`LANGUAGE.INI` = `1`+NUL as in the source). Without the source `--language de` gives the interim variant
  `install/1.31-de-interim/` (CD EXE patched). Boot shows "Version 1.31", New Game in German; two runs gave
  byte-identical screenshots. The store's own 1.40b/1.31 labels do not match the files: the German folder has the 1.31 EXE.
- **GOG's version choice "1.31"** (*static 2026-12-13*): in English and in German it has the same game files as the
  "1.40b" choice of the same language (English: the 1.40b23 EXE; German: the German 1.31 EXE; all `.LBX` identical);
  only the GOG wrapper is older (DOSBox 0.74, Steam-like configs and shortcuts). The two snapshots of that choice and
  the full Steam snapshot (`digital-b-installed`, identical game files to GOG) were deleted on 2026-12-13 (owner
  decision); their hashes and differences stay documented here and in `docs/re/install-layouts.md`.
- Open: the configs' cycle values are chosen, not measured.

## Code (Ghidra)

Setup and details: [`docs/re/ghidra.md`](../docs/re/ghidra.md); names: [`docs/re/labels.csv`](../docs/re/labels.csv).
*Static analysis of the 1.31 `ORION2.EXE`, 2026-12-13 (hypotheses until checked in the running game):*

- LE header at file offset 168676 (0x292E4); LE data pages from file offset 0x95654 (code address A is at file
  offset `0x95654 + A - 0x10000`). Object 1 = code 0x10000-0x168694, object 2 = data 0x170000-0x1CDCCF, entry
  0x10FF18; 51,363 fixup records, no imports.
- Compiler: Watcom C/C++32 (run-time banner in the entry code, register calling convention EAX/EDX/EBX/ECX, ~550
  functions call the stack check). Ghidra: 5,402 functions, 91 % of the code covered after our fixup repair.
- Startup chain `crt_entry` -> `crt_start` -> `crt_cmain` -> `main` (0x10018). LBX loader `lbx_load` 0x126CEB
  (checks the 0xFEAD magic) with wrappers for three modes (mode 2: 460 call sites); 155 string constants name LBX files.
- **Watcom debug information is appended to every DOS build** (*static 2026-12-13, exact*, #8, #38): after the last
  LE page (LE offsets count from file offset 0x26654) follows a block that ends in a Watcom master debug header
  (last 14 bytes, signature 0x8386, format 3.0) whose size field equals the block size: 1.1 501,998 B, 1.30 German
  509,515 B, 1.31 (EN/DE/FR) and 1.40b23 509,029 B. Readable symbol names in it. The own 1.2 copy ends exactly at its
  last LE page: only this block is missing (the complete 1.2 EXE is 502,100 B longer). `ORION95.EXE` (MSVC) has none.
- **What it holds** (*verified with our reader `tools/watcomdbg.py`, 2026-12-13*, #38, details in
  [`docs/re/watcom-debug-info.md`](../docs/re/watcom-debug-info.md)): 1.31 has 388 modules and 8,598 global names
  (5,639 code, 2,959 data) with module address ranges over the whole code object; locals, types (131 structs) and
  15,271 line numbers only for the 48 C modules of the developer's support library; the 133 game modules have names
  and ranges only. Symbol segment = LE object number (address = object base + offset). Register parameters
  EAX, EDX, EBX, ECX confirmed. 1.31 EN/FR and 1.40b23 share identical debug info; the German 1.31 is a separate
  link (same symbols, code 5-28 bytes lower). **Ghidra:** applied to a private copy, 4,571 of the 5,402 functions get a
  name (84.6 %) and 895 functions are added; the symbol sizes exposed two faults of our import pipeline (about 4,000
  call-return overrides that cut function bodies after the stack check, about 730 false starts behind that prologue).
  The names themselves stay in git-ignored local files (`local/re/watcom-symbols/`) until the owner decides about
  original names in public files; six `labels.csv` rows were corrected with them (own names).
- **Import pipeline fixed** (#42, 2026-12-13): the pipeline clears the call-return overrides after every analysis
  round and removes false starts behind the stack-check prologue (`RemoveSplitStarts.java`); with the local symbol
  CSV (`import.ps1 -Symbols`) it seeds the real entries. Rebuilt shared projects: routine bodies within 10 % of the
  debug size 730 of 816 (before: 33), 5,566 functions, 93.3 % code coverage in 1.31; without the CSV 4,861 functions,
  91.1 %. `-Types` applies 633 register prototypes and 73 structs of the support library (1.31 project, local only).
- **Switch tables and gap filling** (#47): Watcom compiles about 1,344 `switch` statements to jump tables inside the
  function (Ghidra leaves their case blocks undisassembled), and data dwords that look like code addresses made
  Ghidra refuse about 2,400 real instructions; `SwitchTables.java` and `FillFallThroughGaps.java` fix both. Now 805 of
  810 routine bodies match the debug sizes (the rest include inline tables) and 97.5 % of the code is covered, in
  both shared projects (1.40b23 got the same prototypes; data +0x8000). **Own struct types** `colony_rec`,
  `planet_rec`, `star_rec`, `player_rec`, `ship_rec` are generated from the verified save layout
  (`tools/ghidra/gen_game_types.py` -> `game-types.json`) and applied to the table pointers; the 30 most-called game
  routines have own names and register prototypes (`game-routines.json`, also in `labels.csv`).

## Community 1.40b23 EXE vs. official 1.31

Details: [`docs/re/exe-diff-131-140b23.md`](../docs/re/exe-diff-131-140b23.md). *Static 2026-12-13 (hypothesis until
checked in the running game):* **1.40b23 changes no rule table.** Its data object has the same size and layout; only
286 bytes in 14 ranges differ (build/version strings, "insert CD" error texts replaced by the switch names and option
labels, one small new table). The game logic is patched in place: 89 code ranges (~1,054 bytes) in 43 functions, mostly
jumps into 1,157 bytes of new code appended to the code object (which grows by 0x8000, so 1.40b23 data addresses are
the 1.31 ones + 0x8000). All switch options are off by default; 11 unconditional logic edits (probably bug fixes) are
listed for testing. Consequence: Classic mode needs no data corrections for owners of the digital versions, only these
11 behaviour differences must not be taken from a 1.40b23 run.

**What the unconditional edits do** (#26, details [`docs/re/fixes-140b23.md`](../docs/re/fixes-140b23.md)): 10 of the
11 listed sites are explained (item 9 was the French CD's language bytes, not a 1.40 edit), plus 3 rule edits the
list had filed elsewhere. *Verified 2026-12-13 in the running game (same save or seed in both builds):* cloaked and
ship-cloak are hidden on the galaxy map in 1.40b23; claimed artifact systems keep their planet specials; consumed
colony ships cannot be selected and moved again (synthetic state); the end-of-turn economy step runs before the colony
step (treasury uses the start-of-turn income); the home-system planet minimum loops to the `/planets` value, so **the
same galaxy seed gives a different galaxy** (first differing random draw inside that step). *Static:* the combat
cloak update, the tech #113 step in the initiative combat branch, the repeat-build guard, the fleet-list
guard, the multiplayer setup button, race screen and VESA checks. Classic = 1.31 at every site; Remake option list
in the doc (for #15). **1.40b23 is no seed-exact oracle at all.** Comparison install:
`install_moo2.py --v140-data <English GOG/Steam folder>` -> `install/1.40b23-en` (`MOO2_INSTALL=1.40b23-en`).
Memory: in-memory tables equal the save byte for byte (players from save offset 0x1AA0E, ships from 0x21F58, each
table preceded by a u16 count); counts at data 0x191994 (ships, colonies, players, stars, current player), stardate
x 10 at 0x18AFD8. A fixed seed written to data 0x18B27C at the main menu reproduces a galaxy (see Random numbers).

**Saves of 1.31 and 1.40b23 have the same layout (#157, verified 2026-12-16, headless):** 1.40b23 loads a 1.31 save without a prompt and its re-saved file is byte-identical (208,000 bytes, no version field or build marker), so one reader and writer serve both builds in Classic; rule edits of 1.40b23 live in the program, not in the file ([`docs/re/formats/save.md`](../docs/re/formats/save.md)).

## Rule tables

Details: [`docs/re/rule-tables.md`](../docs/re/rule-tables.md), tool `tools/ruletables.py` (`locate`, `diff`, `live`).
*Located statically in every build and read live from the running 1.31 on 2026-12-13 (field meanings partly
hypothesis):* six tables in the EXE data object (technology research-cost tiers 83 records, technology flags 212,
buildings 49, weapons 46, hulls 9, AI ship design weights 8 x 6), plus rule data in LBX files (race pick costs and
the 13 stock races in `RACESTUF`, 67 leaders in `HERODATA`).

**Ship components and planet constants** (#27, *live-verified 2026-12-13*: memory equals file; planet values also on
the planet info windows): eight more tables follow the weapons in the data object (specials 40 x 47, armour 7 x 15,
shields 6 x 59, weapon modifiers 15 x 15, computers 6 x 22, drives 7 x 46, ground units 4 x 12, fuel cells 6 x 10).
Record order = the name order in `TECHNAME.LBX` (record 0 = none) and every `tech` field = name index - 83, so each
record is identified. Planet rules are constant arrays, partly in the **code** object between functions: max
population = (min(100, climate % + 25 x bonus) x size base + 50) / 100 with size base 5/10/15/20/25 and climate %
25 (six hostile types), 40, 60, 80, 100; industry per worker by mineral class 1/2/3/5/8; food per farmer by type 0-3.
Monsters and events have no tables (numbers are code immediates; monster rating routine 0x58387). Versions: only
1.1 -> 1.30 changes two special effect values and one setting byte; 1.30 to 1.40b23 change no component table.

**Ship design, monsters, events, difficulty** (#41, `rule-tables.md` 2.1d-2.1h): the DESIGN/REFIT buttons exist
only when **Tactical Combat is switched on** in the New Game dialog (data byte 0x191CB4 = 0; default off). Design
columns *verified on screen for five hull classes*: hull table (re-based to data 0x801E) cost, space, hit points,
class defence; computer cost per hull class and attack %; shield space and cost per class and level; drives cost no
BC and no space (combat speed full/empty hull per class, parsecs per turn); armour hit-point bonus %; ground unit
cost. Monster designs come from six code routines (guard and roaming variants), hit points by type 400/750 ...
500/1500 (*live-verified* for two). Events: one per-turn routine (from turn 50, a roll against 512 scaled by
difficulty, 29 types, monster gates at turns 100-300). Difficulty byte at data 0x191CB0 (0 Tutor .. 4 Impossible);
the `setting_table` is a flat production bonus for AI colonies only. All 38 race pick costs match the custom race
screen.

**Race 13, AI, New Game options** (#48, `rule-tables.md` 2.1i-2.1j, model `tools/invaders.py`): the race 13 attack
rules (start delay by civilization level 200/100/0 turns, counter steps every 25 turns, buying order, attack test
against the counter with a 4x force ratio, up to 6 ships deployed at the galaxy edge) were *verified live* by poking
the stardate and the counters; targets and the five fleet designs are static. The AI's per-race value is its
diplomacy personality (ten tables), the objective byte selects spies / transports / colony ships / research-industry
split. New Game option bytes at data 0x191CAF..0x191CB5 and 0x191BDE (difficulty, opponents, galaxy size and age,
tactical combat, civilization level, random events, race 13 attacks). The hull table's remaining columns are named;
the comet event needs another event slot running (checked in the disassembly).

**Differences between versions:** only the step **1.1 -> 1.30** changes rule tables: the Free-research pick costs 8
instead of 6, the race 9 stock race gets a big home instead of an relic home, four weapons change (space,
cost, damage, one flag), hull class defence values rise, one building's upkeep drops from 5 to 0, leader start
experience becomes 60/150/300 instead of 50/100/250. **1.30 -> 1.31, the English, German and 1.40b23 builds change no
EXE table**; in the leader file 1.31 only fixes a title and resets one flag, and the official German 1.31 keeps the
1.30 leader file. Community claims confirmed: Free-research 8, the race 9 change, the Gyro/Ion Pulse/Plasma changes, the
leader experience values. The two bytes found in #5 at the start of the 1.31 code are the language selector, not rule
logic.

**Own names for the 22 custom-race picks (#179, owner decision: the game's pick names are game texts and stay out of public files):** one scheme, a short descriptive `snake_case` name in code and rule tables (the same words with hyphens in prose, `kCamelCase` constants), index = pick number 0..21; table in [`docs/re/rule-tables.md`](../docs/re/rule-tables.md) section 2.2. Governments keep their order 0..3.

## Research (#73, [`docs/re/research.md`](../docs/re/research.md))

*Verified 2026-12-15* (routine oracle: 6 seeds x 5,000 random player records, whole record and RNG state equal; turn
harness on an edited start save with 5 empires and a fixed seed). Each turn, players last to first: points += research
total; chance = 0 if points <= cost, else min(100, max(1, (points - cost) * 100 / cost)); one `rnd(100)` whenever a
target is set (even at chance 0); breakthrough if the roll <= chance. Surplus points are lost on a breakthrough;
changing the target keeps them. Cost = table cost (+10,000 per completion for the 8 repeatable end fields), no
galaxy-size, difficulty, race or leader modifier. A breakthrough opens the next field of the chain and gives the
chosen application only (Free-research races and the six start fields: all). One gain routine serves trade, theft, capture,
gifts, leaders and events; Random-research races reveal one hidden application per gain. The option "Tactical Combat off"
(default, data byte at 0x191CB4) hides applications without the combat flag. Model: `tools/research.py`, oracle check
`tools/oracle/check_research.py`. **AI choice and the human list (#80, verified 2026-12-15):** the AI's tech value
routine with its personality factors is ported (`check_research_ai.py`: 6 seeds x 5,000 cases, choice, RNG state and
whole records equal; about 6 % of random cases make the original hang because no candidate has weight, the model
raises there). Quirks kept: the tier weight (not the tier) is compared with the rival tiers, and every AI scales by
player 0's research total. The human choice screen shows eight columns, each the first researchable field of its
chain that is not the current target, with up to 4 selectable applications (checked headless on edited saves).
**In the remake (#121):** the whole research model (incl. the AI choice and the human list) is ported to C++ (`sim`)
with its values in `data/rules/classic-1.31/research.rules`; 80 generated worlds (about 2,900 operations) and 338 local
saves (turn, AI choice, human list) equal the model; a changed rule value fails (negative control).

## Research box and build screen (#253, #208, [`docs/re/research-screen.md`](../docs/re/research-screen.md), [`docs/re/build-screen.md`](../docs/re/build-screen.md))

*Verified 2026-12-19* (1.31 EN and DE, headless DOSBox, pixel and save comparison with the remake unless marked). **Landscape of the build
screen:** it uses the blend tables of the screen before it (the colony palette, or those of COLSUM.LBX entry 0 when it was opened from the
colonies list); after any window drawn over it the tables of COLBLDG.LBX entry 0. That is the cause of the 498 differing pixels
in #208; the gray ramp always comes from the colony palette. Pixels that stay off by one ramp step after a palette change point to a lookup
table that was not rebuilt. **Lists:** the ship list ends at y 308, the building list at y 469; a list takes the next smaller font while a
name is wider than 138 / 171 pixels. Long single texts are squeezed in three steps: blanks, then the letter gap, then the smaller font (the
routine family around 0x102f10; remake `render::squeezed_style`). Pointer pictures 16 (REPEAT BUILD) and 17 (DESIGN); the pointer table of a
picked queue slot is set but never seen. **Research box:** the highlight pulse is 8 steps of two 18.2 Hz ticks with the red values
9 17 25 33 39 31 23 15. A screen that opens a colony makes the original recompute the colony's stored industry, which only matters for
edited saves. Player view in the skill `moo2`.

## Colony screen (#75, [`docs/re/colony-screen.md`](../docs/re/colony-screen.md))

*Verified 2026-12-15 in headless DOSBox (1.31 English) with a throw-away compositor, pixel-exact on two saves:* opened
by a star click, the star system popup and a click on an own planet; RETURN goes back where it came from. Palette =
the font archive's palette 1, then picture palette parts. Backdrop = one `COLONY2` picture plus the planet picture
chosen by planet type and scenery (colony +0xE2 = planet type copy). Buildings are full-screen sprites from the
`BLDG?` archives placed on a 6x6 grid by random placement, the RNG seeded with the **colony index** (state restored on
exit), so the picture is a pure function of the save; a quirk swaps a house jitter with cell (t, t). Building flags
= colony bytes +0x136 + id (ids 0..48). Pop icons by race and job, production icons in four rows; growth
accumulators are 10 entries (u16 at +0xB4, s16 at +0xC8). **Side effect:** leaving the screen compacts the build
queue and turns an empty first slot into the default item, so merely viewing changes the save (a read-only view in
the remake must not). **Blending and rows (#93, #94,
verified 2026-12-15 against captures):** picture colours 0xF0..0xFF are blend classes, mixed with the pixel below
through tables the original builds at start-up from the palette (ported: `render/blend`); building and satellite pads
are such translucent pixels. The food and industry rows show the net value (a deficit and pollution have their own
icons); the population row squeezes its icons into 190 pixels, the production rows into 167.
**Orders and keys (#245, verified 2026-12-19, 1.31 EN, headless; captures equal except the blinking marker and the pointer):**
colonists in hand (pick up, put down, refusals), sending them inside the star or to another star through the system panel
and the box with the colonies, selling a building or a satellite: the records are equal right after the order and the
production and treasury after one turn. Keys: `<` next colony, `>` previous, `a` auto build, `b` BUY, `l` LEADERS, Escape =
RETURN; `c` does nothing (a hidden cheat field comes first). Enter is a click at the pointer (nothing over the landscape,
LEADERS over that button; on the colonies list it opens the row under the pointer). RETURN from a colony opened from a star's
box shows that box again. After a trip without a question the planets still show their old population, all other numbers are
new. *Static:* one sale per colony and turn (u16 colony +0x167 = stardate of the last sale), 42 colonists per row (farmers only
while fields are free; the first one refused stops the drop), a right click on a building or satellite shows its description,
on the garrison a box opens. **Transport of colonists** (#251, verified 2026-12-19): player +0x40 = count, +0x42 = 25 records of
4 bytes, +0x36 freighters, 5 freighters per colonist, at most 15 turns; checks in order: owner, blockade, event, outpost, last
colonist, conquered, freighters, 25 transports (the first three seen live, the rest static). Leaving the colonies list with
colonists in hand leaves outdated production in the save (+0xE9). Star byte +0x38 (colony bits per empire) decides whether the
star box lists buildings: edited saves must set it. Facts box of a planet and guard panel: [`docs/re/star-system-popup.md`](../docs/re/star-system-popup.md).
**Ship in the production panel** (#931, *verified* 2026-12-24): its colours are those of the banner (player +0x26) of the empire that builds it, as on the build screen.
**Boxes and rest (#264, verified 2026-12-19, 1.31 EN):** the boxes opened by a click on a number or the morale row, the garrison box and
the descriptions (addresses 0xDDEFB, 0xE08C8, 0xDEB1D, 0xDF518, 0xE03C3, 0xDDA36, 0xCF1E0, 0xCF0D9, 0xCD969; layout in
[`docs/re/colony-screen.md`](../docs/re/colony-screen.md) "Boxes"). Colony +0x12F: 4 = nobody asked about the conquered, 3 = citizens,
0 = being killed. The scroll position (0x17B15A first row, 0x17B15C rows below the window) is shared by the colonies list (10 rows) and the
colony screen's colonist box (6 rows) for as long as the program runs. Paragraph printer: a hyphen at a 0x08 break stands one hyphen width
further right when not even the first character after it fitted (0x1041BB); the notice box (0xA5EBF) measures in 339 pixels, then prints in
the width of the widest line. Leaving the leaders screen recalculates the empire, also without an order. An edited save keeps stored numbers
that do not match its edited population; the original recalculates a colony when somebody is picked up (see the skill dos-game-re).
**Words wider than their box** (*verified* 2026-12-23, #497, 1.31 English and German): the printer 0x10370a ends the line and skips the character that did not fit; the routine that measures the height does not skip it and counts a line more, so the block stands for more lines than are printed (last letter of a refusal reason of the refit box missing in German). No cell outline is drawn while a notice or a question lies over that box.
**Build screen, bright lines** (*static* 0xb04fd, *verified* 2026-12-24, #510): a line of the lists is bright when its code is in the screen's working queue, trade goods and housing too,
however the screen was reached. A colony without a build list is shown after loading; leaving its screens without a choice writes trade goods (-2) into the queue, so a
picture taken later can hold a state that the save beside it does not have.
**Money at completion** (*static*, spy *verified* 2026-12-23, #495): the colony step pays a new building's upkeep, 5 BC for a freighter fleet and 1 BC for a spy (also without room,
beside the 100 BC back). Ships, leaders and sales have no such payment.
**Hall of fame without a file** (0x9F540, *verified* 2026-12-24, #558): 56 draws before the icon rows of the score page: 10 x two rnd(11), 8 x two rnd(8), then per row rnd(k+1) and
rnd(5) with k = 10..1; score 250 + 125 k + 15 (r - 1) + 10 r. The highest stands first in the file, so the first score entered pushes out the best made-up row, unless the table was looked at from the
main menu before (*verified* 2026-12-26): that writes the file at once, a later game loads it sorted and drops the **lowest** row. The end of a game
touches no save; CONTINUE loads slot 10.
**Dialogs after a turn** (*verified* 2026-12-24, #559 to #562): they act when the button is let go. The arrival report has neither a CLOSE field nor a key: any left click closes, Escape and
a right click show the facts of the planet drawn last. A monster's demand: Y pays, Escape refuses. Leaders screen: asteroid belts are searched round (477, 151), the sun stands at
(467, 107); the text scanned last stays. The field that catches missiles (7 pictures) runs on from catch to catch (#563). A battle against side 13 starts from the right fleet icon.

**Small pictures in the system list** (#653, *verified 2026-12-24*): the smallest planet pictures of climates 0, 1 and 2 stand in entries 21, 11 and 16 of
`COLSYSDI.LBX` instead of 11, 16 and 21. **Garrison box:** the own colony's strength is shown without the points of its governor; the invasion counts them but
names nobody, because 0xEC2AF writes colony byte +4 (always 255) as the officer.

## Planets list (#133, [`docs/re/planets-list.md`](../docs/re/planets-list.md))

*Verified 2026-12-15* (1.31-en, headless; 15 captures equal the remake except the pointer): screen id 0x20, opened by
the PLANETS button of the galaxy map. Listed: planets (not asteroids or gas giants) without the viewer's colony or
outpost, at explored stars (or all with the omniscience flag), never at a black hole. Five restrictions, hotkeys 1-5:
enemy at the star (colonies, or ships the viewer sees), gravity penalty, no food, poor minerals (class <= 1), out of
extended range (3/2 of the empire's ship range; on at start). The list is rebuilt only when its count changes; the
three sorts (climate, mineral value, max population) are descending with the C library's unstable qsort, so ties
come out in the original's order only with that exact sort (`sim::watcom_qsort`). Hover on a row sets the scanned
star (it stays); a map star is scanned only on a click. Hotkeys `-`/`+` scroll.
**Part 2 (#146, verified 2026-12-15):** the clicks on scroll arrows and map stars that "did not register" were the
harness' fault (pointer lands 1.5 % short; `mouse X Y left --exact` fixes it), not the game. With exact clicks: the arrows
scroll one row, a map star click scrolls or clamps by the scroll bar pass (position P, previous Q, committed C, first row F;
a position more than half a thumb away from C is clamped and F recomputed; a click near the top leaves F = 0), and a star
without listed planets opens a modal warning box (picture with 7 light-strip frames, colours matched to the screen palette).
SEND buttons (colony / outpost ship, send choice -1/0/1): the free ships (in orbit, or with a move order and no colonise
order) light them; per star the trip planner gives the nearest ship (eta plus weight 0 / 1000 / 2000 for orbit / move order /
on the way); the line under the map shows trip times in red / green / neutral by case (9 cases); a row with an ordered colony
ship shows a small ship icon. Clicking a row with a SEND button chosen orders the ship (colonise order stored in the ship
record, saved in the game: verified) after confirmation boxes; the remake does the same. *Verified 2026-12-18* (edited save
copies, box compared with captures): a colony or outpost ship sent to a monster-guarded star asks first, naming the star and
the monster; a second ship for the same planet and a re-routed ship ask too; these texts name the star, not the planet. When
two ships cost the same, the one that already has the order for that planet is taken. A hyperspace flux darkens the SEND
buttons, so its message could not be triggered. Not modelled: animation phases of the map markers, outpost ship row icon
(hypothesis: same picture). **Send choice after the last free ship got its course** (#255, verified 2026-12-19): both SEND buttons
are drawn dark and take no click, but the choice stays: a row click still shows trip times and asks to re-route (sorting keeps it;
a restriction that replaces the list ends it; reopening starts without a choice). After every row click with a ship to send the
buttons are set as on opening: colony ships first, else outpost ships; a click on a ship icon undoes the order. The trip time
counts nebulae (3 turns instead of 2).

**With the officer who knows the galaxy** (#653, *verified 2026-12-24*): a guarded star nobody visited is listed without its guard, because a monster is only named
when its ship is seen (0x7A47A). For a heavy gravity race the list says 50 percent on a world with little gravity (0x9AF07); the economy takes 25.

**Fleets between stars** (*verified 2026-12-18*): a click on the icon, also of a foreign fleet in view, opens the normal fleet
panel (title with the owner's race, foreign ships unmarked, no orders). The status line names the destination and the turns
when the viewer has explored it, else only the turns; long lines use one pixel less letter spacing.

## Landing scene and notice boxes (#205, [`docs/re/colonise-question.md`](../docs/re/colonise-question.md))

*Verified 2026-12-17* (1.31-en, headless DOSBox, four landings on edited copies of one save): after YES for a colony
ship the landing scene (screen id 0x21) shows; its backdrop is **not generated**: the colony screen's stars picture
(COLONY2.LBX 49, whose palette part holds only colour 0, so a search over pictures with a palette misses it) under the
planet's landscape picture, in the colony screen's palette. It draws no random numbers (Classic parity unaffected). The
landers are COLONY.LBX 6 (73 translucent frames, one per BIOS timer tick = 18.2 per second, measured); the planet facts
appear from frame 70; SOUND.LBX 58 plays at the descent, 57 at the touchdown. Any click or key ends the scene. The star
name prompt opens only when the new colony is the star's only colonised body (box corner 177,125, colours remapped to
the colony palette); then the colony screen with the "new colony" notice, and after RETURN the arrival star report. The
options switch "animations" (settings block +0x06, default on) skips the scene when off; the remake always shows it.
Notice and question boxes take their text colour ramp from a base per box kind (0xA0/0xC0/0xE0) plus 3 x a group of the
screen under the box (planets list and galaxy map: group 0 -> 0xA0; colony screens: 0xA6). The closest-colour search
sorts only palette entries 0..254 by red; a red value no entry has starts at the entry of the next lower red.
**Box fill and place** (#243, #251, #258, *verified 2026-12-19*): the fill of every notice box is made of rows mod 3 in the box
palette's colours 2, 3 and 4 (TEXTBOX.LBX picture 0) mapped through the picture remap table, not a fixed colour. A notice box over
the galaxy map is centred in the map area (shifted by -46, -19 against the full-screen box). Question box: top = 215 - height / 2,
height = (lines - 1) x pitch + 15 in fonts 4, 3 and 2. Text of a half unit of food shows ".1" (the remainder printed as a digit,
original-bugs.md Q18).

## Founding colonies (#255, [`docs/re/colonise-question.md`](../docs/re/colonise-question.md))

*Verified 2026-12-19* (1.31 EN, headless DOSBox, saves compared byte for byte; new games with seed 777, Classic and Remake, 81 turns
each) unless marked static. **When the question comes:** not from the star's arrival mask +0x34, but from the controller byte +0x37
(= the empire), the star's done bit (save 0x31FD1, 9 bytes), a finished base (colony +0x141) or a waiting ship (kind 1 or 4,
+0x65 = star, mode <= 4, +0x80 = 0), with the star's "declined" bit in +0x35 clear. Stars are asked from the highest number down;
base before outpost ship before colony ship. +0x35 is set by NO / CLOSE and when a kind 1 / 4 ship is completed there, cleared
when one arrives. A loaded save with report byte 0x31FC8 set and a base pending asks nothing until after the next turn; the
original asks right after loading when that byte is clear (automatic saves), and the officer offer comes then too. A finished
base that was not placed stays pending in the save. **Dialogues:** planet choice, figures question (from a separate estimate, static
0xE5430, without government, leaders or buildings), wrong-body notice, and a give-up question that pays 100 BC (NO there opens the
choice again); giving a base up books +100 BC, clears the base byte, sets the done and declined bits and clears the order words of
the waiting ship. YES with a base asks no star name when the star has other colonies and then opens the builder colony's screen.
The fleet panel's COLONISE does the same choice and question (the first ship of the kind in panel order founds, marks do not matter);
afterwards the map and the panel of the remaining ships come back (no colony screen). Outposts are founded at once without the
figures question or the scene. A colony on an own outpost keeps the record's slot and sets building byte +0x14C. No founding draws a
random number. **Colony count** (save 0x25B) = highest used slot + 1; a founding raises it, and a colony beyond it gets no turn (no
growth, production or income): the remake lacked this until 2026-12-19. A colony whose build queue is empty opens its colony screen
by itself after the turn's questions (a general step for idle colonies, not part of founding). Order of all turn windows (probe
0xFE63E, static + recorded): wave notice, news, first research, pending research, race picks, leader offer, colonise question,
arrival reports, leader marks, spy reports, ambassador, summary, empty queues. **Turn windows (#257, verified 2026-12-19, 1.31 EN):** the
probe's order of checks was recorded in four, eight, eleven and thirteen steps ([`docs/re/turn-reports.md`](../docs/re/turn-reports.md)
section 1); marks seen: +0x30 = breakthrough, star +0x34 bit and +0x28 >= 50 = a find, +0x657 = message for the viewer, +0x5A1 = leader
offer, 0x31FC8 = reports bit. A mouse button still held from TURN counts as a click in the breakthrough scene. The German original
replaces all leader titles (leader +0x0F, 20 bytes) of an English save when it loads one. *Only seen in the remake's port, not checked in
the original:* TURN clears breakthrough, arrival bits, finds and messages that were not seen; leader offers stay. *Static:* scene text
dissolve and message wording draw from the game's generator.

**A ship keeps its design** (#1258, *verified* 2026-12-26): a new ship of the build list takes the 99 bytes of its design slot at the click; DESIGN and BUILD on that slot afterwards do not reach it, a
ship queued after the change has the new bytes. A refit ordered with a slot that then gets another hull class keeps design and price. For a player: queue the old design, improve it, queue the better one.
The design routine of the computer players fills eight slots of 99 when only a very small weapon is known; the rest of the hull stays empty (*static*).

## Leaders screen (#151, [`docs/re/leaders-screen.md`](../docs/re/leaders-screen.md))

*Verified 2026-12-15* (1.31-en, headless; captures of two pages with offers, idle, working, travelling and limbo leaders
equal the remake except the pointer, the system display and the animated star box): screen id 0x1D, LEADERS button of the
main screen, `OFFICER.LBX`. Two pages (ship officers, colony leaders; keys `s` / `c`; the page survives leaving, a new game
opens on the colony page), four panels, buttons HIRE / POOL / DISMISS / RETURN (dull pictures when the page lists nobody
or offers nobody). A leader is listed on the page of its kind (+0x23) when employer (+0x3A) is the viewer and status (+0x39)
is 0..4; only the first four in record order show. Status 4 = offered (age counter +0x37, 30 minus age shown, darkened
portrait); a leader on the way shows its arrival turns on the portrait. Skill lines: own-kind rows first, then common rows,
value `((level + 1 + div - 1) / div) * value / 10`, print format per row (the 54-row table is `leaders.skill`). The code sets
text colour slot 0 for the cost lines and back afterwards, so on hover only the name changes slot (verified). Right-aligned
text starts at `x + 1 - width`. The star map is the planets list's routine in its own box. Enter does nothing (verified).
**Actions** (#247, *verified 2026-12-19*, 1.31 EN): player +0x5A1 (s8) = leader record waiting for the player's answer (0xFF =
none), set in the turn and cleared by the popup. Leader status 2 ("on the move") exists only while the leaders screen is open;
leaving turns it into 0. Travel turns: from the pool or an offer 0 to the capital's star (or to a ship there), else 5; going back
to the post held at opening = the turns left then. The star arrows of the colony page follow star byte +0x38 (a bit per empire; the
earlier "do nothing" was a save without these bits). Hire popup: MAINPUPS.LBX 0x30 with buttons 0x31 / 0x32 after a turn and
0x3A / 0x3B on the leaders screen; OFFICER.LBX 13 = CANCEL, 14 = chosen ship cell, 16 = scroll thumb, 17 = bar of the HIRE mode;
mouse pointer 19 = the "who?" pointer. On the colony screen the portrait of the star's leader is the LEADERS button's field. On load
the game replaces leader titles by those of its own language data; the monetary unit comes by language (German MC, else BC).
The Watcom qsort keeps the pivot as a copy from 16 elements on (4-byte records), which decides the order of equal ships.

## Fleets screen (#153, [`docs/re/fleets-screen.md`](../docs/re/fleets-screen.md))

*Verified 2026-12-15* (1.31-en, headless; 0 differing pixels in every case, pointer parked on the title bar): screen id 4,
FLEETS button, `FLEET.LBX` + `SHIPS.LBX`. A small star map with fleet icons, a 4 x 5 grid of ship pictures of **one fleet**
(a scroll bar from 21 ships), a ship data panel, buttons ALL / RELOCATE / SCRAP / LEADERS / RETURN and two filter switches.
The fleet shown first is the viewer's first icon of the galaxy map's icon list. Grid order: the stack's ships of modes 0..2
the viewer sees, sorted by key hull class x 50 + picture (colony -1, transport -2, outpost -3) with the Watcom qsort
(`sim::watcom_qsort`; for 16 or more ships the pivot may differ: hypothesis). Map marker colour = the empire with the most
colonies at the star (recomputed, not the file's mark byte). Icon slots 0, 1, 2, 5 verified (3, 4 static); the shown fleet's
icon blinks with the drawing passes. Selecting toggles a cell, ALL selects every ship, SCRAP is lit with a selection; the
scanned ship stays when the pointer leaves. Thumb height `(4 + 234 * 5) / rows`. **Orders** (#248, *verified 2026-12-19*, saves compared after the order and after the next
turn): move of some ships, scrap (with an officer; a ship built by another empire gives technologies; away from home), unload,
engage and portal attack, relocation set and applied (in and out of range, after loading). Ship +0x5D = builder, +0x63 = owner.
Scrap value = cost / 4 per ship, only at a star with an own colony; technologies: one random unknown one of the components, each
further one 25 % minus 5 % per taken one, technology 0 takes part in the draw (0xEDD73, 0x72B33). Relocation star per empire =
star record +0x54 + 2 x empire (0xFFFF = none); new ships are sent in 0xFE793 (also after a load), which clears ship +0x80; in a turn that
is after the last window, until then the ship is in orbit (*verified* 2026-12-25, memory read behind six windows, #1082). The
fleet arrows (fleets and leaders screens) go by the first ship in the ship table, round the ends; the first fleet shown is the first
own icon of the icon list. Fleet panel: it never closes after an order, keeps its place and shows, after a move, the fleet of the
ship whose rank in the ship table equals the grid place of the first unmarked ship (an original bug); another empire's warship
shows only its hull. A right click on an own ship's cell opens a window with all its data. The transport button without a marked
transport prints a wrong text. Fleets in flight: with player +0x172 == 3 (technology 0x5B) orders work everywhere (routine
0xFF6BE; near-star rule static: 5 or 2 parsecs). Details: [`docs/re/fleets-screen.md`](../docs/re/fleets-screen.md),
[`docs/re/fleet-panel.md`](../docs/re/fleet-panel.md).
**More** (#639, #653, *verified 2026-12-24*): 0xA432F counts all ships of an empire at a point without asking what the viewer sees; star box, fleet line and filters
use it. After a change of the fleet the bar stands at track - height of the fleet *before* / 2; on the ship officers page it goes to the top while the first row
stays. Scrapping a foreign ship: the list of technologies holds 0 for an empty computer slot (a message without a name) and one entry per weapon slot. F5 takes an
unexplored star as the goal of all relocations. With the lore byte (+0xE75) the small map also shows the owners' colours of empires not met.

## Galaxy map input and the right panel (#240, #242, #243, [`docs/re/galaxy-map.md`](../docs/re/galaxy-map.md))

*Verified 2026-12-19* (1.31 EN, headless DOSBox 0.83.1, start save of the 36-star galaxy) unless marked static. **Keys of the map:**
C, P, F, L, R, I open the colonies list, planets list, fleets screen, leaders screen, races screen and information screen; G opens the
game menu; T ends the turn; F1 and F2 open the fleet panel of an own fleet at a star (order: see the rest paragraph below); F4 shows a
notice when no relocation is set, F5 / F6 own stars, F9 distance mode (F10 and Alt+F1.. were static here and are verified below). S, Enter, Space, D, F3 and the minus
key do nothing. **Escape does nothing on the map**, and a right click on the map, a star or a fleet icon does nothing (the right
click has help areas, see "Help boxes"). The map stays usable with the star box or the fleet panel open (an older note "modal" was
wrong). **Zoom:** the ZOOM bar has a + half and a - half; + (or the key) shows a frame that follows the pointer, a click on the map
zooms into that area, - shows the whole galaxy again; while zoomed, edge hover and arrow keys do not scroll. Frame size w = new x
506 / old, h = new x 400 / old; the jump back tests 535 / 419, then 526 - w / 420 - h; corner += (frame - 21) x old / 10; zoom out:
corner - window / 4; star fields move by the old corner. A star pick takes the first star in table order within 12 / 10 / 8 pixels by
star size. Star names in brackets for unexplored stars show in the original's captures.
**Boxes of the right panel** (five mouse fields): the money box opens the tax box (0 to 50 percent in steps of 10, takes effect at
once, no cancel; static: tax box 0xcc20b), the command box a summary (command points: start, bases, total, used per ship kind,
maintenance; static 0x8bab9), the freighter box a notice without freighters or the scrap box (0x8b519; its + and - keys work the
wrong way round and the text is wrong when all are in use: original-bugs.md U14), the research box the research choice box. **Values
(#240):** after loading a save the original shows the **stored** sums of the player record (not recalculated), also when jobs or ship
sizes in the save were edited; places, fonts, colours, the fit rule, the red pulse (counter 0..8 x 4/7), German MC / FP, the space as
thousands separator and the stardate comma are in the doc; only this panel and the leaders screen ask for the money unit of the language (0x7ABA6), audience offers and
race traits say BC in every language (*static*, 2026-12-24, #873); the TURN picture is BUFFER0.LBX 2 at (544,441); help hot spots are records
284-296 (static). **Fleets in flight:** with player +0x172 == 3 (technology 0x5B) orders work everywhere (routine 0xFF6BE; near-star
bits +0x3C / +0x3B at 5 / 2 parsecs are static). The relocation lines are drawn on the map too (0x85320, green dashed, static). After
sending all ships the fleet panel stays open, unmarked, with the trip text. **The rest of the map (#242, #254, #263, *verified 2026-12-19*, 1.31 EN, headless DOSBox 0.83.1; details in the galaxy-map, star-system-popup and fleet-panel docs):** F1 and F5 go down their lists, F2 and F6 up; the fleet list is 0x18A248 (order of the first ships), place 0 at the start; with a foreign empire's panel open F1 / F2 walk that empire's fleets (0x82DFF). F4: flag 0x19419C; with two or more relocations a click on a star sends all of them there and a right click cancels, after F4 a click on a screen button does not cancel; Alt+F4 has no setting. F9 measures parsecs between two stars and shows a blocking black hole; F10 saves at once (slot 10); Alt+F1..F8 switch the settings. The star box and the fleet panel that are open at the end of a turn are open again afterwards. The two short-range communication technologies (0xB0 / 0xB4) give orders to ships in flight within 5 / 2 parsecs of a star with a base. **Star names:** only outposts = lower-case first letter, darker shade; several known empires at the star = split colours without outline; unexplored and all-seeing view = brackets; a promise to an empire = underline. Star record +0x67 + n holds the empire that empire n has promised the star to (0xFF = none). The glow of names and the frames of icons are counters of the drawing (one step per marked name / per icon of a picture, pass rate about 18.2 per second). **Star box palette:** an asteroid field adds the 22 colours of picture 92 + 5 x climate + size to the median cut (#263). **Message boxes** freeze the map in the order of the background routine (0x84A95): wormhole and relocation lines lie under the nebulae; F9 draws with 0x8440E; event slot 9 in state 2 / 4 / 6 shows the label with height 224 (0x87CEC). *Not a game bug:* the original crashes at the end of a turn in a crafted save whose colonies got other owners without their other fields.
A harness note: an imported original save opens the Rules
window first in the remake; scripts need a click on ACCEPT (at width 854: 637 458).

## Game menu and settings dialog (#233, #236, [`docs/re/game-menu.md`](../docs/re/game-menu.md))

*Verified 2026-12-18/19* (1.31 EN, headless): the game menu is GAME.LBX panels 0 / 8 / 11 / 14 at (144,25), 279 x 378, buttons 1-6,
volume bar 7, switch 9; the settings dialog uses panels 0, 8, 29-31, 9 = switch, 10 = ACCEPT, 7 = lit volume bar, palette 0 (the German
edition's GAME.LBX pictures are identical, English lettering). Rows are 17 apart in font 2 with letter spacing 1, body colour
(63,34,0), black outline, shade outline (15,5,0). A right click on an option opens a help box (TEXTBOX.LBX, green text, title font 4;
Escape or a left click outside leaves). Buttons show orange lettering while held and act on the release. G opens the menu on the map;
on the menu a right click opens help boxes and never closes it; without saves Continue and Load are grey. The main-menu load list
is entries 20-25 over MAINMENU.LBX 21 (palette 5). Saving: no overwrite question; a click on a used slot loads at once; the first
Backspace clears the old name; 30 characters / 200 pixels; an untouched empty slot gets "ruler, race, n colonies". The list of saves writes the stardate with a
point in German too (seen in a picture of the German game, #873). Quit (H 0xBB) writes slot 10 and leaves; new game (H 0xBA) does not save. *Static:* the menu slides in 14 steps (step n = height x n / 100); volume =
position x 100 / 155, below 6 = off; sound 0x21 when the sound bar is let go; settings byte +9 = news broadcast, +0xC = serious
reports. **The switches (#259, verified 2026-12-19 unless marked; 1.31 EN, headless):** the block sits at VA 0x191BDC (the save's settings block
at 0x2E, flags +0..+0xD; in DOSBox linear = data VA + 0x21E000, code VA + 0x224000); page switch 0 and 1 = +0, +1, switches 2..12 =
+3..+0xD, +2 = random events. The older note "the switches live in MOX.SET and are not taken from a save" is not confirmed and was
dropped (the block is part of the save). +1 off: turns run on by themselves and stop at a report or box, at the mark 0x1A3124 + empire
(save 0x31FC9), at a foreign fleet at or on its way to a star with an own colony, and on a key or mouse press. +3: no reader with an
effect (static; the original's "show enemy moves" does nothing). +4 (growing frame, colours from the game's generator; state restored)
does not animate help boxes: it makes the star system box and the fleet box over the map grow when they open (static, also the row's
own help text; 0x70875, 0x831b1, 0x83669, 0x8a6c2, 0x8a97a, 0x8b2de, 0x8b7a5, 0xc702e). +5 = ship choice (marks), +7 = star byte +0x17
(colony screen at once), +8 = star +0x54 (relocation lines, also on the map), +0xA = build screen. +6 off = animations: audience and council
chamber stand still and answer at once, the ceremony figures are not shown, the studio is still, and the landing scene is dropped.
+9 off = titled box instead of the news studio (text 0x1D of the news archive): the generator is one step behind (the opening line's
rnd(4) is not drawn), so the rest of a game differs from a run with the studio. The studio does not redraw the pixel row above its text
after the first page (the original's drawing slip). Player +0xE5F: bits 0..3 graphs, bits 4..6 page of the information screen. Seen,
not part of the switches: with a hyperspace flux running the original prints two red words in the upper right corner of the map.

## Information screen (#237, [`docs/re/info-screen.md`](../docs/re/info-screen.md))

*Verified 2026-12-19 by captures* unless marked: routine 0x106CAC is the **information screen**, not a spy screen; byte +0xE5F: bits 0-3
= graph switches, bits 4-6 = page (new game 0x4F). Player fields: income +0xAE s16; maintenance sum +0xB4 s32 with parts +0xB8..+0xC2
(buildings, freighters, ships, spies, tribute, officers); "heard of" +0x58D + empire; omniscience pick +0x8BA, officer ability +0xE75
(static). The history arrays are 350 bytes each at +0xB9B (population), +0xCF9 (buildings), +0x8DF (ships), +0xA3D (technology), shown
summed and smoothed 10 times. Texts: INFO.LBX entries, BILLTEXT 5-27, E strings 660-675, HELP entry 15 = topics. Byte 8 in texts is a
soft hyphen (seen only in German texts: descriptions and, *verified* 2026-12-24, help boxes); technology descriptions wrap at 173 pixels; justified text deals the rest pixels
out one by one in rounds. Palette entry 191 pulses on this screen.

## Help boxes on a right click (#258, `docs/re/help-areas.md`)

*Static, hits verified in DOSBox 2026-12-19:* a screen activates a list of s16 records (record, x1, y1, x2, y2; both corners inside) with
0x1196b8 (EAX table, EDX count) and clears it with 0x1196f7; pointer 0x1a8838, count 0x17c4da, switch 0x17c4d8. The mouse input
(0x11cef5) asks 0x119732 on every right button press **before** the screen's own right click; the first hit wins, record -1 is
skipped. *Verified (pixel equal):* all chained records show in one box, titles font 4, texts font 2, 339 wide, block height = lines x
(height + spacing) - spacing + 1, place x 130 centred in 480 (on the map x 84 centred in 400 from y 21). Open: after a custom race
the banner colour screen has other colours in its lower palette half than after a premade race (capture only). **More (verified,
2026-12-19):** every notice box fills its rows mod 3 with the box palette's colours 2, 3, 4 through the picture remap table 0x1b479c;
tables in help texts use the code 7, `X`, a number and a full stop to set the column (printed line by line); the areas 383 and 385 of the
ship design lists begin below the lines of the list (y1 = min(y2, y1 + 15 + 14 x lines)); weapon box areas 392..399 at 0x6f5c1, and the
loops of the design boxes open the rest by the field under the pointer (weapon 688 beside the box, 690 the empty row; special systems 687
CANCEL, 689 beside, 691 empty row; shield 681..683, 692; computer 684..686, 693); a component row opens the text box of its technology;
the home star prompt is record 675 (whole screen). The help boxes never animate (the older table row for settings switch 3 was wrong).
Small differences seen behind the boxes and not yet in the remake: one category heading of the German research box is spaced a pixel
differently; on the fleets screen the original shows the fleet's text in the strip under the map after the pointer rested on an empty
place of the ship grid.

## Behaviour of the original's screens seen while testing (#227, 2026-12-19, 1.31 EN)

On the races screen Escape closes it (also while a race is to be picked) but it is ignored in an audience; a REPORT, AUDIENCE or WAR
button stays lit afterwards in the remake only. Equal in the original and the remake after 5 and 16 turns with the same clicks (saves
equal except display bytes and the hired leader): weapon on / hold / off, specials tab, battle entry, moves, AI shots, raid result,
capture result, retreat. A star +0x34 (arrived) is **not** what the colonise question tests (see "Founding colonies"). The first
contact brings an ambassador's audience that waits for a click (a multi-turn run "hangs" there). The research box of a creative race
lights the whole field and the title is clickable. A deficit sale of buildings shows lines in the turn summary. After a turn the
original opens the colony screen of every colony with an empty queue.
**Third round (#227, 2026-12-19, 1.31 EN, German data for the German checks):** *Verified in the original:* a pending leader offer (player +0x5A1 = record, employer = the player) is shown when a save with it is loaded, also when nothing else is pending; after a turn the ambassador scenes come in this order: war declared because of an attack (message 0x50), then other empires' messages (e.g. 0x03), then the summary; **refusing a demand for tribute (message 0x6A) is a declaration of war the same turn**, refusing a demand for a technology only brings a threat, the empires' questions (0x69, 0x6A, 0x7C) and treaty offers need an answer. A colonies list with a negative income keeps all six lines of its box in the blue-grey (also at -10); the original's build list writes the short name of a ship just added at once, and the design view prints two weapons side by side (two columns); a leader offer's text breaks later ("... for 0 BC / now and ..."). In the German original the leader titles come from the German leader data file. Trade and research treaties over one turn (original) agree with the model once governments 6 and 7 use 100 % (see "Turn sequence"). Without findings (equal in both programs): settlers to another star, mineral events 11 and 12 on a home planet (also with the job memory switch on or off, 14 cases), a finished field with the choice of the next one, held weapons in a battle by hand (a held weapon skips the next volley, then fires), turns 13 to 17 from the original's saves, a turn with and without a tribute treaty. *Not tested:* the weapon arc part of the combat fix, treaties over several turns in the original (the remake: trade and research run from -6 to the limit in about 8 turns), government 7.

### Buttons, fields and keys of the screens (#235, 2026-12-23, 1.31 EN and DE)

*Verified* in the running original unless marked; `docs/re/input-fields.md`.

- **Field table of every screen:** pointer at data VA 0x17C480, count (s16) at 0x1ABE0E, 0x37 bytes a record; key at +0x34. Same addresses in the German program. Details: `docs/re/input-fields.md`.
- Buttons are drawn pressed while held and act **on release**; Enter = click at the pointer. Question boxes take no Escape; notices close with click, Enter or Escape.
- *Verified* 2026-12-23 (English): a press anywhere let go on a button clicks it (no drag of the map, a scroll bar or a job cell protects a button); rows and lines act on release, the fleet panel marks a ship at the press; Enter at the pointer also in GAME menu, settings, load window, research box, new game page; a double click on RETURN of a screen also presses TURN under it and ends the turn.
- YES / NO, CLOSE, RELOCATE, POOL, DISMISS and the tabs of the leaders screen never look pressed (fields without a picture).
- **Radio groups** (kind 3): the variable changes while the button is held and keeps the value off the group. Let go beside it: tax rate and spy mode hold; the hull size holds with its first picture but without the default name; sort buttons and report tabs keep only the light (list and page unchanged until reopened). Info pages: off them the first button is lit, the page stays.
- Menu lines (audience EN+DE, council vote EN; kind 10): light follows the pointer, the last one stays lit, letting go beside does nothing, release over a line acts. Council vote fields 214,408 / 429 / 450, 181x22, the head line is a field too (387, 181x18).
- New game options: the value plates below the pictures cycle too; a held switch shows its new value; race buttons go dark while held.
- GAME menu: letting go beside the panel closes it.
- **Number pad** (*verified* 2026-12-24, 1.31 EN, #810): the game's handler of interrupt 9 (0x12C4D8) calls the BIOS and moves the 16-bit word into a ring of ten at 0x1B42AC; the
  character is the low byte. So Num Lock and Shift are the BIOS's work (seen with DOSBox's; a real PC: *hypothesis*). With Num Lock the pad gives digits and the point, without it no
  character, and its arrows do nothing. Its `/` (0xE02F) is lost in a signed division (0x11CD06), its Enter (0xE00D) is asked for by its own number.
- **Text fields** (*verified* 2026-12-24, #874): names take the signs above the digits too, but not `_`; the home star's field takes 0x20 to 0x7D (0x11A1A4). Tables of both: `docs/re/input-fields.md`.
- Keys: races A R D I, planets 1-5 C + -, leaders H P D X S C , . + -, build < > B E, colony < > A B L.
- Report and audience print the race name of the **empire's record** (+0x15 of the save's player element), not the string table's.
- Leaders screen: gate icons at (587, 185) and 12 further left, the field of the first at (587, 184) 16x16.
- Movement line of a foreign fleet: the test for "own colony at the destination" is the viewer's bit in star byte +0x38.
- Report's pulsing colour: blue = (red - 9) * 7 / 30, rounded.
- An edited save (`S314`) has stale economy numbers and star bits: the original recalculates the economy when another screen is opened, so captures taken after a walk differ from those right after loading.
- **Courses of fleets** (0x734F1) are on the leaders screen too, by the fleets screen's rule, and are not clipped to the small map.
- **Red warning box** (0x77433): width 226; font 4, or font 3 (once) when the text would be higher than 120 pixels; first line at 232 - (pitch x further lines + 1) / 2. The record-score message (English 7 lines, German too) is in font 3. A score that does not enter the hall of fame shows no box.
- Research box: colour 0 is filled from (x+4, 4) to (x+471, 472) before the picture (0x10DC12): six see-through pixels at its right edge are black.
- The pulse of a red number in the map's right panel stands still at a random step while a box is open.
- Build screen: E toggles REPEAT BUILD; colonies list: hidden key Z shows nothing in an idle list.
- **Recipe, message after the end:** load `ui-score/files/*score-B.GAM`, write 0 to the s16 at data address 0x1920E0 (council winner = the player), TURN, click on the score page; ten low scores in the instance's HOF.M2 (s16 at 202) give the record message, higher ones the "good" one. The score page's rows of people depend on the generator: read its state on the page and give it as `seed=`.

For a player:

- A button counts when you **let go** of the mouse, and only the place under the pointer matters then. Pressed the wrong one? Move away and let go: nothing
  happens.
- **Exception: choices of which one is always lit.** Tax rate and spy mode are set as soon as you hold the button on them, also when you move away and let go
  elsewhere. In the ship design the hull size changes in the same way, but the name of the design stays.
- In the GAME menu a click beside the panel closes it without a question.
- Enter works as a click at the pointer; Escape leaves most screens but never answers a YES/NO question.
- New game: the text plates under the pictures step through the values too.
- Races screen keys: A audience, R report, D declare war, I ignore. Planets: 1 to 5 switch the filters, C sends a colony ship. Build screen: B buys,
  E repeats the item, < and > change the colony.
- Leaders and fleets screens show the courses of your fleets as moving dashes, green for your own, red for others that fly to a system of yours.
- After the end of a game: a score that is the best so far gets a long message, one that enters the table a short one, a lower one none.

### The last open points of the screens (#235, #252, 2026-12-24, 1.31 EN, *verified* unless marked)
- **Leaders screen, first pass:** the first picture after a system was loaded leaves out orbits and planets (0xA3643); under the notice of a right click (0x97D62) it stays, with the fleet
  strip or the grid of what was shown before (#607). HIRE is lit for every offer of the kind (0x9427B); a list shows four (0x92E72), a fifth exists in edited saves only.
- **Offer of a leader** (0xC760E): record 0x2F brings the second stage of the empire's government while it has the first (even number; 0xC768B). A text that is too high gets a narrower blank
  (down to the table 0x399684), then less line spacing, then a smaller font (0x102FD8). Without a capitol the popup draws rnd(1) .. rnd(n) over the own colonies (0xC5FB0, #591).
- **Fleet box:** one black rectangle behind the first button (0x70602, 0x704A6), so the map shows round every further one. The outpost and colony buttons (0x71DD8, 0x71F35) take the goal of
  an ordered fleet for its star; pressing them then only takes the marks away.
- **Refused boarding** (0x459E7) in order: kind of target, own ship, range, speed, marines; with special 0x23 the facing shield and then a hard shield, both boxes. *Open:* in two of three
  battles the weapon list was bright under the box (#615).
- **Pictures that run on:** the field that catches missiles goes on with its picture number in the next battle of a run, because the pictures stay in the cache (0x127C27).
- **Title after a bombing:** true black only after a film; else the nearest dark colour of the screen (0x1338C9 leaves out colour 0).

- **Map** (#922): Alt + F10 / Alt + F9 ask whether to save into / load the slot used last (0x80715, 0x807A6; byte 0x191BF1, counted from 0). Star box and fleet panel can be
  dragged by any free place, kept inside 22..526 x 22..420; with the right button the star box goes down until only its title shows (0x91349).
- **Information screen** (#922): a click on a message about a colony in the turn summary ends on the map, because 0x107085 writes over the wish of 0xEF6F0 (a fault of the
  original). The history graph shows the last 350 turns.
- **Music** (#922, corrected with #1004): the numbers of the background tracks come from the program's clock. An audience plays race + 1 for friendly words and 13 + rnd(3) for hostile ones; that one
  number is drawn from the **game's** generator when the scene opens. The mark is byte 4 of the message's entry in the archive (1 = friendly, 47 of 180). While another human answers the track goes on
  (*verified* 2026-12-24, one talk). [`game-audio.md`](../docs/re/game-audio.md)
- **Race relations with a button lit** (#921): one field per empire over the whole row (x 0..319).

For a player: a ruler without a name gets the proposed one. On the fleets screen F5 (not F4, as the help says) sends all relocations to one star.

### Fields, pointer and lists of the screens (#950 to #1036, #1091, 2026-12-24 and 2026-12-25, 1.31 EN, *verified* unless marked)
- **Fields of the stars on small maps:** leaders and fleets screen 12 x 13 pixels (place - 6 .. + 5, - 6 .. + 6), planets list and the map picker of an audience 6 x 6 (- 2 .. + 3), colonies list none. The place is
  computed with the divisors + 1, so it can lie a pixel beside the marker. On the leaders and fleets screen the icons of the fleets come before the stars in the field table.
- **Leaders screen:** the pointer on a fleet's icon writes the fleet into the line under the map (0x957E3), on both pages; a click there does nothing on the colony page.
- **Pointer:** the picture stands at the even column to the left of an odd position; the position in memory stays odd and counts for the click (#1018). The word at +2 of a pointer field is the
  point of the picture that counts: 0 in all 24 fixed tables (*file*), 12 in the table a battle builds (0x46F42) for every picture but number 1 (#1091).
- **Audience:** the lines of every page are fields of x 10..255, 22 rows high and 21 apart, whatever the length of the text; the upper line has the shared row (#971).
- **Planets list** (#1000 to #1003): with a colony ship and an outpost ship free the lit button for outpost ships has no field until a question of the list was closed (0x99E07 marks the wrong kind), and the route
  line is that of the kind that is not chosen (0x9BC46). An order of an earlier visit can be taken back only after such a question, also one answered with NO (0x9AF72). The ships stand in the order of the
  first ship of each stack; inside a stack warships, colony ships, transports, outpost ships (0x5DDE0).
- **Build screen:** with Tactical Combat on, R is REFIT and D is DESIGN (#1036).
- **Name boxes** (#955): Backspace as the first key empties the field, blanks at both ends go, a click on the field accepts, Escape in the ruler's box goes back to the races. CTRL + Backspace empties the field at any time (*verified* 2026-12-26, also the home star's prompt and the name of a
  save). *Static* (0x5C799, 0x5D2BB inside 0x5A3BC, #1109): after a race of one's own that Escape leads back to the race sheet, not to the races.
- **Skills of leaders** (#1012): the formats of the skill rows 4 and 5 (table at 0x17521D) end with a lone percent sign, which is printed as nothing, on every screen.
- **Fleet panel:** the seven owners that are no empire have colours of their own, SHIPS.LBX 413 to 419 (#997). It stays whole when it is dragged with the right button; only the star box goes down (#986).
  It does not grow again after an order (*verified* 2026-12-26). Over TURN it keeps the ships it showed (*verified* 2026-12-26, three splits). With the map zoomed, a right click on the map beside the panel moves
  the map there and the panel stays with its marks; a right click on the panel opens its help (*verified* 2026-12-26, #1252).
- **Ctrl and Alt** (*verified* 2026-12-25 and 12-26, #1199, #1387): a letter with either held is no key; only Ctrl + `[` works, as Escape.
- **Boxes** (*verified* 2026-12-26): help box, command summary and research help close by a click at the release or Escape, a letter does nothing; the garrison box of a colony has no key, and a right click
  there opens the help of a cancel button that lies over it.
- **A message over a screen** (red warning 0x77961, notice 0xA62E0) switches the right-click help off until it is closed; either button closes it (*verified* 2026-12-26 for the warning of a custom race,
  the other callers *static*; `docs/re/help-areas.md`).
- **Colour left open** (*verified* 2026-12-26): the title of the battle report at the invaders' home has 103 outline pixels of (0,12,0), black in the remake; no target window stood before it.
- **Several people:** the last custom race can be taken by a second person too, with the same picture; both keep their own picks (#1046). The cost of a finished refit is worked out with the
  technologies of the person at the computer, not of the owner (0x6B577; *oracle*, #999).
- **Escape before a new game** (#900, seen 2026-12-24): race sheet to race selection, race selection to the options, also for one human; picture choice to race selection only read (0x5C510).
- **First star box** (#1034, memory and pictures): when a box opens, the orbit under the pointer (0x1919C0) is looked for once round the corner of the box drawn last (0x1919E6, 0x1919E8; 0, 0 at the start
  of the program), so the box can name a belt that is not there until the mouse moves.
- **Dimmed map** (#1035, palette read at 0x1B3358): a star box and a fleet panel leave their colours 192 to 255 in the palette until another screen was open, so the map behind the zoom choice has other dark tones.
- **Audience's figure** (*static*, measured on the pictures of all 13 races, #1021): the ambassador is mixed with the room, too: about 0.62 of the room above row 320 (0.54 to 0.69), the lamp and the light at the feet
  are solid. The empty rooms are one painting; single pixels differ by at most 33 of 255 between the races.
- **Council's figures** (*static*, measured on the pictures of all 13 races): the candidates and the figures of the ceremony are opaque pictures with a part of the chamber mixed in, so they fit only before
  that chamber ([`council-screens.md`](../docs/re/council-screens.md) section 1).

For a player:

- Colony ship and outpost ship both free: the button for outpost ships does nothing at first. Click on a planet, answer NO, and it works. The same helps to take back an order of an earlier visit.
- Build screen: R refits, D opens a design. Leaders screen: point at a fleet on the small map to read which ships it has.
- Star box in the way: drag it down with the right button until only its title shows.

### Keys, founding, date, sounds (2026-12-26 and 2026-12-27, 1.31 EN, *verified* unless marked)

- **Keys, each pressed alone** (table: [`docs/re/input-fields.md`](../docs/re/input-fields.md) "Keys pressed one by one"): Enter is a click at the pointer in the council's menus too; the invaders' room knows only Enter; the
  landing scene ends with Enter. F1 to F10 close help, warning and score boxes, the ground battle, landing and laboratory; in the vote they **abstain**, in an audience they say goodbye. Escape on a leader's offer opens the help of
  REJECT. All letters are the same in five languages but AUTO BUILD on the colony screen (U in Spanish and Italian).
- **New game:** Escape goes one step back on every page and is CANCEL on the first one (#1418). The race selection opens with the fourth race lit, or with the one under the pointer.
- **Founding with the animations off** (#1544): after TURN a colony ship ends on the colony screen, by the fleet panel's button on the map; an outpost at a new star asks for the star's name, which it does not with the animations on (seen after TURN).
- **Outposts:** a click on an own outpost in the star box brings a notice. A colony ship's button is lit for a foreign outpost, too.
- **The pick that sees the whole galaxy** shows every empire on the races screen, also those never met.
- **Date:** after 6553.5 comes 6553.6, on the map and in the list of saves (saved with 32 bits).
- **Sounds** (#1402): notices, help boxes, the attack warning, the combat report and the bombing list click (41) when they close; turn summary, leader's level box, arrival report, news and laboratory do not. The laboratory asks for its
  music once for the scene and the choice after it, every further scene again. Between two audiences the background music plays.
- **Demand for a technology** (#1225, *verified (oracle)*): the score is cut to 16 bits, so a price above 32768 turns it round: far behind in research, the dearest technology may be handed over by an empire that hates you, while a
  cheap one brings war. After an accepted demand the exchange list still offers the same technology: agree and you give yours away for nothing.
- **Wandering monsters** (#1233): how far the map is zoomed in at the end of the turn moves the place where one appears by a few units (one save: y 472 at scale 10, 469 at scale 15).
- **Home stars** (#1281, *verified (oracle)*): a race used twice names only the home of its first empire. **Hall of fame** (#1313, *static*): a file without its marker is filled anew at a look, but used as it is at the end of a game.
- **Own race** (#1420): Enter ends the typing of the name, Escape gives the old one back; after that letters are commands again, and `C` clears all picks without a question.
- **Quick presses** (#1497): they are kept while a turn is worked out: T four times within 160 ms ends four turns, unless a window comes up. Alt, Shift or Ctrl alone is no key. The statement of an empire after a turn needs a click longer than 45 ms.
- **More of keys** (#1472): Enter clicks at the pointer on the leaders screen and in a leader's offer, too. No screen has a cursor key, a page key or Tab; lists scroll with `+` and `-`. The box that sends colonists knows no key, CANCEL is the only way out.
- **Sending several colonists** (#1457, *static*): those who may go do go, but the report says "0 turns" when one of them was refused.
- **All 250 colony places taken** (#1457, #1471, *static*): founding a colony, an outpost, or natives who join are written behind the end of the table. All empires share the 250.
- **Relocation** (#1470, *static*): a guard the player does not see on the map is neither refused nor asked about.
- **Music fade:** a step is one tick of the 18.2 Hz clock.
- **More boxes and keys** (2026-12-27): F1 to F10 also close the red box before a battle, the report after an automatic one, the garrison box and the name box of the home star (the old name stays). A letter with Ctrl or Alt does
  nothing on any screen tried.
- **Transports** (#1652): when not all can land, those that stand first in the fleet panel do.
- **Ship record** (*verified (oracle)*): +0x12 is the shield, +0x14 the parsecs a turn. The map hides a monster by +0x14, so by whether it can move (*read*).
- **Music and films** (*read*): a change of music is a short fade down and up; only the intro and the two films of a victory over the invaders fade. **A beam that is thrown back** sounds as 42 instead of 38 at the shield (*verified (oracle)*).
- **Leaders** (#1421, #1428): a debt also releases dead leaders who once served; they come back a level higher. A beaten empire goes on getting offers; what a beaten person is offered is lost for good (*verified (oracle)*). An officer on
  his way to a ship dies when the event takes that ship in flight (*verified (oracle)*). All 67 leaders start without an employer (0xFF) in every edition.
- **Random events** (#1284, measured with our program): about one in 40 turns after turn 50; a lucky race gets about 1.4 gifts in 300 turns.
- **After a landing** the colony screen and its notice use the star's new name at once (#1444). **A split fleet** (#1250): the panel comes back over COLONIES and PLANETS with the ships it showed last, none marked.
- **Leader's offer** (#1399): every opening of the box draws random numbers for the colonies of an empire without a capitol.

### Reported faults of screens, crashes and freezes (#652 to #655, 2026-12-24, 1.31, *verified* unless marked; all rows: [`docs/re/original-bugs.md`](../docs/re/original-bugs.md) 2.7 to 2.9)
- **Right button:** word 0x17C4B0: 0 = it means "cancel", 1 = it goes to the field under it. 0x113E92 sets 1 (map, race screen, hall of fame, modem set-up and research choice
  opening), 0x113EBA sets 0, the program starts with 0. A battle before any of these screens (automatic save of several humans) keeps 0, so right clicks turn no ship.
- **Windows that belong to a star** move the zoomed map (0xC702E, 0x8238B; *verified* 2026-12-26 with the tax box): with the star in sight (0x8A188) always, else only with the growing boxes on
  (settings byte 0x191BE0) and only for the first such window (0x17B1C2 < 1). 0x17B1C4 = the window lies over the map. Nothing moves the map back; the starfields follow by 1, 2 and 4 times the way. The
  freighter box (0xC9EB0) calls the routine with star 0 and does not move the view. The offer of a leader takes the number of the capital's colony (0xC5FB0, colony byte 0x13F) for that of a planet
  (*verified* 2026-12-29 with ten recorded cases, #2277), so the map goes to a star that has nothing to do with it; without a capitol the colony is drawn by lot (0xC5F5C,
  [`docs/re/leaders-screen.md`](../docs/re/leaders-screen.md)).
  For a player: with the map zoomed in, set the tax rate first, then zoom; in Classic a repair keeps the map in place.
- **Race picks chosen again:** the price of an owned step is read as cost[3 x trait + choice of the trait *before* - 1] (0x5B226 to 0x5B234), so steps that fit can stay closed.
- **Last custom race:** CUSTOM, then the last button of the picture choice; it is there once a game was started with a custom race.
- **Text loads:** 0x249F9 (text of an archive into a buffer) ends the program when the text has limit - 1 letters or more; 0x24ACA (place holders) does the same with its own
  limit and works in 200 bytes on the stack. The German 1.31 ends that way when an empire is asked to end an alliance with a third one.
- **Repeat marker by itself:** REPEAT BUILD, a special colonist without room, answer NO: the marker (-10) is added alone. Committed as the first item it makes the colony
  screen (0xBDD2F) wait for a key at every picture.
- **Picture store of the windows** (0x18B174, 8.9 MB) moves pictures in memory when it is full, so older addresses are wrong then. Its limit stands twice (store - 8 and
  0x1B4284) and is compared at every call.

### Several people at one computer (#291, 2026-12-24, 1.31 EN; everything: [`docs/re/hotseat.md`](../docs/re/hotseat.md))
- Shared by all: filters of the fleets screen, order and scroll place of the colonies list, order and restrictions of the planets list, page of the leaders screen, tab of the race report,
  weapon-box filters. Per person: map scale and the page of the information screen (player +0xE5F).
- News go to every person (mask 0x1A350E, save 0x3283F); an attack of a monster only to the first who sits down. A beaten person is told nothing. With two the other one's map opens at once.
- A saved network game can go on at one computer through that list (0xF4760, *verified* 2026-12-24, #605): it keeps the mode of the set-up over the load and sets player +0x2B (number of the
  person's computer in the network, -1 = none) to -1 for all. Who had left (+0x28 = 0) stays a computer player.
- Retreat: the ships leave at the start of the own next turn. The set-up has a list of saves of its own (modes 1 to 3 can be opened; the notice names the slot one too low, the dates have no month).
- **The end** (*verified* 2026-12-26, two and three humans): as soon as one human wins the game is over for all; film, score page and hall line are the winner's, also when the last enemy was another
  human. With all humans beaten the losing film runs through, then the page of the one who ended the turn last (not always the first).
- Exchange list of two humans (0x27094, *verified (oracle)* 2026-12-24, #655): leaves out what the value routine 0xFC845 rates 0 for the receiver, that is an older technology of
  seven kinds when the receiver has a better one (the exact condition is *read*). A surrender to another human hands over colonies, ships and money at the end of the turn (*verified*).

### Network game (#655, 2026-12-24, *hypothesis*: read in the code of 1.31, no network game was run; more in [`docs/design/network-play.md`](../docs/design/network-play.md))
- One computer is the host. At the end of a turn every other one sends its part (0xF7E95): the empire's record, its bits of every star, its colonies, ships and leaders. The host copies
  them over its tables (0xF83D8), runs the turn and sends the difference to the last tables back (0xF74CD, 0xF79F6), with the random state. The star's special (+0x28), planets and other
  empires are not part of what a player sends. Free places of the ship table are shared out among the players (0x10011B).
- Battles run while the turn is calculated (0xEAAA1), several at once; state of 12 bytes per owner 0 to 14 at 0x1A2F88 + 12 x owner. Both sides get star, ships, leaders, colony and the
  212 technology states (0xF88D8, 0xF8F98), not race picks or random state. In a battle of two humans both computers calculate everything; an order carries the random state (0x42B0F),
  and after each both wait for the other's "done" (0x3FBFE, counter 0x191F16).
- *Verified (oracle, 84 calls):* boarding by hand (0x459E7) and on AUTO (0x2BF73) does not send the order when no marine arrives, but waits for the other computer.
- *Verified (oracle):* a gained technology changes more than the 212 states: stored designs, government (technologies 42, 65, 77, 92), command points, fuel range, some ships and colonies.

## Diplomacy (#90, [`docs/re/diplomacy.md`](../docs/re/diplomacy.md))

*Verified 2026-12-15:* the record-level diplomacy routines are modelled in `tools/diplomacy.py` (relation events,
declaring war or peace, breaking a pact, ending trade, research and tribute, the Races-screen pending queue that
starts a war at the turn end, the AI's answer score, the per-turn relaxation, drift, recovery and pressure at the
higher difficulties, the new-game start) and checked with the routine oracle (31 checks x 3,000 random 8-record
tables, whole table + registers + RNG state, 0 mismatches; negative control caught). Live: a pending war became war on
both sides at the turn end as modelled; a refused pact proposal cost the AI's four relation parts 10 each **plus**
`rnd(30) + 20` on the first part (this corrects the earlier "only 10" note). **AI initiative (#101, verified
2026-12-15):** event reactions, scare events, AI-to-AI treaties with the alliance cascade and clean-up, the war
planner, the end of a war and the AI message chooser are modelled in `tools/diplomacy_ai.py` (3,000 cases per routine
in two passes, also with a biased stand-in RNG whose draw arguments are compared; 0 mismatches) and three live cases
over 3 turns behave as modelled. **Part 3 (#110, oracle-verified 2026-12-15, 0 mismatches):** the tech swap,
the choice of the empire to surrender to (0x27A3D), offer assembly, war talk, wishes, the AI asking the human and the audience answer are in
`tools/diplomacy_talk.py` (2,000-2,500 random tables per routine, real and biased-RNG passes). The message chooser
runs once per turn end (after the planners, before the next diplomacy step); the audience answer is called from the
audience routine. The contact bytes are recomputed from colony range two steps before the chooser, so poked contact is wiped; with contact set after that, live wish cases equal the model (#125, `tools/turncmp/wish_live.py`).
**Corrected and new** (#921, 2026-12-24, *verified (oracle)* unless marked): player +0x60C is the number of colonies with 5 or more people, no fleet strength; computer empires
cool towards an empire with more than 3, 6, 9 or 12 of them (smallest to largest galaxy; 0x25C7C). +0xE72 = the empire it has surrendered to; the council vote +0xE71 plays no
part in that choice. The pirates' event (slot 14, 0x2346E) halves a trade treaty when either partner has a colony at the star, at the signing too; research treaties are not
touched. After a refused council ruling (0x1920E2 = 3) every empire refuses an audience (DOSBox).
**Audiences, whole** (#1038, #972, *verified (oracle)* 2026-12-25 unless marked; [`docs/re/diplomacy-actions.md`](../docs/re/diplomacy-actions.md)): all entries, 18 requests with yes and no, the statements and the talks of two people.
- **End of a treaty:** a computer empire answers by the table 0x178DB8 (100 50 50 100 50 20 for the characters 0 to 5), and only when its fleet is weaker than the person's; every other war it fights makes it less
  likely. After a pact, an alliance or a tribute it declares war, after a trade or research treaty it ends the pact. Table 0x179070 is the chance to ask a person for something in spite of a bond (one reader, 0x540EF).
- **Refused demand 0x6A:** war at once; but when the empire has already picked a planet (+0x837), that becomes the plan (+0x7C7, reason +0x7C9), without a war or a word.
- **Statements that do something when they are heard,** in the name of the person: 0x30 to 0x33 (all treaties end), 0x39 and 0x3A (war), 0x60 and 0x6B (what is queued is handed over).
- **Ignored empires:** their messages wait in +0x657 and are thrown away at the start of the next turn (0x5090C).
- **Two people:** no answer of a person starts a war by itself; the words after a treaty's end are 0x99, 0x9C, 0x9E or 0xAB, after a declaration of war 0xA0.
- **Gift mark +0x6E7** (*verified* with the original's routines and the arguments of its four calls, 2026-12-24, #831): a gift (0x53723) marks the giver in the record of the empire that gets it; the answer to a
  proposal (0x5272D) looks into the person's own record, so a person's gift never brings the late thanks 0x89: 0 of 400 accepted proposals.
- **Pirates, callers of 0x2346E:** only the base of a trade treaty (0x101B3C) asks it, used by the growth (0x101E77) and the signing (0x101EE3); a third user (0xDCC31) is never called (*static*, #946).

For a player: ending a pact, an alliance or a tribute with an empire whose fleet is weaker than yours starts a war in 10 to 57 of 100 cases by its character, nearly twice as often when it has next to no fleet; one as strong as
you takes it calmly. An empire that is refused a harsh demand and says nothing has picked one of your planets: the attack comes later. When an empire comes to say that it ends the treaties or declares war,
the others count it as your deed. Ignoring an empire costs nothing. Settle everything before you refuse the council: nobody receives you afterwards. Do not sign a trade treaty while pirates are at a star of either
partner: it starts at half.
**Attacks planned in secret** (#985; counted in whole games of the remake, which plays turns as the original: levels 2 to 4, up to 300 turns, so a *hypothesis* about play): one person among six empires is hit
about once in 450 turns (none in 65 of 120 games; earliest turn 17, half after turn 160). With several people at one computer only the first is ever attacked (143 attacks); most plans then carry a wrong
empire number (362 of 417 with four people). A computer empire holds one plan; a refused demand or a counter message replaces one whose fleet is under way (*static*). More:
[`docs/re/diplomacy-audience.md`](../docs/re/diplomacy-audience.md) "Before an attack planned in secret".
**System counter-offer (#190, *verified 2026-12-18*, 9 cases, whole tables byte-equal):** the empire offers one of its colonised
stars within the other's supply range, sorted by its population there; a high answer level draws from the more populated half,
else from the less populated half; an empire with one colonised star offers none (`docs/re/diplomacy-actions.md`). The
entrance of the audience shows a picture every two ticks of the 18.2 Hz clock (static, not timed live; #188).

## Council and the end of the game (#115, [`docs/re/council.md`](../docs/re/council.md))

*Verified 2026-12-15:* trigger, set-up, the AI's vote score, vote effects, tally, the human's accept/refuse answer,
surrender and absorption, and the end-of-game checks are modelled in `tools/council.py` and oracle-checked (19
checks, 2,500 random worlds per seed, seeds 1-3, 0 mismatches; 8 negative controls caught). Live (a start save moved
to turn 30, one code byte pair patched so the council convenes): three meetings (no result, accept, refuse) matched
the model with 0 differing bytes; accepting an AI's election plays the defeat clip, refusing makes the elected empire
absorb the other AIs and puts it at war with the human. **Part 2 (#123, verified 2026-12-15):** the final score
(parts, race percent, total), the star owner mark the council trigger counts (the empire with colonies on the star,
the current empire first, only empires it has contact with) and the bodies of elimination, absorption and star
hand-over are in `tools/endgame.py`, oracle-checked (7 checks x 1,500 random worlds, 0 mismatches, 23 mutations
caught); two live score screens equal the model in every part, percent and total. Open: the hall of fame update
(static *hypothesis*; ties depend on the C library sort).

**Part 2 (#207/#209, verified 2026-12-17, live captures):** the council screen's texts (head line, messages, menus:
fonts, outline, colour slots, positions) are pixel-equal in the remake; the other empires vote one at a time, each vote
a message waiting for a click, the human's menu comes after them. The message texts fill the vote number, leader and
race names and the year from text codes of the player's tables. The video player ends every clip by starting random
background music. A refused ruling hands colonies, ships, officers and the technologies 1 to 82 (#651) to the new owner and eliminates the
absorbed empire (remake: ported). **Answer and ceremony (*verified* 2026-12-18, live captures):** a click beside the rows
of the answer menu does nothing; after a refusal one message says so and, when the human was elected, names the other
candidate as the winner. When the human was elected and accepts, the other candidate and then every voter comes
forward with one of 14 congratulations (none twice), a click each; then the film and the score follow. Pace of
the animation: one picture per two ticks of the 18.2 Hz clock.
Colony hand-over after the vote (#207, *verified* 2026-12-18 by oracle, 168 cases with destruction): the original then runs the
colony step plus the owner's food shipping for colonies whose byte +6 is clear, and sets the colony flag and the star's
present mask at the end.

### How a game ends (#235, 2026-12-23, 1.31 EN)

*Verified* unless marked; `docs/re/hall-of-fame.md`, `docs/re/council-screens.md`.

- Endings, clips and pages: table in docs/re/hall-of-fame.md section 1. Empires with the mark "invaders' home beaten" each get clips, page, box and table, last to first, computer empires too (seen with the mark set in the save, not after a real battle).
- Human beaten: LOSERFIN, page, table; ships left or not makes no difference. One of several humans beaten: nothing is shown.
- LOSERFIN with all humans beaten in hot seat: *static* (0x13870 calls it unconditionally); the live run did not show it, probably skipped by the harness' own clicks.
- The GAME menu has no way to give up.
- Press or release: score page, message box, hall of fame (also from the main menu), council messages and vote menu act when the button is LET GO. A clip ends on the PRESS.
- Keys: clip = any key, either button; page/table = Escape, Enter, left; box = Enter, either button, not Escape; council message = Enter, left; council menus = no key.
- The ceremony's messages are drawn from the game's generator before the rest of the turn (0x16BFC); the end check comes before the draws of the turn's news.
- **Points for time** (*verified* 2026-12-26, #1312): ((galaxy size 0..4 + 1) x 20 + 80) x empires - turns, a signed word (0x9E68B): in a long game below 0, shown so, and it lowers the total
  (medium galaxy, 5 empires, turn 690: -90). Limits: small with 2 empires 200 turns, medium with 5 600, huge with 8 1440.
- Missing HOF.M2: the original makes 56 generator steps for the default table before the icon rows (the remake does not: open).
- Entered row glows: phase -1, 0..6, 5..-1, one step per 6 passes (0x9EE43, word 0x1947C4).

For a player:

- Win by beating every other empire, by being elected and accepting, or by beating the invaders' home (that last one checked only with a prepared save).
- If the council elects somebody else you may accept (you lose) or refuse: then the game simply goes on.
- Losing your last colony ends the game even if you still have ships.
- With several humans at one computer a beaten one is silently left out; the game ends when the last human is beaten.
- There is no "give up" in the game menu; quit instead.
- The score page is followed by a message box and the table only if the score enters the table's ten rows; a low score goes straight to the table.
- Any key or click skips a film. On the pages Enter, Escape or a left click; the box does not take Escape.
- Votes: abstaining is always allowed; an empire needs two thirds of all votes (see docs/re/council.md), abstentions count in the total.

### Games with a human who plays (#235, 2026-12-23, 1.31 EN)

*Verified* unless marked otherwise.

- The order chosen in the colonies list is kept while the program runs (index 0x17B104, written only by the seven buttons / letters);
  every entry builds the list in slot order and sorts it once, also after a colony or build screen. No save holds it. Key N on the list = by name.
- Colonists still in hand when the colonies list is left work again, but the sums of colony and empire stay without them until the next
  calculation. The build screen calculates its colony in every pass (0xB2542 -> 0xBB1A6).
- Build queue: an empty slot can be picked up; the next click only ends the pick. REPEAT BUILD ends with a click on the queue. The entry
  that settles the star's last free planet stays listed; the next click on it adds the entry below.
- New ships are counted and leave for their relocation star after the last message of the turn.
- YES / NO boxes ignore Escape. The boxes of refit are only left with CANCEL (318, 451).
- Council: line k of a menu answers from y 417 + 21 k to 437 + 21 k, x 217 to 400: (253, 425) the first line, the refusal is the second one at (253, 446). An earlier note had (230, 436) for the refusal, which is still the first line, "yes".
- War declared on the races screen and an accepted demand act at the end of the turn and are dropped by a load.
- Undefined bytes: the AI defence planner reads stack leftovers (U13): 2 of the recorded turns differ for that reason only.
- Turn 95 of that game (#410, *verified* 2026-12-23): with one unset byte forced to 3 in the running original it gives the recorded save again in every compared byte. A
  technology captured with a colony (0xE4204 in turn step 25) draws in this order: the computer empire's five new ship designs, then the reveal of a hidden application
  (random research pick). An empire can capture up to four technologies with a colony, and its next ships already use them.
- Method: an unset stack value can be forced in the running game: a few bytes of code in a zero-filled gap (0xC5200 was free) write it and jump on, a call at the start of the
  routine is turned to them, all over the memory interface. Equal to the recording = no other hidden state plays a part.
- Not rules: header 0x42 at the first save (slot text); leftovers in free ship records (status 5); the scratch design slot.
- Audiences draw random numbers with every picture of the ambassador: orders with an audience cannot be compared byte for byte by clicks.
- Opening an audience (#458, *verified* 2026-12-23): draws rnd(3), rnd(w), rnd(150), rnd(w) with the full menu, also in a war; rnd(3), rnd(w), rnd(w) with
  the restricted menu (race pick +0x8B2 at either empire) or when the empire refuses to talk. Submenus, pickers, cancel and good bye draw nothing. So
  opening and leaving an audience already changes later chance results.
- 17 of 189 recorded turns differ in the step test in step 25 only: the reference's own answers in battles are others; the whole turn is equal.
- AUTO BUILD: the flag (colony +0x129) makes the production step call the planner of the computer empires for a colony whose queue holds only
  housing / trade goods or ran empty. A repeat marker behind a building ends when the colony cannot build it again. Oracle (40 edited saves).
- Repeated androids without room (*verified* 2026-12-24, oracle and DOSBox, #655): 0xE36DF empties item and marker, 0xBAA3B closes the queue by one place at a time, so [-4, -10, 1, 2]
  becomes [-1, 1, 2]. With -1 in place 0 the production step returns at once and stores nothing; turn window 13 (0xFDF93) opens that colony, and leaving it closes the gap.
- A spy without room (63) removes every spy entry and then the head of the queue: the item that moved up is lost (bug of the original).
- The missile warning (settings block +0xB6 = 0x191C92 -> word 0x1918C4, default 1) counts in battles fought with AUTO: ships stop before a
  missile hits. With the switch off (our old default) the same battle, same random state, ends otherwise. Found by a memory dump at the loop head 0x48AFE of
  the running original, the same battle in the oracle, and a text comparison of the two start states.

For a player:

- *verified* Build queue: a click picks an item up, a second click on another place puts it in front of that item, a second click on the same place
  deletes it. An empty place can be picked up, too: the next click then does nothing. Pitfall: moving an item with "repeat" deletes the item
  behind it.
- *verified* The entry that settles another planet of the same star stays in the list after the last free planet is used up. *Static:* clicking it once
  more adds the entry below it (freighters).
- *verified* OK on the build screen asks once per endless item (housing, trade goods, repeated items) that stands before something else.
- *verified* Escape does nothing in a YES/NO box; click an answer or press Y or N.
- *verified* War declared on the races screen starts at the end of the turn. Saving and loading in between forgets it.
- *verified* The same holds for an accepted demand: it takes effect at the end of the turn, a load in between loses it.
- *verified* A fleet at a foreign colony asks each turn whom to attack; a planet without a colony is refused with a message.
- *verified* The council may choose another ruler early in a tiny galaxy (first meeting at stardate 3502.5). Accepting ends the game; refusing goes on.
- *verified* New ships count for the fleet and leave to their relocation star after the last message of the turn.
- *verified* AUTO BUILD fills an empty queue by itself at the end of the turn with a building the computer would choose; housing and trade goods are replaced, too.
- *verified* "Repeat" behind a building builds it once, also the entry that settles another planet of the star, however many planets are free (a recorded game and the oracle, 2026-12-29, #2282). It goes on
  only behind the two that change planets: the milder climate (44) and the planet out of asteroids or a gas giant (48), until nothing is left to change.
- *verified (oracle)* With 63 spies at home a finished spy (100 production) gives 101 BC back, all spies leave the queue, and the next item is lost: do not queue anything behind spies then.
- *verified* Androids with "repeat" stop when the planet is full, and the last one replaces a colonist. The game then opens that colony; RETURN is enough, the next item goes on.
- *verified* The game warns of missing room for a special colonist and you say NO with REPEAT BUILD on: delete the single "Repeat" before OK, else the colony screen stands still.
- *verified* The missile warning is on by default and also stops ships in a battle fought with AUTO, so switching it off changes how such battles end.
- *verified* The order chosen in the colonies list stays until the program ends.

### Buttons, keys and dialogs of a battle (#252, 2026-12-23, 1.31 EN)

- Refit box (#227, *verified* 2026-12-23, 1.31 EN): the reasons "no base" and "captured" are red, small, centred over the ship and wrapped to the cell; while the
  notice of a refusal is open the cell under the pointer has no outline (one refusal seen).
- Prepared saves (#227): for a wave of invaders let one turn pass first (it reserves their ship slots), then set the attack counter (0x32850) and the built ships
  (0x32868): the wave leaves at once. Ship +0x6F = damage of the drive in percent: 85 = cannot move, 100 = blows up at the next check.

*Verified* unless marked; `docs/re/input-fields.md`, `docs/re/tactical-combat-screen.md`.

- All fields of the battle screen, target choice, report, bombing menu, landing scene and scan window act when the left button is LET GO, wherever it was pressed. Buttons have held pictures; lit SCAN and BOARD show the unlit picture while held.
- Options panel: OPTIONS and SELF DESTRUCT have held pictures, the five switches none.
- AUTO on: one field over the whole screen, no key.
- Move grid is filled once more, boarding mode off, after a message window (raid, capture, refused second boarding). Repaired.
- Boarding mode refused (second boarding in a turn): BOARD stays unlit and a click on an enemy fires.
- Bombing menu: 110x26 at x 373, from y 334 up, 25 apart; keys Escape, B, I; while bombs fall H, A.
- Ground combat: a press during the fight decides it; its release after a pass leaves.
- Open: text under the pointer stands still while CLOSE of the target window is held (ours goes on).
- Bombing menu after the colony is wiped out: CANCEL only, its icons gone, the bombs still listed. Ours equal (5 pictures).
- Colony send box: CANCEL lights up while held, below the colonists in hand; ours covered them. Repaired, 6 pictures equal.
- YES/NO of a question light up while held (self-destruct, war, scrap); RELOCATE, POOL, DISMISS do not.
- A press on the map that slides onto DONE lights DONE and clicks it; the boarding slider let go on RAID starts the raid. Classic the same, Remake neither.
- Battle questions use the map group's text colour.

For a player:

- (verified) A button counts when you let go. Pressed the wrong one? Move off it and let go beside it.
- (verified) One boarding per ship and turn. After it a click on an enemy fires instead of boarding.
- (verified) At most half of the marines (rounded up) can be sent.
- (verified) Right click on empty space turns the ship towards it; turning costs movement.
- (verified) A click anywhere stops AUTO.
- (verified) During ground combat a click ends the show at once. (hypothesis) The result is the same as after watching it.
- (verified) Escape closes the boarding window without sending anybody; BOARD stays lit.

### What the played games left open (#235, 2026-12-23, 1.31 EN)

*Verified* unless marked; `docs/re/original-bugs.md` (Q8, U13).

- **Leaders screen, first star:** LEADERS on the galaxy map: star of the open system box if the player has a colony there, else the capital's star (without a colony there the next star with one: static, 0x85BDD). LEADERS on the fleets screen: the star whose system was shown last (0x1919C6; star box or leaders screen itself). Colony screen: that colony's star. 0x19453E = shown star, 0x194540 = chosen star.
- **Battle option switches:** five bytes 0x191C90..94 (settings +0xB4: fast animations, legal moves, missile warning, shield arcs, grid) -> words 0x19187E, 0x1918EE, 0x1918C4, 0x1918CC, 0x1918E4 at a battle's start, back at its end. In MOX.SET and in saves (0xE2..0xE6), but a load does not take them from the save.
- **Outpost lost in a battle:** the battle step reads the planet's colony again after the battle; with the outpost gone the player's ships without weapons at the star are destroyed (with a message), they do not withdraw.
- **Fighter attack pictures** leave rnd(3) draws in the game's stream (0 to 12) when an earlier unit's beam is over while later units still fly (0xA9033, early return at 0xA90E9). Q8. Checked with 1500 made-up attacks in the oracle.
- **Invaders' home:** ships with mode 1, +0x65 = 500 + star count, +0x6D = 1 arrive there. Film DIMTVFIN in the window over the map, tactical battle, then clips, score page (250 points for the home), praise box, table, main menu.
- **Main menu in the middle of a recording** = the human lost the last colony.
- **AUTO BUILD** by click and by key `a` (colony screen): 30 turns, 29 equal in the remake.
- **U13 seen in play** (first covered turn of the defence planner, unset stack byte): in a running game the byte was a small positive number every time it mattered (series A2b turn 11, G1 turns 12, 15, 20, 22): a lone ship that blocks a star leaves. After a load it is 0 or 0xFF and the ship stays. Proven: the save loaded fresh into the original gives the port's turn, two turns in a row without a load give the recorded one, and the oracle gives the recorded orders with 1, 6 or 18 on the stack.
- **Slider fields** (0x1156E2): value = start + (pointer - left) * (end - start) / width, then limited. The freighter box passes end = most + 1: (x - 212) * (most + 1) / 207. 20 clicks in the original.
- **Star window, mouse fields** (0xA1C74): a planet's field = picture + 1 pixel, two pixels right and down of the picture (leaders screen: one left and up, static). A belt has none: the nearest of seven ellipses around box + (171, 134) decides (0xEBFCB), so it answers along its whole orbit.
- **Building 11 in the build list** (0xAFF9E): stands while the star has a planet without a colony *or with an outpost* and the build check is not 0 (2 is enough).
- **Notice of a course on the planets list:** Escape closes the one of the first ship, not the one of the last free ship (3 live tries; reason open).
- **Lore officer:** hiring him sets +0xE75, and the owner marks (star +0x14) are written again when the map comes back, now with empires nobody has met (verified: G1 turn 93, running game and fresh load). Star names on the map take the owner's colour too, unexplored ones in brackets; an unexplored star without a colony stays plain (verified 2026-12-24, #639).
- **News after a turn:** the original swallowed nine clicks (about 18 s) in one recording, ours closes at the first; a replay must leave the swallowed clicks out (G2 turn 78 is then equal).
- **Player records start at 0x1AA0E in a save**, one byte before the 0x1AA0F I first used; check with byte +0x28 = 100 for a human.
- **U13, more cases:** G1 turns 96 and 97: a fresh load in the original gives our result, the running game did not.

For a player:

- *verified* Look at the star before you press LEADERS: from the fleets screen the leaders screen opens on the system you looked at last, from the map on the open system box if you own a colony there. A leader you send off goes to the star shown.
- *verified* The switches of the battle's OPTIONS panel stay for later battles and after a restart. Loading a save does not bring old ones back.
- *verified* With the missile warning on, ships stop before a missile hits them, also under AUTO.
- *verified* An outpost shelters ships without weapons only while it stands: if it falls in the battle, colony ships, outpost ships and transports there are destroyed.
- *verified* AUTO BUILD keeps the queue you made and adds a building of its own choice when the queue runs out; endless items (housing, trade goods) at the head of the queue give way to its pick.
- *verified* A fresh installation has ten made-up scores in the hall of fame, about 375 to 1700 points; your first entry pushes out the best of them. If you opened the hall of fame from the main menu before that game ended, the lowest of them drops instead (2026-12-26).
- *verified* The report of an arriving ship closes with a click anywhere; for an asteroid belt on the leaders screen point a little below and right of its picture.
- *verified* The invaders' home can also be won with Tactical Combat off (300 of the largest ships won and lost 3, 24 lost).
- *verified* Beating the invaders' home ends the game at once with a win and 250 extra points. 24 very strong ships of the largest class won in the first round.
- *verified* The game ends as soon as you lose your last colony, whatever ships you have left.
- *verified* (offered in the list; that it then settles there is read from the code) Building 11 can also be built when every other planet of the system is taken, as long as one of them only carries an outpost of yours: the base turns the outpost into a colony.
- *verified* In the window of a star you may point at any place of an asteroid belt's ring, not only at one spot.
- *verified* A ship officer with the lore skill shows at once which stars belong to whom, also of empires you have not met.
- *verified* You lose as soon as the last colony with people is gone; outposts do not count (six outposts were left).

What the screens do not tell a player (#639, #651 to #655, *verified* 2026-12-24):

- The box of a star counts all ships of a foreign fleet, also those your scanners do not see.
- With the officer who knows the galaxy the planets list shows guarded worlds as if they were free: visit the star before you send settlers.
- A race that lives everywhere pays the higher building maintenance on toxic, radiated and desert worlds like all others, whatever the planet window says.
- The ship design shows too much beam defence with the engine upgrade and too little attack with the scanner that adds 50.
- At the two highest levels computer troops have 1 or 2 points more than the number under them.
- "Only serious reports" also hides that ships or buildings were sold for money: look at the turn summary when your income is red.
- Several humans at one computer: in a battle right after loading the automatic save the right button turns no ship; load a save made on the map instead.
- German 1.31: do not ask an empire to end its alliance with a third one, the program ends.
- Choose a research field before you end the first turn, else the points of that turn are lost.
- The research box shows 10000 points too many for the endless fields; "100 %" beside "2 turns" means the next turn.
- A spy trained with 63 at home brings 101 BC for 100 production, trade goods only half as much.
- Two finished colony bases at one star: one YES to giving up gives back all of them.
- A colony ship and an outpost ship at one star can block each other: send the second one a turn later.
- An empire that gives itself up leaves its heir ships, colonies and money, but not the later technologies.
- A conquered world can rise for its old empire. If that empire is blockaded there and the world has no natural food, the next turn may never end: keep more than one save.

## Random events (#109, [`docs/re/events.md`](../docs/re/events.md))

*Verified 2026-12-15:* event creation, the per-turn effects, the victim/colony/star/ship pickers, the event-luck roll, the
monster setter and the slot reset are modelled in `tools/events.py` and oracle-checked (28 checks x 1,500 random
worlds, creation 4,000, two seeds and two saves; whole tables, event slots, globals, RNG state and calls into other
subsystems equal; negative control caught). Injected events of several kinds behaved live as modelled. Findings:
slots 30 and 31 are not events but the domination tally and a timed roll; one gift event pays `rnd(50) + 50`; one
monster's strength is research x (2 x difficulty + `rnd(8)`). Rules per kind (preconditions, effects, end) in the
doc. Open: forced creation live (covered by the oracle only); a few callees are stand-ins.

**Reported faults** (#652, *verified (oracle)* 2026-12-24; rows in [`docs/re/original-bugs.md`](../docs/re/original-bugs.md)): event kinds 4 and 5 pick the other side with one bit of the first contact
byte (0x23B7D), so only empire 0 can be it and incidents and marriages never change a relation. Relation events (0x4E3B5) add the change as one byte before the limits: a sum
below -128 or above 127 wraps. For a player: wandering monsters attack once and are gone at the end of the turn they arrive (one kind stays and never attacks). The danger to a
star of yours without research there ends by itself after a turn; research there makes it real.
**End of the hydra** (#998, *verified (oracle)* 2026-12-24): event 23 ends without a word, because the news builder (0x21371) asks for state 3 where it asks for 5 at the other four monsters; both texts are in the data of
all languages. That routine is no pure screen routine: it also edits the slots of the monster events 19 to 23.

## Leaders (#112, [`docs/re/leaders.md`](../docs/re/leaders.md))

**Skills whose effect differs from the printed number** (#469, *read in the port, which is checked against the original*, 2026-12-23): the plain spy hunter
catches no spies (the pass asks for the improved bit), but at a star it keeps telepaths from taking over a colony; defence against spies = level x 2 / 3, so nothing at
level 0; improved morale = (level x 3 + 4) / 2 steps of 5 %; navigation = level / 4 + 1 or level / 3 + 1; skills 50 and 51 raise the target of trade treaties, not the
spies; 14 and 15 are attack and defence of the side's fighters. A colony leader helps every own colony of the star, only after arriving. *Verified (oracle)* 2026-12-24
(#652): the spy hunters as said here (improved: 3 % per level and turn); the mind reader does not stop a takeover and defends one level lower than shown. A navigator counts at the
moment of the order only, so one navigator can send off fleet after fleet. A hero found at a star is lost when an offer of the same turn takes the last free place. **Leaving**
(#655, *verified (oracle)*): 0x933F2 raises the experience to the start of the next level, so a dismissed leader comes back one level higher.
**Nobody's officer** (#1386, *verified* 2026-12-26 from prepared saves): the release takes a leader off a ship only when the employer owns it, so a ship can go on naming somebody who has left. When it is
lost or scrapped the leader becomes idle with employer 255: never paid, never usable, never offered again. The whole way there in play (captured ship, then a debt) is a *hypothesis*.
**Officer of a lost refit** (#1259, *verified* 2026-12-26 for a sold yard): the ship is gone at once without a word, the officer keeps its number, is paid and does nothing; POOL frees him.

**Skills, second look** (#921, *verified (oracle)* 2026-12-24): the colony skills 46 and 47 do nothing. Crew training counts every colony leader in service who is not on his way,
also without a post or offered in this very turn. Commando: (level + 1) x 5 or x 7.5 on a ship of the landing fleet, only x 2 or x 3 as governor and in boardings.
**Calculated battles** (Tactical Combat off, or between computer empires) give neither crews nor leaders experience (#1038, *verified (oracle)* 2026-12-25, 174 turns).

*Verified 2026-12-15:* `tools/leaders.py` models the offer chance, pick and roll, experience and levels, release,
timers, death, hiring (at most four per kind, gift techs), hire cost, the AI's hire decision, rescue of marooned
leaders, start offers and assignment; the routine oracle (26 checks, 3 seeds x 4,000 random worlds) shows 0
mismatches, the negative control and 7 single rule mutations are caught. Live: at turn 100 the model's 10 RNG draws
equal the recorded calls; a staged turn matches except that the AI assigned new hires to ships in the same turn (not
modelled); the human's hire cost equals the model. `leaders.md` has the state machine, the formulas and a table of
the roles of all 54 skills. Open: the AI's choice of ship or colony for idle leaders, combat experience amounts, the
human screens, and a few skill roles traced from code only (*hypothesis*).

## Espionage (#102, [`docs/re/espionage.md`](../docs/re/espionage.md))

*Verified 2026-12-15:* the espionage step (about 35 routines) is modelled in `tools/espionage.py` and oracle-checked
(18 checks x 3,000+ random worlds over 6 seeds, 0 mismatches; negative control caught); 4 live turns (a tech theft, a
sabotage, a failed weak attack, an AI plan) were reproduced exactly, RNG draws included. Player +0xE57 + o: spies at
empire o (low 6 bits count, top 2 bits mode: espionage, sabotage, hide); the own slot is the home guard pool. The step
runs after diplomacy and before research and the colony pass. A contest compares rolls plus attack, defence and a
strength curve of the spy counts (+ difficulty for AI against a human); espionage needs 80, sabotage 70, blaming a
third empire 90; a second contest can kill an attacking or a home spy. Attack/defence come from techs, race picks,
the best leader and (defence) the government. Theft picks a tech weighted by its field's research cost (the thief's
current field excluded); sabotage picks a building weighted by its cost (one building id is immune); both worsen the
relation. Open: two inputs of the AI start test (*hypothesis*).

**Spies on the screens** (#903, #935, *verified (DOSBox)* 2026-12-24, EN and DE; [`docs/re/diplomacy-screen.md`](../docs/re/diplomacy-screen.md)): the report on an empire shows how many spies
**it** keeps at the viewer, exactly, those in hiding too, without their task (0x10A6C0 calls 0x1026CF). The own spies at home are a row at the lower right of the races screen: a click takes the icon and
all to its right on the pointer, a click on an empire's row puts them there (63 at most, the rest stays on the pointer), any other way out brings them back; written when the screen is left.
The task belongs to the place, not to the spies.

## Turn sequence (#134, [`docs/re/turn-sequence.md`](../docs/re/turn-sequence.md))
  **Live role checks (#172, verified 2026-12-17, 1.31 English, start save, values poked, one turn, memory read back; `docs/re/turn-sequence.md` 3c):** `treaty_values_step` growth (flag set: target words recomputed from half the smaller counter times the government percent, value moves by a fifth of the target; the percent table has entries for the governments 0..5 only, **governments 6 and 7 use 100 %**, i.e. the plain base: verified 2026-12-19, one turn of a trade + research treaty with an empire of government 6 compared with the remake, #271), `diplomacy_war_memory_update` (the three per-empire arrays are reset to -1/0/0 every turn; a real war target never showed, the helper returns -1 while world flag 0x1a21c8 is 0), `star_blockade_pass` set branch (ship of a war partner in orbit at a colony star: mask +0x2A and per-empire byte +0x2B, relation event kind 0x11 / message 3), `ships_drive_upgrade` (a differing drive byte +0x13 is reset to the owner's best known drive). Poked treaty bytes of pairs without contact are cleared by a later step. Still hypothesis: colony_ground_*, event_messages, bombard_*, frame_stack_pop, council_speech_pick.

*Verified 2026-12-15* on 10 recorded turns from 8 saves (2-5 empires): the end-of-turn routine makes 51 calls in a
fixed order; the doc lists each step with its routine label, condition, per-empire order, RNG use and model file, and
is the blueprint for the remake's C++ turn loop. Every recorded RNG draw comes from a routine in its step's call tree
and the steps run in table order; a quiet 5-empire turn makes 460-500 draws. Tools: `tools/turn_seq_record.py`,
`turn_seq_annotate.py`, `turn_seq_steps.py`. **Part 2 (verified 2026-12-15):** turns with a small battle, a colony
fight, a bombed colony, a council meeting, a first contact and a human breakthrough are recorded too (all 51 steps
ran, chain check ok): the battle step draws 31-34 numbers for small fights and 538 for the bombed colony, the council
meeting 6 x rnd(200) as in the model, first contact and the breakthrough add no draws. The recorder's ring now wraps
and is drained while the game runs; a whole turn (2,200-2,900 entries) must fit the ring, because polling over REST
is too slow to rescue a small one. **Part 3 (#152, verified 2026-12-15):** a played (tactical) battle (AUTO button; about
74,300 draws in step 25), big fleets in auto-resolve (22 ships: 593 draws, 82 ships: 2,461) and a human refusing the council
ruling (11 draws in step 46) are recorded. The recorder also runs on 1.40b23 and on the community 1.50: **the step order
differs by build** (1.40b23 runs 31 before 22 and 30 after 29; 1.50 reorders more and calls the extension at steps 27 and
47); the draws per step are equal for 1.31 and 1.40b23 except fights: big auto-resolve fights are far shorter in 1.40b23 / 1.50
(82 against 81 ships: 315 / 253 draws instead of 2,461; the defender seems capped at 8 ships: hypothesis), so Classic must
not take fight lengths from them. 1.50 adds 5 draws every turn in step 47 (a leader-offer shuffle: hypothesis), does not
restore the saved random state on load, and its hook misses some draws in a played battle. Open: a human accepting the ruling,
a hand-played battle, a played battle against a colony.
**In the remake (#141):** `sim::run_turn` runs the 51 steps in this order on one turn state loaded from a save
(`save::to_turn_state`), with a draw log per step and hook points; movement (steps 20, 25 retreat, 29 recall), the AI data
pass, the AI settling pass and colony planners (5, 12, 13, 15), diplomacy, leaders, research, espionage, economy (22, 30, 34),
council absorb and trigger, events, the breakthrough step (31) and the history record (50) are built in, the rest are no-op
hooks. **Part 3 (verified 2026-12-16):** step 15 is not a conquest pass but the **AI settling pass** (a colony ship in orbit
at a star its empire controls alone founds the colony): with it the colony step 22 matches on all 10 recordings (was 3/10),
step 26 on 9/9, and the new colony's table bytes equal the original's. The "extra" AI treasury gains of earlier parts are
**cash finds**: a one-shot star special (2 or 3) gives 50 or 100 BC to the empire whose ship arrives and leaves a marker
(50 / 60 + empire); with them every treasury equals the original's (the discovery routine itself is not ported; the half-cost
refund of a colony building at a star without a free planet is from static reading only, no recording has the case). Steps 12
and 13 still differ (ship strengths and the empire building planner are not ported). Still missed in the table bytes: free
colony slot reservation byte (after step 22), star controller and masks of arrived-at stars (step 40), ship removal and owner
shift (step 17), crew experience (step 27).
**Step 50 (#177, verified 2026-12-16 on three turn pairs):** the u16 at save 0x31C06 is the **write position of the history
graph arrays** (four 350-byte arrays per empire: population, summed building costs, ship strength, known-tech cost), not a
turn counter as such; the step writes one byte per graph and empire there, advances it (wraps at 350), and the four u16
after it are the graph scales (a value is stored as value / scale; the scale grows until it fits 250 and old entries are
rescaled). Ported (`record_history`), equal on all pairs. The per-empire "something happened" report flags (save
0x31FC9..0x31FD0) are cleared in step 18 and set by ship arrivals, a negative-balance test in step 31 and two colony routines
(not ported); the save byte 0x31FC8 did not change in any pair.
**Ending a turn in the program (#174, #176):** `save::apply_turn_state` writes a turn state back into a save (only differing
bytes, stardate and the council/event tail globals included; an unchanged state gives a byte-identical file);
`app::end_turn` assembles the rules, runs `run_turn` and replaces the session's save. The galaxy map's TURN button (rectangle
543,436 92x36 read from captures, not from the original's mouse fields: hypothesis) and `--turns N` / `--save-to FILE` use it
(`docs/tools/input-script.md`). Test findings (#176, #177): the stardate bytes written must be those the readers use, and a
synthetic save with random bytes can hold colony owners outside the empires, which indexed past the turn code's tables, so
`to_turn_state` refuses it. Gaps: unported steps stay hook points, no nebula slow-down, the original's auto-save cadence and
the end-of-game checks are not wired.
**More steps (#172, *verified 2026-12-17/19* with the routine oracle: 1.31 English code, saves of AI-played games changed at random,
compared after every step):** step 2 (0xEEB3A) divides the 100 places of the message list among the living empires (first 0x1A240C,
capacity 0x1A2B24, used 0x1A2B1C); step 4 (0xDCBB0) moves new race picks (second block +0x8BF, 30 bytes) into the picks in use
(+0x8A0) once (+0x8DD chose again, +0x8DE in use); step 7 (0x1FD80) picks per living AI and human in contact and range (+0x584,
+0x595 = 1, no flux event) the best human colony to attack from the staging star +0x59E (0xDBC5C, limit 100, only difficulty >= 2)
into +0x837 planet, +0x847 value, +0x857 ratio, else -1 / 0 / 0; step 18 clears the report count 0x1A3502, the 9 bytes at
0x1A3504, 0x1A350D..F and the eight flags at 0x1A3124; step 24 only marks the memory pool; step 48 (0xEF827) = messages of running
events; step 49 (0x92C87) changes no byte in 1.31. The war planner's bias of an AI is temper(i, k) (provoked personality 4 -> value 6
= -70 x 3), not the plain personality. An empire without a (non-outpost) colony leaves the game at the end of step 25 (event slot 29
= news); an AI that gives up (0xE4D06) serves another empire (event slot 34; on the levels 0 to 2 the choice 0x27A3D can end at the human, *static*) and step 23
absorbs it: colonies and outposts, ships, money, spies and only the technologies 1 to 82 (*verified (oracle)* 2026-12-24, #651) go to the master; its officers are released (0x933F2), and a governor going back to the pool
recalculates his empire (0xE2D72). The recall of ships (step 29) clears the colonise target of colony and outpost ships, as the
withdrawal after battles does. The retreat pass 0xE6E52 runs once after the battles and once per empire in step 29 (0xED8BF), which removes monsters in orbit too (*verified (oracle)*
2026-12-24, #652). Conquered people rise in step 38, after both economy passes (30, 34), and only part of the colony's values is worked out again, so a colony can enter the
next turn with values of two owners (#654). Technologies taken with a colony recalculate the conqueror's colonies at once. The owner marks of
stars (+0x14) are refreshed at the start of step 20, at the end of step 25, after battles and AI colonies. Star offers count the
range of allies (0xFF5F8); "systems seen" 0xDBDB8 = own warships in orbit or under way at systems with a colony of the other. The
council speech (0x16BFC) draws rnd(14) until an unused speech. Undefined value: the defence planner 0xD9A7E uses an unset stack
table (original-bugs.md U13).
**Order of things** (#920, #927, *verified (oracle)* 2026-12-24): step 5 also fills the memory of the job values, which step 13 wipes only when there are computer players, else it
lasts into step 22. A battle question seats the person it asks (0xE7CDB writes 0x19199C): the owner marks made after steps 25 and 29 follow that person, and step 26 looks for the
star of its events by them (0x23BEC). A finished building does not calculate the colony again in step 22; AUTO BUILD with an empty queue does.
**Turn summary and notices** (#225, *verified 2026-12-19*; [`docs/re/turn-reports.md`](../docs/re/turn-reports.md) sections 3, 4, 5, 7):
save 0x3283E is the **shown mask** of the turn summary (a bit per empire), not the council winner (that one is not in a save; the
loader sets "none"). Records, producers, the list window's geometry, hover and paging are in the doc. Wave notice: the room
(ANTAROOM / ANTARMSG) or the film (ANATKFIN in frame MAINPUPS 0x53). Message kinds 1, 2, 5, 12 and 13 have texts but no sender
(static); the expired-peace text never appears. The battle report's names of sides 8..14 are literals of the program (English in
every language; verified for 8 and 9). A row height that does not follow lines x pitch: the original divides a measured height by a
step (integer division); captures with 1, 2, 3 and 4 lines were needed. Kinds 0-22 of the message queue are fully read in
[`docs/re/info-screen.md`](../docs/re/info-screen.md).

### Whole games against the original (2026-12-23, 8 real games, 1335 turns, 1.31 EN; addresses English 1.31)

*Verified* unless marked; details `docs/re/turn-sequence.md`, `docs/re/economy.md`, `docs/re/events.md`, `docs/re/new-game-state.md`.

- Star given up in a battle: a computer empire (difficulty 3+) may leave mark 8 + attacker at star +0x67 + owner (step 25). The next turn's step 5 (end of
  0xD3D34; test 0xE4A09, hand-over 0xE4AB3) makes it a hand-over, step 23 moves the colonies.
- Colony without people (0xE3E9A, step 22): every building goes with 1 in 10 per turn with all its side effects (0x145EA); with none left and no settler on the
  way the colony ends (0xDCDAC).
- Deficit sale (step 31): selling building 15, 23, 24 or 28 recalculates the environment; people above the new limit leave in random order (0xEC97C).
- Roaming monsters (owners 10..14 = event slots 19..23): 0xF9711 -> 0x2332C writes the slot when one bombs a colony, is beaten or leaves.
- Council: every vote changes relations at once; a refused ruling ends agreements and starts the war.
- Option bytes in the save: random events 0x30, attacks of race 13 0x101 (0x102 difficulty, 0x103 players, 0x104 size, 0x106 tactical off, 0x107 tech).
- Hire value of a leader (0x946B7): by research cost (below 1000: 1, below 5000: 3, else 4); an ability of no research field sets the sum to 1 (0x947F2).
- Endless loop: the event that completes a research field never returns for an empire without a research target (0xE401D).
- Still open: turns with a tactical battle of a human are not part of these series; 2 emulator turns depend on an undefined stack value.

For a player: a beaten computer empire can hand over a whole star system one turn after the battle, without an invasion; an empty colony decays before it ends,
and a settler on the way keeps the place; debts can cost people when a building that makes a planet livable is sold; always choose a research target.

## Computer empires' turn and the lockstep check (#192, [`docs/re/ai-fleet-planner.md`](../docs/re/ai-fleet-planner.md))

`original/tools/ai_lockstep.py` plays one remake turn from each save of an original series and compares the computer
empires' records with the original's next save. *Verified 2026-12-17* (recorded turns, lockstep): turn step 31 ends by
clearing the "new this turn" flag of every computer empire's ship, so step 34 already counts a ship finished that turn
in the command points used; inside every technology gain the AI design update (with its random rolls) runs before the
random-research empire's reveal draw. *Static, confirmed by the lockstep:* the routine that adds a finished building
to a colony has per-building side effects (buildings that replace others, the new capital, terraforming, a gas giant
or asteroid field turned into a planet, star masks, refunds); the queue is then tidied in one pass. The remake ports
all of these. The original's idle warships and rare wars are its own behaviour as well (two original series of 92 and 125
turns). **Result (2026-12-18):** 123 of 123 turns without contact and 68 of 91 with contact are equal. The original's own
end-of-turn code, run in the emulator on the same saves, also reproduces only these 68 (the player acted between the saves),
and all 51 turn steps equal it in every turn (`original/tools/oracle/turn_steps_ref.py`).
**When do they build warships?** (#1038, *verified (oracle)* 2026-12-25, 13 runs of the original's own turns): neither contact nor the fleets at the start decide it. From an average start the first one
came in turn 1 to 13, also without any contact; from a pre-warp start in turn 86, before the first contact, and the technologies of the average start alone did not bring it forward. *Open:* what holds it back.
**Events and AI leaders (#210/#211, 2026-12-17, lockstep-verified):** at the end of turn step 11 every computer empire
(highest first) places its idle leaders: an officer on its best ship without one (or a better ship at the same spot), a
colony leader at the star where its skill helps the empire's colonies most; no random draws. The random-event steps
pick their victims' technology (strongest beam weapon or best shield another empire has) and fleets as the original
does, and apply the effects in the original's order.
**More turn steps (#192, #210, *verified 2026-12-18* with the routine oracle, details in
[`turn-sequence.md`](../docs/re/turn-sequence.md) section 8 and [`events.md`](../docs/re/events.md)):** the invaders start
after 200, 100 or 0 turns by civilization level, earn points every 25 turns, and choose their victim by population (the
weakest empire is spared while another lives). One enemy warship in orbit blockades a star; blockading without an own colony
there costs 1 to 5 attitude a turn. Pops on their way are lost when the target star is blockaded or the colony is full or has
changed hands. Conquered pops that are not integrated rise with 1 % each per turn (double right after the conquest, half with
a garrison building). Warships in orbit of a star with an own colony are repaired, and every ship in orbit gets the best
drive. A monster of a random event starts one to five parsecs from its target; the exact place depends on the zoom of the
galaxy map stored in the save (quirk).

The ship order routine 0xA1C0D clears a colony ship's target with every move order (*verified* 2026-12-18 by oracle: 400 colony
and 283 attack cases, 0 mismatches). All recorded cases run against the remake with `tools/reference_suite.py`
([`docs/tools/reference-suite.md`](../docs/tools/reference-suite.md)) before every merge.

## New game (#135, [`docs/re/new-game.md`](../docs/re/new-game.md))

**Opening of the main menu** (#438, #473, 1.31 EN, 2026-12-23): at the start of the program the monitor swings in for 2.7 seconds; space, Escape or a click
ends that, M goes straight to multi player (*verified*); C, S, L, H, Q skip it too (code). S instead of N is a slip of the original: N works only when
the menu stands still (*verified*). The credits begin again at every return to the menu; hall of fame fades out and out, continue out and in
(*verified*). Code: menu 0x816F2, opening 0x80DB4, its flag 0x192005. `MAINMENU.LBX` 1 = bare painting, 2 = finished menu, 21 = the one for the load list.

*Verified 2026-12-15* (1.31-en, headless; 14 captures equal the remake pixel for pixel): main menu, new-game options
and race selection. Options: a left click on a picture cycles forward and wraps, a right click does nothing; the
values are written into the settings block only at accept: +0xD3 race-13 switch, +0xD4 difficulty, +0xD5 players,
+0xD6 galaxy size 0..3, +0xD7 galaxy age (0 mineral-rich, 1 average, 2 organic-rich), +0xD8 tactical combat off
(default 1), +0xD9 start tech 0..2, +0x02 random events (save.md had it as unknown). The age picture's palette part
decides the screen colours. Race pick bytes go to the empire record (+0x89F+k) and from there into the galaxy
generator's traits (low/heavy gravity, water-dweller, big home, minerals, relic home, no food). The C++
generator gives the original's start galaxy for 2 seeds (`--seed N`).
**Part 2 (verified 2026-12-15, remake pixel equal with captures):** (#142) ruler name dialog (`INBOX.LBX`, palette colours
**matched** to the nearest screen colour, not loaded; the screen palette includes the chosen race's portrait colours, so the
look depends on the race; name field limit: text width before a key below 103 pixels; Enter accepts also an empty name, which
means the proposed one (0x5D2BB); default name = one of 8 per race, drawn at random: hypothesis) and the banner colour screen (8 emblem pictures per race; a click
picks the colour and starts the galaxy). (#144) the race description lines (built from the 31 pick bytes: stat picks 1..9,
abilities, government, joined with ", " and a joining word; wrap width 292..297), the idle credit roll (starts 1.8 s after the
menu, 2 pixels per 0.165 s, text clipped to its row) and the black hole animation (16 whole-picture frames, one step every second
timer tick; every hole has a counter of its own, 0x1912F2 ff., and shows the picture after that of the hole before it). The title picture does not animate. (#143) custom race screen: the
31 pick bytes (byte 0 government, 1..9 stat groups, 10..30 abilities); picks left = 10 minus costs, score = 100 + 10 x picks
left, shown as 0 at the lowest; a click is accepted whatever the budget (picks went to -17); costs are in `race.rules`.
**Part 3 (#171, verified 2026-12-16, remake pixel equal):** the custom race screen refuses three things with a message box
(a click that would take the picks given back above 10 in all; any food pick while the rock-eater ability is taken, which
also empties the food group; accept with picks left below 0), name field limit 14 characters and an advance sum of at most
152 pixels, keys `C` clear and `A` accept; the fades are palette fades (ten steps of 28.6 ms, values times k / 10, rounded
down), out and in between options and race selection, out only for menu / options cancel / banner to map, none between the
race, name and banner screens; the home star name prompt reuses the ruler dialog's pictures over the standing map (limit: text
width at most 112 pixels and fewer than 14 characters; fixed palette colours). Open: what enables Continue / Load, the AI
races' draw and the start fleets' numbers (#145), the prompt's Enter / Escape.
**Corrected and new** (#922, #928, *verified* 2026-12-24): the credits' window is x 66 to 354, y 179 to 422, and the rows that come in and leave are darker (0x81147). The options
page opens with the options of the last new game, also after a new start of the program (settings block, `MOX.SET`). The first event of a name's text field ends the box
(0x91F14): after a click beside it typing does nothing, a click on it takes the name. The automatic save of a new game is written just before the last step puts the
generator back on the galaxy seed, so a comparison with such a save must leave out the field 0x257. The galaxy does not depend on the language of 1.31.
All 111 saves made on the first map, with one or several people, stand on the galaxy seed (#946), so the first turn of every new game starts there. Going on in memory and a load before every turn give the same
turns in new games (234 turns, *oracle*). The word 0x1939B8 (a device that adds to the combat speed counts in the design) is 1 while the design screen is open and has no effect on a turn (36 turns with 0 and 1).
The credits leave the window with step 521 and leave it empty for about 1.8 seconds (#950).
**Race picks again** (#261, *verified 2026-12-19*, 1.31 EN): technology 62 opens the race pick sheet right after the turn that finishes it: ten picks to spend, the second pick block (+0x8BE, byte k at +0x8BE + k) takes the choice and is in use from the next turn (step 4, see the turn sequence); leaving the screen is not possible without choosing but accepting with picks left is (they are lost); details in [`docs/re/new-game.md`](../docs/re/new-game.md).

## Fleet movement and ship design (#132, #131)

*Verified 2026-12-15:* `tools/movement.py` models the movement pass, the one-turn step (nebula and rival-zone stops,
ceiling rounding), arrival, the trip planner (arrival turn, speed, supply range incl. allies, lanes, wormholes, gates,
officer bonus, refusal during one galaxy event), move orders and the per-empire speed and range; oracle-checked (3
seeds x 1,500 worlds, 0 mismatches); in turn pairs every human ship and every unmodified AI ship matches. Corrections:
ship +0x6C is the speed in parsecs per turn, +0x6B "ignores nebulae", player +0x324 the supply range. The black hole
path test for trips that start between stars is ported too (#136). **Part 2 (#137, verified 2026-12-15):** the retreat
pass and the supply recall are modelled (oracle 0 mismatches): ships parked beyond 1.5 x the supply range (or beyond
range without one special) are recalled every turn, ships in flight are never stopped for range; retreating groups go
to the nearest own colony star or are lost with their leaders. A move order given by scripted clicks matched the
model over two turns. **Interception does not exist:** an AI ship and human ships ended a turn at the same point
between stars without a stop or battle (live). A colony ship arriving opens the planet choice for the human. **In the
remake (#139):** the whole movement model (step, arrival, pass, supply range, black hole path, officers, planner,
orders, arrival times, retreat, recall) is ported to C++ (`sim`) with `data/rules/classic-1.31/movement.rules`; it
equals the model on ~5,600 generated operations (60 worlds, negative controls) and on 124 local saves (868 stages;
fails with changed drive values). The galaxy-event switch that refuses trips lies outside the save (data offset
0x192BF6), so a loaded save cannot restore it. The extra map-point record after the stars is kept as a zero record;
planner loops are bounded and an endless loop of the original is reported as an error. `tools/ship_design.py` models miniaturization, weapon cost and space with mods, arcs and ammo, hull
space, totals, the government discount, speed, structure, the default designs, equipment refresh and the AI's class
choice (27 oracle checks, 0 mismatches; values in `data/rules/classic-1.31/design.rules`); five design-screen values
are reproduced exactly. **AI design (#131 part 2, verified 2026-12-15):** the AI's design routine, the screen's
modifier masks per weapon kind, the refit price and the per-technology refresh of an AI empire are in
`tools/ship_design_ai.py` (16 oracle checks, 0 mismatches); in a live turn all five new AI designs and the RNG state
equal the model. Finding: each technology's type byte is zero in the program file and set at game start, so the model
derives it from the rule tables (equal to the running game for all 212). **Part 3 (#131, verified 2026-12-15):** the
design screen's two preview routines (space of one weapon with one arc bit or one modifier, for the modifier tooltips)
are modelled (18 oracle checks, 0 mismatches). An over-full design is never clamped (live): the free space is shown
signed, the BUILD button exists only while hull space >= used space, a count increase that would not fit does nothing,
and the shown combat speed stops at the full-hull value. The AI's late-game refit (after a stardate threshold, a
chance by difficulty from `design.ai_refit_chance`, then a population draw) gives one waiting ship per turn its
hull class's current design for free, unless a human ship arrives within 3 turns or another empire is at the star
(oracle-checked, not seen live yet). Open: the meaning of the weapon flag and research selector bytes. **In the
remake (#148):** both ship design models (incl. previews, the BUILD button test, count limit and the late-game refit)
are ported to C++ (`sim`) with `design.rules`; equal on 4,500 generated operations (100 worlds, ~19 negative
controls) and on 124 local saves (744 stages). Research field 0x4A points to itself, so the miniaturization chain
would loop forever if that field were marked as done, which the original's own gain never does (the chain ends for all its eight technologies, *verified (oracle)* 2026-12-24): the port stops after 1,000 steps
and reports a fault. The one refit model in Python is `ship_design_ai.py` (#150).
**Largest class with Tactical Combat off** (*static*, 2026-12-25, #1031): the build screen (0xB4041) makes this design afresh at every opening with the computer players' routine 0x56460, random draws
included, into the sixth design slot (player +0x515). **Fighters of computer players' designs** (0x616A5, *verified (oracle)*, #1032): the space they take off is that of the smallest kind; with weapon 29
89 of 110 designs were fuller than their hull allows, 117 % on average.

## Ship design screen (#175, [`docs/re/ship-design-screen.md`](../docs/re/ship-design-screen.md))

*Verified 2026-12-16* (1.31 EN, headless DOSBox 0.83.1; the remake is pixel equal on 21 captures: 4 saves x design slots 0..4
and one hand-patched save). The screen the DESIGN button of the build list opens: size list, ship picture, three text panels,
weapon table, special systems table, bottom bar. Opening: build list, DESIGN, a click on a design name (five design rows plus
the spy item); DESIGN reacts only in saves whose byte 0x106 is 0 (hypothesis for the cause). The screen shows the **initial
template**, i.e. the best known drive, computer, armour, shield of the viewer, so an old design can show a negative free space
and no BUILD button. Palette = font palette entry 5 plus the hull picture's own palette part; two text colour sets, spacing 1
for the panels and 2 from the weapon table on. Numbers: structure triples and armour points with their specials, shield
strength times 3/2 with one special, beam defence and missile evasion from the speed and evasion specials (a speed special is
counted twice in the beam figure). The plus button is lit iff the count still fits, minus iff count >= 2. All names come from the
player's data (no texts in docs). **Editing** (#246, #256, *verified 2026-12-18/19*, 1.31 EN, 140 click chains compared with the remake; details in the doc's
"Editing"): the screen's working copy is a template of 0x125 bytes (bytes from 0xF5 on are list marks only); the stored record is
99 bytes at player +0x326 + 99 x slot, slot 5 (+0x515) is the scratch record of a refit. **No hull size is ever refused**: the routine
that should decide (0x6a3e5) answers only 1 or "refit" (0xF4), so the messages about orbital bases and construction techniques are
dead text in 1.31. The special systems box does not check the space (the weapon box dims and BUILD stays dark instead). The bracket
number of the weapon box shows only 1 or 0 (wrong division); part boxes centre columns with widths of other headings; the scroll bar
of a list is placed with the old height when the row count changes (all harmless, all ported). Weapon filters and the mark "name
changed by the player" live in the program's data, not in the save: they survive closing the screen and loading, until the program
ends; a filter switch that hides the chosen weapon chooses "none" (ACCEPT then empties the slot). Box pictures with palette index 0
over the frame's holes are never cleared, so remains of an earlier box show through after a second box. **Refit prices:** the screen
takes max(hull cost / 2 after the government's discount, 2 x (new cost - ship's cost)), the queue max(hull cost / 4, the same
difference); the ship record takes the new design (mode 4, cost field = price) at the click, not when the item is finished.
The text field (0x11cef5, shared): the first Backspace empties it, Enter keeps, Escape restores; letters typed ahead of the loop skip
the width check (static). CANCEL of the build screen with a queued refit asks a question; a refit taken out of the queue, or CANCEL + YES, loses the ship (ship mode 5, star 0xFFFF; *verified 2026-12-19*, saves byte-equal, #253).
*Static:* a save with **all** technologies known hangs the original when the weapon box opens (list buffer for 40 weapons). The German
edition's technology descriptions are in the German data file of the same kind. New game with Tactical Combat on: the human gets five
designs in the slots and equipped scouts (#256, verified from a save the original wrote).

## The window with all data of a ship (#268, `docs/re/ship-window.md`)

*Verified 2026-12-19* (1.31 EN and DE, pixel by pixel: 36 campaign cases of 12 ships with Tactical Combat on and off, the fleets screen, 13
battle scans). Routines 0x31F25 / 0x30631 draw it; it opens by a right click on an own ship in the fleet panel, the fleets screen or the
leaders screen's ship list, and in a battle by SCAN plus a click on any ship, base or the planet. **Special 0x1B (not 0x1F) triples the
drive's hit points** (routine 0x36470; the remake had the wrong number, so every battle with that special was wrong; verified with changed
records). **Parsecs a turn** in the window are the drive's alone: the fast-ships trait (player +0x8BC) raises only the
combat speed (+4) and the beam defence there, although the ship flies 2 parsecs more (*verified* 2026-12-26). **Battle portrait** (0x2D1ED): one shield outline per side by strength (masks COMBAT.LBX entries 0x0C..0x1F, 85 x 80), message 0x47 without speed, planet lines. **Other facts seen on the way:** officers in a battle are converted to 32 greys by
(r + g + b/2) x 32 / 158 of the screen palette; palette colours 76 and 223 pulse in a battle; the scanned ship of the fleets screen has no
animation (every ship picture has one frame; the older note was wrong); the leaders screen's ship box draws damage bars at cell + (3, 52),
55 wide; the fleet panel's scroll bar is a black track with round ends, thumb from 102 x first / (rows - 1).

**A ship without a drive** (#1047, *verified* 2026-12-25, played twice, and oracle): a right click on such a ship of one's own on the map or a list ends the program, because the combat speed is scaled by the
drive's hit points (0x4CF97). The window works in a battle. For a player: early warships of a race with fast ships can be such ships; never right click on them.

**Shared record** (#653, *verified 2026-12-24*): the window reads 0x139 bytes at 0x191A12. SCAN in a battle copies a combat record there (0x33C1E); the loader for the map (0x4CB1E)
leaves +0xB0 (captured) as it was, so the word stays after a captured ship was looked at. The window counts half of the race's defence trait against missiles, the battle all of it.
In the scan of a planet the blocked damage protects the defences only; once they are gone the planet's own shield alone counts.

## Galaxy generator (#70, [`docs/re/galaxy-generator.md`](../docs/re/galaxy-generator.md))

*Verified 2026-12-15:* `tools/galaxygen.py` (driven by `moo2rng.py`) reproduces 12 recorded new games exactly: every
random draw (850 to 17,000 per game: n and state) and every star and planet field written. Covered: all four galaxy
sizes, all three ages, 2 to 8 players, all difficulties, pre-warp and average starts, several race picks; advanced
starts too (extra colonies, #149). Order: star-name shuffle, reseed, nebulae,
stars, per-star contents, black holes, a lane connectivity test (`rnd(2)` per join), home worlds, the special star,
monsters, wormholes, stranded leaders, final reseed. **The player's data shapes the galaxy:** the star name list and
the label font widths decide star spacing, the nebula picture sizes decide nebula places and which black holes become
stars (so another language may give another galaxy from the same seed: *hypothesis*); the model reads these from the
player's install. Facts: a huge galaxy has 71 stars; the special star is always star 0, swapped with a star near the
centre, never a home star and never given a special. Classic quirks: some random picks only widen when an item is
taken; the home orbit pick accepts occupied orbits (homes can have fewer than 3 planets); one food-world candidate list
is shared by all players; monster upgrade entry 4 equals entry 1; the stranded-leader limit is compared with the map
zoom variable; the nebula mask is read 4 bytes early, so the test looks 12 units (0.4 parsec) left of the star (*verified* 2026-12-24, 45 galaxies, #654); a wormhole
without a partner gets partner 0 (star +0x29; 0xFF = none), one way to the guarded star (seen in 1 of 55 galaxies, the flight was not tried); the planet promised near every
home can be the guarded one; the wormhole shuffle uses 1-based values as 0-based indices;
ties are ordered by the unstable Watcom `qsort` (ported). The advanced-start colonies are modelled (#149, `docs/re/advanced-start.md`, finished 2026-12-16: the list build also gives records of planet -1 worth 0, which take part in the sort; with them the equal-worth order of a 5-player game equals the original's; C++ port and rule tables done). Open: the 250-body limit step (never hit), other languages, 1.40b23/1.50. **In the remake (#85):** the generator is ported to C++ (`sim/galaxy_generator`)
with its rule values in our own published rule-table format (`data/rules/classic-1.31/galaxy.rules`, format in
`docs/tools/rule-tables.md`, design in `docs/design/rule-tables.md`); all 12 recorded new games match the model in
draw count and every field (data-gated test, case file from `tools/galaxygen_cases.py`, kept under `local/`).

## Economy (#68, [`docs/re/economy.md`](../docs/re/economy.md))

**New costs are free in their first turn** (#495, *verified* 2026-12-23, played turns of the English 1.31): a new spy's upkeep is charged and given back (a building's
likewise, static), a new ship over the command points counts from the next turn on. A colony that falls back to trade goods after its build earns them in the same turn.

**Old values decide** (#880, #920, *verified (oracle)* 2026-12-24): growth at the end of the turn uses the sums the colony has at that moment, so people picked up and put back without a new
calculation can starve although there is food. The endless job loop (0xD61E7) asks for the food per farmer (+0xDD) only once, before its first pass: a value
left by another owner leads into a loop that never ends (original-bugs.md L5). Without money ships are scrapped and buildings sold, for computer empires too.

**Reported faults of colonies, production and research** (#651, 2026-12-24): all rows in [`docs/re/original-bugs.md`](../docs/re/original-bugs.md) 2.10. *Hypothesis* for play, no recorded game comes
near: settlers beyond a planet's limit, a refund above 32767 BC. *Verified* live 2026-12-24 (#897, #1062): the planet choice of a colony ship or
base accepts a planet with any outpost (0xC8981 tests only the outpost byte), so a foreign outpost becomes the settler's colony at once, in peace and in war, without a fight. Only humans found outposts, so it matters
in games of several people.

*Verified 2026-12-14:* `tools/economy.py` models the whole colony pass (per-colony food, industry, research, BC, upkeep,
pollution, morale, replicators, tax, food shipping, starvation, growth per race, specialty, empire sums). Routine
oracle: 32,011 cases byte-equal; 102 of 103 local saves reproduced byte for byte (the other one holds stale sums that
the original's own pass also replaces); turn pairs: treasury and research gained equal the pass's net values. The
oracle's `save_state.py` loads a save the way the original's load routine does. Corrections: the AI bonus is per pop;
colony +0x08 is pollution, +0x0B the specialty; player +0xB4 a u32 upkeep sum; difficulty at save 0x102. **Part 2
(#78, verified 2026-12-15):** officer hire cost and upkeep are modelled (upkeep = cost / 100 rounded up, at least 1;
details in `economy.md` "Officer upkeep"), and the turn step that applies the pass: pop growth, integration, ground
forces, empty colonies (each building has a 1 in 10 chance per turn to vanish), production of buildings, freighters,
spies, special pops and housing (`tools/economy_turn.py` for turn pairs). Oracle: 903 cases per stage, 0 mismatches,
negative controls caught. Turn pairs: every human-empire colony matches; 6 AI colonies stay unexplained because the
AI planner changes queues and jobs before the step (*hypothesis*). 108 of 116 local saves reproduce byte for byte.
Not modelled: ship completion, the automatic builder, queue editing, building effects. **AI colony planner (#122,
verified 2026-12-15):** the planner that runs before the colony step (job assignment, clearing queues after a new
tech, freighter top-up, buying outright, its pop comparators and the library sort, whose tie order depends on the
array's address alignment) is in `tools/ai_colonies.py`, oracle-checked (0 mismatches); with it the turn pairs
explain the earlier unexplained AI colonies in 30 of 32 pairs. **AI empire planner (#127, verified 2026-12-15):**
the empire building planner (forced items, outpost plan, six-way weighted draw, ship creation with the colony ship
and transport designs), the design refresh, the ship upgrade cheat (constants by difficulty), the surrender step and
the neighbourhood planet worth are in `tools/ai_planner.py` / `ai_data.py`, oracle-checked with whole records, RNG
state and the weights of every draw (0 mismatches in 1,604 cases each); a live harness (`turncmp/planner_live.py`)
stops the running original inside each planner call: 15 real calls equal. Quirks of 1.31 (copy, do not fix): the
ground item costs in the warship weights are asked at colony 0, the same weights read the AI record of the list
position, not of the colony; the refit weight is always 0 (dead branch); ship creation reuses only dead slots of
the same owner or slots beyond the ship count. **Helpers (#147, verified 2026-12-15):** ship strength, travel turns,
the planet worths, stage weight, refit desirability with the AI technology table and the top-class design loader are
ported (`tools/ai_power.py`, `ai_travel.py`, `ai_worth.py`, `ai_stage.py`, `ai_tech.py`; 12 oracle stages, 0
mismatches, controls fail); the live planner harness ran 8 real calls with 0 skipped, all equal. Quirk: colony worth
reads the food and gravity flags of the dominant race's empire, not of the empire asked about. **AI in C++ (#140):**
building choice, data pass, empire needs and colony planner are ported to `sim` with `ai.rules`; equal to the models
on 30 generated worlds and on 362 local saves (one turn incl. the unstable library sort). **In the remake (#96):** the
whole economy (colony pass, shipping, growth, specialty, empire sums, officers, turn step, production) is ported to
C++ (`sim`) with its values in `data/rules/classic-1.31/economy.rules` (16 tables, our own format); it equals the
Python model on 15 generated cases and on 136 local saves (data-gated test, whole pass and one turn with production).
The program finds and validates the rule tables at start (`--rules`, `OPENMOO2_RULES_DIR`, else next to the program).

## Combat (#71, [`docs/re/combat.md`](../docs/re/combat.md))

*Oracle-verified 2026-12-14* (18 checks x 10,000 random states, results + every written byte + RNG state; not yet in a
played battle): about 50 routines in `tools/combat.py`. Range band = (grid distance + 2) / 3 with grid distance = max +
min/2; beam shot: roll 1..100 (> 95 -> 100) + attack - defence, hit at >= 40 - range change (cap 95), damage scales
linearly between min and max above the threshold; damage order: energy store, quartering, shields (+3 hard), facing
shield points, armour, internal systems by weight, structure. Shield strength and 30 % / 100 % recharge, attack /
defence / missile defence with side bonuses (the base bonus counts for attack only), initiative without tie-break,
missile volleys with jamming and anti-missile shots, the two-turn hold-and-destroy weapon, lasting damage, retreat,
auto-resolve volleys (50 rounds max; a ship's first target is reused for all its volleys; ships destroyed in a round
still fire in it). Classic quirks kept: a miss special is tested on a ship record with a stack index; one weapon flag
adds structure damage twice; a unit with 0 hit points would hang the missile hit loop. **Part 2 (#82, oracle-verified
2026-12-15, 0 mismatches):** the auto-resolve round loop and loader, colony and planet damage, point defence and
defensive fire, a ship's turn start, the energy store discharge. Classic quirks: the loader does not reset the best
component values between the ships of one side; the discharge uses the attacker's specials for the ship damage; a
colony with defence bit 4 can address record -1. **Part 3 (#89, 2026-12-15):** leader fleet bonuses, the special
weapon dispatch (with the effects off), fighter bomb and beam routines and one auto-resolve weapon are oracle-verified
(10,000 cases each, 0 mismatches). **Played-battle check, *verified once*:** a stub written into the running game
through the REST API copied the auto-resolve records and the RNG state before and after the round loop of a real
battle (2 ships against 1, 3 rounds); the model, started from the captured state, gave byte-identical records and the
same RNG state (`tools/oracle/combat_hook.py`, `combat_spot.py`). To get such a battle: set `war_pending` (+0x897 + o)
to 0, end the turn, answer the combat dialog with the fleet icon (CLOSE skips the battle); settings byte 0x106 = 1
means tactical combat off. Open: the fighter branch of the volley routine, fighter launch and movement, raids and
capture, the position fire routine, more played battles. **Part 4 (#105, oracle-verified 2026-12-15, 10,000 states
per check, 0 mismatches):** ground combat in `tools/ground.py`: both sides roll `rnd(100)` plus the strength of
their front unit class and the **lower** total takes the hit (both on a tie); a unit dies after one or two hits
(race and tech dependent); class strength adds armour, weapon and shield stats, race bytes, a difficulty term and
leader bonuses. Boarding and raids build on it (commando and security leader bonuses, a ship special adds 20 for the
defender; survivors become the target's marines). The spherical weapon's radius is half its effect picture width,
so it comes from the player's graphics (static, *hypothesis*). **Fighters and the whole strategic combat (#105,
oracle-verified 2026-12-15, 10,000 cases per check, 0 mismatches, 29 mutations caught):** stack launch, flight,
retarget, removal and formation points; the whole strategic combat routine with its rounds; the spherical weapon
effect with a stand-in picture header. Corrections: the fighter shot counters per fighter kind are 1, 2, 1, 4 (not
the decompiler's order); the spherical damage roll keeps a first roll of 1, otherwise a second roll replaces it. A
second played battle matched the model on result, RNG state and every record byte. **Colony entry (#119, verified
2026-12-15):** a colony fights only when the attacker picked its planet as the target (the human clicks the planet in
the combat dialog; an AI prefers a fleet when enemy ships are at the star); the side loader builds the colony mask.
Tech lookups, monster and special-faction counters, the net presence test, officer pool/removal and ship removal are
ported and oracle-checked (0 mismatches); played battles with colony defences and with bombs were reproduced byte for
byte. Still stand-ins: relation wrappers, the end message, colony destruction, building removal, a design helper.
**In the remake (#120):** the combat rules of `combat.md` sections 2-9 (beam, missile and damage chain, shields,
speed, bonuses, initiative, the auto-resolve battle with its loader, ground fights, boarding, raids, fighters,
special weapons) are ported to C++ (`sim`) with the values in `data/rules/classic-1.31/combat.rules`; about 650
generated cases equal the model (negative controls: a changed rule table or seed fails), and the four captured played
battles end with the original's result, RNG state and record bytes (data-gated). **Tactical battles (#187, 2026-12-18; [`docs/re/tactical-ai.md`](../docs/re/tactical-ai.md)):** whole tactical
battles are ported, by the computer and by hand. Compared with the original's own code in the routine oracle: 91 battles
with 1,621 human orders, 220 set-ups and 231 ends of battles, 780 runs of the battle step, all equal. *Verified* in the
running original: three battles with 67 orders, the target dialog, the treaty question, the popup over a beaten colony.
How a battle by hand works: a ship stays current after firing and is done by itself only without move points and
loaded weapons; a ship that was done can be chosen again; a click on a weapon holds it back for one volley, a second
one switches it off; boarding needs an adjacent ship, or with the transporter four cells and the facing shield down; a
retreat happens at the ship's next turn. With Tactical Combat on a bombardment is ten volleys of what is in the weapon slots
(0x42781; with it off the hull is armed with the best known weapons; loads fall by two per volley, so ten bombs last five volleys, and fighters never fire: *verified (oracle)* 2026-12-24, #652), and defence buildings it destroys stay destroyed, also when
only the estimate was shown. **Point defence** (0x36C9C) switches every slot on by itself and puts the switches back, so a held or switched off mount fires at
missiles and fighters all the same; only the area weapon 13 stays silent when it is off (*verified (oracle)* 2026-12-25, #737). The computer's side modes (0x191B4C) are never cleared between battles, so a battle can
depend on the one before. The loop at 0x4B9E1 that gives the surviving ships their speed back has no limit and hangs for a ship that gets
none; it leaves out only ships without a drive of the attacker's side (#650), so a defender's ship without a drive freezes the game (*verified* 2026-12-24, DOSBox and oracle). **Monsters and initiative** (#228, oracle 2026-12-19; [`docs/re/tactical-ai.md`](../docs/re/tactical-ai.md) 18 and 19): the break-up of
a monster (first owner >= 10, 0xaec7b) has no blast and no draw, clears the web damage and removes the unit; the guardian (side 9)
explodes normally. Side 11 (0x29790): after each shot of its own turn a target of sides 0..8 without marines changes sides and stays
in the battle. Initiative (byte 0x191be9 -> word 0x175853): one list of both sides through the Watcom qsort, the web step of the first
then the second side, a second pass only for special 34, no vortex step, the end-of-turn update only for player 0's ships. The
value is speed + beam attack / 10, the tenth cut off towards 0: 50 and 59 count the same, -9 counts 0 (0x42E66, *verified (oracle)* 2026-12-25, #730). **The view**
(0x455A4) goes to a ship outside the picture only while word 0x193578 is 1, the first ship of a side's turn: 12 of 12 first ships, 0 of 10 later ones (*verified (oracle)*
2026-12-25, #1096); with ship initiative to every ship (read). The
screen rebuild 0x2c601 is a rule routine (it fills the move grid again): a stand-in for it hid a gap in the port. The fighters' weapon
tables (0x191242, 0x191254) are never cleared; a monster's side number reads behind them. A click on the planet selects it only
while a colony defence stands (0x45507, static). **Beam effect at stacks** (0xa8197, verified in the running original, effects on):
for a stack as target it takes the units hit by each beam record off the stack's count (+0x0f) and calls 0x3bc80 when none is left;
units leave the stack after all slots of the shot sequence, or before a slot that is no beam. With effects off (or in fast forward)
nothing is lost (static, oracle): original-bugs.md Q17. Run for real in the oracle, every other no-op routine changed only the
screen word 0x1918f4 apart from the AUTO switch (a sample, not a proof). Auto-resolve battery hits at record -1 = the 12 bytes
before the table (a memory block header): lost, no draw (oracle). Unfinished oracle battles: endless loop L10. AUTO still shows the
report windows of raids and captures and waits for the player (verified). **1.40b23 option state** (static): area 0x1784dd (+1 Post
Warp, +2 Cluster), tech table 0x178802 (5 tactical + 23), appliers 0x1690cf / 0x1690f9, hook 0x1278a; Cluster = setting large + size
class 3 (71 stars), extent 1011 x 800, scale 15, whole scale 20. Byte 0x19935c = 1 when Tactical Combat is ON (copy of the options
screen, the inverse of 0x191cb4). The colony food text is right; only the research breakdown counts specials 10 / 11 twice
(static; economy.md).
**Ground combat screen** (#229, *verified 2026-12-19*, 1.31 EN and DE, 102 frames of four English fights and ten German ones equal the
remake, 0 pixels differ; [`docs/re/ground-combat-screen.md`](../docs/re/ground-combat-screen.md)): the screen is fully deterministic
from the generator state before the fight, the generator state when the screen opens, the two side blocks and the pass counter (a
16-bit tick count the popup before it keeps running); the first placement and the first pass use the opening state, everything later
the state before the fight, and the screen puts the generator back after every picture. The "three rocks" of the field are houses:
the colony grid in mode 1 (buildings in number order, then population / 3 + 1 houses, at most 18). The officer line shows rank word
and name. Title font 3 (fight) / 4 (after), headings font 2, the darkened rectangles go through blend class 0. *Static only:* sounds
and their moments, the fade as a picture sequence, rebels, the colony leader line, the horizon lines 0-2, help. Byte +0x33 (the computer's troop
bonus) has a line of its own when it is above 0: the release check 0x110B5C before it is always 1 in 1.31 (*verified* 2026-12-24, #653).
**Grid fill after the screen rebuild** (#227, #228, 2026-12-19): one prepared battle of 36 (a patched save, run twice in the original)
ended differently from Classic because the port did not fill the move grid again after the screen rebuild (0x2c601); with that step
Classic gives the original's generator state, so Q9 holds. **Job memory (Q12)** confirmed in the running game: with a deficit sale of two research buildings the
research booked is 152 (150 with current values). Open: the messages when attacked (#226).
**Animations of the tactical screen** (#252, *verified 2026-12-19* by frame comparison with the original's code run in an emulator; [`docs/re/tactical-animations.md`](../docs/re/tactical-animations.md)): flights, turns, beams and their sounds. The combat record's weapon slot byte +8 is a state (1 = ready), +9 the shots left (a test case that puts the count into +8 makes the ship not fire). A picture that is drawn without setting its frame goes on by itself with every draw (balls of weapons 27/40/43), so its frame depends on all earlier draws of the battle. The closest-colour search uses a list sorted by red that is rebuilt only when the palette is loaded in a certain way, so tables built at the start of a battle depend on the screen before it. *Original bug candidate (hypothesis):* the shield draws one frame with the picture "whole ship covered" when no beam is left (entry -1 of a list).
**Monster's demand for money** (#262, *verified 2026-12-19*, 1.31 EN; [`docs/re/turn-sequence.md`](../docs/re/turn-sequence.md) section 9): when side 12 (the monster) is about to attack a human's colony, the battle search (0xE9D62, at 0xEA110) first opens a dialog (0xCC735) that asks for 500 BC; the answer is a star or -1 (= attack). With a star the dragon ship (owner 12, +0x65 = star, lowest index wins) gets a trip and a go order (0xFF799 / 0xFFD08), the treasury loses 500 and presence bit 0x10 is cleared (0xE9CD3). *Static only:* with less than 500 BC the dialog goes to a refusal state; the dialog's picture comes from MAINPUPS.LBX.

### Colonies taken and lost (#1161, #1196, 1.31 EN)
- **Captured technologies** (*verified* 2026-12-26): after an invasion or mind control the laboratory shows them at once in one scene with a soldier, a click each (0x10D0DA, only for a human who got one).
- **The planet-destroying weapon** (*static*, 0xE87D2): a human's use turns the planet into an asteroid field (its special goes); a computer empire's use (0xE9084) destroys only the colony, the planet can
  be settled again, and the human victim sees no film.
- **Invaders' home** (*verified* 2026-12-26, memory at the first battle round): its ships and fortress carry no fighters.
- **Largest population of a foreign colony** (0xE0B4F, *verified (oracle)* 2026-12-15): counted with the technology and building of the colony's owner, so it can tell of them.

### Repairs, special weapons and automatic battles (#648, #652, #654, 2026-12-24, 1.31 EN, *verified (oracle)* unless marked; rows: [`docs/re/original-bugs.md`](../docs/re/original-bugs.md) 2.6)
- **Repair in a battle** (0x35821) raises points only: not the damaged bits, not the units of a weapon slot, not the full strength of the shield. The next damage to a slot counts its
  units again, so a hit "repairs" it. The complete repair after it (0x4B184) copies the points and clears the bits, but 0x4B9E1 then writes the old units (+0x54) to the ship.
- **Weapon 0x28** needs the 10000 flight points only the launch animation (0xAF37E) sets; without it (super-fast mode) the damage is negative and the stack is emptied.
- **Two slots with weapon 0x20:** the loss of one frees the victims of both (0x35251 counts per slot, the hold is per ship).
- **Boarding** is refused for owners above 8 (monsters, the guardian).
- **Automatic battle** (0x40148): the minefield (0x3868F, flag 1) runs before the defenders are loaded, and defenders = all records less the attackers left; the result is 0 when both
  sides end empty. The star's minefield mark (+0x3F) is written when building 3 is completed or a colony is founded, not every turn: a prepared save needs both.

### Battles that crash or freeze, minefield, attack without warning (#650, #720, #808, 2026-12-24, 1.31 EN, *verified (oracle)* unless marked; [`docs/re/original-bugs.md`](../docs/re/original-bugs.md) L10, L11)
- **Drawing outside the page:** the screen draw 0x2f4ee leaves the limits of the drawing off. When beams that hold a ship make it run during a flight, the ship is then drawn without limits;
  over the top edge it writes into the list of changed rows (0x1B38C0, 480 x 2 words) in front of the page (0x1B390C), and the copy to the display (0x125D4F) trusts these lengths.
  Seen in 10 of 76 battles on AUTO, not reproduced in DOSBox.
- **Retreat at the left edge** (DOSBox): in the leftmost column the window of a small attacker's last pictures (0x32D94) has its left side beyond its right one. 0x128AB6 takes that, and
  0x14861D copies rows of negative length without end.
- **Endless fire** (DOSBox and oracle): beams, missiles and bombs always use up shots; only special weapon 0x21 can refuse a target the loop has accepted. 0x3A82F looks at the owner of
  the stack, the choice of the target (0x2AFA9) at the present side of its launcher, so a launcher captured while its missiles fly makes the computer or AUTO fire for ever.
- **Fighters:** weapon 28 cannot be launched at sides 9 and up (0x389E8). Their hit points (0x3E095) come from the armour of the launcher's present side, 0 for the sides 10 to 14: a division
  by zero for the next ship on AUTO. *Hypothesis* for play: a monster only takes a ship without marines, and no battle with normal crews got there.
- **Warships before the first drive** (DOSBox): the build list asks for supply range (+0x324) and parsecs (+0x5A0) only, and the trait for fast ships alone gives 2 parsecs. Such a ship has
  drive 0 and combat speed 0.
- **Special 23** (#921): ten own turns; a shot shows the ship for that turn and the next and stops the counter meanwhile; with special 6 on board it never works. **Turn cost:**
  with specials 17 and 18 both on board the worse one (18) counts. A bombardment (0x42781) takes nothing over from the last battle that matters; fighters never hit a planet.
- **Minefield in automatic battles** (0x3868F, flag 1; #808): each attacker is hit when `rnd(100)` <= the chance of its hull class (words at 0x178EC8), with `rnd(201) + 74` points and its shield
  set to 0 for the hit; a destroyed one gets state 2 and leaves the count. Chances by hull class 0 to 5: 20, 30, 40, 50, 80, 100 % (1,500 calls, #759). No estimate of the computer empires reads the minefield.
- **Attack by a secret plan** (#808, #870, *verified (DOSBox)* 2026-12-24, EN and DE): 0x1AFA0 (called at 0xE7433) opens the leader's scene with message +0x7C9, then comes the "attacked" box, then the battle.
  The scene draws three random numbers and changes nothing; the war was declared in step 14, when the fleet was one turn away. The plan's target +0x7CA is never written (*static*): 0 at the start, -1 after the
  first plan, so each computer empire does this once per game at most, and only to empire 0.
- **Weapons that break after loading** (#720): defensive fire does not strike a ship that comes nearer, but missiles hit it during its own flight. That is how a weapon can be broken after it was
  loaded for the turn (10 of 12 battles). The speed routine 0x4528F also clears the ship's retreat order, even when only the other side's defence range is worked out (0x37173).
  So a ship whose drive is shot below half while it leaves gets away but counts as destroyed at the end (0x4B184), also when the battle ends in that round (*verified (oracle)* 2026-12-24, #926, #987).
- **Devices broken in an earlier battle** (#926, #987): the set-up (0x36470) gives points only to devices that work, the damage (0x35251) counts the broken ones too. All devices behind a broken one are
  booked one place off, and the last can never break. Played games get there: ships are repaired only at a star with a colony of their own, and in 12 of 31 pairs of second battles another device was marked.
- **Hang with two people** (#926): boarding shuttles take a ship while its owner turns it on the spot, both by hand, ship initiative off: 0x42F7F asks for no order any more.
  With ship initiative on the original goes on asking for orders for the taken ship (#949); what a person can do then is not known.
- **Super-fast mode** (word 0x1918E0 = 1, key Z; #743, #745): other rules, not only no pictures: every weapon arc counts, an exploding ship does no harm, weapon 0x22 does not turn its target, weapon 0x28 does
  nothing. The area weapons 13, 36 and 44 work, their routine asks only for word 0x1918F6 (75 battles replayed). *Open:* in one of them the original fires weapon 36 at the first stack although the
  colony has building 23, against original-bugs.md Q15; *hypothesis:* a slip of the test set-up.
- **Bombardment** (0x42781, #987): it runs with the effects off, so every other weapon hits at once and in every direction, but weapon 0x28 never hits (808 recorded steps replayed).
- **Ships without a drive** (#871, #886): the end of a battle takes a combat record without a drive for an orbital base. An attacker's ship without one costs the colony its station (3 of 3 battles that were
  fought), and it can also reach the endless loop L10. Guard monsters get a drive from the loader (0x4954A), but not when an empire has taken them over. The cleared block holds 210 ship records.
- **The question whom to attack** (0xE7CDB, #1025): at the extra star it answers side 8 at once; without a target it seats nobody; else it sets the seat, the visit bit and the owner marks before its window opens.
- **Boxes in a battle** (0x77961, #605, *verified (DOSBox)*): they switch to the plain pointer and draw the screen once, so the weapon list lights for what lies under the pointer's corner, not its middle.

### Pictures of the tactical battle (#252, recordings of the German 1.31, 2026-12-22; addresses English 1.31)

- 0x2c601 makes the whole screen again and always shows a picture of its own (jump of the view, turn on the spot 0x3fa61,
  box after a boarding or raid). Until the next one a flight's still picture is the stored screen (0x124dec / 0x124d41);
  launches and the pictures after a weapon slot draw all ships over it a second time.
- Tick word 0x19187a: counted by the screen draw (0x2f4ee, before the flip) and by a flight step (0x3ee0f, after it), so
  a log at the flip jumps by 2 there; nothing hidden is drawn.
- Tabs and buttons (0x34921) only while 0x191900 (AUTO of the current ship) is 1; set by the ship order 0x455a4 after the
  new ship's first picture. 0x1918da: 1 = missile warning in place of the radar, 2 = ships drawn again.
- A closed notice box sets 0x19194C (0xa613f): the ship's turn then ends with one more picture (0x4337b).
- Retreat 0x32d94: facing 8 (attacker) / 0 (defender), flash CMBTSFX entry 0x2A (20 pictures), sound 52.
- A stack is drawn only when the middle of its cell is on the screen (0x3ce4f). Refused boardings (messages 0x3E..0x46)
  use the red box 0x77433, other refusals the notice box 0x77423.
- The tremble of fighters is seeded with the DOS clock (0x129FE4; German 0x129FD4): poke `31 C0 C3` there for recordings
  and start the replay at a fitting tick modulo 24. German addresses are 0..0x1C lower, not by a constant.
- Hypothesis: a waiting player's lit tab is drawn after the flip (pages read at the flip do not have it).

### Battles with monsters, raiders, cloaked ships and defended planets (#252, 2026-12-23, German 1.31; addresses 1.31)

*Verified* by recordings unless marked; `docs/re/tactical-animations.md`.

- Cloaked enemy ship under the pointer (#470, 1.31 EN, cloak byte +0x40 set to 0, 1 and 4): pointer picture, target window and lit weapon lines are the same
  as for a visible one, and SCAN (data window opened in state 4 only) shows all its data. State 4 changes only the map: thin outlines in the player's own turn.
- A monster that takes a ship opens a message box (0x29790, message 0x4C + the ship's name). Its turn goes on after CLOSE and ends with one more picture (word 0x19194C).
- Fighters of side 8 are entries 64..79 of the fighter archive, first type only (0x4a263..0x4a338).
- Monster bars: both whole, then the lost ends of the lower one, then of the upper one.
- Missile warning in the radar's place only if word 0x1918da = 1 and the current ship belongs to a human player (0x2fd2e).
- Stored screen (0x124d41): start of every picture of a volley, of the numbers of a hit and of a turn step on the spot. Word 0x191904 (stacks aimed at the ship left out) is only set for a flight's still picture.
- Palette 144..175 keeps the colours of the last beams for all later pictures.
- Web damage at the start of a round (0x4a5ce): four facings together, numbers for nine pictures, no shield light, then the dead check, then web - 5.
- A stack loses its destroyed units in the picture after the beam's hit (0xa8f5d).
- A stack can reach a ship while it turns on the spot: the hit is shown with the ship drawn apart.
- Teleporter: a target cell outside the view moves the view first and that is one picture.
- Beams at a planet end at the shield size of slot 0's hull class (63 pixels), not of the drawn shield (0xa6eae, 0xa96d2). The planet is drawn lightened below the shield (0xa9e69).
- A second blast from a ship the first one destroyed is drawn over the first one's map.
- An empty weapon slot leaves its line of the list free (0x2e96f), also for clicks.
- After the current ship's or planet's defence fire the lists are drawn again on the page behind (word 0x1918f4).
- Fighters that attack: their pictures go by the tick after the map's (0x2f4ee counts it up before 0x3dbd1 draws them).
- Clipped sprite draw 0x1489f4: a run of pixels that starts in the last column is not drawn. The remake's `render::draw_sprite` has the rule for run-coded sprites, not for unpacked ones (stacks): there it is in `put_unit`.
- Bombs: 0x33f60 (flight, explosion, number), beam 0xad7f5 for special 0x23 (*static*).
- Shield light: mask values 29, 31, 143 index behind the 16 tables at 0x17c5e8: undefined memory, a few pixels in up to six pictures of a flash.
- A roaming monster must be on its way (state 1, star 500) for its battle to start. Side 13 could not be recorded that way.
- Scanners: nothing in the battle's drawing asks for one (it only reads the cloak state, byte 0x40); they count on the galaxy map (0x5d953). *Static.*
- The extra star has a planet picture though it has no colony: `CMBTPLNT.LBX` 60 (map), 61 (portrait), 62 (palette), loaded at 0x4a8d3; elsewhere slot 0 is removed when there is no colony (0x4aa1a). *Verified.*
- Palette 144..175 starts black if a fleet's ship carries weapon 0x25 or 0x26 or the colony has the building of byte +0x160 (0x48457, 0x3a142, 0x48887, 0x489c8). *Verified* but for weapon 0x26.
- Making a battle there from a save: ships in orbit at star number = star count (36 here); no question is asked, TURN and three clicks lead to the battle.

For a player:

- **Guard monsters** act like a ship of their own side. One kind can take over a ship that has no marines left: a message names the ship, and from then on it fights against you (verified). Keep marines on board.
- **The raiders of side 8** launch interceptors like an empire does; they fight until one side is gone (verified).
- **Webs** go on hurting a ship at the start of every round, on all four shield sides at once; the damage falls by 5 each round (verified). Strong shields take most of it.
- **Cloaked ships** get visible when they fire and hide again at the end of their side's turn (verified). A scanner does not help inside a battle (read in the code), it only finds ships on the galaxy map.
- **Bombs** only work next to the planet (one cell), with a transporter from up to four cells (read in the code). The number that rises is the damage of the whole salvo (verified).
- **A planet's defences:** when its missile bases, batteries or fighters are shot down, their weapons vanish from its list and the free lines stay empty (verified).
- **Fighters** can reach a ship while it still turns, so a turn does not shake them off (verified).

### Tactical battle for a player (verified 2026-12-22)

- Retreat: works at the start of the ship's next turn; it turns to its own side's edge and jumps out. Enemy defensive
  fire can hit it meanwhile. If that breaks its drive, the ship still leaves the map but is gone after the battle (o): retreat early. The computer retreats its last ships too; the battle ends when they are gone.
- BOARD without a transporter: the target must be next to you and unable to move, otherwise a red box says why. BOARD
  stays lit for the next target. The centre of the pointer's picture counts, not its tip; an empty cell does nothing.
- With a transporter ships can be raided from further away; a raid by the computer shows a report that waits for you.
- With AUTO on the radar can show a ship that has just flown twice until its next step; the pulsing dot is right. The lit
  tab may belong to the ship before for one picture when the sides change.

More for a player (#648, #650, #652, #655, 2026-12-24; (o) = the original's code in an emulator, else seen in the running game with changed ship values):

- Repairs in a battle do not bring back destroyed weapons, special systems or a shield whose generator was destroyed; the complete repair afterwards leaves out lost weapons (o).
- A ship out of sight cannot be shot at, but it can be boarded if it stands still. A frozen ship can be boarded too.
- Several trap weapons in one slot are all used up on one ship. Separate slots can be switched off one by one.
- Start fighters from the right side of the target: over one free square they strike at once, from the left they need another turn.
- Four fighters fill a bay: losing one of twelve costs a whole bay (o). Pilot and weapon officers help fighters to hit, the officer for more damage does not (o).
- The field against missiles stops half of single missiles but only a third of large salvos (o).
- The minefield does 160 to 560 points in blows of 20, each reduced by the shield (o). In automatic battles it can win for a defender who has nothing left (o).
- A ship that flies past from far away is hardly hit: the enemy aims as if it still stood where its move began (o).
- Key Z changes the battle: exploding ships do no harm then (the mode was set in memory, the key was not pressed).
- In the bombing question bombs count half and fighters nothing; missiles and beams count fully (o).
- Do not order a small ship to retreat from the leftmost column of the map: the game freezes. One column further right it leaves.
- A ship captured while its missiles still fly can freeze the battle, when a ship of its old side that can shoot missiles down with rockets is on AUTO or belongs to the computer.
- With beams that hold ships in a battle AUTO can crash the game: a ship that holds or is held flies out over the top of the picture. Flights you click yourself are safe (o).
- A race that travels faster by nature can build warships before it knows a drive. They cannot move in a battle, and if one defends and survives, the game freezes at the end.
- Repair a ship with a broken device before its next battle: hits are booked on the wrong device there (o). Repairs happen only at a star with a colony of yours.
- One torpedo (weapon 40) does nothing when you bomb a colony (o). Calculated battles teach your crews and leaders nothing (o).
- Two people at one computer: do not turn a ship on the spot while boarding shuttles are close. If they take it then, the game hangs (o). Fly instead.
- A computer empire can prepare an attack while your treaties still stand. It declares war one turn before its fleet arrives; then its leader says why and the battle follows. Nothing can be answered (verified).
- Shuttles with marines cannot be sent against monsters and guardians (o). Two exploding ships do not set each other off again and again (o).

### What batch 157 added (2026-12-28 and 29, English 1.31 unless named)

*verified* = seen in the running original or run with its own routines; *read* = read in the program only; *model* = worked out with a model of its rules.

- **What nobody had compared, third part** (#2102, *verified*): twelve journeys of colonists, refused or allowed ([`docs/re/colonies-list.md`](../docs/re/colonies-list.md)); the
  records of ships chosen in the build list, and what lies under a resting pointer ([`docs/re/build-screen.md`](../docs/re/build-screen.md)); the messages 0x01 to 0x7C of the empires with the
  replies to every request ([`docs/re/diplomacy-audience.md`](../docs/re/diplomacy-audience.md)); sounds and the front line of a ground combat
  ([`docs/re/game-audio.md`](../docs/re/game-audio.md), [`docs/re/ground-combat-screen.md`](../docs/re/ground-combat-screen.md)); texts that are too long in French, Italian and Spanish.
- **Hall of fame** (#2180, *verified*): the file is written when the message over the score page is closed, not before ([`docs/re/hall-of-fame.md`](../docs/re/hall-of-fame.md)).
- **Guardian and monsters** (#2111, #2113, *verified* for computed battles, a battle by hand *read*): after 50 rounds the prize of the guardian comes although it is still there, and a wandering monster
  counts as beaten ([`docs/re/original-bugs.md`](../docs/re/original-bugs.md) R210 and 148).
- **Invaders** (#2116, *model*): in very long games no wave comes for some 2,700 to 3,800 turns (R211).
- **Research** (#2088, #2089, *read*): stored designs keep their old price after some research (R198); the chance of a breakthrough is kept in 32 bits (R197).

For a player:

- A fleet that still has one ship after the 50 rounds has "beaten" the guardian and gets its ship, its officer and the technologies (computed battle *verified*, by hand *read*).
- Your score is in the hall of fame only after you have closed the message on the score page. End the game before that and the line is missing; the automatic save from before the end is still
  there, so end that turn again (*verified*).
- After a level of a repeatable field your saved designs cost the old price until you learn another technology; saving the design again gives the new price (*read*).
- Five freighters for each settler, at most 25 settlers on their way. When the freighters suffice for some of them only, those go. Nobody leaves a colony that is blockaded, closed by an event or has the plague;
  people may travel to one (*verified*).
- A star can send every new ship to another star by itself; a click on the same star twice ends it, F5 on the fleets screen gives all such stars one new goal. A goal out of range keeps the ship at
  home (*verified*).
- Your last colony at a star goes to another empire: the leader in service there dies for good, and nothing says so (*read*). A second colony or an outpost at the star keeps the leader; one still on the way lives.
- A colony whose build list runs empty makes trade goods in the same turn (*verified* for one turn). Computer empires come to live on it: in our own games with the original's rules a third of their booked
  money at turn 200, 62 percent at turn 300 (measured in OpenMOO2, not in the original).

### What batch 158 added (2026-12-29, English 1.31)

*oracle* = the original's own routines run by our tools; *read* = read in the program only. Nothing of this was watched in the running original.

- **Spies of the computer empires** (#2215, *oracle*): the weight of a target is cut to 32 bits without a sign, so a spy defence above 100 draws nearly all of them
  ([`docs/re/original-bugs.md`](../docs/re/original-bugs.md) Q38, [`docs/re/espionage.md`](../docs/re/espionage.md)).
- **Spies in a debt** (#2216, *oracle*): 0xEDCBF takes the empire's record, not its number, and dismisses one spy for each BC that is missing, empires from 0 up, the pool at home at its own place in that order.
  They do not come home, and no message is written ([`docs/re/economy.md`](../docs/re/economy.md)).
- **Damage sums of the battle plans** (#2034, *oracle*, captured battles with changed ships): signed 16-bit words, so a volley of 32,768 to 65,535 damage counts as less than none (Q39,
  [`docs/re/tactical-ai.md`](../docs/re/tactical-ai.md) "Widths").
- **The previous target of a ship** (#2299, *oracle*): it counts ten times, but at most 60,000 (0x2ACF9). Above that worth the factor lowers it, and a ship of about 11,000 damage a volley changes between two equal targets.
- **Bought item at a production blackout** (#2204, *hypothesis*, read only): it reads 1 turn, though nothing is built in that turn (R152).
- **Fleet box at an unexplored star** (#2232, *read*): the line names the star without asking whether you have been there ([`docs/re/fleet-panel.md`](../docs/re/fleet-panel.md)).

For a player:

- A spy defence up to 100 keeps computer spies away, but only with at least one spy at home. In the original stop at 100: above it nearly all of them come to you (*oracle*). It takes both race picks for spies,
  all five technologies, a strict government and a good leader to get there.
- In a debt every missing BC costs a spy for good, after the ships and buildings with upkeep and before the last warships and the leaders. Nothing tells you (*oracle*).
- Only the largest hull at the very end of a game does more than 32,767 damage in one volley: 84 shuttle bays, or the best missiles in their fourfold form after several levels of the last missile field
  (calculated from the design rules). The computer players do not flee from it, and your own ships on AUTO choose badly with it (*oracle* for the routines, not played).

### What batch 159 added (2026-12-29, English 1.31 unless named)

*verified* = seen in the running original; *oracle* = the original's own routines run by our tools; *read* = read in the program only.

- **Repeat behind the entry that settles another planet of the star** (#2282, *verified* with one free planet, *oracle* with up to two): it builds one and ends. What stood here before was wrong
  ([`docs/re/original-bugs.md`](../docs/re/original-bugs.md) R242, [`docs/re/economy.md`](../docs/re/economy.md)).
- **A leader's offer and the zoomed map** (#2277, *verified*): the number of a colony is taken for that of a planet ([`docs/re/leaders-screen.md`](../docs/re/leaders-screen.md)).
- **New ships that leave by themselves** (0xFE793, #2265, *oracle*, five saves): the routine asks for the owner and the mark "new this turn" (+0x80), not for the builder (+0x5D). The write-back of a battle leaves the mark alone
  (*read*; R240).
- **A conquered colony** (0xECBF7, #2266, *oracle*, 15 colonies): the queue and the progress (+0x125) are cleared, bought production (+0x12C) stays (R241).
- **Turns of foreign fleets** (0x10041C, #2263, *read*): counted again when building 45 is finished or lost and when the colony changes its owner, not when the colony is destroyed (R220). The number (ship +0x6D) moves no ship: the flight
  goes by place and speed. Computer empires, the search for battles and one event read it.
- **The memory of a person's answers** (+0x827, #2278, #2281, *oracle*; put together by reading): it counts in the price of an exchange, in how soon an empire comes with a wish, in its angry reply and in the council, there against the
  person. One answer can move it by several steps, by character. Between computer empires it never moves. In an exchange an empire asks for, only the first line of its list counts as a yes (R230, R232).
- **Ancient artifacts** (#2279, *oracle*): of two technologies the report leaves the only one that is new out; the empire must know nearly everything for that (R231).
- **The previous target of a ship** (#2299, *oracle*): row Q40. The target of the whole fleet (0x193540) is only ever written with -1, so its own bonus never acts (*read*).
- **Colony screen** (*hypothesis*, read only): with a surplus of 129 to 256 the icon rows draw the whole output and the surplus once more (V209); the system list keeps the old climate of an outpost after a planet was built there (V210).
- **Names for ships** (#2315, read in the data of every installed language, 1.31, 1.40b23 and 1.50): 672 places of 16 bytes, no name longer than 15 letters, one ends in a blank. The original stores it without the blank.

For a player:

- For several planets at a star put the settling building into the queue several times, once for each free planet: Repeat builds only one (*verified*).
- Repeat works behind the building for a milder climate and behind the one that makes a planet out of asteroids or a gas giant, until nothing is left to change; any other building is built once (*oracle*).
- When a leader offers to join and the zoomed map jumps to a star, that is no hint: the game mixes up two numbers (*verified*).
- A destination for new ships also counts for an enemy ship you capture in the turn it was built: it leaves by itself, perhaps damaged and alone (*oracle* for the sending, *read* for the mark).
- Bought production outlives the bought item: the next item gets it, and when the colony is conquered first, the conqueror. So do not sell the yard of a border colony in the turn you bought a ship there (*oracle*).
- When an empire asks for an exchange, take the first line of its list if you want the yes to count. Many yes make your own exchanges with it cheaper and its wishes rarer, but cost its vote in the council; an ally votes for you
  whatever it remembers, unless it also leans to the other candidate: then it abstains (*oracle*, not watched in a played game).
- A certain building of a colony slows the ships of others within 3 parsecs to one parsec a turn. Of two fleets sent one after the other the first can take that colony, and the second flies the rest at full speed (*read*).

### What batch 160 added (2026-12-29, English 1.31)

*verified* = seen in the running original (saves and pictures compared); *read* = read in the program or its data only.

- **A function key at the council's question about the ruling** (#2310, *verified*) is no answer. The chamber closes, nobody has won, nobody joins the ruler, it is never asked again, and the next meeting comes
  25 turns later. `session` (0x1920E2, in a save 0x32840) stays at 3 when another empire was elected: from the next turn on every pair of empires is put at total war each turn, allies too, until that meeting; the wars stay after it. It stays at 2 when the
  human was: nothing more happens ([`docs/re/council-screens.md`](../docs/re/council-screens.md) section 6).
- **Ships of a build list** (#2128, *verified*, 53 prepared saves): a new ship takes the lowest free record of the empire at the click and gives it back when it is taken out; a ship that was in the list before
  frees its record at OK only, and BUY makes the whole list count as "before". With Tactical Combat off every click uses up a number in the names, also after a removal or CANCEL. A record behind the count of ships
  (0x21F56 in a save) raises that count for good ([`docs/re/build-screen.md`](../docs/re/build-screen.md)).
- **A ship behind a moved pair** (an item and its repeat marker) falls out of the list and keeps its record in no list, one ship less for the empire; a refit there stays under refit with its officer aboard (*verified*).
- **A refit taken out of the list** (#1259, *verified*): the officer who stayed aboard is forgotten and paid on; after CANCEL he is free (R136).
- **After the notice about a refused ship** the original goes on as if it had been added: the picked line is put down, and behind "no yard" REPEAT BUILD leaves its marker alone. Only the notice about the largest
  hull class leaves both as they were. The line of that class is dim without a yard (*verified*).
- **News studio** (#2407, *verified*): it goes round without an end. Its header and that of the council chamber name the last picture as the one to go on with; with flag 0x20 that means from the beginning (*read* for the chamber).
- **Star names in the words of an empire** (#2292, *read* in the five languages): only the messages 0x17, 0x20, 0x2B, 0x34, 0x3D, 0x50, 0x92 and 0x97 name the star of relation slot +0x67F.
- **The smallest font** (#2149, *read* in the font files, corrected 2026-12-31): font 0 has pictures without a meaning on most codes from 0x7F to 0xFE, 21 to 24 of them are empty; fonts 1 to 5 have none there ([`docs/re/formats/lbx-fonts.md`](../docs/re/formats/lbx-fonts.md)).

For a player:

- Leaving the council with a function key at "accept the ruling?" does not end the game. After another empire's election everybody is at war with everybody, but the others have not joined into one empire as after a "no"
  (*verified*); that this is easier is a *hypothesis*.
- No room for another ship: take one out of the build list, press OK and open the list again (*verified*).
- Do not move a repeated item with a ship right behind it: the ship is gone, and so is its place (*verified*).
- Send a leader to the pool before the ship is refitted: taking the refit out of the list costs the ship, and the leader is paid for nothing (*verified*).

### What batch 161 added (2026-12-29, English 1.31 unless named)

*verified* = seen in the running original; *read* = read in the program only.

- **Clicks and keys** (#2437, #2473, *verified* on every window looked at): a click counts when the button is let go, for the field under the pointer then; only ships of a fleet are marked at the press. While the button is held on a
  field keys wait; the click counts first, then the keys in their order, each in the window open then ([`docs/re/input-fields.md`](../docs/re/input-fields.md)). A film ends at the press, and a button held on longer than about a third of a
  second clicks in the window behind it.
- **After a turn the map behind the windows is not quite the new one** (#1780, *verified*, seven turns of played games): owners of stars and foreign fleets are noted near the end of the turn's
  calculation, before contacts and research, and again only when the last window has closed. So an empire met in this turn, the reach of a new scanner and the view of a leader who knows the galaxy show on the free map only
  ([`docs/re/galaxy-map.md`](../docs/re/galaxy-map.md)).
- **A leader's offer after a turn** (#2349, *verified*): on the two easiest levels the box waits with its answer; from Average on (0xC7ADA, difficulty byte 0x191CB0 not below 2) it closes at once.
- **Audiences** (#2406, *verified*): entrance, statement, greeting, reply, refusal and the room of the invaders go on when the left button is let go; the click that ends a greeting never answers the request. The scene of a finished research
  field goes on at the press.
- **Build screen** (#2346 to #2348, *verified*, 18 cases): the panel of the largest hull class shows the design in the sixth slot, also a colony, outpost or transport ship put there by a click; a repeat marker has a panel of its own (0xB3466); a box that a
  key opens stands over a panel about the first item of the list ([`docs/re/build-screen.md`](../docs/re/build-screen.md)).
- **Names of support ships** (#2423, *verified* in five languages): from tables of the program (0x174FEE, 0x17510E, 0x17504E, 16 bytes for each language), not from the technologies.
- **Lines between two rows** (#2424, *verified*): in the job columns of the colonies list the line belongs to the lower row; where two fields of the reference share one, the first counts.
- **Words of an ambassador** (#2398, #2399, *verified*): an empire that joins its ally's war may name the wrong enemy, because the enemy's number is written at the ally's place (R250); a refusal over ships in a system names the first star of the map
  after any later event between the two, because every event writes that word (+0x67F, R251).
- **Peace after a refused election of one's own** (#2402, *verified*): an enemy can still come and offer it. Each battle between the two sets the attacker's count of the war (+0x717) back to 0, so whoever attacks every turn never offers peace.
- **Battles in a network game** (#2352, *hypothesis*, read; no network game was run): each computer shows only the fights its person takes part in, the host's too.

For a player:

- Pressed the wrong star, planet or colonist? Move away and let go (*verified*). Click a film away with a short click, or you press HIRE in the window behind it (*verified*).
- Point at the line of the largest ship on the build screen before you click a colony, outpost or transport ship: afterwards that line builds a second one of those (*verified*, Tactical Combat off).
- BUY pays for the first item of the list, whatever line you point at (*verified*).
- "No room" in a full build list hides every other reason; take one item out to learn whether a yard is missing, too (*verified*).
- Whoever has complained about your colonies near its own keeps refusing treaties for that reason; the system it names is often wrong (*verified*).

### What batch 162 added (2026-12-30, English 1.31, headless)

*verified* = seen in the running original; *read* = read in the files only.

- **The clock at the pointer** (#2477, *verified*): one counter for the whole run of the program (0x194324, 0 to 15), one step for each use, another picture with every fourth. It stands over turns that start by themselves and while a
  save is read or written, there only when the mouse moves meanwhile. A turn ended with TURN keeps the hand, however long it takes ([`docs/re/mouse-pointer.md`](../docs/re/mouse-pointer.md) "The clock").
- **More about clicks and keys** (#2437, #2473, *verified*; the rule itself stands under batch 161): the right button counts at its release, too, and closes notices, the help and the command summary; only the help of a button opens at the press.
  The middle button does nothing. A key waits only while the held button is over a field at that moment; on the frame of the map and in the gaps of some windows it counts at once.
- **A second click over a film** (*verified*, 80 trials of 2026-12-30, #2486): the window behind a film ended with the left button stands 0.27 s after the press (median; 0.22 to 0.56 s). A second press of either button counts when it goes down at most about 0.07 s before that, an earlier one is
  lost. One click held for up to 0.35 s never counts, one held for 0.8 s did. After the right button the window stood after about 0.2 s (few tries) ([`docs/re/input-fields.md`](../docs/re/input-fields.md)).
- **Help boxes of the new game screen** (#2456, *verified*): the box of each of the three switches shows the switch's picture, and two of the three titles need two lines because of it. In the English help archive 119 records name a picture (*read*).
- **Spanish help, older file** (#2447, *read*): one record has the code 0xA4 inside two words, for which the font has no picture; the newer file does not.

For a player:

- The pointer does not change while a turn you ended yourself is worked out; that is no fault (*verified*).
- With "wait after every turn" off a key or a click stops the row of quiet turns (*verified*).
- Click once to end a film: a second click counts in the window behind it from about 0.2 s after the first on and can hire a leader before the offer can be read (*verified*, 80 trials).

### What batches 163 to 166 added (2026-12-30 and 31, English 1.31 unless named)

*verified* = seen in the running original, *oracle* = made by its own routines, *read* = read in the program or its data only.

- **A plan of revenge is mostly forgotten** (#2583, *oracle*): the answer of a provoked computer empire writes its plan (0x4F59B, step 44) but starts no wait (+0x816), and step 9 of the next turn (0x53EDB) drops every plan without one, before a fleet could leave
  ([`docs/re/original-bugs.md`](../docs/re/original-bugs.md) Q42).
- **A computer fleet without bombs never attacks a colony** (#2583, *read*, 0xE79E9): it wants more bombs than the ground defence, so 0 against 0 is no attack either ([`docs/re/combat.md`](../docs/re/combat.md)).
- **An event stays with the empire it began with** (#2125, *oracle*, 400 conquests): plague, comet and population boom name the loser of a conquered colony, and he, not the new owner, counts as having a bad event (Q41, [`docs/re/events.md`](../docs/re/events.md)).
- **Two people at one computer, demand of a system** (#2068, *verified*): the one who is asked sees the map of the stars with the star's name, its colonists and planets. Yes writes only the star's +0x68, no writes nothing there ([`docs/re/hotseat.md`](../docs/re/hotseat.md)).
- **Custom race with several people** (#2634, *verified*): Escape at the choice of the picture changes the screen in one step, without a fade ([`docs/re/new-game.md`](../docs/re/new-game.md)).
- **Design data in the REFIT boxes and on the build screen** (#1871, *verified*, English, German, Spanish): a paragraph that is too high for its box gets the smallest font; the gaps between letters are not narrowed there, because the printer of formatted texts reads them from the font
  ([`docs/re/build-screen.md`](../docs/re/build-screen.md)). The ship window has no limit of width ([`docs/re/ship-window.md`](../docs/re/ship-window.md)).
- **Help box higher than the screen** (#2481, *verified*, French): nothing shortens it, the heading and CLOSE are cut ([`docs/re/help-areas.md`](../docs/re/help-areas.md)).
- **Answers in an audience** (#2659, *read* in five languages): of the messages 0x82 to 0xAF only 0x92 and 0x97 name a star; no refusal names a treaty, a third empire or a building ([`docs/re/diplomacy-audience.md`](../docs/re/diplomacy-audience.md)).
- **Text tables** differ in length from edition to edition (#2504, *read*); help pages 630 to 642 are the 13 races, and headings are not always the names used elsewhere (#2674, #2767, *read*; [`docs/re/formats/lbx-text.md`](../docs/re/formats/lbx-text.md)).
- **Pointer pictures** (#2506, *read*): of the 13 palette entries only number 2 has empty pictures for the clock ([`docs/re/mouse-pointer.md`](../docs/re/mouse-pointer.md)).
- **Battle panel** (#2616, *verified*): the black line above it and the black corners are painted into its picture ([`docs/re/tactical-combat-screen.md`](../docs/re/tactical-combat-screen.md)).

For a player:

- Provoking a computer empire is safer than it looks: it plans a secret attack at once but mostly forgets it a turn later (*oracle*).
- Whoever loses a colony with a plague or a comet is spared by other disasters until that event is over (*oracle*).

### What batches 167 to 169 added (2026-12-31 and 2027-01-01, English 1.31)

*verified* = seen in the running original, *oracle* = made by its own routines, *read* = read in the program, its data or our port of it.

- **Keys while a window closes** (#2603, *verified*, each trial once): none is lost, each counts for the window that stands afterwards ([`docs/re/input-fields.md`](../docs/re/input-fields.md)).
- **Technology pictures** (#2811, *read*): of the 30 frames of a turn only 0 to 8 are disturbed ([`docs/re/breakthrough-scene.md`](../docs/re/breakthrough-scene.md)).
- **Planet globes, race portraits, double colours** (#2809 to #2814, *read*): [`docs/re/formats/lbx-images.md`](../docs/re/formats/lbx-images.md), [`lbx-palettes.md`](../docs/re/formats/lbx-palettes.md).
- **Planet shield and burning web** (#2641, *read* in the pictures): how their light moves from picture to picture ([`docs/re/tactical-animations.md`](../docs/re/tactical-animations.md)).
- **ZOOM words of the map** (#2626, *read*): part of the frame picture only ([`docs/re/galaxy-map.md`](../docs/re/galaxy-map.md)).
- **Outposts** count for the council's half of the stars like colonies (#2817, *read*; [`docs/re/council.md`](../docs/re/council.md) section 2).
- **A declared total war** does not close the talks for ever: the views still recover each turn (#2817, *read*, [`docs/re/diplomacy.md`](../docs/re/diplomacy.md)).
- **After a battle** (#2817, *read*): the loser's ships stay only with a colony or outpost left; officers of lost ships escape with technology 179 ([`docs/re/combat.md`](../docs/re/combat.md) 8 and 9).
- **Contact** is tested like supply, so a black hole cuts it off (#227, *read*; [`docs/re/fleet-movement.md`](../docs/re/fleet-movement.md)).

For a player:

- The original remembers what you type while a window closes: GAME, RETURN and a quick P open the planets list, a quick T ends the turn (*verified*).
- Outposts bring the council earlier (*read*).
- In a total war on the two hardest levels the empire never offers peace; after at most eleven turns you can ask for it yourself (*read*).

### What batch 156 added (2026-12-28, English 1.31)

*verified* = seen in the running original; *read* = read in the program only.

- **Documents against Classic** (#2043, *verified*): the closing click of a box belongs to the box; which planet a star's box takes a click for; the
  release counts at the choice of a planet and of a kind of game; volume bars; F1 to F10 over the map's boxes; answers between two people
  ([`docs/re/input-fields.md`](../docs/re/input-fields.md), [`docs/re/star-system-popup.md`](../docs/re/star-system-popup.md),
  [`docs/re/hotseat.md`](../docs/re/hotseat.md)).
- **Settlers, simple battles, council** (#2044, *verified*): every answer about settlers forgets the planets of both waiting ships
  ([`docs/re/colonise-question.md`](../docs/re/colonise-question.md)); with Tactical Combat off a ship item copies the sixth design slot at the click; a
  refusal in the council draws no random number.
- **Recorded games** (#2049, *verified*): the colonies list always leaves the same stack bytes for the computer's defence planner
  ([`docs/re/colonies-list.md`](../docs/re/colonies-list.md)).
- **Saves** (#1822): a save can hold each of the four map sizes with each of the four map scales ([`docs/re/formats/save.md`](../docs/re/formats/save.md)).

### What batch 155 added (2026-12-28, English 1.31)

- **Recorded games** (#1934, *verified*): while the build screen is open the game's random generator is put aside and one of its own runs, begun
  from the number of the colony shown before; with Tactical Combat off the largest design depends on it
  ([`docs/re/build-screen.md`](../docs/re/build-screen.md)). Stack bytes left by the colonies list decide whether a computer empire's defenders
  stay ([`docs/re/colonies-list.md`](../docs/re/colonies-list.md)).
- **Input** (#1934, #1975 to #1977, *verified*): a dead key in a box comes from what an older box left in the table of fields
  ([`docs/re/input-fields.md`](../docs/re/input-fields.md)); fields and sounds of the fleets, leaders, settings, ship design and battle screens
  ([`docs/re/game-audio.md`](../docs/re/game-audio.md)).
- **Smaller points** (#1934, *verified*): a refused peace of the short talk menu costs 10 points; an exchange offer lists eight technologies a
  page; the player's bombs fall three to four a second and CANCEL keeps back the rest.
- **Turn** (#1994): an empire that loses its last colony after the battles plays on for one turn (**hypothesis**, from the order of the steps,
  [`docs/re/turn-sequence.md`](../docs/re/turn-sequence.md)).

### What batches 151 to 154 added (2026-12-27 and 28, English 1.31)

*verified* = seen in the running original; *oracle* = the original's own routines run by our tools; *static* = read in the program only.

- **Sounds of input** (#1827, *verified*): a button counts and sounds at the release, for the field under the pointer then; pulled away, nothing happens. A key that presses a field sounds as that field; Enter as the field under the pointer
  ([`docs/re/game-audio.md`](../docs/re/game-audio.md)).
- **Pointer** (*verified* for most screens): each screen's palette load also sets the pointer's picture ([`docs/re/mouse-pointer.md`](../docs/re/mouse-pointer.md)).
- **Arrival of a colony ship** (*verified*): the choice of the planet takes over the arrival report and tells the find itself. The colonies list comes back with its first line lit. While the box about departing settlers is open, income,
  freighters and research show the old figures. Fleet lines are not drawn behind the turn summary and the battle windows.
- **Hall of fame** (*verified*): a right click on the table does nothing.
- **Queue with endless items** (#1827, *verified*): OK asks whether something stands behind over the whole queue, so one YES can take the last endless item too.
- **Victim of a random event** (*oracle*): the weight, the square of an empire's lead in people, is cut to 16 bits; an empire 256 people ahead of the smallest is never drawn. The invaders' choice has the same arithmetic (*static*).
- **Computer players' plans** (#1725, *oracle* unless marked): a ship's strength is read as a signed 16-bit word (above 32767 it counts negative); the spy plan loses groups (64 spies on one target become 1); from the third difficulty level a
  beam may get a heavy mount the player could not build with it; a captured shield better than its owner knows counts 10 percent less a level. *Static:* ships in the yards count with strength 0; colony ship orders end 50 colonies behind the largest empire.
- **Diplomacy** (#1709, *oracle*; rows in [`docs/re/original-bugs.md`](../docs/re/original-bugs.md)): with several people everybody is offered what was built for the last one; a demand is handed over without a look at the giver; a request is carried out
  whatever the treaties are by then; pact and trust counters run over; the gift menu offers a tribute also in a war. Ending an alliance *raises* the breaker's standing by 40 (#1558; the rule *oracle*, that it is a mistake is a hypothesis).
- **Battles by hand** (#1518, *oracle*; details 2.5a of `original-bugs.md`): without ship initiative a click on an own ship out of turn while nobody is done can lead the turn order outside its memory; a captured ship fires at once; one ship can board
  again after WAIT; with ship initiative T leaves the last ship of the round; fighters aimed at missile stack k follow ship k when it moves.
- **Our saves** (#1827, *verified*, five saves of turn 20 to 200): the running original loads the remake's Classic saves and goes on as from its own.
- **Versions** (#1779, #1799, with our program on our copies): one seed gives one galaxy with the data of every version that can start a game. 1.1 without the official patch cannot be played (eight archives of 1.31 are missing); the cut-down 1.2 copy
  cannot show its main menu even when patched.
- **Languages** (#1565, #1689): 63 routines ask the language byte 0x191CAE (*static*, French program). The Italian program calls the smallest galaxy "medium" in the options of a new game (*verified*). The smallest Spanish font has no picture for the
  accented o (*verified* in the file). The German program paints ACCEPT, CANCEL, OK, TURN and the other buttons of the game's screens in English (seen on the remake's pictures of the German data). The Polish text file holds English.
  `CONFIRM.LBX` (the question box) and `MAINMENU.LBX` are the same file in the English, German, French, Spanish and Italian 1.31 (hashes of the installed
  copies compared 2027-01-01), so the words on their buttons, YES and NO among them, are English in each of them (not seen in a running original of another language).
- **Homes without food nearby** (#1693, counted with our generator, not seen in the original): about 9 to 12 of 100 homes have no free planet with food within 6 parsecs, because the start's check also counts asteroids and gas giants.

## Project state (2026-12-16)

Phases and milestones: [`docs/roadmap/README.md`](../docs/roadmap/README.md) (state of 2026-12-16; first playable = end a
turn from the map, #174, done in a first version). The project website is live at <https://kejoat.github.io/open-moo2/>
(Astro Starlight, EN/DE, `website/`, plan #64; deployed by `.github/workflows/pages.yml` on pushes to `main` that touch
`website/`). CI: pushes that change only documentation or `website/` start no CI run (but documents that tests of the game read do,
`scripts/ci/tested_documents.txt`, #2508); the pages workflow
runs the game-data guard itself.

## Random numbers

Spec: [`docs/re/rng.md`](../docs/re/rng.md), own reimplementation `tools/moo2rng.py`. *Verified 2026-12-13 in the
running game (headless DOSBox, exact English 1.31 install): the first 2000 calls of a new game matched the
reimplementation; the only 3 differences were the game's own reseeds.*

- One 32-bit linear congruential generator: state = state * 0x41C64E6D + 0x3039 (mod 2^32).
- `rnd(n)` returns 1..n with rejection sampling: it steps again while the state falls into the incomplete top bucket,
  then divides; `n = 0` faults in the original (divide error before the test; our ports return 1 instead, *verified in the routine oracle 2026-12-13*, #46). 528 call sites in 191 functions.
- Seeding: at program start from the clock (unless a start option at data 0x18B27C is set); a new game stores the state
  as the galaxy seed (data 0x191CB6) and reseeds from it later. State at data 0x1B1E34 (DOSBox linear 0x3CFE34).
  A load brings the saved state back (0x257), so the same orders give the same turn. The start option makes the next new game use exactly that seed. Not yet
  checked: very large `n`.
- **C++ port** (#35): `src/sim/include/openmoo2/sim/rng.hpp`; recorder `tools/rng_record.py` (hooks `rnd` and
  `srand`). *Verified 2026-12-13:* a new game up to the home-star name prompt made 11,997 `rnd` calls (mostly
  `rnd(829)` for the galaxy) and 3 `srand` calls with the galaxy seed; the port reproduced 11,996 of 11,997 (the first
  only syncs the start state). No rejection occurred in that run (rejection and n = 0: unit tests only).

## Launch chain, rules, memory map

Empty until the next RE sessions. Generic method: skill `dos-game-re`.
