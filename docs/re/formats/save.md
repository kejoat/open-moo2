# Savegames (`SAVEn.GAM`): layout according to third-party tools

Status 2026-12-13, refs #17. **Every statement here is a third-party claim, hypothesis.** Nothing was checked against
a real save or the running game; no save file was read. Sources, licences and credit lines:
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
