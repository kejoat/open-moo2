# Savegames (`SAVEn.GAM`): layout according to third-party tools

Status 2026-12-13, refs #17 and #36. The layout below started as a third-party claim; on 2026-12-13 the turn
comparison harness ([`original/tools/turncmp`](../../../original/tools/turncmp/README.md)) checked it against real
1.31 saves (English install, headless DOSBox, saves written by the game itself). **The result of each claim is marked
*verified* (with the section "Verified 2026-12-13" below) or stays *hypothesis*.** Sources, licences and credit lines:
[`community-tools.md`](../community-tools.md) section 5. Own wording; offsets are facts, no code is copied.

## Sources and what they give

- **Savegame editor of the site sohryuasuka.de** (author Dennis [Merediana] Preuss, Windows binaries only, versions
  0.01 of 1999-10-24 up to 0.68 of 2026-01-22, 0.65+ for 1.31 and 1.50, 0.68 for saves of 1.50.25 and later): the
  page lists features only (star systems, colonies, ships, diplomacy and more). **No layout, no offsets, no source**;
  the binaries were not downloaded. Gives one fact: save formats differ between the 1.31 and the 1.50 line (a 1.50.25
  change needed a new editor), so version differences exist (hypothesis, details unknown).
- **TomFinley-scratch/MoO2** (GitHub, Python 2 script `moo2.py` + notes file `moo-notes.txt`, last push 2015-01-11, no
  licence file): the only source with offsets. It names the save by the pattern `SAVE<n>.GAM` inside the game's
  `ORION2` folder (the script's default is slot 4). Which game version it was written for is not stated (1.31 is
  likely, hypothesis).
- The `liblbx`/`lbx-tool` repos of MarcoKull do not touch saves.

## Layout claimed by the script (all offsets from file start, little-endian)

| Region | Start | Element size | Count | End (computed by us) | Notes |
|---|---|---|---|---|---|
| Header and unknown data | 0 | | | 0x25D | not described |
| Colony table | 0x25D | 0x169 | 250 (see below) | 0x162E7 | absent colony slots start with six 0xFF bytes |
| Planet table | 0x162E9 | 0x11 | 360 | 0x17AD1 | 360 = 5 orbit slots x 72 stars |
| Star table | 0x17AD3 | 0x71 | 72 | 0x19A9B | a star exists if its first byte (name) is non-zero |
| Unknown | 0x19A9B | | | 0x1AA0C | 3953 bytes, not described |
| Player count | 0x1AA0C | 1 byte | | | |
| Player table | 0x1AA0F | 0xEA9 | up to 8 | 0x21F57 | |

Consistency check by us: 0x25D + 250 x 0x169 = 0x162E7, 2 bytes before the planet table; 0x162E9 + 360 x 0x11 =
0x17AD1, 2 bytes before the star table. Both gaps are 2 bytes, which supports **250 colonies** (the notes' number)
over the script's constant of 360 and suggests a 2-byte separator or count between the tables (hypothesis). The
minimum file size for 8 players would be 0x21F57 = 139,095 bytes; the real size and anything after the player table
(ships, leaders, tech state, diplomacy) are not described.

Fields (offsets inside the element):

- **Star (0x71 bytes):** NUL-terminated name at 0; x as u16 at +15, y as u16 at +17 (coordinate units; the 1.50 Lua
  API counts 30 units per parsec, see `community-tools.md`); star size at +19 (0 big, 1 medium, 2 small); +20 "related
  to the owner", unclear; star colour at +22 (the notes list blue, white, yellow, orange, red, brown, black hole in this
  order; the script only knows the first five); five orbit slots as u16 planet numbers from +0x4A, 0xFFFF = empty.
- **Planet (0x11 bytes):** u16 colony index at 0 (0xFFFF none); star number at +2; orbit 0..4 at +3 (must match the
  star's slot list); body kind at +4 (1 asteroid field, 2 gas giant, 3 planet); size at +5 (0 tiny to 4 huge); gravity
  at +6 (0 low, 1 normal, 2 high); +7 unknown (a counter 0,1,2,3 in the notes' sample, 0 on constructed planets);
  planet type at +8 (0 toxic, 1 radiated, 2 barren, 3 desert, 4 tundra, 5 ocean, 6 swamp, 7 arid, 8 terran, 9 gaia);
  scenery picture 0..2 at +9; richness at +0xA (0 ultra poor to 4 ultra rich); base food at +0xB; terraform count
  0..3 at +0xC; +0xD correlates with size (typical 2, 4, 5, 7, 10 for tiny to huge, with exceptions of unknown
  meaning); +0xE marks constructed worlds (0x20 from asteroids, 0x25 from gas giants); +0xF special (0 none, 4 gold
  deposits, 5 gem deposits, 6 natives, 7 splinter colony, 0xA artifacts, 0xB Orion); +0x10 unknown (0 at start, 2 on
  well-developed worlds, possibly weather control or similar).
- **Colony (0x169 bytes):** owner player index at +0 (0xFF none); u16 planet number at +2; the rest is not described.
- **Player (0xEA9 bytes):** leader name at +0 and race name at +0x14, each a NUL-terminated string of at most 14
  characters in a 0x14-byte field (the script's author wonders about a hex/decimal confusion by the programmers; our
  hypothesis: the field width is simply 20).

Cross-references (planet <-> star, planet <-> colony, orbit slot) are by index, which matches the 0-based id tables
of the 1.50 Lua API ([`community-tools.md`](../community-tools.md) H-L1..H-L6).

## Version differences

Only the editor page: 1.31 and 1.50 saves are supported by editor 0.65+, 1.50.25+ saves need 0.68 (so 1.50.25 changed
the format or the meaning of fields; hypothesis). Whether 1.40, GOG/Steam or the 1.50 line keep the 1.31 offsets
above is unknown.

## Verification plan

1. Write own `original/tools` save reader (own code) and run it on the saves of a fresh game in the installed copy.
2. Check the region arithmetic: file size, the two 2-byte gaps, the star count (72 = 360/5), the player count byte at
   0x1AA0C against the real number of empire slots.
3. Cross-check the planet fields against the in-game galaxy and colony screens (size, type, richness, specials) for
   known systems; check star x/y against the galaxy map and the "30 units per parsec" claim.
4. Compare saves taken one turn apart and after one controlled action (build, colonize) to find the unknown parts of
   the colony and player blocks and the tail of the file (ships, leaders, techs, diplomacy): diff, then name fields.
5. Compare the same galaxy saved by 1.31 and by the 1.50 line to document version differences; record file sizes per
   version.
6. Only after steps 1 to 3 mark any of the above as verified (with date and conditions) and merge into `original/README.md`
   and skill `moo2`.

## Verified 2026-12-13 (turn harness, issue #36)

Conditions: English 1.31 install (`ORION2.EXE` hash `4e11be14...`), headless DOSBox Staging 0.83.1, test config;
saves written by the game's own save screen (a new game, 36 stars, 5 empires, human player first) at
stardates 3500.0 to 3500.7, plus one older save of a fresh game. Tool: `original/tools/turncmp/savecmp.py` (field
names are the tool's own). All offsets from the file start.

**Verified**

- **File size is 208,000 bytes (0x32C80)** for every 1.31 save seen (all 36-star, 5-empire games); the 0x21F57 of the
  claim is only the end of the player table, followed by about 70 KB of further tables (ships, designs, other state;
  see "Tail" below).
- **Colony table: 250 slots of 0x169 bytes from 0x25D, planet table: 360 slots of 0x11 from 0x162E9, star table:
  72 slots of 0x71 from 0x17AD3, player count at 0x1AA0C (value 5), player table 8 slots of 0xEA9 from 0x1AA0F**:
  all five colonies, all 90 planets, all 36 stars and all 5 empires decode consistently; every cross-reference holds
  (star orbit slot -> planet -> star number and orbit index, planet colony index <-> colony planet number and owner).
- **The 2-byte "gaps" are counts:** `u16` at 0x162E7 = number of planets (90 = 36 stars' orbit slots actually in use,
  matches the distinct planets referenced by the stars), `u16` at 0x17AD1 = number of stars (36). In a 36-star galaxy
  only the first 90 planet slots and the first 36 star slots are used; unused planet slots are all zero.
- **Colony element:** owner at +0 (0..4 = empire index, 0xFF = free slot), planet number `u16` at +2. A free slot has
  owner 0xFF and planet 0xFFFF; the "six 0xFF bytes" of the claim is **refuted** (byte +1 is 0xFF in used slots and a
  small leftover value in many free slots). New colonies take the next free slot (an empire founded colony slot 6 at
  3500.2 on planet 40, the planet's colony index changed from 0xFFFF to 6 in the same turn).
- **Planet element** fields +0..+0xF checked on 90 planets: kind 1/2/3 (13 asteroid fields, 26 gas giants, 51 planets),
  size 0..4 (and +0xD = 4 for small, 5 for medium: the size-dependent value matches), gravity 0..2, type 0..9, richness
  0..4, special 0/4/5/0xB; the home worlds are type 8 (terran) with kind 3 and size 2 (medium).
- **Star element:** name at +0 (NUL-terminated), x `u16` at +15 (47..702 here), y `u16` at +17 (34..559), size at +19
  (0..2), colour at +22 (0..5), five orbit `u16` slots from +0x4A (0xFFFF empty). Coordinates are plausible; not
  checked against the galaxy screen.
- **Player element:** leader name at +0 and race name at +0x14, both NUL-terminated in 20-byte fields (leader
  "Durash IV" / race "Human" and four AI empires). Hypothesis on the width: confirmed as 20 bytes.
- **Header:** `u16` at 0x29 = stardate x 10 (35000 = 3500.0, +1 per turn); the 30 bytes at +4 hold the save's
  description text ("<leader>, <race>, <n> colony"); **the RNG state (`rng_state`, [`rng.md`](../rng.md)) is stored
  as `u32` at 0x257** and the game restores it on load (verified: writing 0x44332211 to the state, saving, searching
  the file found it at 0x257; loading a save put its value back into the state). Bytes 0x2D.. repeat the settings file
  `MOX.SET` from its start; the byte at 0x43 is the slot index (0-based) of the last save, so before/after saves differ
  there (compare with `--ignore 0x43`).
- **Autosave:** the game writes `SAVE10.GAM` itself (description "(Auto Save)") around a turn end in some
  situations; the harness does not rely on it (a turn from a loaded 3500.1 save wrote none).
- **Turn effects seen in the save:** stardate +1; the human treasury (`u32` at player element +0x31, read as BC: 50, 62,
  74, ..., 134 after 6 turns at +12 per turn, equal to the screen) changes; per-colony and per-player counters at the
  same element offsets in every colony / player (+0xDC of a colony 0 -> 1 -> 2 ...); new colonies appear in the colony
  and planet tables (AI empires colonise from the second turn on).

**Determinism (the point of #36):** the same save loaded in two fresh DOSBox processes with the same RNG state written
before the turn gives **byte-identical** saves after one turn and after six turns (208,000 bytes, no offset ignored).
A different RNG state changes the saved RNG state after one turn and, after six turns, 182 bytes in colony, player,
the table after the stars and the tail (an AI empire builds a different ship design). So the original's turn is a
pure function of (save, RNG state); nothing else (time, host) leaks in.

**Still hypothesis (new, from the diffs)**

- `u16` at 0x25B = high-water mark of used colony slots (5 at the start, 7 after a colony in slot 6, 10 after slot 9
  at 3500.7): matches three observations, not tested further.
- Tail from 0x22B70: records of 0x81 (129) bytes, with a 36-byte text field first (a ship design name such as
  "Destroyer") and numbers after it: ship design or ship records. Periodic changes with stride 0x81 start near 0x22D74;
  a second table with stride 0x81 changes from 0x23D76. Only the stride is known.
- Player element: +0x31 treasury as above; +0x1EA small counter that rose with turns; +0x5A0..+0x640 a table of small
  records that changes per turn (research or relations); the table after the stars (0x19A9B..0x1AA0C, 3953 bytes) holds
  at least a few bytes that change when empires expand (+0x19C, +0x285).

## Open from the verification plan

Steps 1, 2 and 4 are done (reader/diff tool, region arithmetic, saves one turn apart); step 3 only for
cross-references, not against screens; step 5 (1.50 line) not started. Naming the unknown fields of colony, player and
tail is the next job, with controlled one-action experiments through the same harness.
