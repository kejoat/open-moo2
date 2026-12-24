# One key fills the free ship designs (#700)

Status 2026-12-24. A comfort of the Remake ([`comfort-features.md`](comfort-features.md); decided as S87): switch `design_fill` (on),
key **F** on the ship design screen (own keys: "Fill free designs"), off in Classic. On at first, because nothing happens without the
key.

## For the player

**F** on the ship design screen puts a sensible ship into every free design slot. A message says how many; **U** on the map takes
the whole filling back. Later, with better technology, F brings the same slots up to date.

**A design of the player is never changed, replaced or deleted.** What is free:

| Slot | Free? |
|---|---|
| empty: no name, no weapon, no special system | yes |
| holds a ship the program designed: at the start of the game, or with this key | yes |
| BUILD was ever pressed on the design screen for it, also for an unchanged or an unarmed ship | no, for good |
| its design is being changed on the screen right now | no |
| a game that came from a save of the original: nobody can tell who made the designs | only empty slots and those F filled |

To keep a ship of the program, open its slot and press BUILD: from then on it is the player's.

F does nothing while a name is typed, a box is open or a ship is refitted. With Tactical Combat off the game designs all ships itself;
the message says so. Several players at one computer: only the slots of the one whose turn it is.

## Which ships

A new game starts with a scout and four warships, one per hull class, all from the design routine of the computer players
([`../re/ship-design.md`](../re/ship-design.md) sections 9 and 10). F uses that rule again, with the technology of today:

1. **Hulls:** a scout, and one warship of each of the four largest hull classes the empire has the technology for. A class the
   player has a design of his own for is left out (an unarmed ship of the smallest class counts as his scout). With fewer free slots
   than ships the largest hulls come first. The slots are filled from the smallest hull to the largest.
2. **Equipment:** the best known drive, armour, shield and computer.
3. **Weapons and systems:** that same routine, always asked for its plain kind of warship (the one it builds most often) and for its
   best choice of weapons, whatever the difficulty of the game. It shares the hull out among special systems, missiles, beams and bombs.
4. **Legal:** the routine may take arcs, shots and modifications the design screen does not offer; they are replaced by offered ones.
   What does not fit goes out; what space is left gets more of the ship's own weapons, one of each in turn.
5. **Check:** every ship passes the check of the player's own BUILD (`sim::check_design`: known technology, space, exclusions, name)
   as if its slot were empty. A draft that fails is thrown away, the next one is tried (8 at most).

Storing a design costs nothing, as in the original; what a ship costs to build stands on the screen.

**Nothing the player cannot know:** the computer players' routine looks at the shields and drives of its rival. Here every
other empire is replaced by a copy of the player's own, so his ships are made against an enemy as strong as himself. **No random number of
the game is used:** the routine gets a generator of its own that always starts the same, so the same technology gives the same ships.

@EXAMPLES@

## How it works

| Part | Where |
|---|---|
| which ships, the check | `sim/design_fill.*` (`plan_design_fill`); the kind of ship: `DesignState::asked_kind` |
| free slots, orders, messages | `app/design_fill.*` |
| the open screen and the build list under it | `ShipDesignScreen::slots_changed` |
| the order | `StoreDesign` with `filled`, text `design-fill` ([`commands.md`](commands.md)) |

Who made a design is read out of the command journal, which every game carries anyway: `design` = BUILD, `design-fill` = this key,
neither in a game started in the Remake = the start of the game. So nothing new is saved, a save without the key is the same byte for
byte, and taking an order back also gives the slot back.

## Tests

`tests/sim/design_fill_test.cpp` (made-up empires of twelve levels of technology), `tests/app/design_fill_test.cpp` (all 32 mixes of own
and free slots byte by byte, taking back, several players, imported games, setting off, Classic; with `MOO2_SAVE_DIR` every empire of the
real saves), `tests/ui/comfort_keys_test.cpp`, `key_map_test.cpp`, `ship_design_screen_test.cpp`.
