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
| Leader table | 0x19A9B | 59 | 67 | 0x1AA0C | *named 2026-12-13 (#44):* 67 x 59 = 3953 bytes, see part 2 |
| Player count | 0x1AA0C | u16 | | 0x1AA0E | *corrected 2026-12-13 (#44):* the claim says 1 byte and a table at 0x1AA0F; a u16 count precedes every table |
| Player table | 0x1AA0E | 0xEA9 | up to 8 | 0x21F56 | the claimed start 0x1AA0F is **refuted by one byte** (memory comparison, #26) |
| Ship count | 0x21F56 | u16 | | 0x21F58 | not in the claim |
| Ship table | 0x21F58 | 0x81 | 500 | 0x31B4C | not in the claim, see "Ship table" below |

Consistency check by us: 0x25D + 250 x 0x169 = 0x162E7, 2 bytes before the planet table; 0x162E9 + 360 x 0x11 =
0x17AD1, 2 bytes before the star table. Both gaps are 2 bytes (u16 counts, verified below), which supports **250 colonies** (the notes' number)
over the script's constant of 360. The
minimum file size for 8 players would be 0x21F56 = 139,094 bytes (the claim said 0x21F57); the real size and anything after the player table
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

**1.31 versus 1.40b23 (verified 2026-12-16, issue #157).** Conditions: headless DOSBox Staging 0.83.1 (no window, no
sound), exact English 1.31 install and the 1.40b23 comparison install (the build the digital releases ship), test config,
`session.py` of the turn harness. A start save written by 1.31 (stardate 3500.1, 36 stars, 5 empires) was loaded in
both builds, saved again with the game's own save screen, then one turn was ended with the same pinned RNG state and
saved again; the files were compared with `savecmp.py`.

- 1.40b23 **loads** the 1.31 save without any prompt (galaxy map, treasury and stardate as expected).
- The re-saved file of 1.40b23 is **byte-identical** to the one of 1.31 (208,000 bytes, same table bases; only the RNG
  seed field differs from the source save because the test pinned it). After one turn both builds again write
  byte-identical files. So the **save layout of 1.40b23 equals 1.31**: same size, same offsets, no version field and no
  build marker in the file. The 1.40b23 data segment moved by 0x8000 in memory, but the file layout did not
  (consistent with [`../fixes-140b23.md`](../fixes-140b23.md)).
- Consequence for Classic: **one reader and one writer serve both builds**; a 1.40b23 save needs no conversion and
  cannot be told from a 1.31 save by its bytes. Rule edits of 1.40b23 live in the program, not in the file, so a loaded
  save plays under the rules of the chosen Classic bug-fix preset. Limits of this check: one 36-star, 5-empire,
  turn-1 state; states that exercise the 1.40b23 fixes (cloaked ships, artifact planets, cloned colony ships) are not
  covered, and other 1.40 patch levels were not tested (hypothesis: same layout).
- Still open: saves of the 1.50 line (see the editor note below; hypothesis).

Editor page: 1.31 and 1.50 saves are supported by editor 0.65+, 1.50.25+ saves need 0.68 (so 1.50.25 changed the format
or the meaning of fields; hypothesis).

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
  claim is only (about) the end of the player table, followed by about 70 KB of further tables (ships, designs, other state;
  see "Tail" below).
- **Colony table: 250 slots of 0x169 bytes from 0x25D, planet table: 360 slots of 0x11 from 0x162E9, star table:
  72 slots of 0x71 from 0x17AD3, u16 player count at 0x1AA0C (value 5), player table 8 slots of 0xEA9 from 0x1AA0E (not 0x1AA0F, see below)**:
  all five colonies, all 90 planets, all 36 stars and all 5 empires decode consistently; every cross-reference holds
  (star orbit slot -> planet -> star number and orbit index, planet colony index <-> colony planet number and owner).
- **The 2-byte "gaps" are counts:** `u16` at 0x162E7 = number of planets (90 = 36 stars' orbit slots actually in use,
  matches the distinct planets referenced by the stars), `u16` at 0x17AD1 = number of stars (36); likewise `u16` at 0x1AA0C = number of players and `u16` at 0x21F56 = number of ship records (see the correction below). In a 36-star galaxy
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
- **Table bases corrected by one byte (2026-12-13, #44):** the in-memory tables (players_ptr / ships_ptr in `labels.csv`) were compared byte for byte with the save (#26): **player records start at 0x1AA0E** (u16 count at 0x1AA0C; the claim's 0x1AA0F was one too high) and **ship records at 0x21F58** (u16 count at 0x21F56 = 0x1AA0E + 8 x 0xEA9; 500 x 0x81 end at 0x31B4C). Absolute file offsets of all fields are unchanged; **player field offsets below are therefore +1 and ship field offsets -1 compared with the earlier text** (e.g. treasury +0x31 -> +0x32, which matches memory). Every table in a 1.31 save is preceded by a u16 count.
- **Player element:** leader name at +1 and race name at +0x15, both NUL-terminated (leader
  and race of the human player and of four AI empires). The leader's field has 20 bytes, the race's 15: at +0x24 `eliminated` begins.
- **Header:** `u32` at 0x29 = stardate x 10 (35000 = 3500.0, +1 per turn; all four bytes are written and read, *verified* 2026-12-27); the 30 bytes at +4 hold the save's
  description text ("<leader>, <race>, <n> colony"); **the RNG state (`rng_state`, [`rng.md`](../rng.md)) is stored
  as `u32` at 0x257** and the game restores it on load (verified: writing 0x44332211 to the state, saving, searching
  the file found it at 0x257; loading a save put its value back into the state). Bytes 0x2D.. repeat the settings file
  `MOX.SET` from its start; the byte at 0x43 is the slot index (0-based) of the last save, so before/after saves differ
  there (compare with `--ignore 0x43`).
- **Autosave:** the game writes `SAVE10.GAM` itself (with an auto-save description) around a turn end in some
  situations; the harness does not rely on it (a turn from a loaded 3500.1 save wrote none).
- **Turn effects seen in the save:** stardate +1; the human treasury (`u32` at player element +0x32, read as BC: 50, 62,
  74, ..., 134 after 6 turns at +12 per turn, equal to the screen) changes; per-colony and per-player counters at the
  same element offsets in every colony / player (+0xDC of a colony 0 -> 1 -> 2 ...); new colonies appear in the colony
  and planet tables (AI empires colonise from the second turn on).

**Determinism (the point of #36):** the same save loaded in two fresh DOSBox processes with the same RNG state written
before the turn gives **byte-identical** saves after one turn and after six turns (208,000 bytes, no offset ignored).
A different RNG state changes the saved RNG state after one turn and, after six turns, 182 bytes in colony, player,
the table after the stars and the tail (an AI empire builds a different ship design). So the original's turn is a
pure function of (save, RNG state); nothing else (time, host) leaks in.

**Hypotheses from the first diffs** (0x25B, the 0x81-stride records, +0x1EB, the table after the stars) were tested
in the next section; the table after the stars (0x19A9B..0x1AA0C, 3953 bytes: the leaders, part 2) holds a few
bytes that change when empires expand (+0x19C, +0x285 in the first six-turn run) and +0x5A1..+0x641 of the player
element is a table of small records that changes per turn (research or relations).

## Named 2026-12-13 by one-action experiments (issue #40)

Conditions: as above; start save = a new game at stardate 3500.1 (human + 4 AI empires, 36 stars), RNG state pinned to
0x12345678 in every run. Method: from the same start save change exactly one thing in the running game (through the
screens, driver `original/tools/turncmp/session.py`), save immediately ("before" = pure effect of the action) and again
after one turn, and diff against the untouched run with the same RNG state. All names are ours; offsets are from the
element start unless noted. *Verified* = the value moved as stated and matched the screen (or two independent
experiments agree); *hypothesis* = only a pattern.

Baseline: a run without any action reproduces the start save byte for byte in the "before" state (except 0x43), and
the after state is identical between runs (determinism, see above). The RNG state after the turn was the same
(0x16add3da) in every experiment that did not change a colony's food balance below zero.

**Colony element (0x169)**

| Offset | Size | Name | Status |
|---|---|---|---|
| +0x0A | u8 | `population` (8 at the start, 7 after a turn with a food deficit of 4) | verified |
| +0x0C + 4k | 4 x 16 | `pop_job[k]`: one entry per inhabitant, in order; byte 0 = race nibbles (0x11 x empire number) with bit 7 set for an industry worker, byte 1 = 2 for farmer or worker, 3 for scientist; bytes 2-3 zero | verified for farmer/worker/scientist moves (the human colony `00 02` farmer, `80 02` worker, `00 03` scientist; AI colonies `11 02`, `91 02`, `11 03` ...); entries 8..15 only guessed from the field size |
| +0x08 | u16 | `pollution`: industry lost to pollution (2 when a pop was moved to industry in that experiment). **Corrected 2026-12-14 (#68)**, see [`../economy.md`](../economy.md) | verified (routine oracle) |
| +0x0B | u8 | `specialty`: 0 food, 1 industry, 2 research when that output is more than half of the three, else 0xFF (it became 2 when pops moved to science). **Corrected 2026-12-14 (#68)** | verified (routine oracle) |
| +0xB4 + 2r | u16 x 8 | `growth_acc_race[r]`: population growth accumulator in thousands, one entry per race/empire `r` (the human colony uses entry 0, an AI colony of empire 1 entry 1 ...); +1 turn adds the growth value; passing 1000 gives one more inhabitant; a starving turn wraps it by 1000 (73 - 127 + 1000 = 946) | verified (human: 73 -> 146 -> 219, with Housing 73 + 94 = 167, starving 946; AI entries by owner) |
| +0xC8 + 2r | i16 x 8 | `growth_race[r]`: growth per turn in thousands, the "(+73k)" of the colony screen; negative when food is short ("-27k" with 3 farmers, "-127k" with 2) | verified against the screen |
| +0xDC | u8 | `age_turns`: 0 on the founding turn, +1 every turn | verified (all colonies, new colony 0 -> 1) |
| +0xE7 / +0xE9 / +0xEB / +0xED | u16 each | `food`, `industry`, `research`, `bc_gross`: the colony's production sums as the colony list shows them (4 farmers 8, 2 workers 6, 2 scientists 9, 15 BC). A farmer moved to industry: 8/6/9/15 -> 6/7/9/16; two workers to science: industry 0, research 18, BC 12 | verified |
| +0xF9 | i16 | `bc_net_negated` = -(bc_gross - upkeep): -12 at the start (income +12, upkeep 3 = "20% buildings" on the Info screen), -13 / -9 after the changes above; a new colony has -2 | verified by three experiments |
| +0x115 + 2s | i16 x 8 | `queue[s]`: production queue, slot 0 first. 0xFFFF empty, **0xFFFE Trade Goods, 0xFFFD Housing** (slot 0 changed fe->fd when Housing replaced Trade Goods); a building id >= 0 on a new AI colony (0x16); ship items 0xFF80 + n (a hull class 0 added to slot 1 wrote 0xFF8A, an AI queue holds 0xFF80): the exact meaning of n is open | verified for slots 0-1 and the two special values, rest hypothesis |
| +0x12E | u8 | `integration_progress`: progress of taking in conquered people; for every 240 one more counts as own | verified (oracle, [`../economy.md`](../economy.md)) |

Not stored: the farmer/worker/scientist counts as numbers (they follow from `pop_job`).

**Player element (0xEA9)** (the human is player 0)

| Offset | Size | Name | Status |
|---|---|---|---|
| +0x32 | u32 | `treasury_bc` (62 -> 74 at +12; -3 after a production change that lowers income) | verified |
| +0xA6 | u16 | `population_total` (8; 7 after a starving turn) | verified |
| +0xA8 / +0xAA / +0xAC / +0xAE | u16 each | empire sums `food_produced`, `industry_total`, `research_total`, `bc_gross` (same values as the colony fields, one colony) | verified |
| +0xB0 | i16 | `food_net` (0 at the start, -2 with 3 farmers, -4 with 2; Food readout of the colony list) | verified |
| +0xB2 | u16 | `bc_net` = bc_gross - upkeep (the "+12 BC" readout; +13 after one pop moved to industry) | verified (width of the field is a guess) |
| +0xB4 | u32 | `bc_upkeep`: sum of the six upkeep parts at +0xB8..+0xC2 (buildings, freighters, ships over the command points, spies, tribute paid, officers); see [`../economy.md`](../economy.md) | verified 2026-12-14 (#68) |
| +0x1EB | u32 | `research_accumulated`: research points collected for the current target; 0 at 3500.1, 9 after one turn at 9 RP, 18 after the next, 18 after one turn with 4 scientists, 14 in a starving turn | verified for the first turns (a 6-turn run showed 36, i.e. less than 6 x 9: unexplained, perhaps the target changed) |
| +0x321 | 2 bytes | `research_target`: first byte = tech id (see part 2), second byte = the application chosen in it ([`../research.md`](../research.md), the field and its pick +0x322): `04 0d` at the start, `1f 46` after choosing a physics tech, `12 3d` after a biology tech; choosing the already selected target changes nothing; `00 00` before the first choice | verified (first byte #44, second #73: oracle and live) |
| +0x7EC | u8 | `food_deficit_turns`: 0 -> 1 after a turn with food net below zero (human, two experiments), AI 1 -> 2 while its food net was -1 | verified as a counter (turn pairs; the computer players read it, [`../diplomacy.md`](../diplomacy.md)) |
| +0x515 .. +0x580 | ~0x6C | the sixth ship design slot (the colony ship design; never shown by the design screen in the original, #183) and the bytes after it, rebuilt whenever the production screen is opened (no game effect, see part 2) | verified (no game effect), ignore it in diffs |

**Ship table (the former "tail from 0x22B70" hypothesis, now verified)**: **500 slots of 0x81 bytes from 0x21F58 to
0x31B4C** (u16 count at 0x21F56); they are **ships (also queued ones), not designs**. Evidence: every empire starts with three records (two
frigates, one colony ship; the human's are slots 6-8, owner 0), a monster record follows (slot 15), a ship added to a
production queue takes a free slot at once, and a colony ship that founded a colony turns into a free slot.

| Offset | Size | Name | Status |
|---|---|---|---|
| +0x00 | text, ~21 | `name`: design name plus a running digit | verified |
| +0x5D | u8 | `builder`: the empire that built the ship; differs from `owner` once a ship was captured or taken over; the technologies of a scrapped ship depend on it | verified (#248, 2026-12-19) |
| +0x63 | u8 | `owner` empire index, 8 and more for monsters | verified (0 for the human's ships, others as the colony owners) |
| +0x64 | u8 | `mode`: 0 in orbit at a star, 1 in transit, 2 move ordered (before the turn), 5 free slot, 6 queued / under construction | verified (G: 0 -> 2 -> 1; 5 on every unused slot; 6 for a queued hull class 0) |
| +0x65 | u16 | `star_or_trip`: star number while in orbit (7 = home star); 1000 + destination star when a move is ordered, 500 + destination star in transit (0x3F0 = 1008 ordered, 0x1FC = 508 after one turn; the galaxy map and the grouping into fleets read it, docs/re/galaxy-map.md "Fleets") | verified (#108, 2026-12-15) |
| +0x67 / +0x69 | u16 | `x`, `y` in the star table's coordinate units (334, 124 = the home star; after one turn of a 78-unit trip 326, 184) | verified |
| +0x6C / +0x6D | u8 | `trip_speed` (parsecs per turn of the trip, 0xFF = at once; the earlier name `trip_turns` was wrong) and `trip_left` (turns left; 2 / 2 when ordered, 2 / 1 after one turn), docs/re/fleet-movement.md | verified (routine oracle, #132) |
| +0x61 | u16 | 35000 on all starting ships: `built_x10`, the build date (stardate x 10), written when the ship is made | verified (whole ship table equal over 1335 turns of real games, [`../turn-sequence.md`](../turn-sequence.md)) |
| +0x1C | u16 | colony ship only: 0 -> 0xFFFF when it was sent (target planet, none) | hypothesis |

Bytes 0x31B4C..end hold more tables (layout of their start: "Galaxy block after the ship table" below). Seen so
far: values from 0x31B50 that changed from 480 / 640 to 273 / 347 while the map was used lie in the five 0x1C-byte
records at 0x31B4C, which hold states of the map's popup boxes (the system and fleet box places are read from them), **not** the map view (that is at 0x32892, corrected 2026-12-13, #61); some bytes change with
selections; the records near 0x32120 are the message queue of the turn summary (part 4).

**Hypotheses checked**

- `u16` at 0x25B (now `colony_slot_high_water`): **supported, refuted as a count.** Values 5, 7, 8, 10 matched "highest
  used colony slot + 1" in every observation; in the 6-turn run nine colonies existed with slot 8 free and the value 10,
  and in the 3500.2 -> 3500.3 turn it went 7 -> 8 when slots 5 and 7 were filled although slot 6 already was. So it
  is not the number of colonies.
- The 0x81-stride records are **ships** (above), not designs. The ship **designs** are somewhere else (the player
  element holds a design-like block near +0x326, a design name follows two flag bytes there); not named yet.

## Named 2026-12-13, part 2: designs, BUY, tax, leaders, queue items, tables (issue #44)

Conditions: as above, but a **new game with Tactical Combat ON** (needed for the DESIGN button, see
[`rule-tables.md`](../rule-tables.md) 2.1e), galaxy seed fixed by writing 0x00C0FFEE to data 0x18B27C before the new game
(`rng.md`), human race 'Humans', 5 players, medium galaxy; start saves are local only. Experiments: one action from the
same start save with the RNG state pinned to 0x12345678, save right after (before) and one turn later (after), diffed
against an untouched run; the base run and a design run reproduce each other byte for byte after a turn (a design
change does not touch the turn). Names are ours (savecmp.py).

**Ship designs (player element +0x326, 6 slots of 99 bytes = to +0x578)** *verified* (saves of the experiments plus
live memory reads of the player record, which sits at a flat heap address; the DESIGN screen edits one slot in place
and writes it when BUILD is pressed, CANCEL discards):

| Offset in the 99-byte record | Size | Name | Status |
|---|---|---|---|
| +0x00 | 16 | `name` (NUL-terminated; a new hull class proposes a new generated name) | verified |
| +0x10 | u8 | `hull` 0 frigate, 1 destroyer, 2 cruiser (3 battleship, 4 titan, 5 hull class 5 by the class buttons) | verified 0..2 |
| +0x11 | u8 | `ship_kind`: 0 warship, 1 colony ship, 2 transport, 4 outpost ship | verified (fleet panel, [`../ship-design.md`](../ship-design.md)) |
| +0x12 | u8 | `shield`: the kind of shield. The earlier names of +0x12 (range) and +0x14 (shield) were the wrong way round | verified (oracle, [`../ship-design.md`](../ship-design.md)) |
| +0x13 | u8 | `drive`: index in the engine list (1 = first drive, 6 with all engine techs) | verified |
| +0x14 | u8 | `parsecs`: parsecs a turn of the drive (2 to 7) | verified (oracle, [`../ship-design.md`](../ship-design.md)) |
| +0x15 | u8 | `computer` (0 none, 1 first, 5 best) | verified |
| +0x16 | u8 | `armor` (1 first, 6 best of the list) | verified |
| +0x17..+0x1B | 5 | `specials`: one bit for each special device, bit n = device n | verified (design screen and battles, [`../ship-design.md`](../ship-design.md)) |
| +0x1C + 8j (j = 0..7) | 8 each | **weapon slot j**: u16 `id` (index in the weapon table: 3 beam, 0x0E tech #204 in this build), u8 `count`, u8 `count2` (equal to count), u8 `arc` (bit flags 1 forward, 2 forward-extended, 4 back-extended, 8 back, 0x10 360 degrees), u8 `mods` (bit 0x02 heavy mount, 0x04 point defense; others not tried), u8 unknown, u8 `ammo` (missiles: 15 shown as "(15)") | verified (arc 1/2/8/0x10, mods 2/4, count 1 and 2, id 3 and 0x0E) |
| +0x5C | u8 | `picture`: hull class x 8 + picture 0..7 (+0x5D is the empire that built the ship) | verified (pictures of the design screen and of every ship list) |
| +0x5E | u16 | `cost` in BC (35 for the frigate with one beam, 100 for the destroyer, 130 / 385 / 330 with missiles / best components, equals the DESIGN screen) | verified |
| +0x60 | u8 | `combat_speed` (14 destroyer, 10 after adding a missile, 13 frigate with a lighter beam: the value on the screen) | verified |
| +0x61 | u16 | `built_x10`: stardate x 10 when the design was saved (35001 at 3500.1; the preset designs say 35000) | verified |

The six start designs (five named classes and the colony ship) fill the slots in the order of the production list; the
colony ship's slot is the sixth. The ship record's own copy (ship table, +0x00..+0x62) is the same 99-byte layout
(#41); the rest of a ship record is the owner, mode and position. The "scratch of the production dialog" noted earlier
at player +0x515..0x580 is the sixth design slot (0x515 = 0x326 + 5 x 99) and the bytes after it: they change when the
production screen is opened because the sixth design is rebuilt then (no game effect).

**Colony production queue, BUY, tax**
- **Ship items in the queue** (`queue[s]`): the i16 is `-100 - ship_slot`, where `ship_slot` is the ship table slot of
  the ship under construction (a queued ship takes a free slot at once, mode 6). Three queued warship designs and a
  colony ship in slots 20..23 wrote 0xFF88, 0xFF87, 0xFF86, 0xFF85; an AI transport in slot 28 is 0xFF80 (= -128). The
  old "0xFF80 + n" is n = 28 - slot of this galaxy, i.e. not a design number. *Verified* (4 human + 1 AI item).
  Non-ship items: a value >= 0 is a building/product id (0x0B = the colony-founding building in this build), 0xFFFE Trade Goods, 0xFFFD
  Housing, 0xFFF9 (= -7) the spy item (the fixed codes -1 to -10: [`../build-queue.md`](../build-queue.md)).
- **BUY** (colony screen button): asks for confirmation with the BC cost and the production bought (a 200-production
  building for 800 BC from zero progress, i.e. 4 BC per point; a colony ship at 500 production was refused at 62 BC
  with the missing amount shown, so about 4 BC per point there too); Housing and Trade Goods cannot be bought. The save changes in exactly two places:
  player `treasury_bc` 3000 -> 2200 and colony `bought_production` (u16 at +0x12C) 0 -> 200 (the part of the item
  that was bought; it is reset when the turn ends and the item completes). *Verified.* That completed building asks for
  the target planet before the turn can be saved.
- **Production progress** `production_progress` (colony u16 at +0x125): 0 -> 6 after a turn with 6 industry on the
  first item, 5 with a 20% tax (the tax pays the difference). *Verified.*
- **Tax rate** (galaxy map: click the treasury box, dialog 0/10/20/30/40/50%): player `tax_percent` (u8 at +0x31, value
  in percent: 20 -> 0x14), and the effect on that same turn: industry_total 6 -> 5, bc_gross 12 -> 13, net income 9 -> 10, the
  human colony's `tax_bc` (u8 at +0x127) 0 -> 1 (20% of 6 industry = 1.2 -> 1 BC, rounded down: [`../economy.md`](../economy.md) step 11, *verified (oracle)*); the colony's
  industry and gross BC move by the same amounts. After the turn the treasury was 3010 instead of 3009. *Verified.*

**Leaders**: the former "unknown block after the stars" (0x19A9B..0x1AA0C, 3953 bytes) is **67 records of 59 bytes**
(3953 = 67 x 59 exactly; the record id equals its index): the leader pool of the whole game. *Verified* by structure
(names, titles and ids of all 67 decode, the last two are the strongest) and by the changes over 16 turns plus one hire.

| Offset | Size | Name | Status |
|---|---|---|---|
| +0 | 15 | `name` | verified |
| +15 | 20 | `title` (the type of leader / officer as text) | verified |
| +35 | u8 | `kind`: 0 ship officer, 1 colony leader (the routines that free a leader clear the ship's leader field for 0 and the star's leader slot for 1) | verified (code + saves, #77) |
| +36 | u16 | `experience`: preset 0 for ordinary leaders, 60 / 150 / 300 / 1000 by tier; **+1 per turn while employed**, capped at 30000. Level thresholds: below 60 level 0, below 150 level 1, below 300 level 2, below 500 level 3, from 500 level 4, from 1000 level 5 (the top level only with a flag) | verified (saves; thresholds by the oracle, [`../leaders.md`](../leaders.md)) |
| +38 | u32 | `skills_common`: bit mask of the common skills (an entry's bit is tested against the leader's mask in the skill table of the EXE) | verified (oracle; the bits: [`../leaders.md`](../leaders.md)) |
| +42 | u32 | `skills_special`: bit mask of the special skills | verified (oracle; the bits: [`../leaders.md`](../leaders.md)) |
| +46 / +47 / +48 | u8 x 3 | `trait_id0..2`: up to three extra ability ids (0 none; a few leaders have one, 0x34 / 0xB7 / 0x15 + 0x9B ...; the random hero of the pool gets `rnd(102) - 1` and `rnd(102) + 100` at new game) | static, values seen in saves (#77) |
| +49 | u8 | `picture`: index of the portrait entry (equals the record number in every save seen) | verified by use (portrait load) (#77) |
| +50 | u16 | `rating`: the cached "skill value" of the leader (3 .. 37): the sum of the point values of the leader's skills that fit the leader's kind, plus 1, 3 or 4 for each extra ability by its cost class; it drives the hire price and upkeep | verified (new games equal byte for byte, [`../new-game-state.md`](../new-game-state.md)) |
| +52 | u8 | unknown, 0 in every record of every save | unknown |
| +53 | s16 | `assigned`: -1 none; kind 0 = ship slot number, kind 1 = star number (a hired leader sent to a place; the routines that free a leader write -1 here and in the target's leader field) | verified (AI leaders 0, 1, 10 seen; ship and star targets from code, #77) |
| +55 | u8 | `timer`: **status 4 (offered): counts up by 1 per turn from 0, the offer is withdrawn after 29 turns; status 1 (hired, on the way): counts down by 1 per turn to 0 = arrived; status 0 / 2: 0** | verified over 16 turns (offered leaders 1 .. 6, travellers 4 .. 0, #77) |
| +56 | u8 | `level_changed`: set to 1 when experience raised the leader's level (the colony is recalculated) | static (#77) |
| +57 | u8 | **`status`**: 0xFF not in play yet (also: withdrawn offer), 0xFE dead, 0 hired and idle (the empire's pool), 1 hired and assigned or travelling, 2 in limbo (temporary while a leader is moved), 4 **offered for hire to the empire in +58**, 5 marooned hero waiting at star `assigned` (it can be picked up there) | verified: 0xFF -> 4 -> 0 over the offer and hire, 4 for the two offers, 1 for an AI hire, 5 for the three marooned leaders of a start save (#77); 0xFE and 2 static |
| +58 | u8 | **`employer`**: the empire number the leader is hired by or offered to; 0xFF none. Offers and hires of one kind per empire are limited to four: a new offer replaces the oldest offer when the four are used, and is not made when all four are hired | verified (human hire wrote status 0 + employer 0, AI hires 2, 4, 1, 3), limit static (#77) |

Hiring (headless, stardate 3501.7 after 17 turns: a leader offer popped up with a hire price of 100 BC and a leader
upkeep of 0 BC a turn): the offered record changed only in +57/+58 (0xFF -> 0); the player's treasury fell by 100 BC, the
gross BC rose by +10 (the leader's wealth bonus shown on the offer: `bc_gross` 16 -> 26) and the empire's history
arrays (below) got their turn entry. The offer appeared at the turn change; it stands in the leader's own record (status 4, `employer` = the empire it is made to). A leader without a colony goes to the officer pool; DISMISS/POOL buttons
exist on the leaders screen but were greyed out at the start of a game (no leaders yet).

**Research target** (player +0x321, 2 bytes): the **first byte is the tech id** of the current target, equal to the
alphabetical order of the tech name list (five choices checked: ids 4, 10, 0x12, 0x1F and 0x38). The second byte changed with every choice (0x0D, 0xA3, 0x3D, 0x46, 0x2E) without matching
the tech's cost or category: it is the **application chosen in the field** (0 .. 211, +0x322; *verified*, oracle and live, #73). The byte at player +0x30 is 1 while a
new research choice is pending (the choice dialog is open after a completed tech) and 0 after the choice
(`research_pending`, verified once at the first completion at 3502.2).

**History arrays in the player record**: four u8 arrays of 350 entries at player +0x8DF + 0x15E k (k = 0..3), indexed
by turn number; one new entry per turn (15 entries over 15 turns in all empires); values after turn 16 for the human
60, 165, 9, 220. They are the four curves of the history graph: ships (+0x8DF), known technology (+0xA3D), population (+0xB9B), buildings (+0xCF9) (*verified*, [`../info-screen.md`](../info-screen.md)).
The u16 at +0xE6A is the stardate x 10 of the last leader hire (0x88C8 = 35016, verified once).

**Tail after the ship table** (0x31B4C..0x32C80, 4404 bytes):
- `u16` at **0x31C06 = turn number** (1 at 3500.1, +1 each turn up to 16): *verified*; it is the write position of the history graph arrays (wraps to 0 at 350), advanced by turn step 50 (#177, verified 2026-12-16 with three turn pairs, [`../turn-sequence.md`](../turn-sequence.md) section 8). The four u16 at 0x31C08..0x31C0E are the graph scales. The per-empire flags 0x31FC9..0x31FD0 are cleared and set during the turn (same section); the byte 0x31FC8 is a **per-empire bit mask** (bit k = the report probe of human empire k found nothing pending), *static reading + headless check 2026-12-17 (#191)*: the map screen's probe (data 0x1a350d) returns at once when the empire's bit is set or the stardate is exactly 3500.0, otherwise runs ten checks (research target of tech 0 unchosen, empire flag +0x30, pending leader offer +0x5A1, +0x155 == 3 with +0x8DD == 0, star/ship/report-queue based ones) and sets the bit when none fires; nothing clears it during play. An original save above 3500.0 has it 1; the original refuses the random state of a save above 3500.0 with it 0 (colony screen, RNG 0). The remake sets it after each turn (`update_reports_done`, step 50 area; the research-target check is not ported: the remake starts without a target).
- What stood here about 0x31B4C, 0x31FCA, 0x31FDA and 0x3211C to 0x32839 was a first guess; the right layout stands in "Complete file map" below.

**Hypotheses checked in this part**
- "The design-like block near player +0x325 is the design list": *confirmed*, 6 slots from +0x326 (above).
- "Ship item 0xFF80 + n": *refuted as a design number*; it is -100 minus the ship table slot.
- "Research target = tech id + a second code": *confirmed*: field and application (above).
- "Per-empire 0x38-byte block at 0x31B50": *not confirmed*; the records are 0x20-0x38 bytes of mixed fields.
- Diplomatic relations: **not reached in part 2, named in part 3 below** (all other empires stayed without contact for 22 turns in this galaxy; the race
  relations screen has per-race spy-mission settings and buttons for an audience, a report and declaring war, all
  unavailable without contact). Open: a new game with two players or a small galaxy for early contact.
## Named 2026-12-14, part 3: diplomacy, treaties, spy settings (issue #67)

Conditions: 1.31 English, headless, start save 3500.1 (5 players, medium galaxy). Contact was **forced** by writing 1 to
the contact bytes of both records (see below), then one action at a time through the Races screen or an audience, with
a dump of all player records before and after (live memory; the player records are a flat array, stride 0xEA9). The
panel / text effects were checked by writing a byte and reopening the Races screen. Offsets are inside the **player
element** (the human is player 0, `o` = the other empire's index 0..7). Names are ours (savecmp.py).

**Per-pair arrays** (each empire's record holds its own view of every other empire):

| Offset | Size | Name | Status |
|---|---|---|---|
| +0x584 + o | u8 | `contact[o]`: 1 = the empires have met; the Races screen shows a panel only for contacted races (set both ways: A at +0x584+B and B at +0x584+A). **It is cleared and recomputed at every turn end** (from ship / range contact), so a forced contact lasts one turn | verified |
| +0x5A4 + 2o | i16 | `trade_bc[o]`: BC per turn shown on the panel of a trade treaty (-4 after the first trade treaty; the gross BC of both empires fell by 4 in the same moment) | verified for the panel text, the sign / formula open |
| +0x5B4 + 2o | u16 | `research_rp[o]`: 6 (human side) / 4 (AI side) after the same trade treaty; the research treaty panel shows an RP value so the name is wrong: it is the **target the trade income +0x5A4 moves to**, one BC a turn (+0x5C6 / +0x5D6 are the same pair for research) | verified (2026-12-17, [`../turn-sequence.md`](../turn-sequence.md): set to -10, one turn later -9 with the target 6) |
| +0x60F + 8k + o | u8 x 8 | per-pair byte arrays, 8 bytes apart (k = 0, 1, 2 ...; entries of a self index o = own number are unused) | structure verified |
| k = 0 (+0x60F + o) | u8 | `war_declared_by_me[o]`: set to 1 on the declaring side only (human declared via audience) | verified once |
| k = 1 (+0x617 + o) | i8 | **`attitude[o]`** (all names of the arrays up to +0x897: [`diplomacy.md`](../diplomacy.md) section 1) = the colour slider on the Races screen: 0 mid, +80 high, -97 (0x9F) low, written by hand and reopened; a war sets about -97 | verified (slider), it is **recomputed each turn** from the `relation_mod` sums below (the manually zeroed value was back at -97 after one turn) |
| k = 2 (+0x61F + o) | u8 | `attitude_target` (signed): the value the attitude drifts to; every war lowers it by 10 | verified (oracle, [`../diplomacy.md`](../diplomacy.md) section 1) |
| k = 3 (+0x627 + o) | u8 | **`treaty_state[o]`**: 0 none, 1 non-aggression pact, 2 alliance, 3 peace treaty, 4 limited war, 5 war (each value written by hand and read back from the panel text) | verified |
| k = 4 (+0x62F + o) | u8 | `trade_flag[o]`: 1 = trade treaty (set on both sides when an AI accepted; panel shows the trade text with `trade_bc`) | verified |
| k = 5 (+0x637 + o) | u8 | `research_flag[o]`: 1 = research treaty (panel text with an RP amount) | verified by writing the byte |
| k = 25 (+0x6D7 + o) | i8 | `reputation_hit[o]`: -5 (0xFB) written at the declarer for each **third** empire when it declared war (three entries; it comes from the trade or research treaty that the war ended, a war without one leaves it); it enters every answer and the council votes | verified (oracle, [`../diplomacy.md`](../diplomacy.md), [`../council.md`](../council.md)) |
| k = 26, 34, 36, 39 (+0x6DF / +0x71F / +0x72F / +0x747 + o) | u8 | set by war (7, 1, 5 ...) and by the trade treaty (k = 36: 0x28 on the human side, 0x14 on the AI side, cleared by the war; k = 34 counts refusals, k = 36 is the `bond`: the turns a new treaty is protected, k = 39 the treaty state at the last loss of a pact) | verified (oracle, [`../diplomacy.md`](../diplomacy.md) section 1) |
| +0x68F + 0x10 j + 2o (j = 0..3) | i16 | `relation_mod[j][o]`: four components of the AI's feeling for another empire. **Every answered proposal subtracts 10 from each and a random 21..80 from one of them** (corrected 2026-12-15, #90: [`diplomacy.md`](../diplomacy.md) 5), a war sets them to -200 (and -130 for the fourth), they recover by +10 (turn end) plus two random 1..5 rolls per turn | verified (run, oracle) |
| +0x897 + o | u8 | `war_pending[o]`: 0xFF none; **declaring war on the Races screen sets it to 0 and the war starts at the turn end** (the screen says so), after which it is 0xFF again and `treaty_state` = 5 on both sides | verified |
| +0x595 + own | u8 | 1 = known and in range of each other, also 1 at the own index; rebuilt every turn with the contacts | verified (oracle, [`../turn-sequence.md`](../turn-sequence.md)) |

**Treaties** (audience, an AI player): proposing a trade treaty to the first AI **was accepted** and wrote `trade_flag`
on both sides; research treaty and non-aggression pact **were refused** (only the `relation_mod` penalties changed);
the alliance entry was greyed out. A declaration of war through the **audience** takes effect at once (`treaty_state`
= 5 on both, `war_declared_by_me`, `reputation_hit`, treaty flags cleared); through the **Races screen** it only sets
`war_pending` and applies at the turn end. At that turn end `attitude` for the new enemy fell to about -90 (0xA6).

**Spy settings per race** (Races screen, three buttons per race): the human record's `spy_mode[o]` byte at
**+0xE57 + o** (o = 1..4 checked: E58..E5B), the **top two bits** hold the mode: 0x00 espionage, 0x40 sabotage,
0x80 hide; the low 6 bits are the number of spies there (*verified*, oracle and screen: [`../espionage.md`](../espionage.md)). It is written when the Races screen is left
with RETURN. *Verified.*

**Ignore** (IGNORE button, then a race portrait): the human's u8 at **+0xE60** is a bit mask, bit `o` toggled for each
ignored race (race 1 -> 0x02, race 2 added -> 0x06, race 1 removed -> 0x04). *Verified.*

**Not decided** (open in this part): the AI personality (+0x27, values 1, 2, 4, 5 seen) changes the size of the
`relation_mod` recovery and the AI's first answers, but the numbers are not separated yet; the second byte meaning of
k = 2; the formula of `trade_bc`; spy counts; per-turn changes of `reputation_hit`; the arrays beyond k = 5.
## Economy fields (#68, 2026-12-14)

The colony pass writes these fields from the rest of the save (formulas and verification:
[`../economy.md`](../economy.md); the model `original/tools/economy.py` reproduces every byte of the colony and player
tables of 108 of 116 distinct local saves). Difficulty: settings byte at file **0x102** (the settings block starts at 0x2E).

- **Colony:** +0x07 s8 morale (5 % steps), +0x08 u16 pollution, +0x0B specialty, +0x0C + 4k pop entries (race bits
  0-3, job bits 7-8, working bit 9, flagged bit 10), +0xB4/+0xC8 growth (see above; race 8 at +0xC4/+0xD8, race 9 at
  +0xC6/+0xDA), +0xDD food per farmer x2, +0xDE industry per worker, +0xDF research per scientist, +0xE0 grows food
  (0xFF/0), +0xE2 effective planet type, +0xEF food upkeep, +0xF0 industry upkeep, +0xF2 building upkeep (u8), +0xF3
  s16 food received (negative: surplus), +0xF5 industry consumed, +0xF9 upkeep - BC, +0xFB AI/building production
  byte, +0xFC..+0xFF food upkeep groups, +0x100..+0x103 industry upkeep groups, +0x104 + race / +0x10C + race upkeep
  per race, +0x114 food bought by replicators, +0x127 u16 tax from industry, +0x12F (growth flag of flagged pops), +0x136
  + id building present (ids 0..48).
- **Player:** +0x29 s16 capital planet, +0x36 freighter capacity, +0x38 s16 capacity left / shortfall, +0x3A command
  points, +0x3C command used, +0x3E food shipped, +0xB8..+0xC2 upkeep parts, +0x117 + id technology known (3),
  +0x5A4 + 2r / +0x5C6 + 2r treaty values, +0x62F + r / +0x637 + r treaty flags, +0x63F + 2r tribute setting,
  +0x89F government, +0x8A0..+0x8BD race picks, +0xE57 + r spies, +0xE78 u32 tribute received.

## Galaxy block after the ship table (#61, 2026-12-13)

Read statically from the original's load routine (it reads the file field by field, so the order of its reads is the
file layout) and checked against real saves: the values below were confirmed with live memory reads after loading
(scale 15, zoom cap 1, extent 759 x 600, one nebula) and by drawing the galaxy map from them (pixel-exact, see
[`../galaxy-map.md`](../galaxy-map.md)). Names are ours. The colony, planet, star, player and ship tables are read
in the order of the table at the top; the "unknown" region after the stars is read as **67 records of 0x3B bytes**
(67 x 59 = 3953 bytes): the leaders. After the ship table (file offsets):

| Offset | Size | Name | Status |
|---|---|---|---|
| 0x31B4C | 5 x 0x1C | states of the map's popup boxes (the system and fleet box places are read from them; slot 0 the star box, slot 2 the fleet panel; +8 and +10 their place) | verified 2026-12-24 (places read while eight star boxes and panels opened) |
| 0x31BD8 | 5 x u16 | the order in which the boxes lie on each other | static |
| 0x31BE2 | u16 | `current_player`: the human at the computer | verified 2026-12-20 ([`../hotseat.md`](../hotseat.md)) |
| 0x31BE4 | u16 | `whole_galaxy_scale`: map scale that shows the whole galaxy (10, 15, 20, 30). A new game makes the one of its size, but saves of 1.31 also hold a map of 759 x 600 with 10, 20 or 30: each of the four sizes can come with each of the four scales | verified (15 for 36 stars; the others seen in saves, 2026-12-28) |
| 0x31BE6 | s16 | `zoom_cap`: galaxy size step 0..3, upper limit of the sprite step | verified (1) |
| 0x31BE8 | u8 | `map_background`: a picture number (`BUFFER0.LBX` entry value + 3) for a routine that nothing calls (0x81CB4): without effect. A load sets it to 2 whatever the file holds, a question about a star system in a talk to 0 ([`../hotseat.md`](../hotseat.md)) | verified 2026-12-28 (memory read after two loads and every click of two talks), the routine static |
| 0x31BE9 / 0x31BEB | u16 | `galaxy_width` / `galaxy_height` in galaxy units (506/759/1012/1518 x 400/600/800/1200) | verified (759 x 600) |
| 0x31BED | u16 | `fleet_icon_count`: number of icons in the map's list; made anew when a save is loaded | static |
| 0x31BEF | 4 x 5 | nebulae: u16 x, u16 y (top-left corner in galaxy units), u8 picture kind 0..11 | verified (one nebula) |
| 0x31C03 | u8 | `nebula_count` 0..4 | verified |
| 0x31C04 .. 0x32891 | | further tables (event state, the race 13 state at 0x32850 = 0x42 bytes, ...); not named here | static |
| 0x32892 | u16 + s16 + s16 | the map view at saving: scale, view x, view y. **Not used on load** (the original then shows the whole galaxy; verified); the remake sets it to that when it loads a game, because a monster's place is worked out with this scale (events.md, #1150) | verified |
| 0x32898 | 1000 | reserved: read and discarded by the loader, up to the file end 0x32C80 = 208,000 | static (matches every save's size) |

The C++ reader is `save::read_galaxy_block` (`src/save/src/game_state.cpp`); `save::to_game_state` builds the
simulation records (stars, nebulae, extent) from it.

## Named 2026-12-15, part 4: file map, settings, leaders, events, race 13, queues (issue #77)

Method: the order and sizes of the original's own read sequence (disassembly of its load routine: one read per table,
`size` and `count` in registers) give the **complete file map**; each table was then named from the routines that use it
(decompiled locally, not published) and checked against **live memory** (headless run of the English 1.31 on the
corpus saves, 2026-12-15: the memory of every tail table equals the file bytes after a load, with the two exceptions
named below) and against the 98 saves of the corpus (36 turns of one game plus single-purpose saves). Offsets are file
offsets unless noted. Names are ours (`savecmp.py`). *static* = read from code only, *verified* = observed in saves or
in the running game.

### Unknown ranges before this part

| Range | Size | State before #77 |
|---|---|---|
| header 0x2E .. 0x257 (settings block) | 553 | unknown (only the RNG seed and the slot byte named) |
| leader records, bytes +38..+58 | 21 of 59 x 67 | `skills_a/b`, `class_code`, one counter unknown |
| player record | 2982 of 3753 x 8 unnamed | tech state, race bytes, score parts, histories, hero timer, ... |
| colony record | 229 of 361 unnamed | (still open, below) |
| star record | 81 of 113 unnamed | (still open, below) |
| tail 0x31B4C .. 0x32898 | 3404 | only the galaxy scalars (#61) and the turn counter named |

After this part the unnamed bytes are: header 0 (every byte of the settings block is either named or documented as the
player's own option), leader 1 (+52, always 0), player 1245 (list below), colony 229, star 81, ship 98 (unchanged), tail 0.

### Complete file map (1.31, 208,000 bytes)

Every row is one read of the loader, in file order (`n x size` = count x element size). The sum reaches the reserved
block exactly (0x32898 + 1000 = 208,000), which proves there is no gap. *Static* (loader) and *verified* (memory equal).

| File offset | Size | Content |
|---|---|---|
| 0x00 | 4 | format version 0xE0 (the loader refuses other values) |
| 0x04 | 37 | save description text (the slot's name) |
| 0x29 | 4 | stardate x 10 (u32; 35000 = 3500.0) |
| 0x2D | 1 | `game_mode`: 0 one human, 1 several at one computer, 2 network, 3 modem (*verified* 0 and 1, 2026-12-20, [`../hotseat.md`](../hotseat.md)) |
| 0x2E | 553 | settings block (below) |
| 0x257 | 4 | RNG state |
| 0x25B | 2 | colony count field (`colony_slot_high_water`) |
| 0x25D | 250 x 0x169 | colonies |
| 0x162E7 | 2 + 360 x 0x11 | planet count, planets |
| 0x17AD1 | 2 + 72 x 0x71 | star count, stars |
| 0x19A9B | 67 x 0x3B | leaders |
| 0x1AA0C | 2 + 8 x 0xEA9 | player count, players |
| 0x21F56 | 2 + 500 x 0x81 | ship count, ships |
| 0x31B4C | 5 x 0x1C | popup box states (map screen) |
| 0x31BD8 | 5 x 2 | popup box order |
| 0x31BE2 | 0x22 | galaxy scalars and nebulae (#61) |
| 0x31C04 | 12 | history block: u16 step (2), u16 recorded turns (= turn number, cap 350), u16 x 4 per-graph maxima (start at 1) |
| 0x31C10 | 2 + 50 x 19 | spy report count and records (cleared at the turn start; see "Spy reports" below) |
| 0x31FC8 | 18 | `reports_done` u8, `interesting[8]` u8, `colonize_check[9]` u8 (`reports_done`: bit = empire whose reports of this turn are through; `colonize_check` at 0x31FD1: one bit per star whose colonise question is answered in this turn; both cleared each turn) |
| 0x31FDA | 36 x 9 | **event slots** (below) |
| 0x3211E | 100 x 18 | message queue records (below) |
| 0x32826 | 3 x 8 | per empire: first message index, capacity, count (below) |
| 0x3283E | 2 | `msgs_shown_mask` (bit per empire), `news_shown` |
| 0x32840 | 16 | council state u16, next council turn u16 (25 at the start), race 13 strength level u16, invasion chance u16, save-block code u16, last event stardate u32, event delay u16 |
| 0x32850 | 0x42 | race 13 state (below) |
| 0x32892 | 6 | map view at saving (#61) |
| 0x32898 | 1000 | reserved, read and ignored |

Exceptions to "memory equals file": the **nebula** block (20 bytes at 0x31BEF) is rewritten after the load (the in-memory
copy is not the file bytes; the file layout is the one of #61, drawn pixel-exact) and the **options** inside the settings block (next section).

### Settings block (0x2E, 553 bytes)

The block is the one the game also keeps in its own settings file (a separate small file in the game folder, read at
start). A **load copies only the new-game parameters from the save and leaves every other byte at the player's own
value** (verified live 2026-12-15: after loading a save whose block was changed at +0x00, +0x11, +0x12 and +0xD2 those
bytes kept the player's values, while +0x02 and the parameters changed at +0xD3, +0xD4, +0xD7, +0xD9 took the save's
values). Offsets are inside the block (add 0x2E for the file offset).

| Block offset | File | Size | Name | Status |
|---|---|---|---|---|
| +0x00 .. +0x0D | 0x2E | 14 | option flags of the options screen (sound, music and display switches, 0 or 1) | player options, not part of the game state |
| +0x02 | 0x30 | 1 | `random_events`: the options screen's *random events* switch (1 = on, the default); named `options_restored` before #135: it is the only option byte the load takes from the save (the others in +0x00 .. +0x0D stay the player's) | verified live (new game options, #135) + load test |
| +0x11 .. +0x14 | 0x3F | 4 | switch and volume pairs (volumes 50 by default; slider position = value x 155 / 100) | player options |
| +0x15 | 0x43 | 1 | slot of the last save (255 = none); rewritten by the game on every save and load, ignore in diffs | verified |
| +0xB4 .. +0xB8 | 0xE2 | 5 | the switches of the battle's options panel, copied when a battle is set up: fast animations, legal moves, **missile warning (default 1)**, shield arcs, grid ([`tactical-combat-screen.md`](../tactical-combat-screen.md)) | player options: written into the save, not taken from it by a load; verified (#235) |
| +0xD2 | 0x100 | 1 | player option 0..4 (not restored, 0 in the saves seen) | player option |
| +0xD3 | 0x101 | 1 | `invaders_enabled`: race 13 attacks option (default 1); the turn logic runs the race 13 invasion check only when it is not 0 | static, equals the earlier live note (#48) |
| +0xD4 | 0x102 | 1 | `difficulty` 0 .. 4 (0 Tutor ... 4 Impossible, #48) | verified earlier |
| +0xD5 | 0x103 | 1 | `player_count`: number of empires (2 and 5 seen; equals the player table count in all 98 saves) | verified |
| +0xD6 | 0x104 | 1 | `galaxy_size`: 0 small (20 stars), 1 medium (36 stars), 2 large (54), 3 huge (71) | verified (98 saves; 2 and 3 by the options screen, #135) |
| +0xD7 | 0x105 | 1 | `galaxy_age`: 0 mineral rich, 1 average (the default), 2 organic rich (options screen, verified by memory reads, #135) | verified |
| +0xD8 | 0x106 | 1 | `tactical_combat_off`: 1 = tactical combat off (the harness saves have it on, the game default is off, #48 note) | static + earlier live note |
| +0xD9 | 0x107 | 1 | `civilization_level`: 0 pre-warp, 1 average, 2 advanced; selects the starting equipment | static, equals earlier note |
| +0xDA | 0x108 | 4 | `galaxy_seed`: RNG state at the start of the galaxy generation (shown as the map seed) | verified earlier |

The rest of the block (+0x16 .. +0xD1, +0xDE ..) holds the modem and network setup defaults and the player's other
settings; it is not game state and stays untouched by a load.

### Leaders (the pool, hired and offered)

The table at 0x19A9B is the leader pool of the whole game: 67 records, filled from the game's leader data file at
new game (names, titles, kind, tier experience and skill masks) and then changed by play. The field table is in the
part 2 section above (rows +35 .. +58, updated here). **Life cycle (status, +57), verified over 32 turns and one hire:**
`0xFF` (not in play) -> `4` (offered to empire `employer`, `timer` counts the age) -> `0` or `1` (hired: `1` while
travelling to the assignment with `timer` as the remaining travel turns, `assigned` = ship slot or star) -> `0xFE`
(dead). Marooned heroes start as `5` at a star (`assigned` = star number, 3 records in the start save seen). The AI hires
without an offer step (status `1` at once). The human's `leader_hired_flag` (player +0xE75) is set to 1 by a hire.
Experience grows by 1 per turn for a hired leader; the player's `last_hire_stardate` (player +0xE6A, u16 stardate x 10) is the
turn of the last hire (verified, #44).

### Events (36 slots of 9 bytes at 0x31FDA)

One slot per **event kind** (index 0 .. 35); a new event of a kind overwrites the slot of that kind. Record:

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0 | u8 | `subject` | empire number the event happens to, 0xFF none |
| +1 | u8 | `state` | 0 free, 1 just created, 2 ongoing, 3 finished (kept in the slot), 4 ongoing with an announcement due, 5 finished with an announcement due, 6 started with an announcement due |
| +2 | u8 | `timer` | turns until the effect (kinds with a delay), 0xFF or 0 otherwise |
| +3 | s16 | `target` | depends on the kind: planet number, colony, star, ship slot, technology id or an amount |
| +5 | s16 | `amount_a` | second value (remaining strength, second technology, ...), -1 none |
| +7 | s16 | `amount_b` | third value (initial strength, ...), -1 none |

Empty slot: `FF 00 00 FF FF FF FF FF FF`. State machine, static from the per-turn routine and **verified live for kind 6**:
at the start of each turn `5 -> 3`, `4 / 6 -> 2`; a slot in state 1 becomes 6 and its effect runs; the announcement screen
then shows slots in states 4 / 5 / 6 (`news_shown` in 0x3283F is set when that screen was shown). Every 20 turns (stardate x 10 divisible by 20) all slots are
cleared if none is free. Kinds with a delay get a `timer` of about 10 turns minus the difficulty value.

Kinds read from the code (others only as index): 0 gives one or two technologies (`target`, `amount_a` = tech ids) to the
subject; 1 changes a planet's type (`target` = planet); 2 an incoming impact on a planet with a countdown (`amount_a` /
`amount_b` remaining / initial strength, `timer` turns); 3 moves 50 .. 99 research points (capped at what the empire has
stored) into a tech reward; 6 gives `target` BC; 7 a planetary quake on `target`; 8 loses the officer of the ship `target`;
9 a hyperspace disturbance with an up-to-20-turn run; 0x0A an industrial accident on a colony; 0x0B lowers and 0x0C raises a
planet's richness (by 1 / 2 steps, capped); 0x10 disease outbreak and 0x11 population boom on `target`; **0x13 .. 0x17 the
five monster kinds** (`target` = star where it roams, `subject` the empire it was last seen by, `amount_a` its
remaining strength); the announcement-only kinds 0x1C .. 0x23 never leave state 5. **Slots 30 and 31 are not events** (2026-12-15, #109): they
store the domination tally (slot 30: subject = leading empire, state 6 when announced, target = its star count, byte +5 = phase 0..3) and a
timed roll (slot 31: state 6, word at +5 = `rnd(4) - 1`). Creation, effects and ending of every kind: [`../events.md`](../events.md).

*Live check 2026-12-15* (1.31 EN, headless, saved game of turn 16): writing `00 01 00 09 03 00 FF FF FF` into slot 6
(kind 6, `target` = 777) of the running game and ending the turn gave: treasury 245 -> 1035 (= +777 +13 income), the
announcement screen appeared, slot 6 became state 5 with `target` unchanged, `news_shown` 0 -> 1. The saves of all 32
observed turns had no active event (the random events start later).

### race 13 state (0x32850, 0x42 bytes), council and counters

Static, from the build-up and deployment routines; all zero in every save of the corpus (the race 13 build-up starts at
stardate 3500 + 25 turns and the first attacks come much later), so only the layout is established:

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0 | s16 | `invasion_pressure` | raised when a deployed fleet is smaller than the built one, then used in the attack chance roll |
| +2 / +4 | s16 | `offense_points` / `defense_points` | resource pools: at every 25th turn after a start delay the offense pool grows by `n x 100%` rounded up (n = number of the mark; 150% on Hard, 200% on Impossible), and a second amount goes to the defense pool, or to the offense pool when the defense is full (matches the earlier live note, #48) |
| +6 | 9 x s16 | `defense_ships0..8` | defensive ships built, by ship size 0 .. 8: the fleet of the battle at the extra star ([`../tactical-ai.md`](../tactical-ai.md) 17) |
| +0x18 | 9 x s16 | `offense_ships0..8` | offensive ships built, by size |
| +0x2A | 9 x s16 | `offense_deployed0..8` | offensive ships currently deployed, by size |
| +0x3C | u8 | `invasion_stopped` | the turn logic skips the invasion check when set (stays 0 in the saves) |
| +0x3D | u32 | `last_attack_stardate` | stardate x 10 of the last deployment (the arrival check compares with the current stardate - 1) |
| +0x41 | u8 | `player_mask` | bit per empire already handled by the arrival check this turn (cleared by the turn start) |

`invader_strength_level` (0x32844) and `invader_invasion_chance` (0x32846) are u16 parameters set during the build-up;
`save_block_code` (0x32848) disables saving when non-zero (0 in all saves); `council_session` (0x32840) is 0 in the saves of that time: 0 no council yet, 1 a meeting has run, 2 the human elected, 3 somebody else ([`../council.md`](../council.md)); and `next_council_turn` (0x32842) is 25 in every start save. **Counters seen over 32 turns:** `event_delay`
(0x3284E) 2, 3, 4, 5, then stays 5; `last_event_stardate` (0x3284A) 35000 (3500.0) all the time; history
step 2 and recorded turns = turn number (1 .. 32), history maxima (0x31C08 + 2k) start at 1 and rise when a graph value
exceeds them (4th maximum 2 -> 3 at turn 29).

### Message queue (0x3211E) and report queue

100 records of 18 bytes shared by the living empires (divided anew at the start of every turn, turn step 2; an eliminated
empire has none): with five empires each gets 20 (first index 0, 20, 40, 60, 80; capacity 20; count at 0x32836). A record starts with `kind` (u8, 0 .. 22) and `priority` (u8; a full queue
replaces the lowest priority); bytes +2 .. +9 depend on the kind, kind 0 has the planet in +2 and a subtype in +3 (all kinds:
[`../turn-reports.md`](../turn-reports.md) section 4); the other bytes are 0. The records are what the turn summary lists. A bit of
`msgs_shown_mask` is set when the empire has seen its list; when it counts after loading: [`../turn-reports.md`](../turn-reports.md) "When the list opens by itself". The spy report list (50 x 19 bytes, 0x31C12) is emptied at every turn start; its records are described under "Spy reports" in part 4.

### Player record map (static access sites, #77)

Named fields were added to `savecmp.py` where the use is clear. Fields marked *hypothesis* are named from the routines
that read them (not from an observed change).

| Offset | Size | Name | Status |
|---|---|---|---|
| +0x24 | u8 | `eliminated`: 0 for every active empire (tested by 67 routines: message sharing, ship slots, turn processing) | verified (written by hand: the losing clip plays, [`../videos.md`](../videos.md)) |
| +0x25 | u8 | `race_index` (5, 2, 6, 0, 10 in the five empires of the sample game) | verified (new games equal, [`../new-game-state.md`](../new-game-state.md)) |
| +0x26 | u8 | `color_index` (index into colour and fire-point tables) | verified (names and icons of the map in all eight colours, [`../galaxy-map.md`](../galaxy-map.md)) |
| +0x27 | u8 | `ai_personality` (earlier note, #67) | earlier |
| +0x28 | u8 | `control`: 100 for the human (111 of 111 saves), 0 .. 5 for AI empires (differs per game; the human test of 96 routines is `== 100`) | verified for the human, AI codes open |
| +0x29 | u16 | `home_planet`: planet number of the empire's capital | verified (the planet is owned by that empire's colony in 554 of 554 empire records of the corpus) |
| +0xC4 | 83 x u8 | state of every research field 0 .. 82 (1 .. 3) | verified (oracle, [`../research.md`](../research.md)) |
| +0x117 | 212 x u8 | **`tech_state[id]`**, `id` 1 .. 211 (index 0 unused): 0 locked, 1 researchable, 3 known (2 seen only in `area_state`) | verified: three completions in 36 turns changed 1 -> 3 and unlocked the follow-ups 0 -> 1 |
| +0x1EF .. +0x1F2 | 4 x u8 | `orion_flag`, `antares_flag`, `council_wins`, `eliminations`: parts of the final score | verified (score page and endings, [`../council.md`](../council.md) section 9, [`../videos.md`](../videos.md)) |
| +0x202 | u16 | `captured_colonists`: score part | verified (score page, [`../council.md`](../council.md)) |
| +0x204 .. +0x206 | 3 x u8 | +0x204 the empire that attacked it last (`FF` none; it gets the date of the fall, [`../council.md`](../council.md)); +0x205 and +0x206 two choices of a computer empire for research and ship designs | verified (oracle: [`../turn-sequence.md`](../turn-sequence.md), [`../ship-design.md`](../ship-design.md); new games equal) |
| +0x224 | u16 | `known_tech_cost` (s32): the sum behind the technology line of the history graph, made after the research step | verified (oracle and run, [`../research.md`](../research.md)) |
| +0x229 | 5 x u32 | one stardate for each empire, all 35000 at the start; a fallen empire gets its date in the record of the one that took it (the dates of the score page) | verified (start: new games equal, [`../new-game-state.md`](../new-game-state.md); [`../council.md`](../council.md)) |
| +0x89F | u8 | `government`: 0 to 7. A new game has 0, 2, 4 or 6 (4, 2, 6, 2, 0 in the sample), which selects one starting technology; the government technology makes it the next odd number ([`../research.md`](../research.md)) | verified (economy, research and race picks, oracle); 9600 saves of the original hold only 0 to 7 (read 2027-01-01) |
| +0x8A0 | 30 x u8 | race picks `pick_*` (signed percent or flag bytes; named one by one in part 5) | verified by use (economy, research, combat, growth routines) |
| +0x8DF | 4 x 350 | `history0..3` (graph data, #44) | verified (#44) |
| +0x5A1 | s8 | `pending_offer`: the leader record offered to the empire this turn (offer roll), -1 none; the human's popup / the AI's decision clears it | verified (oracle + live, #112, leaders.md) |
| +0xE6A | u16 | `last_hire_stardate` = stardate x 10 of the last offer made to the empire (not of the hire); 0 = never; the offer chance counts the turns since it | verified (#44; oracle #112) |
| +0xE71 / +0xE72 | u8 / u8 | council vote and surrender choice, 0xFF = none (255 in every save) | verified (oracle: [`../council.md`](../council.md); surrender: [`../hotseat.md`](../hotseat.md)) |
| +0xE73 | u16 | `event_luck_turns`: turns since the last good event of an empire (events routine) | verified (oracle, [`../events.md`](../events.md)) |
| +0xE75 | u8 | `leader_hired_flag`: set by hiring a ship officer with officer skill bit 0x10 or 0x20 (leaders.md) | oracle (#112) |

Still unnamed in the player record (1245 bytes): 0x00, 0x2B .. 0x31, 0x36 .. 0xA5 (counters and per-turn totals, 112
bytes, 6 vary), 0xB6 .. 0xC3, 0x1F3 .. 0x203 and 0x204 .. 0x322 except the rows above, the per-design tails inside the six
design slots, 0x578 .. 0x583, 0x58C .. 0x5A3, 0x5C4 .. 0x60E (research agreement values), 0x61F .. 0x626, 0x63F .. 0x68E,
0x6CF .. 0x6D6, 0x6DF .. 0x736, 0x737 .. 0x7EB (AI diplomacy bookkeeping, #67 arrays beyond k = 5), 0x7ED .. 0x896,
0x8BE .. 0x8DE (32 bytes, 31 vary over the corpus: set by the empire set-up), 0xE60 .. 0xE69 and 0xE76 .. 0xEA8 (cheat
and bookkeeping flags, 0 in all saves). The per-pair arrays of #67 explain most of 0x5C4 .. 0x896.

### Still open after this part

- Colony record 229 unnamed bytes (per-colony counters at +0x12E, building bit fields at +0x4C .. +0xB3, ...), star record 81
  (visit bits, specials), ship record 98 (the leader slot at +0x74 was found, #77 code: it holds the officer's record number).
- Event kinds without an effect description; the report record layout; the race 13 state with real values (needs a late game);
  the message record payload by kind; `galaxy_option` role; skill bit names; the options-block bytes (not game state).
- The first change of the AI hire rules (status 1 without an offer) was only seen for the first hire per empire.

## Named 2026-12-15, part 5: colony, star, ship and player record fields (issue #100)

Method: the economy, combat, research and galaxy-generator models (their documents name most colony and player bytes
in prose, but `savecmp.py` did not know them) cross-checked against the layout, then the original's own routines that
touch the remaining bytes (local decompiler output, not published), then statistics over the **98 distinct 1.31 saves**
of the corpus (36 turns of one game plus single-purpose saves; early game only). All names are ours (`savecmp.py`, the Ghidra
types regenerated). *Verified* = checked on the corpus (count given) or in the running game earlier; *static* = read from
code; *hypothesis* = name from the use only. No live run was needed for this part: nothing here changes a byte that the
turn harness had not already compared (the economy model reproduces every colony and player byte, #68 / #78).

Unnamed bytes per record after this part: colony **10** (all constant 0: +0xE1, +0xE3..+0xE6, +0xF1, +0xF7..+0xF8,
+0x12A..+0x12B; no routine found that reads them), star **27** (+0x17..+0x1E, +0x2B..+0x32, +0x3A, +0x65, +0x66), ship **0**,
leader 1 (+52), player **958** (was 1245; list at the end of this part).

### Colony record (0x169)

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0x01 | u8 | `reserved_for_empire` | 0xFF in every used slot; in a **free** slot the empire number the slot is reserved for (static, the slot-reservation routine of the new game; verified: the byte differs from 0xFF only in free slots, 623 of 34,000) |
| +0x04 | u16 | `slot_marker` | set to 0xFFFF together with `planet` and `owner` when the table is cleared (0xFFFF in every slot of the corpus, also used ones); role unknown |
| +0x06 | u8 | `disabled` | non-zero = the colony is skipped by almost every routine (41 routines test it, none sets it in the code that was read); 0 everywhere in the corpus |
| +0x07 / +0x08 / +0x0B | s8 / u16 / u8 | `morale`, `pollution`, `specialty` | #68 |
| +0x0C + 4k, k < **42** | 4 bytes | `pop_job[k]` | the pop list has room for 42 entries (0x0C..0xB3); the corpus never uses more than 16 |
| +0xB4 + 2r / +0xC8 + 2r, r < **10** | u16 / s16 | `growth_acc_race[r]`, `growth_race[r]` | races 0..7 = empires, 8 and 9 = the two special pop kinds |
| +0xDD, +0xDE, +0xDF | u8 | `food_per_farmer_x2`, `industry_per_worker`, `research_per_scientist` | #68 |
| +0xE0 / +0xE2 | u8 | `grows_food` (0xFF / 0), `effective_planet_type` | #68 |
| +0xEF / +0xF0 / +0xF2 | u8 | `food_upkeep`, `industry_upkeep`, `building_upkeep` | #68 |
| +0xF3 / +0xF5 | s16 | `food_received`, `industry_consumed` | #68 |
| +0xFB | u8 | `ai_bonus` (AI colonies: production bonus byte; others: population) | #68 |
| +0xFC..+0xFF | 4 x u8 | `food_group[0..3]`: pop upkeep groups in half units (owner race, other races, flagged others, kind 9) | #68 |
| +0x100..+0x103 | 4 x u8 | `industry_group[0..3]` (owner race, kind 8, other races, flagged others) | #68 |
| +0x104 + r, +0x10C + r | 8 x u8 each | `food_upkeep_race[r]`, `industry_upkeep_race[r]` | #68 |
| +0x114 | u8 | `replicated_food` | #68 |
| +0x115 + 2s, s < **7** | s16 | `queue[s]` | the queue has **7** slots (the build screen loops over 7); the eighth word is the next field |
| +0x123 | s16 | `last_completed` | -1 at the start of every production step, set to the item completed (0xFFFD = housing); the corpus shows it as 0xFFFF in 946 of 34,000 slots |
| +0x125 / +0x127 | u16 / **u16** | `production_progress`, `tax_bc` | (the old byte width of `tax_bc` was wrong, #68) |
| +0x129 | u8 | `auto_build` | 1 = the automatic builder picks the next item when the queue head completes; toggled by a button of the build screen and drawn as a marker on the production panel (static; the economy model lists the "autobuild" effect on it) |
| +0x12C | s16 | `bought_production` | carry / bought amount (#44) |
| +0x12E / +0x12F | u8 | `integration_progress` (0..239), `integration_state` (0, 3 and 4 seen; the turn turns 4 into 3, see economy.md) | #78 |
| +0x130 / +0x132 | s16 | `ground_infantry`, `ground_tanks` | #78 |
| +0x134 / +0x135 | u8 | `tank_counter`, `infantry_counter` | #78 (counts to 5, then adds one unit) |
| +0x136 + id, id 0..48 | 49 x u8 | `building[id]` | non-zero = present; ids are the building table ids |
| +0x167 | u16 | `last_scrap_stardate_x10` | stardate x 10 of the last building sale at this colony; a second sale in the same turn is refused with a message (*verified*, [`../colony-screen.md`](../colony-screen.md)). The stardate x 10 lives in a global that the colony pass also uses as a rotation offset |

### Star record (0x71)

**What *static* means in the tables of this part:** the name was read from the routines that use the byte. That the remake's turn writes the same values is checked since:
colony, star, planet, ship, leader and player tables equal the original's byte for byte over 1335 turns of eight real games (2026-12-23, [`../turn-sequence.md`](../turn-sequence.md)). So blockade, arrival,
hold and building masks, `artifact_flag`, `last_completed`, `auto_build`, `ai_target_mask`, `new_this_turn`, crew level and `ai_task` have the described values after a turn; what a screen does with them stands in its own document.

Masks hold one bit per empire (bit n = empire n). The galaxy generator document ([`../galaxy-generator.md`](../galaxy-generator.md))
already wrote `size`, owner mark, picture, class, lane bits, special, wormhole, the eight 0xFF leader bytes, the orbits and
the nebula flag; `savecmp.py` now has all of them.

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0x14 | u8 | `owner_mark` | 0xFF except at a home star (was `unk20`; galaxy generator) |
| +0x15 / +0x16 | u8 | `picture`, `color` | 0..2 picture, 0..6 class (colour) |
| +0x1F .. +0x27 | 9 bytes | `lane_blocked_bits` | bit = other star (4 bytes are used with 36 stars): the lane passes near a black hole (galaxy generator, verified there) |
| +0x28 | u8 | `special` | star special code; 10 is set together with planet special 10 (artifacts), 11 is the Orion star (a routine runs when the first ship arrives while no empire has visited it), 8 and 9 are used by the map code (9 is a temporary mark); other values 2..5 seen |
| +0x29 | u8 | `wormhole_partner` | star number at the other end, 0xFF none; **verified symmetric for 692 of 692 wormhole stars** |
| +0x2A | u8 | `blockade_mask` | bit = empire whose ships block the star (cleared and rebuilt each turn; economy: blockaded colonies) (static) |
| +0x33 | u8 | `visited_mask` | bit = empire that has explored the star; set by arrival and colonisation; **a superset of `colonized_mask` in 4,914 of 4,914 records**; the galaxy map draws the plain name for it |
| +0x34 | u8 | `arrival_mask` | bit = empire whose ship arrived this turn (cleared at the start of the movement pass; not exact in 550 of 4,914 records, stale between turns) (static) |
| +0x35 | u8 | `colonise_declined_mask` | bit = empire that is not asked to colonise for ships waiting here; set by declining the question and when a colony or outpost ship is completed here, cleared when one arrives (verified 2026-12-19, [`../colonise-question.md`](../colonise-question.md)) |
| +0x36 | u8 | `hold_mask` | bit = human empire that has already been told about a ship at the star; cleared when a ship is built there and when the star is looked at (static, hypothesis) |
| +0x37 | u8 | `controller` | the empire that alone has a ship of kind 1 or 4 at the star or a colony with building id 11 there; 8 during the scan, 0xFF = none or contested (4,638 of 4,914 are 0xFF) |
| +0x38 | u8 | `colonized_mask` | bit = empire with a colony at the star; **verified on 4,914 of 4,914** |
| +0x39, +0x3B, +0x3C, +0x3D, +0x3E, +0x3F, +0x40 | u8 | `mask_building45`, `mask_group_tech_b4`, `mask_group_tech_b0`, `mask_tech_aa`, `mask_tech_63`, `mask_building3`, `mask_building14` | summary masks rebuilt by one routine from the colonies at the star: bit = empire that has a colony with building id 45 (+0x39), with any of the three kinds 8, 40, 41 and knows tech #180 (+0x3B) or tech #176 (+0x3C), a colony and tech #170 (+0x3D) or tech #99 (+0x3E), a colony with building id 3 (+0x3F) or 14 (+0x40). The travel code tests +0x3D / +0x3E at both ends of a trip. All 0 in the corpus (early game) (static) |
| +0x41 | u8 | `ai_target_mask` | bit = AI empire that has chosen this star as its next colonisation target (set together with player +0x59E) (static) |
| +0x42 + n | 8 x u8 | `leader[n]` | colony leader record number of empire n, 0xFF none (#44) |
| +0x17 + n | 8 x i8 | `last_colony[n]` | orbit (0 .. 4) of the colony empire n looked at last here, -1 none; used when a click on a star opens the colony at once (**verified** 2026-12-19, #259). Only a click on a star and the change from colony to colony inside the colony screen (next / previous, a planet of the strip) write it; a colony opened from the colonies list leaves it (**verified** by saves 2026-12-23, #235) |
| +0x54 + 2k | 8 x u16 | `relocate_to[k]` | the star that gets the new ships empire k builds at this star, 0xFFFF none; the map draws a line (#259) ([`../fleets-screen.md`](../fleets-screen.md) "Orders", verified 2026-12-19) |
| +0x64 | u8 | `saved_special` | 0xFF at the prompt (galaxy generator) |
| +0x67 + n | 8 x u8 | `promised_to[n]` | the empire that empire n has promised this star to, 0xFF none; the map underlines the name (**verified** 2026-12-19, #254) |
| +0x6F / +0x70 | u8 | `nebula_flag`, `artifact_flag` | 1 = the star lies in a nebula; the second is set to 1 by the routine that places artifact planets (static, 125 of 4,914) |

Still unnamed: +0x2B..+0x32 (8 zero bytes, probably a per-empire array), +0x3A, +0x65, +0x66 (0xFF / 0).

### Ship record (0x81): the first 0x63 bytes are a design copy

The ship table's records start with a **copy of a design record** (same offsets as the six designs in the player record, part 2):
for 1,703 of 2,518 live ship records of the corpus bytes +0x10..+0x5B are identical to one of the owner's design slots (the
others differ through refits). The name is 16 bytes (the old 21-byte field covered the hull and the first stats). The ship
creation routine writes them, so the layout is certain.

| Offset | Size | Name | Meaning |
|---|---|---|---|
| +0x10 | u8 | `hull` | hull class |
| +0x11 | u8 | `ship_kind` | 0 ordinary ship, 1 the start ship that founds the first colony (the colony ship; 427 records), 2 and 4 two more special-purpose kinds (175 and 1 records). Kinds 1 and 4 count as star guards for `controller` / `guard_present_mask`; the economy skips kinds other than 0 in the hull sum and the command points |
| +0x12 .. +0x16 | u8 | `shield`, `drive`, `parsecs`, `computer`, `armor` | as the design (our save tools still call +0x12 `range_level` and +0x14 `shield`: #1679) |
| +0x17 | 5 x u8 | `specials` | special bits |
| +0x1C + 8j | 8 slots | `w{j}_id`, `count`, `count2`, `arc`, `mods`, `b6`, `ammo` | as the design weapon slots; `b6` = byte +6 of a slot, role unknown (varies in slots 2 and 3) |
| +0x5C | u8 | `picture` | picture index = hull class x 8 + a random 0..7 at creation for hull classes 0..3 (checked on the corpus), class 4 the same way, class 5 always 0x2B ([`../ship-design.md`](../ship-design.md), the design routines *verified (oracle)*, #131); copied to the combat record's picture field |
| +0x5D / +0x63 | u8 | `builder`, `owner` | equal (2,518 of 2,518) until a ship changes hands; the routines read +0x63, only scrapping compares the two |
| +0x5E | u16 | `cost` | cost of the ship (0x64 = 100 for the start ships) |
| +0x60 | u8 | `combat_speed` | 10 at the start |
| +0x61 | u16 | `built_x10` | stardate x 10 of the build (35000 at the start) |
| +0x6B | u8 | `trip_flag` = ignores nebulae (set by the move order when the fleet has an officer with a navigation bonus) | verified (routine oracle, #132) |
| +0x6E / +0x6F / +0x70 | u8 | `damage_shield_pct`, `damage_drive_pct`, `damage_computer` | damage to the systems: the combat record's shield points = max x (100 - damage) / 100, drive points likewise, computer points = max - damage (static, read by the battle loader; 0 in the corpus) |
| +0x71 | u8 | `crew_level` | the combat record's crew level; +1 when a ship is completed at a colony with building id 38, and `crew_experience` then takes the table value of the new level (static) |
| +0x72 | u16 | `crew_experience` | 0..120 at creation (random), at least 20 with the +0x8BD race pick; replaced by a table value when the level rises (verified: 41 different values in the corpus) |
| +0x74 | s16 | `leader` | the officer's leader record number, -1 none (#77) |
| +0x76 | 5 x u8 | `damaged_specials` | bit set = the special named by the same bit of `specials` is damaged (a special works when its bit is in `specials` and not here) |
| +0x7B / +0x7D | u16 | `armor_damage`, `structure_damage` | damage taken (the combat record's armour points = armour maximum - `armor_damage`, structure damage copied, kept below the structure) |
| +0x7F | u8 | `ai_task` | AI planner task of the ship (0 none; 3 and 7 seen on moving ships of the AI, 1, 4, 6 tested by the planner: 4 marks ships grouped for the move) (static) |
| +0x80 | u8 | `new_this_turn` | 1 when the ship was just completed; a ship with it set does not count as a user of command points. For computer empires the end of turn step 31 clears it on every ship (0x100828), so the second colony pass (step 34) already counts the new ship (verified 2026-12-17, #192: a remake without the clear saved command points used one lower); a human's flag stays until the human's report of the new ships (0xFE793, static). 0 in every save of the corpus |

### Player record (0xEA9)

Added: `freighter_capacity` +0x36, `freighter_spare` +0x38, `command_points` +0x3A, `command_used` +0x3C, `food_shipped` +0x3E,
`transport_count` +0x40 and the list `transport[0..24]` (25 u32 entries at +0x42 + 4k, ending at `population_total`: every entry takes 5 freighters
of capacity, byte 1 = planet, the high nibble of byte 2 a countdown: the colonists on their way, *verified* in [`../colony-jobs.md`](../colony-jobs.md)), the upkeep parts
`upkeep_*` +0xB8..+0xC2 (#68), the u32 `bc_upkeep` (+0xB4, was u16), `repeat_count[0..7]` +0x21C (research.md: completions of the
eight repeatable fields), `known_tech_cost` s32 +0x224 (the old note "330 in all empires" was its low byte), the research selectors
+0x205 / +0x206 (formerly "design theme bytes", research.md names them), `tech_gained_flag` +0x323, `supply_range` s16 +0x324 (formerly `ai_strength`; parsecs of supply range = the best known fuel cell, 4 / 6 / 9 / 12 / 255 or 0, recomputed when a technology is gained; the trip planner and the AI planning use its square x 900; #132), `ship_speed` +0x5A0 and `best_drive` +0x59F (#132), `stamp_x10[k]` u32 at +0x229 + 4k (set to the stardate x 10 for every
empire at the start; the date on which empire k fell, for the score page), `relation_tally[k]` u32 at +0x5EC + 4k (per other empire; the AI tests a 66 % ratio of two such
tallies), `ai_target_star` +0x59E, `research_fallback_flag` +0x59D (research.md), `fields_researched` +0x5E8, `hull_size_sum` +0x5EA,
`big_colonies` +0x60C, `tribute_received` u32 +0xE78, each design slot's `ship_kind` (+0x11) and `rating` (u16 +0x5C), and the 30 race
picks +0x8A0 .. +0x8BD as separate signed bytes: growth, food, industry, research, tax, defence, attack, ground, then light gravity
+0x8A9, heavy gravity +0x8AA, water-dweller +0x8AB, underground +0x8AC, half upkeep +0x8B0, no food upkeep +0x8B1, integration slow
+0x8B2 / fast +0x8B3, random-research +0x8B4, free-research +0x8B5, pollution-proof +0x8B6, trade +0x8B7, event-luck +0x8B9, fast ships +0x8BC and the
veteran / leader pick +0x8BD (names of the roles, not of any race; +0x8A8, +0x8AD..+0x8AF, +0x8B8, +0x8BA, +0x8BB are used by
the code but their role is open).

**Per-pair arrays, by access width** (static, from the load / access patterns of the routines; entries indexed by the other
empire, 8 entries): u8 at +0x58C (bit mask) and +0x58D (counters), +0x595 (mutual contact marker, see part 3), +0x61F, +0x64F,
+0x657 (55 uses), +0x6CF, +0x6E7, +0x717, +0x71F, +0x727, +0x72F, +0x74F, +0x75F, +0x767, +0x787, +0x7AF, +0x7E4, +0x7EE ..
+0x80E; s16 at +0x63F (tribute settings), +0x65F, +0x66F, +0x67F, +0x6EF, +0x6FF, +0x737, +0x777, +0x7B7, +0x817, +0x827, +0x837,
+0x847; u32 at +0x857. Roles of these arrays are open (they are the AI diplomacy bookkeeping).

**Still unnamed in the player record (958 bytes, 105 vary in the corpus)**: 0x00, 0x2B..0x2F (0x2B: s16, the number of a human's computer in a network game,
-1 = none, [`../hotseat.md`](../hotseat.md); tested against -1 by the "players with a pending ..." counter), 0x1F3..0x203, 0x204, 0x207..0x21B, 0x228, 0x249..0x320, 0x337, 0x39A, 0x3FD, 0x460, 0x4C3
(design tail bytes), 0x578..0x58C, 0x59F..0x5A3 (AI choices made at start: best known item at 0x59F), 0x5C4..0x5E7, 0x60E, the arrays
above, 0x89C..0x89E, 0x8BE..0x8DE, 0xE5F (0x4F at the start: graphs and page of the information screen, [`../info-screen.md`](../info-screen.md)), 0xE61..0xE6C.., 0xE76..0xEA8 and the part of the
0x5C4..0x896 block not named in part 3.

### Event effects and the report record

Not finished in this part: the 36 event kinds are described in part 4 (kinds named from the effect routines).

## Open from the verification plan

(The remake builds the whole state of a new game in this layout, compared byte for byte with saves the original wrote after a new
game: [`../new-game-state.md`](../new-game-state.md), issue #182.)


Done: steps 1, 2 and 4 for colony, player, ship table, designs, BUY, tax, leaders, diplomacy and the tail tables (above). Open:
step 5 (1.50 line). The other points that stood here are answered: research target, leader skills, histories, colony +0x12E, specials and weapon modifiers (the tables above,
[`../leaders.md`](../leaders.md), [`../ship-design.md`](../ship-design.md)).

### Spy reports (0x31C10, #269)

`u16` count at 0x31C10, then up to 50 records of 19 bytes at 0x31C12. They are **not empty in every save**: 12 of 37653 saves of the original that were written while
the reports of a turn were still open hold some (*verified* 2026-12-19). The turn appends two records for every successful spy deed (one for each side) and empties
the list at the start of the next turn. Record: +0 kind (1 told to the spy's own empire, 2 told to the victim), +1 `s16` empire that is told (0xFFFF once the empire has seen
it), +3 0 theft / 1 sabotage; kind 1: +4 `s8` the empire that is blamed (-1 none), +5 victim; kind 2: +4 `s16` the empire named as culprit; +6 theft: `u16` technology,
sabotage: planet (u8), +7 sabotage: building number; the other bytes are 0 or stale stack bytes. The windows: [`../turn-reports.md`](../turn-reports.md) section 8.
