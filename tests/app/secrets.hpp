// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What human 0 of a game of several people must not know (#1470): changes of a game that are all secrets to him. A test
// makes a game with prepare(), a second one with a change more, and compares what human 0 gets of both. Needs only a
// save with two humans (0 and 1), a warship of human 1 in slot 10 and computer player 3; no data of the original.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"

namespace secrets {

using namespace openmoo2;

inline constexpr std::size_t kMet = 0x584, kTreaty = 0x627, kLore = 0xE75, kSeesAll = 0x8BA;
inline constexpr std::size_t kSpies = 0xE57;
inline constexpr std::size_t kExplored = 0x33, kColonized = 0x38;
inline constexpr std::size_t kWarship = 10;   // human 1's in the save
inline constexpr std::size_t kStranger = 3;   // the computer player nobody at the computer has met
inline constexpr std::uint8_t kMonster = 10;  // the owner number of one kind of monster

inline bool has(const save::Star& s, std::size_t mask, int empire) {
    return ((s.raw[mask] >> empire) & 1) != 0;
}
inline void put_ship(save::SaveFile& g, std::size_t slot, std::size_t star, std::uint8_t owner) {
    save::Ship& s = g.ships[slot];
    const auto word = [&s](std::size_t at, std::uint16_t v) {
        s.raw[at] = static_cast<std::uint8_t>(v & 0xFF);
        s.raw[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    s.owner = s.raw[0x63] = s.raw[0x5D] = owner;
    s.mode = s.raw[0x64] = 0;
    s.star_or_trip = static_cast<std::uint16_t>(star);
    s.x = g.stars[star].x;
    s.y = g.stars[star].y;
    word(0x65, s.star_or_trip);
    word(0x67, s.x);
    word(0x69, s.y);
    s.trip_turns = s.raw[0x6C] = 0;
    s.trip_turns_left = s.raw[0x6D] = 0;
    word(0x74, 0xFFFF);  // no officer
}
// A copy of ship `like` in a free slot at a star; not in that of a ship scrapped in this turn: a new ship on the map
// there would be no order's doing.
inline std::size_t add_ship(save::SaveFile& g, std::size_t like, std::size_t star, std::uint8_t owner) {
    std::size_t slot = 0;
    while (slot < g.ship_count && (g.ships[slot].used() || save::gone_ship(g, slot) != nullptr)) {
        ++slot;
    }
    REQUIRE(slot < g.ships.size());
    g.ship_count = std::max(g.ship_count, static_cast<std::uint16_t>(slot + 1));
    g.ships[slot] = g.ships[like];
    put_ship(g, slot, star, owner);
    return slot;
}
// The colonies of an empire, by slot.
inline std::vector<std::uint16_t> colonies_of(const save::SaveFile& g, std::size_t empire) {
    std::vector<std::uint16_t> out;
    for (std::size_t c = 0; c < g.colonies.size(); ++c) {
        if (g.colonies[c].used() && g.colonies[c].owner == empire) {
            out.push_back(static_cast<std::uint16_t>(c));
        }
    }
    return out;
}
inline std::size_t star_of_colony(const save::SaveFile& g, std::uint16_t colony) {
    return g.planets[g.colonies[colony].planet].star;
}
// A star with a planet that human 0 has not visited and that nobody owns; `which` = the how manieth.
inline std::size_t unknown_star(const save::SaveFile& g, std::size_t which) {
    std::size_t found = g.star_count;
    for (std::size_t s = 0; s < g.star_count && found == g.star_count; ++s) {
        const save::Star& star = g.stars[s];
        const bool world = std::ranges::any_of(
            star.orbit, [&](std::uint16_t p) { return p < g.planet_count && g.planets[p].kind == 3; });
        if (star.color != 6 && !has(star, kExplored, 0) && star.raw[kColonized] == 0 && world && which-- == 0) {
            found = s;
        }
    }
    REQUIRE(found < g.star_count);
    return found;
}
// The star farthest from everything of human 0.
inline std::size_t farthest_star(const save::SaveFile& g) {
    std::size_t best = 0;
    int most = -1;
    for (std::size_t s = 0; s < g.star_count; ++s) {
        int near = 1 << 20;
        const auto away = [&](int x, int y) {
            near = std::min(near, std::max(std::abs(x - g.stars[s].x), std::abs(y - g.stars[s].y)));
        };
        for (const std::uint16_t c : colonies_of(g, 0)) {
            const save::Star& star = g.stars[star_of_colony(g, c)];
            away(star.x, star.y);
        }
        for (const save::Ship& ship : g.ships) {
            if (ship.used() && ship.owner == 0) {
                away(ship.x, ship.y);
            }
        }
        if (near > most) {
            most = near;
            best = s;
        }
    }
    return best;
}

// The game both sides start from: the two humans know each other and are at peace, one warship of human 1 stands at a
// star of human 0, he has spies at home and at human 0, and nobody has met the stranger.
inline void prepare(save::SaveFile& g) {
    for (save::Ship& s : g.ships) {  // no other fleet of human 1
        if (s.owner == 1) {
            s.mode = s.raw[0x64] = save::kShipFreeMode;
        }
    }
    for (const std::uint16_t c : colonies_of(g, 0)) {
        if (const std::size_t star = star_of_colony(g, c); !has(g.stars[star], kColonized, 1)) {
            put_ship(g, kWarship, star, 1);
        }
    }
    REQUIRE(g.ships[kWarship].mode == 0);
    g.players[0].raw[kMet + 1] = g.players[1].raw[kMet] = 1;
    g.players[0].raw[kTreaty + 1] = g.players[1].raw[kTreaty] = 0;
    g.players[1].raw[kSpies + 1] = 5;  // at home
    g.players[1].raw[kSpies] = 3;      // at human 0
    for (const std::size_t human : {std::size_t{0}, std::size_t{1}}) {
        for (const std::size_t at : {kMet, kTreaty}) {
            g.players[human].raw[at + kStranger] = 0;
            g.players[kStranger].raw[at + human] = 0;
        }
        g.players[human].raw[kLore] = g.players[human].raw[kSeesAll] = 0;
    }
    for (const std::uint16_t c : colonies_of(g, kStranger)) {
        g.stars[star_of_colony(g, c)].raw[kExplored] &= 0xFC;
    }
}

// Orders of human 1, as his screens give them; the number the game took.
inline std::size_t give(const app::RulesOfGame& of_game, save::SaveFile& g, const std::vector<sim::Command>& orders) {
    app::Session rules;
    rules.rules = of_game;
    auto state = save::to_turn_state(g, "test");
    REQUIRE(state.has_value());
    state->movement_shell.nebulae_asked = true;  // these sessions have no pictures
    const save::SaveFile before = g;
    std::size_t taken = 0;
    for (const sim::Command& order : orders) {
        const sim::CommandResult r = sim::apply_command(*state, *app::play_rules(rules), order);
        UNSCOPED_INFO(sim::to_text(order) << ": " << r.message);
        taken += r.ok() ? std::size_t{1} : std::size_t{0};
    }
    REQUIRE_FALSE(save::apply_turn_state(g, *state, "test").has_value());
    for (const sim::Command& order : orders) {
        save::note_before_orders(g, before, order);  // as app::issue_command does
    }
    return taken;
}

// Something the person at the computer must not know. `spared`: places that show it because of a fault that has its own
// issue and is repaired elsewhere.
struct Secret {
    std::string name{};
    std::function<void(save::SaveFile&)> change{};
    std::vector<std::string> spared{};
    // When the change is made of orders of human 1: which. A running game has them in its journal, a changed save alone
    // has not (journal_of).
    std::function<std::vector<sim::Command>(const save::SaveFile&)> orders{};
};

// An order of human 1.
template <class Order>
sim::Command by_one(Order what) {
    return {.player = 1, .order = std::move(what)};
}

// The lines the orders of a secret have in the journal of the running game.
inline std::vector<std::string> journal_of(const Secret& secret, const save::SaveFile& g) {
    std::vector<std::string> out;
    if (secret.orders) {
        for (const sim::Command& order : secret.orders(g)) {
            for (std::string& line : save::journal_lines(g.header.stardate_x10, sim::to_text(order))) {
                out.push_back(std::move(line));
            }
        }
    }
    return out;
}

// The orders of the other person and what he, computer players and unknown stars have.
inline std::vector<Secret> of_the_others(const app::RulesOfGame& rules) {
    std::vector<Secret> out;
    const auto by_orders = [&out, rules](std::string name, std::vector<sim::Command> (*orders)(const save::SaveFile&)) {
        out.push_back({.name = std::move(name),
                       .change =
                           [rules, orders](save::SaveFile& g) {
                               const std::vector<sim::Command> all = orders(g);
                               CHECK(give(rules, g, all) == all.size());
                           },
                       .orders = orders});
    };
    by_orders("a fleet that will leave", [](const save::SaveFile& g) -> std::vector<sim::Command> {
        const std::size_t home = star_of_colony(g, colonies_of(g, 1).front());
        return {by_one(sim::MoveShips{.ships = {kWarship}, .star = static_cast<std::uint8_t>(home)})};
    });
    by_orders("a fleet that was scrapped", [](const save::SaveFile&) -> std::vector<sim::Command> {
        return {by_one(sim::ScrapShips{.ships = {kWarship}})};
    });
    by_orders("the other orders of the other person", [](const save::SaveFile& g) -> std::vector<sim::Command> {
        sim::SetBuildQueue trade{.colony = colonies_of(g, 1).front()};
        trade.items[0] = sim::kQueueTradeGoods;
        return {by_one(sim::SetTaxRate{.percent = 30}), by_one(trade), by_one(sim::SetSpyMode{.other = 0, .mode = 1})};
    });
    by_orders("spies sent and called back in this turn", [](const save::SaveFile&) -> std::vector<sim::Command> {
        return {by_one(sim::SendSpies{.from = 1, .to = 0, .count = 4}),
                by_one(sim::SendSpies{.from = 0, .to = 1, .count = 2})};
    });
    out.push_back({.name = "the name of an unknown star",
                   .change = [](save::SaveFile& g) { g.stars[unknown_star(g, 0)].name = "Secret"; }});
    out.push_back({.name = "the worlds of an unknown star", .change = [](save::SaveFile& g) {
                       for (const std::uint16_t p : g.stars[unknown_star(g, 1)].orbit) {
                           if (p < g.planet_count && g.planets[p].kind == 3) {
                               g.planets[p].type = g.planets[p].type == 1 ? 8 : 1;
                               g.planets[p].richness = g.planets[p].richness == 0 ? 4 : 0;
                           }
                       }
                   }});
    out.push_back({.name = "a ship out of sight",
                   .change = [](save::SaveFile& g) { (void)add_ship(g, kWarship, farthest_star(g), 1); }});
    out.push_back({.name = "what an empire nobody has met is and owns", .change = [](save::SaveFile& g) {
                       constexpr std::size_t kTechnology = 0x117 + 60;
                       save::Player& p = g.players[kStranger];
                       p.leader = "Nobody";
                       p.race = "Strangers";
                       p.treasury_bc += 500;
                       p.raw[kTechnology] = p.raw[kTechnology] == 3 ? 1 : 3;
                       p.raw[kTreaty + 2] = p.raw[kTreaty + 2] == 5 ? 0 : 5;
                       g.players[2].raw[kTreaty + kStranger] = p.raw[kTreaty + 2];
                   }});
    return out;
}

// The same game for a person whose officer knows the galaxy, and what he must not know all the same.
inline void prepare_for_one_who_knows(save::SaveFile& g) {
    prepare(g);
    g.players[0].raw[kLore] = 1;
}
inline std::vector<Secret> of_monsters() {
    return {{.name = "a monster at a star nobody has visited", .change = [](save::SaveFile& g) {
                 const std::size_t slot = add_ship(g, kWarship, unknown_star(g, 0), kMonster);
                 g.ships[slot].raw[0x14] = 0;  // no shield: only a visit shows it
             }}};
}

}  // namespace secrets
