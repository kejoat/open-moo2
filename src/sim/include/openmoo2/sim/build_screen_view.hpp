// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the build screen (the original's screen 0x19, behind CHANGE on the colony screen) shows of one colony
// (docs/re/build-screen.md, issue #193): the colony's queue and flags, the items the two lists offer, the costs of
// every item shown and the numbers of the build-time lines. Plain records with the original's field meanings; the save
// layer fills the names. Read-only: the screen edits a working copy and sends SetBuildQueue (sim/commands.hpp).
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

inline constexpr std::int16_t kQueueGap = -9;  // an empty line of the ship list (separator)
inline constexpr std::int16_t kQueueSpecialPopFirst = -4;
inline constexpr std::int16_t kQueueColonyShip = -12;
inline constexpr std::int16_t kQueueOutpostShip = -17;
inline constexpr std::int16_t kQueueTransport = -11;
inline constexpr std::int16_t kQueueLargestHull = -16;

// Cost and upkeep of one queue code.
struct BuildItemFacts {
    std::int16_t code = 0;
    std::int32_t cost = 0;    // "cost here": the colony's price of the item
    std::int32_t upkeep = 0;  // buildings: BC per turn
    friend bool operator==(const BuildItemFacts&, const BuildItemFacts&) = default;
};

// A line of the ship list: the queue code, dimmed when it cannot be built now.
struct BuildListEntry {
    std::int16_t code = 0;
    bool dim = false;  // drawn in the second colour set: the colony cannot build it now
    friend bool operator==(const BuildListEntry&, const BuildListEntry&) = default;
};

// A ship of the viewer at the colony's star that the REFIT popup lists (docs/re/build-screen.md "REFIT"): in orbit
// (mode 0 to 2), kind 0. The flags are the popup's own checks in the order the original makes them.
struct RefitShip {
    std::uint16_t ship = 0;
    std::string name{};
    std::uint8_t hull = 0;
    std::uint8_t picture = 0;  // the design picture byte (+0x5C); 0x2C = the special unit
    std::uint8_t colour = 0;   // picture number of the empire that built it (`colour_picture`, 8 = nobody)
    bool special_unit = false;
    bool buildable = true;        // the colony's build check for the ship's hull class (the yard rule)
    bool captured = false;        // built by another empire
    std::uint8_t crew_level = 0;  // ship +0x71: 0 green .. 4 ultra elite
    std::int16_t officer = -1;
    std::uint8_t officer_level = 0;         // 0..5, the rank word
    std::string officer_name{};             // filled by the save layer
    std::array<std::uint8_t, 99> design{};  // the ship's 99 design bytes (the hover paragraph shows them)
    std::array<std::int32_t, 5> price{};    // refit price to design slot k (-1: another hull class or empty slot)
};

// A ship under construction (or being refitted) in the queue, as the selection panel shows it: its design bytes and
// picture. `refit` = mode 4: the queue line reads "refit ship <name>".
struct QueueShip {
    std::int16_t code = 0;
    std::uint8_t picture = 0;
    std::uint8_t colour = 0;
    bool refit = false;
    std::array<std::uint8_t, 99> design{};
};

// A design slot of the viewer as the second REFIT popup lists it.
struct RefitDesign {
    bool named = false;
    std::string name{};
    std::uint8_t hull = 0;
    std::array<std::uint8_t, 99> record{};
};

// Everything the build screen shows of one colony.
struct BuildScreenView {
    PlayerId viewer = 0;
    std::uint16_t colony = 0;
    std::uint8_t star = 0;
    std::uint8_t planet_place = 1;  // 1-based place among the star's planets
    std::string star_name{};        // filled by the save layer
    std::string planet_numeral{};   // "I" .. "V" (the screen shows the word for "I" instead on its title)
    std::array<std::int16_t, kQueueSlots> queue{};
    bool autobuild = false;
    std::uint16_t bought = 0;         // colony +0x12C: production bought this turn
    std::int32_t treasury = 0;        // the viewer's BC
    std::uint8_t population = 0;      // colonists of the colony
    std::int32_t max_population = 0;  // the limit of its planet: a special pop beyond it asks first
    std::int16_t industry = 0;        // colony +0xE9
    std::int16_t industry_upkeep = 0;
    std::int16_t progress = 0;  // colony +0x125
    bool blockaded = false;
    std::uint8_t gravity = 1;  // of the planet: 0 low, 1 normal, 2 heavy
    // Building ids 1..48 (except 11) the build check allows, in id order (the screen sorts them by name), with trade
    // goods and housing added by the screen.
    std::vector<std::int16_t> building_ids{};
    // Building ids the colony can never build (again) although it does not hold them: work on the planet that is done,
    // what its government has no use for. The Remake's build lists leave them out (#2283).
    std::vector<std::int16_t> never_ids{};
    // Building 11 is offered while fewer than `free_planets` are queued and the check allows it.
    bool building11_listed = false;
    int free_planets = 0;
    // Ship records of the viewer that are free now (a new ship item takes one at the click, E 0x21A when none is left).
    int free_ship_records = 0;
    // The ship list below building 11, in the original's order, gaps as kQueueGap.
    std::vector<BuildListEntry> ships{};
    std::array<std::string, 5> design_names{};  // design slots -50 .. -54 (filled by the save layer)
    std::vector<std::pair<std::int16_t, std::string>> ship_names{};  // ships under construction (codes <= -100)
    std::vector<BuildItemFacts> facts{};                             // every code of the lists and of the queue
    bool design_buttons = false;                                     // REFIT and DESIGN exist (tactical combat on)
    bool refit_known = false;  // both technologies behind REFIT (player +0xDA, +0xDB) are researched
    bool titan_known = false;  // hull classes 4 and 5: the notices of a design the colony cannot build
    bool largest_hull_known = false;
    std::vector<QueueShip> queue_ships{};
    // What a new ship item becomes at once in the original: a ship record. By code of the ship list (the design slots,
    // the largest-hull item, the three support ships, whose names the screen takes from the player's data).
    std::vector<QueueShip> new_ships{};
    bool numbered_ships = false;                  // Tactical Combat off: a new ship's name carries a number ...
    std::array<std::uint16_t, 6> ship_numbers{};  // ... the next one by hull class
    // `opt.ui.refit_price_shown`: the words above a pointed design in the second REFIT popup, with {} for the price in
    // production, in English and German, as UTF-8; empty = not shown, as in the original (filled by the program).
    std::array<std::string, 2> refit_price_words{};
    std::vector<RefitShip> refit_ships{};
    std::array<RefitDesign, 5> refit_designs{};
    std::uint8_t viewer_colour = 0;  // a picture number too
    // `fix.ui.queue_moves`: the ship list follows the queue, and an item moves with its repeat marker and nothing else
    // changes; false = as the original, which loses the item behind a moved pair.
    bool whole_moves = true;
    // 1.31: NO at the question about a special colonist still adds the marker of REPEAT BUILD, also as the first line;
    // `fix.ui.lone_repeat` = false.
    bool lone_repeat = true;
    // `fix.colony.bought_item_locked`: a purchase puts down the picked first line, so nothing gets before the bought
    // item.
    bool bought_locked = false;
    // With that rule: the item BUY paid for has left the queue by itself (its yard was sold or lost). Nothing is locked
    // then, `bought` goes to what is built next (Economy::first_item_bought, #1180).
    bool bought_gone = false;
    // The star has the production blackout: nothing is built. With `fix.ui.build_time` the turns left say so (#2204).
    bool blackout = false;
    // `fix.colony.repeat_cancel_after_purchase`: the repeat marker of the item bought this turn must stay (#693).
    bool repeat_locked = false;

    // `fix.ui.build_time`: the build time of an item is the turns it really takes from nothing (#1706); false = as the
    // original, which adds one turn when the cost divides evenly and forgets the industry upkeep.
    bool real_build_time = false;

    // `fix.colony.refit_taken_back`: a refit ordered on this visit and taken out again gives the ship back (#996).
    bool refit_kept = false;
    // The largest warship of simple battles is a copy of the sixth design slot at the click, as in the original: a
    // colony, outpost or transport ship clicked before it stands there (fix.design.largest_class_simple off, #2071).
    bool largest_from_slot = false;
    // Classic (#2128): a new ship takes its record at the click and gives it back when it is taken out again on the
    // same visit, a ship of the list only at OK. False (Remake) = all of it at OK, in the order of the list.
    bool ships_at_click = false;
    // The program is Classic, also when it plays a game of the Remake: titles, the pointer and what follows a ship that
    // is refused are the original's (docs/design/modes.md). `ships_at_click` goes by the game.
    bool as_original = false;

    // The facts of a code, nullptr when the view holds none.
    [[nodiscard]] const BuildItemFacts* find_facts(std::int16_t code) const noexcept {
        for (const BuildItemFacts& f : facts) {
            if (f.code == code) {
                return &f;
            }
        }
        return nullptr;
    }
};

// `lists`: only what the colony can build and what stands in its queue, for whoever asks that of many colonies (#2847).
// Without the ships to refit, the records of new ships, the costs and the designs of queued ships.
enum class BuildParts : std::uint8_t { all, lists };

// Works the view out of the game state (borrows the state's tables for the call, like apply_command). `tactical_off` is
// the game option "Tactical Combat off" (the default): it hides the DESIGN and REFIT buttons and changes which design
// slots and the largest-hull item (code -16) the ship list offers. Errors name the colony and what is wrong.
[[nodiscard]] Expected<BuildScreenView, std::string> build_screen_view(TurnState& state, const TurnRules& rules,
                                                                       PlayerId viewer, std::uint16_t colony,
                                                                       bool tactical_off = true,
                                                                       BuildParts parts = BuildParts::all);

// What BUY would do, for the original's boxes: the refusal and its numbers, or the confirmation's cost and the
// production bought (`bc` and `production` as in CommandResult). Changes nothing.
[[nodiscard]] CommandResult preview_buy(TurnState& state, const TurnRules& rules, PlayerId viewer,
                                        std::uint16_t colony);

}  // namespace openmoo2::sim
