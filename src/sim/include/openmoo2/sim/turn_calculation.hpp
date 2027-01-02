// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The number of the way turns are calculated (#1102, docs/design/replay.md). A recorded game is calculated again when
// somebody watches it, so it says with which number it was made; another one means "this may come out differently".
//
// RAISE IT when the same orders on the same save can give another game than before and no switch of the rules says so:
// a repair without a switch, another order of steps, one more or one less random number, also in an order of a player.
// NOT for what stands behind a rule option (a recording holds its options) and not for a value in data/rules (it holds
// their number too). tests/app/same_game_test.cpp fails when a turn comes out differently and says what to do.
//
//  0  every recording from before this number (until 2026-12-25)
//  1  2026-12-25, the first one with a number
//  2  2026-12-26, spy leaders at a blackout (#1223), the offer that waits behind a hero found at a star (#1221)
//  3  2026-12-26, a computer empire that finds no research to finish looks again (#1267: under the switch
//     fix.research.ai_pick_nothing_finishable, which older recordings may hold)
//  4  2026-12-26, fix.research.repair_tech_offer also leaves out one draw when a hidden technology shows (#1238), a
//     demand to an empire whose treaty a campaign keeps (#1225), an exchange for a technology that was demanded a
//     moment before (#1227), ships on AUTO that leave a battle (#1244, #1246), empty bays (#1245)
//  5  2026-12-26, new ships and the hyperspace flux (#1431), the turns of ships through a nebula after an answer, after
//     sitting down and after a sale (#1432, #1433), a changed pilot counts before the ships move (#1434: under the
//     switch fix.leaders.navigator_at_once, which older recordings may hold), the job values of whoever sits down
//     (#1440)
//  6  2026-12-27, natives who would join wait while there is no free colony record (#1474)
//  7  2026-12-27, battles worked out with more than 500 records (#1621), the news of a beaten monster with more than 8
//     empires (#1634), where more than about 30 defenders of a colony with an orbital base stand (#1633), the turn
//     order after many captures (#1622), fighters that wait beside their ship (#1670);
//     in a battle by hand: the trial of the missile warning for a turn draws and moves nothing (#1632, under the
//     switch fix.combat.turn_missile_warning, which older recordings may hold), the click on a frozen ship (#1620)
//  8  2026-12-27, the opinion of an empire about somebody with more than 8 allies stops at its lowest value (#1716), a
//     truce that a campaign keeps does not run out (#1721), the exchange list of an audience counts the leaders from
//     its opening on (#1719), whom the end of trade, research, a tribute or a treaty counts against (#1759: under the
//     switch fix.diplomacy.treaty_end_penalty, which older recordings may hold)
//  9  2026-12-27, an empire with more than 255 colonies in reach of a star (#1739), a ship of the invaders that leaves
//     a star is home again (#1766); in games with the longer tables the sums of an empire stop at the end of their
//     fields (food, freighters, building upkeep, treaties, score: #1770); under switches that older recordings may
//     hold: computer empires pay the command points of a new ship from the next booking on (#1771,
//     fix.turn.economy_step_first), the empire a monster bombed can draw a bad event (#1767,
//     fix.events.monster_news), a paid monster on its way is still about (#1769, opt.events.come_again)
//  10 2026-12-27, numbers of a long or large game (#1777): the work left at a supernova is counted in full (#1791), the
//     hits of biological weapons stop at 32,767 (#1790), a computer empire counts up to 255 transports, colony ships
//     and missing freighters (#1792), a repeatable field stops at level 255 (#1794), the council keeps its 25 turns
//     after turn 32,742 (#1795); under switches which older recordings may hold: missiles that reach a ship in flight
//     go by where it is (#1828), a colony a computer player or a monster bombed away counts no more (#1829), the
//     lasting mood and the reputation stop at their limits (#1832), no diplomatic event names two people, and the lucky
//     event of a research keeps the surplus (#1826).
//  11 2026-12-28, under switches which older recordings may hold, the plans of the computer empires: the threat of a
//     star stops at the top of 32 bits and a colony worth above 32,767 counts (fix.ai.strong_ships, #1735), a warship
//     on order above 32,767 counts as such (fix.ai.ships_on_order, #1737), the wish for spies stops at 255
//     (fix.ai.spy_groups, #1738); fix.turn.economy_step_first: no lucky event completes a field that was finished in
//     the same turn (#2003), what an empire's technologies are worth is counted after everything a turn brings
//     (#2006), and so are the warnings of money, food and freighters (#2007).
//     Orders: the numbers of the largest design that the build screen makes begin with the colony shown before, the
//     game's own stay as they were (#1972); a refused peace of the small menu costs 10 points of the opinion, not 20
//     more (#1973).
//  12 2026-12-28, under switches which older recordings may hold: a technology the taker has or cannot have, and a
//     system the giver has lost, do not change hands (#2047, fix.diplomacy.only_own_goods); after a YES the second of
//     two settlers at a star still asks for the planet it was sent to (#2070, fix.fleets.settlers_together); a leader
//     who has left does not come back with a ship lost in flight that still names him (#2072,
//     fix.leaders.gone_stays_gone). Without a switch, invader counters that no game can reach are cut at loading
//     (#2045).
//     Remake (#1813): an order for a support ship gives the sixth design slot back, so the largest class stays a
//     warship. A game begun from now on also makes the design of the largest class at the build screen and rates its
//     colonies with the job memory, as the original; a recording holds which way its game goes.
//  13 2026-12-29, under a switch which older recordings may hold (fix.events.monster_news): a monster that is still
//     there after the 50 rounds of a battle is not told as beaten (#2113), one that no empire destroyed is told as
//     gone (#2115). Several people at one computer in the Remake (#2099): the sale of the building that slows foreign
//     ships near its star takes effect when the turn runs, which changes the turns of the ships the zone slows.
//     The rest only with rule numbers of one's own or of a mod: an offered research field without a price costs 1, a
//     branch that stops before a repeatable field ends there, in the Remake the chance of a breakthrough keeps the
//     whole product (#2082); leaders without a place, large prices, pay and trainer numbers (#2117, #2130, #2131,
//     #2132); in a very large game the votes of the council and what a voter thinks of a candidate count in full
//     (#2176) and the captured colonists stop at 65,535 (#2183); a replaced building takes its own price off that of
//     its successor, no longer the shipped one, so one bought in the turn of the update may not be finished (#2157).
//  14 2026-12-29, under a switch which older recordings may hold (opt.turn.beaten_at_once): an empire that falls after
//     the battles takes its blockades, the income of its treaties and its ship slots with it (#2213), and no base
//     (building 11) is scrapped (#2214) and no other beaten empire kept from settling (#2219) because of it
//  15 2026-12-29, under a switch which older recordings may hold (fix.diplomacy.outdated_requests): an exchange that an
//     empire asks for is dropped when nothing is left to choose for it (#2280).
//     Without a switch, only in games of a campaign: the total war after a refused ruling waits for a treaty that the
//     campaign keeps (#2308); a ship in refit that the campaign takes away leaves the build list of its yard, and an
//     order that such a removal had left behind goes when the save is read (#2264); a rival who is given building 45
//     has the turns of the fleets on their way there counted again (#2262).
//     Without a switch, only with a mod's numbers, 1.31's tables give the same turns: a better climate counts the food
//     of the planet's own climate also on a shielded radiated planet (#2258); a planet's food and a colony's morale
//     stop at the ends of their byte (#2260).
//  16 2026-12-29, orders of a Classic game: a build list tells its clicks, and new ships get their numbers in that
//     order (#2128). An order without them, from the Remake or from before, does what it did. Under a switch which
//     older recordings may hold (fix.design.largest_class_simple): the largest hull class needs a yard whatever stands
//     in the sixth design slot, and only that.
//  17 2026-12-29, with German, French and Spanish data: new colony ships and outpost ships have the names the original
//     gives them (#2423). With English and Italian data every turn is as before.
//  18 2026-12-30, under switches which older recordings may hold: whoever ends a tribute is trusted less by the other
//     empires, too, as after trade and research (fix.diplomacy.treaty_end_penalty, #2458); while a finished settlement
//     base waits for a free colony record, the next one in the list waits with its production, and a repeat goes on
//     behind it (opt.colony.repeat_settlement_base, #2474), computer empires build as before.
//  19 2026-12-31, under switches which older recordings may hold: a computer fleet weighs two colonies at a star in
//     full (fix.ai.strong_ships, #2586), an event goes with a colony that a refused ruling hands over
//     (fix.events.new_owner, #2587), a campaign counts the guardian that falls in the last round of a computed battle
//     as a victory (fix.combat.guardian_must_fall, #2588), nobody demands a tribute that runs already
//     (fix.diplomacy.only_own_goods, #2661), and a spy without room has another message (fix.colony.spy_without_room,
//     #2667).
//     Without a switch, only in the Remake and for an empire without a home world: an officer needs 5 turns to a ship
//     between the stars (#2665), and every colony can build the capitol (#2666).
//     Without a switch, only in games of a campaign: under a locked war no star is given up (#2590), under a locked
//     peace no planned attack leaves (#2591), a race that draws its technologies has one offer in a field (#2696), and
//     the guardian's officer who came along does not join again (#2704).
//  20 2026-12-31, under a switch which older recordings may hold (opt.research.keep_surplus): a computer empire weighs
//     the fields within its reach by what is left to pay (#2585).
//  21 2027-01-01, under a switch which older recordings may hold: a colony whose spy was sold for want of room has no
//     note of a finished one (fix.colony.spy_without_room, #2891).
//     Without a switch, only in games of a campaign: a ship that came along from an earlier map keeps a better drive
//     than its empire has, also without a group (#2885).
//  22 2027-01-01, only in games of a campaign: the war after the player refused their own election comes when the lock
//     of the treaty ends, and is told (#2326), and trade, research and tribute with the other candidate last until
//     then; a colony that an event gives is there although no place was kept for it (#2995), no treaty ends trade and
//     research (#2996), and the weapons of an author's design have a rack (#2999) and a mount (#3000) of the game.
//     Under a switch which older recordings may hold, a battle that the attacking guardian survives counts as
//     undecided (fix.combat.guardian_must_fall, #2589).
//     Without a switch, with more than 8 empires: an engineer aboard a ship of the monsters, the invaders or the
//     guardian repairs it after a computed battle, as with 8 (#3013). No game gives them one by itself.
#include <cstdint>

namespace openmoo2::sim {

inline constexpr std::uint32_t kTurnCalculation = 22;

}  // namespace openmoo2::sim
