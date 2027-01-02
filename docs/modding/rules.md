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

The numbers are those of the original (version 1.31). Rules that are no number (in which order something happens, which technology gives a thing) are
part of the program and cannot be changed. For some of them the Rules window has a switch, and a mod can set that: "Switches" below.

## What a colony gets

Each building, technology and government has its numbers in the area `economy`. This mod makes the building with the number 21 feed five people, lets the one with
the number 20 lift morale by 30 percent, gives the sixth government cheap ships, and trade goods pay three quarters:

```json
{
  "set": {
    "economy.building_food.21": 5,
    "economy.building_morale.20": 6,
    "economy.government_ship_price.5": 9,
    "economy.trade_goods_percent.0": 75,
    "economy.tech_morale": 2
  }
}
```

**Buildings.** One row for each, column = number of the building (1 to 48). Any building that stays in a colony may give any of it, also one that gives nothing today. Numbers for 11, 17,
18, 37, 44 and 48 have no use, and `mod check` says so: 18 is never built, and the others change or settle a planet and are gone. 9, 20 and 31 cannot be built under the governments 6 and 7.

| Table | What the building gives |
|---|---|
| `building_farmer_food` | food of one farmer, in halves, where anything grows |
| `building_worker_industry` | industry of one worker |
| `building_scientist_research` | research of one scientist |
| `building_food`, `building_industry`, `building_research` | for the colony, without anybody working for it |
| `building_industry_per_person` | industry for each inhabitant, whatever he does |
| `building_money_percent` | percent more of the taxes and of the money of a planet special |
| `building_morale` | morale in steps of 5 percent; the two barracks have `barracks_morale`, by government |
| `building_clean_percent` | percent of the pollution it takes away; several take it one after the other |
| `building_replicator` | 0: industry for one food (at least 1), 1: BC for one food, in the building that makes food of industry |
| `building_integration` | how fast the building for conquered people assimilates them: 240 make one loyal |
| `building_cost`, `building_upkeep` | price and upkeep |

**Technologies:** `tech_barren_food` (a farmer where nothing grows, in halves), `tech_worker_industry`, `tech_scientist_research` (only the empire's own race), `tech_tolerance_percent` (more
pollution that does no harm), `tech_money_percent`, `tech_low_government_morale` (governments 0 to 3), `tech_morale`. Which technology it is stands above the table.

**Governments**, column = government (0 to 7): `government_food`, `government_industry` and `government_research` in steps of 5 percent of what people make, `government_money_percent`,
`government_ship_price` in twelfths of the price (12 = all of it), `government_morale`.

**People and planets:** `scientist_research` (before everything else), `android_work` (farmer in halves, worker, scientist), `native_food` (in halves), `mixed_races_morale`, `head_tax` (one
inhabitant, in quarters of a BC), `special_money` and `special_research` (column = planet special), `pollution_loss_percent` (of what the planet does not bear), `trade_goods_percent` (without and
with the trait for trade).

- The boxes of the colony screen, the tooltips, the encyclopedia and the computer players take the same numbers. The game's own help text of a building keeps its words.
- One worker or scientist makes at most 100 before his race counts, a farmer 50 food (127 and 63 with his race), and a colony's food, industry, research and money end at 32767.
- Taxes never fall below nothing: where morale or a government takes more than there is, the colony gives no money.
- The computer players rate a planet by these numbers, but which building comes first is a fixed wish of theirs: they do not see that yours has become better.
- An advanced start rates planets by `galaxy.advanced_special_worth`: 256 for each BC and 320 for each point of research of a special.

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
Modded torpedo loss counts the current round's flight, with the last cell left out before impact. A torpedo with a
higher loss than the original's is also gone once its whole way has cost all its damage, as the original's is.
The forecast and the computer's estimate adjust their standard figures by the change in loss for that leg: the forecast
to the near end of the range band, the computer player to its middle.

In Remake, `movement.fast_ships_bonus` also sets the parsecs written into newly made fast-ship designs.
Kept designs with the old two-parsec bonus are still accepted. Older recordings made with a custom bonus
can play differently with that mod active. Classic always writes two parsecs into its designs.

`mod check` reports a value outside its bounds or a mismatch between paired drive rows. With Tactical Combat
off, calculated fights use their own hull-based volleys and the drive contribution to defence. They have no
tactical distances, firing arcs, or separate fighter sorties. Changing what weapons a fighter can carry is a
separate change.

## Switches

A file in `rules/` can also set switches of the Rules window, the one before a new game:

```json
{ "switches": { "opt.galaxy.no_wormholes": true, "opt.galaxy.rare_space_monsters": true } }
```

`true` = on, `false` = off. `"switches"` and `"set"` may stand in one file, or only one of the two. A finished mod with two switches:
[`examples/mods/quiet-borders`](../../examples/mods/quiet-borders/README.md).

**Which there are:** `openmoo2-tool mod switches` lists them all with what a new game begins with; `mod switches opt.galaxy` only those that begin so.
An unknown name, a switch that is not offered for a new game, a value other than `true` or `false`, and the same switch in two files are mistakes.

**A setting with several steps** (size and shape of the galaxy, picks for an own race and others) is one line of the window. Its switches exclude each other, so only one
of them can be `true`, and that one decides the whole setting. When you write only `false` for it, the original's way counts, also for a player who has chosen another step; `mod check` says so.
With "No space monsters" (`opt.galaxy.no_space_monsters`) on, by a mod or by the player, the setting for how many there are does nothing.

**Two mods, one setting:** the one that counts later decides it as a whole. The window Mods says so, as with numbers.

**The player has the last word.** The window shows "Mod" behind a line that a mod has set, and its name when he points at it. When he changes the line, his choice counts, also in
later new games as long as your mod decides that line. When he picks a preset, the switches of the mods lie over it again.

- Switches count **from the next new game on**. The game keeps them like those of a player and goes on without the mod.
- **Every network game needs** some repairs of the original. When your mod switches one of them off, its players can play no game in a network; `mod check` warns you.
- In a **campaign** they do not count: its author sets the rules.
- They need OpenMOO2 0.174.0. An older one refuses the file, so write `"needs_game": "0.174.0"` into `mod.json`; then it says why.

## What to think of

- **The computer players** use your numbers, too, but judge weapons and buildings partly by fixed values of their own. They may never build a weapon you
  made strong.
- **Numbers of the galaxy** (`galaxy`, `newgame`) only count when the galaxy is made. If no galaxy can be made of them, the new game says so, and the log
  names the table. `galaxy.size`: 1 to 72 stars, a map of at most 1518 x 1200, a scale of 10 to 30. With few stars on a large map, "Stars (factor)"
  and the widest shapes together can still ask for a map that is too wide.
- **Rule options** (the Rules window before a new game) work on top of your numbers. Your mod can set them, too, but the player can change each of them ("Switches" above).
- Try a new mod for some turns. The limits keep the game from breaking, not from becoming dull.
- A name that is once in this list stays valid in later versions of the game. An older version refuses a name it does not know: for the numbers of "What a colony gets" and "Battle behaviour"
  write `"needs_game": "0.174.0"` into `mod.json`, then it says why.
