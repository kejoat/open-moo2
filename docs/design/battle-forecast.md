# Battle forecast before an attack (#303, #888)

Status 2026-12-25. A comfort of the Remake (switch `battle_forecast`, **off** by default, forced off in Classic). It
reads only: no rule, no draw of the game's generator and nothing in a save changes.

## Use

- **The window that asks whom to attack** shows a strip below it: one line for every side that can be attacked at this
  star, with "good chances", "an even fight", "poor chances" or "unknown". A side with several colonies there gets a line
  for each, because each has its own defences. The pointer on the strip shows what was counted.
- **The fleet panel** shows the same for the marked ships while the pointer is on a star where the player sees monsters,
  or a fleet or a colony of an empire he is at war with.

The words come from 48 automatic battles: "good" from 4 of 5 won, "poor" up to 1 of 5, else "even".

## What the player can know

The forecast uses what the original's star system window shows, and nothing else (`docs/re/star-system-popup.md`):

| Thing | Known when | Else |
|---|---|---|
| a colony, its owner and its people | the star is explored | the colony is not mentioned |
| the base in orbit; missiles, beams, fighters and the great beam on the ground | an own colony or a visible own fleet is at the star, or the player sees everything (`sim::sees_buildings`, the window uses the same function) | "defences unknown" |
| the minefield | the star is explored: the window shows it with its owners | "system unexplored" |
| planet shield, troops, other buildings | never | not counted; the pointer's box says that shields are not |

In the attack window the own fleet is at the star, so the defences are always known there. The game keeps no memory of an
earlier visit, so there is no "seen in turn ..."; spies and scanners show no buildings. With several people at one
computer only the sight of the one who plays counts. Ships the map hides stay hidden here, too.

## What goes in

| Side | Taken |
|---|---|
| own | the armed ships as they are (officer, damage, special devices) |
| another empire | only owner and hull class of the ships seen. The automatic battle arms every ship with its owner's best equipment, which the race report shows; officers, special devices and damage are left out |
| its colony | owner, number of people and the seven defence buildings of the table above; everything else is zero. Base and ground weapons get the owner's best equipment, as in the automatic battle |
| its minefield | as the campaign does it: before the first round, each ship by the chance of its hull class |
| monsters, invaders | as they stand, without officer and damage; the strip's last line says so and speaks of the best equipment only for empires (#374) |

"Unknown" when the player sees neither ship nor colony of that side or has not met the empire. The estimate is for the
**automatic** battle; a battle fought by hand can end differently, and the strip says "rough estimate".

## Words

| | English | German |
|---|---|---|
| defences not seen | good chances, defences unknown | gute Chancen, Abwehr unbekannt |
| only a colony, defences not seen | defences unknown | Abwehr unbekannt |
| star not explored | good chances, system unexplored | gute Chancen, System nicht erkundet |
| mines | Mines: 1 to 2 of 6 ships lost | Minen: 1 bis 2 von 6 Schiffen verloren |
| mines, hardly a loss | Mines: probably no ship lost | Minen: wohl kein Schiff verloren |
| pointer's box | 3 ships; small base in orbit, missiles on the ground; mines | 3 Schiffe; kleine Basis im Orbit, Raketen am Boden; Minen |
| its last line | A planet shield cannot be seen and is not counted. | Ein Planetenschild ist nicht zu sehen und nicht mitgerechnet. |

The range of the mines leaves out the best and the worst tenth of the 48 runs.

## How

`sim::forecast_battle` copies the campaign tables for every run, reduces the other empire's ships and its colony to what
is known and calls the campaign's automatic battle on the copy with a generator of its own with fixed seeds, so the same
sides give the same words. It fights with the rule switches of the game, as the turn does. The campaign's battle tells
how many ships the minefield took (`CampaignCombatEnv::minefield`).

Below the attack window at most eight lines have room beside its CLOSE; what is more goes to the pointer's box, first the
last line, then the heading (`app::fit_rows`).

| What | Where |
|---|---|
| the runs (pure) | `sim/battle_forecast.*` |
| the sides from the player's sight, the words | `app/forecast.*` |
| strips | `app/panel_extras.cpp`, `ui::TargetDialog::set_footer` |

## How often it is right

Measured 2026-12-25 in games the computer players play among themselves, with the Remake's recommended switches (48
starts, up to 450 turns; a second set of 36 starts with minefields put at the stars, because the computer players built
none). Before every automatic battle of an empire three things were asked: the forecast as it was (ships only, without
the switches of the game), the words of today's program for the same battle, and 48 battles with everything as it really
stood. "Right" = the same word as those 48 battles give; "opposite" = good instead of poor or the other way round.

| Battles | Number | As it was: a word at all / right / opposite | Today: right / opposite |
|---|---|---|---|
| all of the first set | 3,278 | 760 / 84 % / 9 % | 99 % / 0.2 % |
| fleet against fleet | 226 | 226 / 89 % / 2 % | 90 % / 2 % |
| colony without defences | 2,632 | 379 / 96 % / 0.8 % | 99 % / 0.1 % |
| colony with defences | 420 | 155 / 50 % / 41 % | 98 % / 0 % |
| minefield (second set) | 183 | 109 / 8 % / 51 % | 90 % / 0 % |

A spot check after the battle repairs of batch 140 (978 battles): 96 % right at 78 colonies with defences, 92 % at 93
minefields, no opposite word at either. Not measured again since attackers who lose ships to a minefield and then destroy every defender win (#833).

The old forecast had no word for a colony without a ship. What is still wrong comes from what the player cannot know:
officers, damage and special devices of the other ships, planet shields, troops. The longest of 40 estimates from real
saves took 3 to 20 ms, depending on how busy the PC was (before: 17 ms). A window with several colonies asks once for
each.

Tests: `tests/sim/battle_forecast_test.cpp` (what is not known changes nothing); `tests/app/forecast_test.cpp` (the same
for the lines on the screen, a switch of the game that changes the word; with real saves, that the tables and the
generator are unchanged: needs `MOO2_LBX_DIR` and `OPENMOO2_SCOUT_SAVES`).
