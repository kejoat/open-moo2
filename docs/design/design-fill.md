# Filling ship designs (#700, #1053)

Status 2027-01-02. A comfort of the Remake ([`comfort-features.md`](comfort-features.md); decided as S87, changed by S142): one switch
`design_fill` (on; page Controls, Keys) for both parts, off in Classic. On at first, because nothing happens without a key or a click.

| Where | What it fills | How |
|---|---|---|
| ship design screen | the rest of **the ship one is looking at** | **F**; the button **DEFAULT** while the ship is cleared |
| build screen of a colony | **all free designs** | **Shift + D**; Shift + click on DESIGN, which shows FILL while Shift is held; a quiet line below the ship list, in the middle of its panel and a little above the frame, names the key while the pointer is on the button |

Until S142 the key F on the ship design screen filled all free designs. A key of the player's own for it (`key_design_fill`) stays on the
ship design screen; the one for all designs is `key_fill_designs`.

## DEFAULT on the button CLEAR (#2991)

Until 2027-01 a button of its own, FILL, stood left of CLEAR on windows from 800 columns on. Now CLEAR does both, in every window:

| The ship | The button reads | A click, or **L** |
|---|---|---|
| is cleared: no weapon, no special system, and the drive, computer and armour that CLEAR gives (`sim::DesignEditor::cleared`) | DEFAULT | fills it, as F does |
| has anything of its own | CLEAR | clears it |

- The word follows every change of the ship, also one by hand. When nothing can be added the ship stays cleared, and the message says why.
- With the switch off, where the game designs the ships itself and in Classic it always reads CLEAR.
- F stays: it is the way to complete a ship that is half built. The line "Fill the rest of this ship" at the top of the weapon and the system list is gone (#3050, owner): DEFAULT does its work.
- The word is **DEFAULT**, with German data **Standard** (#3049, owner); the other languages have the English one. It is written in our own lettering (`ui/lettering`, `design_button` in `ui/button_words`), in the middle of the metal and in the colours of the painted words, at rest and held down. Until #3049 it was put together from letters of CLEAR and BUILD: seven letters in the room of five, pushed into each other.
- The tooltip names F; a right click explains DEFAULT in our own words, on CLEAR it opens the text of the player's data.

## The ship on the design screen (#1053)

- The hull, name, picture, shield, computer and **every weapon and system the ship has stay**, with their number and their place. New
  weapons go into free slots. Nothing is stored before BUILD. It works for a refit, too.
- **What:** the plan of the same routine as below for this hull. A ship without a weapon gets its first one, any that fits when none of
  the plan does, so that no system takes its room; then the special systems of the plan, which take at most half of the free space and half of the free money; then the plan's weapons, one at a time, always of the kind
  that is furthest behind the plan. Where nothing of the plan fits, the best weapon that does. A system that rules the ship's shield out
  is never added, and a ship without a shield gets none that only works with one (systems 13, 20 and 30).
- **Cost:** the whole ship costs at most what the player's **best colony makes in 20 turns** (its production today). A hull that takes most of
  that alone may still cost half as much again as it does without weapons and systems, so that no ship stays unarmed. When this
  limit leaves space free, the message says so, with the number.
- With all eight weapon rows taken no weapon can be added; the message then points to the plus buttons.
- The same ship, technology and production give the same result; no random number of the game is used.

## All free designs

On the build screen: a sensible ship for every free design slot. A message says how many; **U** on the map takes
the whole filling back. Later, with better technology, it brings the same slots up to date. Ships and refits that wait in the list keep the
design they were chosen with (#1258).

**A design of the player is never changed, replaced or deleted.** What is free:

| Slot | Free? |
|---|---|
| empty: no name, no weapon, no special system | yes |
| holds a ship the program designed: at the start of the game, or with this key | yes |
| BUILD was ever pressed on the design screen for it, also for an unchanged or an unarmed ship | no, for good |
| a game that came from a save of the original: nobody can tell who made the designs | only empty slots and those F filled |
| a very long game, whose save may have lost its oldest orders (see below) | only empty slots and those F filled |

To keep a ship of the program, open its slot and press BUILD: from then on it is the player's.

With Tactical Combat off the game designs all ships itself: DESIGN of the build screen and DEFAULT are not there. DESIGN in the bar of the map and the key D
open the designs only to look at them; the window says so when it opens, F says it again, and the right click on DESIGN explains it (#2460). Several players at one
computer: only the slots of the one whose turn it is.

## Which ships

A new game starts with a scout and four warships, one per hull class, all from the design routine of the computer players
([`../re/ship-design.md`](../re/ship-design.md) sections 9 and 10). The filling uses that rule again, with the technology of today:

1. **Hulls:** a scout, and one warship of each of the four largest hull classes the empire has the technology for. A class the
   player has a design of his own for is left out (an unarmed ship of the smallest class counts as his scout). With fewer free slots
   than ships the largest hulls come first. The slots are filled from the smallest hull to the largest.
2. **Equipment:** the best known drive, armour, shield and computer.
3. **Weapons and systems:** that same routine, always asked for its plain kind of warship (the one it builds most often) and for its
   best choice of weapons, whatever the difficulty of the game. It shares the hull out among special systems, missiles, beams and bombs.
4. **Legal:** the routine may take arcs, shots and modifications the design screen does not offer; they are replaced by offered ones.
   What does not fit goes out; what space is left gets more of the ship's own weapons, one of each in turn, 99 of one stack at most.
   **A weapon against ships (#1607):** bombs work against planets only, so every filled warship and scout keeps at least one other weapon when one fits.
   A weapon that its modifications make too large is tried without them; still none, the one the drafts wanted or else the best of the box goes in
   (a missile with its smallest rack if need be), and the other weapons come back as far as they fit. The filling of a single ship and the computer
   players' own designs are not concerned.
5. **Check:** every ship passes the check of the player's own BUILD (`sim::check_design`: known technology, space, exclusions, name)
   as if its slot were empty. A draft that fails is thrown away, the next one is tried (8 at most).

Storing a design costs nothing, as in the original; what a ship costs to build stands on the screen.

**Nothing the player cannot know:** the computer players' routine looks at the shields and drives of its rival. Here every
other empire is replaced by a copy of the player's own, so his ships are made against an enemy as strong as himself. **No random number of
the game is used:** the routine gets a generator of its own that always starts the same, so the same technology gives the same ships.

**Examples** (a made-up empire with every technology up to a tier of research; prices at the full rate; also the empires of real saves were
tried, 679 with 3395 ships, all legal):

| Game | Ship | Weapons | Special systems | Space | Cost |
|---|---|---|---|---|---|
| early (tier 2) | scout, class 0 | 1 beam | more range | 22 of 25 | 24 |
| | class 0 | 2 beams, 1 bomb | | 24 of 25 | 25 |
| | class 1 | 1 heavy and 3 plain beams, 2 bombs | | 58 of 60 | 76 |
| | class 2 | 3 missiles, 1 heavy and 4 plain beams, 5 bombs | | 118 of 120 | 250 |
| | class 3 | missile defence, 6 missiles, 3 heavy and 7 plain beams, 10 bombs | | 250 of 250 | 585 |
| middle (tier 8) | scout, class 0 | 1 beam, 1 bomb | more space, more range | 23 of 25 | 42 |
| | class 1 | missile defence, 1 heavy and 2 plain beams, 2 bombs | 1 | 56 of 60 | 134 |
| | class 2 | 2 missiles, 2 heavy and 3 plain beams, 5 bombs | 2 | 118 of 120 | 398 |
| | class 3 | missile defence, 4 missiles, 3 heavy and 8 plain beams, 9 bombs | 3 | 250 of 250 | 915 |
| | class 4 | 3 missile defences, 12 missiles, 5 heavy and 11 plain beams, 17 bombs | 3 | 500 of 500 | 2068 |
| late (tier 15) | scout, class 0 | 6 beams | 3 | 30 of 31 | 45 |
| | class 2 | 3 missile defences, 9 heavy and 11 plain beams, 7 bombs | 2 | 150 of 150 | 404 |
| | class 3 | 3 missile defences, 2 torpedoes, 14 heavy and 24 plain beams, 14 bombs | 3 | 309 of 312 | 927 |
| | class 4 | 3 special weapons, 3 missile defences, 4 torpedoes, 23 heavy and 36 plain beams, 26 bombs | 4 | 623 of 625 | 2078 |
| | class 5 | 7 special weapons, 7 missile defences, 12 torpedoes, 48 heavy and 86 plain beams, 65 bombs | 4 | 1500 of 1500 | 5691 |

The missiles carry only two shots each: that is how the routine builds its plain ship. Whoever wants more changes the ship and presses BUILD.

## How it works

| Part | Where |
|---|---|
| which ships, the check | `sim/design_fill.*` (`plan_design_fill`); the kind of ship: `DesignState::asked_kind` |
| free slots, orders, messages | `app/design_fill.*` |
| the rest of one ship | `sim::fill_ship` on the screen's `DesignEditor` |
| the button, the key | `ShipDesignScreen::set_fill`, `BuildScreen::set_fill`, offered by `app::Comforts::look`; the words FILL (build screen, from the letters of the player's own button) and DEFAULT (our own lettering): `ui/button_words.cpp` |
| the order | `StoreDesign` with `filled`, text `design-fill` ([`commands.md`](commands.md)) |

Who made a design is read out of the command journal, which every game carries anyway: `design` = BUILD, `design-fill` = this key,
neither in a game started in the Remake = the start of the game. So nothing new is saved, a save without the key is the same byte for byte, and taking an order back also gives
the slot back.

**The very long game (#670):** a save holds at most 1 MiB of orders and leaves the oldest out, without saying so. A design whose order is gone
must not pass for one of the program. So "no order of the player" counts only when the journal is surely whole (`save::journal_is_whole`), which its size tells: a shortened
journal is full except for the one order that found no room, and it never shrinks again. Below 960 KiB (about 30,000 orders) nothing can be missing; above that, every slot that
is not empty is the player's, unless F filled it by an order the journal still has. This also holds for saves shortened before this rule existed,
and it needs no mark in the file. Whoever concludes something from an order that is *not* in the journal has to ask the same question.

## Tests

`tests/sim/design_fill_test.cpp` (made-up empires of all 18 levels of technology), `tests/app/design_fill_test.cpp` (all 32 mixes of own
and free slots byte by byte, taking back, several players, imported games, setting off, Classic; with `MOO2_SAVE_DIR` every empire of the
real saves), `tests/ui/comfort_keys_test.cpp`, `key_map_test.cpp`, `ship_design_screen_test.cpp`.
