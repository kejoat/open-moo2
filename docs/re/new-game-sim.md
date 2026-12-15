# The simulation part of a new game: leader draws, computer players' races, start fleets (issue #145)

Status 2026-12-15. How the 1.31 original sets up the empires before the first turn, in own words with own names
([`labels.csv`](labels.csv)); no listings, no game texts (race, ruler, ship and design names come from the player's data and
are only referred to by number). Model: [`original/tools/newgame_sim.py`](../../original/tools/newgame_sim.py) (tests
`original/tools/tests/test_newgame_sim.py`, rule file generator `newgame_gen.py`, routine check
`original/tools/oracle/check_newgame.py`). C++: `sim/new_game_start.cpp` and `data/rules/classic-1.31/newgame.rules`
(rule tables, numbers only). Companion: [`new-game.md`](new-game.md) (the screens), [`galaxy-generator.md`](galaxy-generator.md).

**Verified (2026-12-15, headless DOSBox Staging 0.83.1, English 1.31 install):** 9 new games with a fixed galaxy seed (the
seed variable written at the main menu, [`rng.md`](rng.md); every `rnd` call recorded with its caller as for the galaxy
generator): tutor to impossible, 2 to 8 players, all three start options, 6 different human races. For all of them the model
makes **the same random state before the first computer player's draw and after the last one**, the same races, banners,
ruler name indexes and both pick blocks of every player, the same leader skill masks and technology numbers, and the same
ship table records (every byte except the name and the picture byte, see below). The routine oracle (Unicorn, 1,500 random
cases per check) agrees for the skill roll, the race customisation and the ship record; with a planted model error the checks
fail. Everything below is *verified* unless marked *hypothesis*.

## Order of the draws

The new-game routine seeds the generator (fixed-seed option or the clock), takes this state as the **galaxy seed** and then
runs, all from this one stream: the **leader set-up** (below), the **empires' set-up** (below) and the AI personalities
(not part of this issue). Only after that does the galaxy builder reseed with the galaxy seed. So the computer players'
races depend only on the seed (and the settings), never on the galaxy; the galaxy depends on them through the home world traits
of the races (the picks, see below).

## Leader set-up draws

Four numbers decide the first draws of every game, in this order (about 110 draws in the recorded games; the
count varies with the rejection sampling):

1. leader record 0x29 (a colony-leader hero): skill roll, kind 2, 5 skills, with the common-skill draw;
2. leader record 0x34 (an officer hero): skill roll, kind 1, 5 skills, with the draw;
3. leader record 0x41: two random technology numbers: `rnd(102) - 1`, then `rnd(102) + 0x65` (stored as bytes).

**Skill roll** (`leader_skills_roll`): both output masks start 0. For each of the `count` skills: with the flag, one
`rnd(7)`; a result below 3 makes it a **common-skill roll** (kind 0 is one anyway), otherwise a roll of the kind. Then
the 27 pairs of the 54-entry skill table (mask, kind) are walked in order: a pair counts when the kind of its **first**
entry matches (common roll: kind 0) and neither of its two masks is in the set of that roll yet; the `n`-th counting pair
is taken when `rnd(n) == 1`, and then its second entry instead of its first when `rnd(2) != 1`. The chosen mask (entry 0
when no pair counted) is added to the set of that roll: the common set is leader record +0x26, the kind set +0x2A. Table:
`newgame.skill_mask`, `newgame.skill_kind`.

## Computer players (`new_game_players_init`)

Players are made in index order (the human is player 0 and only keeps what the race and banner screens gave). Per **computer
player**, with `earlier` = the players with a lower index:

1. **Race:** `rnd(13) - 1`, again while an earlier player has it. (Not "the k-th unused race": a rejected draw costs a step,
   which changes everything after it.)
2. The race's 31 pick bytes (the premade record of the player's data, see [`new-game.md`](new-game.md)) are copied into
   **both** pick blocks of the player record (+0x89F and +0x8BE).
3. **Customisation** (`race_variant_picks`), **hard and impossible only:** `rnd(3) - 1` picks a variant. The table
   `newgame.race_custom` (per race, level = difficulty - 3, variant: a count and pairs "pick index, value") sets picks in
   both blocks; `newgame.race_extra` (same shape, shorter) sets picks in the **second block only**. Customisation can
   change picks 10 and above, which the galaxy generator reads (low or high gravity, aquatic, large home, minerals,
   artifacts, no food world), so a hard-level computer player's home world can differ from the plain race.
4. **Re-map:** picks 1..9 of both blocks (value 0 stays 0): new value = `newgame.pick_remap[3 * k + old]` (old values 1..3 or
   negative; *hypothesis:* small steps that become the percentage-like values the economy reads). *The human's picks
   are re-mapped too* (seen in the player record; done by the race screen, which the model puts into `draw_players`).
5. **Banner colour:** `rnd(8) - 1`; while an earlier player has it, the next colour upwards (wrapping at 8) is tried.
6. **Ruler name:** `rnd(8) - 1`; the name is record `8 x race + k` of the race name table of the player's data.

Order of the draws per computer player: race (1 or more), customisation (hard levels), banner, name. The human keeps the
banner and race the screens chose; the remake takes banner 0 until the banner screen exists.

## Start fleets

Which ships an empire starts with depends on the start option (the "civilisation level" of the options screen). The ship
records are made by `ship_create`: owner, design slot and colony; it takes the first slot of the owner's table that is
free (the callers mark the slot at the ship count with the owner first), so the ships fill the table from the front.

| Start option | Ships per empire | When | Order in the ship table |
|---|---|---|---|
| pre-warp | none | | |
| average | three: two of design slot 0, one of slot 5 (the colony ship design) | with the home colony of each empire | home colonies in **star order** (ascending star index); the monster ships come after (the monster step runs later) |
| advanced | by a budget, below | after the galaxy and the monsters, last empire first | after the monster ships; empires from the **last to the first**, each empire's ships best class first |

**Advanced start budget:** the budget is the **lowest command point total of all empires** (player record +0x3A, after the
colony calculation; the same for every empire). Class cap = `(budget - 2) / 2` (truncated towards zero), at least 0; a cap
of 4 or more becomes 3, or 4 when the empire knows technology #186 (state 3, record byte +0x1D1). One ship at a time: slot =
`min(budget left - 1, cap)`, the budget left shrinks by `slot + 1`, until it is 0. Examples: budget 9 gives slots 3, 3, 0;
budget 11 gives 3, 3, 2 (4, 4, 0 with the technology). The same loop gives every empire the same ship classes. The advanced
start also sets the treasury to `(pick 5 + 2) x 100` BC (pick 5 = the race's money pick; 200 BC for a plain race), marks the
stars in normal range as seen and sets the freighter capacity from the command points; only the treasury is in the model.
A budget of zero or less never happens (the model makes no ships).

**Ship record (0x81 bytes):** the 99-byte design copy of the empire's design slot (the same layout as a design slot), owner
at +0x5D and +0x63, mode 0 (in a system) at +0x64, star (u16) at +0x65, x and y (u16) at +0x67 and +0x69 (the star's
position), 0xFFFF at +0x74, everything else 0. The stardate x 10 at +0x61 (35000) comes from the design. Differences from the
design slot seen in the saved game: the **name** gets " n" appended (n = how many ships of the same hull class the empire made
before, counted per empire and hull class in player record +0x578 + 2 x hull; only with Tactical Combat off, which is the
default: with it on the name stays the design's) and, in the advanced start, byte +0x5C (the picture of the design, which a
later design refresh changes) is the design's value of that moment.

**Command points** are an economy value (colony calculation) that the model takes as an input; the remake computes them from
its economy once the home colonies exist.

## Rule tables (`newgame.rules`)

`newgame.races` 13, `banners` 8, `names_per_race` 8, `custom_first_difficulty` 3, `custom_variants` 3, `leader_tech_range`
102, `start_stardate_x10` 35000, `fleet_average` (0 0 5), `advanced_cap` 3, `advanced_cap_tech` 4, `advanced_tech` 186,
`advanced_treasury_add` 2 / `unit` 100; tables `skill_mask` and `skill_kind` (54), `pick_remap` (31),
`race_custom` (13 x 170), `race_extra` (13 x 50). Equal in 1.30 and 1.31 (the generator reads the data object of the
program). Written by `newgame_gen.py`.

## Open points

- **Advanced start: extra colonies not modelled.** The advanced start makes extra colonies for every empire (a reseed with the
  galaxy seed, then a planet choice) after the home worlds and before the monsters are placed. The generator does not do this
  step yet (as noted in [`galaxy-generator.md`](galaxy-generator.md)), so for an advanced start the galaxy after the home worlds
  (monsters, wormholes, stranded leaders) and with it the **number of monster ship records** can differ from the original's:
  that number only shifts the ship table slots of the advanced start fleets (the ships, owners, designs and positions are
  right). The data-gated test takes the original's monster count for advanced starts. Tracked in issue #149.

- The home star **order** of the average start is the order the home colonies are made in the galaxy step (ascending star
  index): verified in 9 games; the C++ takes it from the generated galaxy (`home_stars`).
- The command points at the time of the advanced start come from the economy; the remake's own economy values for them at
  game start are not checked yet (the parity test feeds the original's).
- Network games and the custom race (the race screen for it does not exist) are not covered.
- Other languages and the 1.40b / 1.50 builds were not examined.
