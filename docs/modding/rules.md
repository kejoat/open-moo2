# The numbers of the rules

```json
{ "set": { "council.interval": 20, "economy.building_cost.7": 45, "design.hull.2.0": 300 } }
```

A name is the table and the place in it, counted from 0:

| Table | Written as |
|---|---|
| a single value | `council.interval` |
| one row | `economy.building_cost.7` = column 7 |
| rows and columns | `design.hull.2.0` = row 2, column 0 |

**Which there are:** `openmoo2-tool mod rules` lists every table with its lowest and highest allowed value and the numbers of today; `mod rules design`
only those that begin so. What rows and columns mean stands above each table in the files of
[`data/rules/classic-1.31`](../../data/rules/classic-1.31); they also lie beside the installed program, in the folder `data`. Buildings, technologies, weapons and hulls are numbers there.

The numbers are those of the original (version 1.31). Rules that are no number (in which order something happens, which building gives which bonus) are
part of the program and cannot be changed.

## Pairs

A few places of a table allow less than the table as a whole, and `mod check` says so: the divisor of a skill (`leaders.skill.N.3`) is at least 1, the lowest
damage of a weapon is not above its highest one (raise `combat.weapons.N.4` together with `.3`), and every armour leaves some hit points.
The price of a hull (`design.hull.N.0`) is at most 20000, a technology has a number from 0 to 211, and each of the eight research branches stands
once in `research.column_order`. The `design` numbers end at 32767, and with a mod every sum made of them or of the battle's numbers stops there
(prices and hit points never fall below 0; a reduction stays one). Some are kept in one byte and end earlier: the marines and the weapon counts
of a hull (`design.hull.N.3` to `.7`) at 127, the speeds of a drive (`design.drive.N.13` to `.24`) at 120, its parsecs (`.25`) at 250.
`design.ai_weights`, `ai_devices`, `ai_wish` and `weapon_flags` are no prices or sizes and keep their wider limits.

A game that was saved with a number that is no longer allowed still opens: the number is limited, and the log says so.

With numbers of your own the leaders keep to the four places for each kind (#2117): a start offers no more than that, however high
`leaders.offers_per_empire` is, and an older game with an offer that has no place opens without asking and takes no money. The price of a leader and a
hero's discount end at 32767. The pay follows `leaders.cost_scale`, as the price does.

A building that replaces another one costs less by the price of the replaced one (`economy.building_cost`), so a changed price counts there too.

Two things stand in tables but belong to the program: the date a game begins at (`*.start_stardate`) cannot be changed, and the value of a leader's skill
(`leaders.skill.N.2` and `.3`) changes only what the window shows, but for the two skills that train crews. `mod check` says both.

Some numbers stand in two tables, one for a screen and one for the battle: the top damage of the weapons (`combat.weapons.N.4` and `design.weapon.N.5`),
the hit points of the hulls (`design.hull.N.2` and `combat.hull_tactical.N.0`), the speed of the drives, the range of the fuel cells, the
food and the upkeep of the climates and some more. Change both. The check tells you the other name.

What a pick of an own race gives stands in `newgame.pick_remap` (play) and `race.stat_amount` (the description of the race); food is five, industry
and science ten and tax five times the number there. Change both. The score takes them from `newgame.pick_remap`, so `endgame.pick_codes` changes
nothing, and `endgame.pick_budget` changes only the score, not the points of the screen for an own race. `mod check` says all of this.

## Battle behaviour

These settings apply in the Remake. For example, give the second rack seven launches, add 30 space to that
rack, and set the radius of a particular blast against ships to 120 tactical pixels.

```json
{
  "set": {
    "design.rack_shots.1": 7,
    "design.rack_space.1": 30,
    "combat.blast_ships.2": 120
  }
}
```

| Tables | What they change |
|---|---|
| `combat.missile_speed`, `combat.missile_defence`, `combat.missile_hp`, `combat.torpedo_hp` | Flight speed, defence bonuses and points needed to destroy a unit. The last missile speed entry is the bonus from the fast modification. |
| `combat.fighter_speed`, `combat.fighter_hp`, `combat.fighter_shots` | Flight speed, armour-scaled hit points and number of attacks for flyer types 28–31. Type 28 is spent after one boarding attempt and its number of attacks is fixed at 1. Types 29–31 return after their attacks. |
| `combat.flyer_defence`, `combat.torpedo_loss` | The speed multiplier used for stack defence, the bonus to fighter beam attack, and the damage lost per cell for each of the two dissipating torpedoes. |
| `design.rack_shots`, `design.rack_space`, `design.rack_cost` | Launches and the additions to space and price for each of the five rack choices. Saved designs keep their rack choice. |
| `design.arc_space`, `design.arc_cost` | Beam surcharges in percent for a side arc and an all-round arc, respectively. |
| `combat.weapon_reach`, `combat.tractor_reach`, `combat.tractors_to_hold` | Distance bands for beams and torpedo 19 in column 0, and torpedo 40 in column 1. The tractor rows set how far a tractor can keep holding and how many tractors stop each hull class. |
| `combat.blast_ships`, `combat.blast_stacks` | Separate radii for area weapons and ship explosions. Each radius uses tactical pixels, with 20 pixels per cell. Zero takes the radius from the effect picture. |
| `combat.speed_bonus`, `combat.minimum_speed` | Contributions from drives, the fast-ships trait and the engine device, and a speed floor for mobile ships, including those partially held by slowing beams. Stopped ships stay stopped. |

One range band is three tactical squares. A tractor uses its reach to catch a ship and to keep holding it.
Plain armour gives a fighter half its listed hit points, with at least one.
Missile bases use rack column 1 and orbiting bases use column 4, counting from zero.
Modded torpedo loss counts the current round's flight, with the last cell left out before impact.
The computer's estimate and the forecast adjust their standard figures by the change in loss for that leg.

In Remake, `movement.fast_ships_bonus` also sets the parsecs written into newly made fast-ship designs.
Kept designs with the old two-parsec bonus are still accepted. Older recordings made with a custom bonus
can play differently with that mod active. Classic uses two parsecs.

`mod check` reports a value outside its bounds or a mismatch between paired drive rows. With Tactical Combat
off, calculated fights use their own hull-based volleys and the drive contribution to defence. They have no
tactical distances, firing arcs, or separate fighter sorties. Changing what weapons a fighter can carry is a
separate change.

## What to think of

- **The computer players** use your numbers, too, but judge weapons and buildings partly by fixed values of their own. They may never build a weapon you
  made strong.
- **Numbers of the galaxy** (`galaxy`, `newgame`) only count when the galaxy is made. If no galaxy can be made of them, the new game says so, and the log
  names the table. `galaxy.size`: 1 to 72 stars, a map of at most 1518 x 1200, a scale of 10 to 30. With few stars on a large map, "Stars (factor)"
  and the widest shapes together can still ask for a map that is too wide.
- **Rule options** (the Rules window before a new game) work on top of your numbers.
- Try a new mod for some turns. The limits keep the game from breaking, not from becoming dull.
- A name that is once in this list stays valid in later versions of the game.
