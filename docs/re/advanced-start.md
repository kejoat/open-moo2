# The advanced start: extra colonies of the galaxy generator (issue #149)

Status 2026-12-15. How the 1.31 original makes the extra colonies of the advanced start (tech level 2 of the options
screen) while it builds the galaxy, in own words with own names ([`labels.csv`](labels.csv)); no listings, no game texts.
Model: `Generator.advanced_colonies` and `settle_colony_stars` in [`original/tools/galaxygen.py`](../../original/tools/galaxygen.py);
C++: `advanced_colonies` in `src/sim/src/galaxy_generator.cpp`, numbers in `data/rules/classic-1.31/galaxy.rules`
(`galaxy.advanced_*`). Companions: [`galaxy-generator.md`](galaxy-generator.md), [`new-game-sim.md`](new-game-sim.md).

**Verified (2026-12-15, headless DOSBox Staging 0.83.1, English 1.31 install):** see "Verification runs" at the end. For
those new games the model makes the **same random draws** (every `n` and every state, from the reseed of the step to the
last wormhole and stranded leader draw) and the **same star and planet tables** (all fields the generator writes) and the
same colony table (owner and planet of every colony) as the original. Differences that are not the generator's business
are listed under "Not part of the generator". Everything below is *verified* unless marked *hypothesis*.

## Where the step sits

New-game routine, after the home worlds: planet limit, black hole marks, **the colony step (only when the start option is
advanced)**, then monsters, monster ships, wormholes, the leader offers of the advanced start and the stranded leaders.
The step **reseeds the generator with the galaxy seed** first (so its draws depend only on the seed and on the galaxy so
far) and draws from this stream until the end of the generator; the other steps after it therefore see a changed stream
(the monster count, the monster ships, the wormholes and the stranded leaders differ from the same galaxy without the
step, and the ship table slots of the start fleets shift by the number of monster ship records).

## Data of the step

Per empire (`p`), sizes for 8 empires, 72 stars and 360 planet slots:

- a star list: for every star `k` the star number or "none" and a distance (9999 = not known);
- a list of up to 360 **planet records**: own-star flag, neighbourhood part, worth (signed 32 bit), planet number (-1 none),
  taken mark; initially all zero with planet -1, except the record at index = the home planet's number (a quirk: the home
  planet's number is used as list index), which holds flag 1, worth -32766, the home planet and mark 1;
- counters: planets listed, planets chosen so far, the largest distance seen (`far`, below) and a flag per planet that it is
  listed (the stars of the list are counted too).

Global: the parsec table (`parsecs(i, j)` of the generator, 0 on the diagonal and outside the stars), a flag per planet
(the empire that chose it, -1 none) and an owner per star (the empire with a colony there, -1 none; initially the empires'
home stars).

**Colonies per empire** `L = ((stars / 2) x 10 / empires + 9) / 10 - 1` (integer divisions; 3 for 20 stars and 3 empires).

## 1. Lists and worth (the same routine runs at the start of every round)

For every empire in turn:

1. `far` = the largest distance from the empire's home star to any star, **kept as a running maximum across the empires**
   (the variable is not reset between them: a quirk) and stored in every empire's record.
2. For every star `c` (1 and above, not a monster star, with an own colony: the star owner of `c` is this empire) every
   star `s` (1 and above, not a monster star, at most `galaxy.advanced_near_parsecs` = 9 parsecs from `c`) is entered in the
   star list with the smallest distance seen to any own colony.

Then, for every empire, every star of the list with a distance of at most 9 and a number above 0 adds its planets (kind
planet, not yet listed by this empire, **no colony**) at the end of the planet record list (the record is cleared first).
The list only grows; planets already listed stay where they are.

Then the worth of every listed record is computed (0 if some empire has chosen the planet already; flag, neighbourhood
part and worth otherwise) and the **whole table of 360 records is sorted** by worth, best first, with the C library's sort
(element size 10, so the pivot is swapped to the front: `watcom_qsort(..., true)`). Records beyond the listed ones keep what
they had (worth 0, planet -1, or stale copies, see below) and take part in the sort: a quirk that can push real records out
of the first `count` places.

**Worth of a planet to an empire:** `w` = the AI's free planet worth (a population room, mine and food values, special,
climate and gravity factors; the rule values are `galaxy.advanced_*`, the formula is written down in
[`ai-colonies.md`](ai-colonies.md) as "planet worth"), as 16 bit; `ex = (proximity x w) / 100` as a signed 16 bit
number, where the **proximity bonus** is the sum, over the empire's stars with an own colony, of 20 (1 or 2 parsecs from
the planet's star), 10 (3 or 4) or 5 (5 parsecs); if the empire has a colony at the planet's own star, `w = w x 67 / 100`
and the flag is 1; result `w + ex`. A planet number of -1 gives -1 as such, but the list build gives a record of planet -1 (unused or stale) worth 0: the original tests the choice flag table at index -1 (the byte before it), which is not 0xFF (verified 2026-12-16 by copying the unsorted record table before the sort: with worth -1 the order of equal worths differed in round 3 of a 5-player game). The inputs from the empire are: the growth pick (+0x8A0),
underground, poor food, pollution-proof, water-dweller, low and heavy gravity picks, no-food, and three technologies (the
population plus technology, the food technology and the gravity technology: each known or not). For an average empire none
of the three technologies is known (checked for all recorded empires; they come from the start technology assignment, which
is not modelled: the caller supplies them).

## 2. Choosing the planets (rounds)

Rounds repeat until no empire is left. Each round:

1. lists and worth are rebuilt (section 1);
2. the **order** of 8 slots (the empire numbers, -1 in the unused slots) is shuffled: 12 swaps, each two draws `rnd(8) - 1`,
   swapped when different;
3. for every slot in turn, if it holds an empire `p`: the **best listed planet** the empire may still take is looked up
   (below). None: the empire is removed (`left` - 1, **the entry with index p of the order is set to -1, not the entry just
   handled**: a quirk). Otherwise the planet is marked as chosen by `p` and `p` owns the planet's star;
4. if **every** empire got a planet this round: for each empire the record is marked taken, its worth set to -32766 and
   replaced by the last listed record (the list shrinks by one: the old last record stays as a stale copy at its place);
   the chosen counter grows, and an empire that reached `L` is removed. If **some** empire got none (also if it was removed
   before), the whole round is undone for the flags, with the quirk that the **list index is used as the planet number**
   (so other planets' flags are cleared), and the step ends.

**Best listed planet** of an empire: none if it chose `L` already; reach `r` = the larger of `far x 40 / 10` (integer) and
`galaxy size + 9`; the first listed record (in sorted order) whose planet is not chosen, whose star has no colony of another
empire, and whose star is at most `r` parsecs from the empire's home star.

## 3. Improving the planets

The empire with the highest average worth (`average = worth of its chosen planets x 10 / chosen count`, strict `>`, empire 0
when all are 0) is the reference. For every other empire in turn, every chosen planet in planet order is changed until the
empire's average reaches 90 % of the reference's:

- if the empire has fewer planets with the special gold, gems or artifacts than the reference, the planet and its star have no
  special, and it is not the empire's home planet of a race with the artifacts trait: up to 100 rolls of the special picker
  (without applying; **the picker's side effect on the stranded leader counter stays**); the first roll that is one of
  gold (4), gems (5) or artifacts (10) is applied to the planet and the star. After this an average check;
- then up to 6 times: a weighted pick between three weights (4 - size, 8 - climate type (at least 0), 4 - mineral class;
  weights as bytes, the sum 0 stops the planet): size, climate type or mineral class +1 (limits 4, 9, 4), that weight - 1; the
  farms and food of the planet are recomputed (the same routine as when a body is made; gravity is **not**); after each an
  average check.

An average check that reaches the goal ends the empire's improvement (the reference empire itself is not changed).

## 4. Making the colonies and the settling step

All chosen planets get a colony in planet order (colony number = the next one after the home colonies; no draws): the
planet's colony field is set. The original's colony set-up for a non-home colony also adds buildings; their effects on the
planet table are listed under "Not part of the generator".

After the whole galaxy (monsters, wormholes, stranded leaders) a **settling step runs for every colony** (also the home
colonies): a star special of 2 or 3 (the star specials) vanishes; natives or a splinter colony (6, 7) vanish with the
specials of all planets at the star; a stranded leader at the star (8) is released and the special vanishes; artifacts (10)
set byte +0x70 of the star. (Only the home colonies did something here before; with extra colonies it changes the stars of
the extra colonies.) The model does it at the end of the run, the C++ too.

## Not part of the generator (seen in the recorded tables, not modelled here)

- The star byte +0x33 (the bits of the empires that have seen the star) and the star owner bytes of non-home stars come from
  later steps.
- The food of colonised planets: with some buildings of the new colony (a soil building, +0x10 of the planet record = 2) the
  planet's food per farmer is 1 higher than the generator makes it. It belongs to the colony set-up of the economy.
- The 38 technologies of an advanced start empire and the leaders offered to the empires (own draws after the generator).

## Open points

- The proximity sum reads the star owner of "star -1" for list entries without a star (the byte before the owner table). The
  model counts it as "no owner"; if that byte held an empire number the bonus would differ; no recorded game showed that.
- The route when the choosing aborts (the quirk with the list index as planet number) was not met in the recorded games
  (always every empire got its planets); the model follows the routine.

## Verification runs (2026-12-15)

See the table in [`galaxy-generator.md`](galaxy-generator.md) ("Advanced start").
