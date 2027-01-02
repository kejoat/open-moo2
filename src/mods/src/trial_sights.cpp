// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A made-up galaxy for the trial of a mod's script (script_sights.hpp): what game.star, game.colony, game.ship and the
// others answer there. The same arguments get the same answer, and no answer contradicts another one.
#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "script_sights.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Function;
using scripting::Value;

// The moments of the trial name the stars 1 to 36 and their five places, so there is a planet at each of these in both
// galaxies. In the small one each has a colony; in the large one only an outpost, and the colonies stand behind them.
constexpr std::int64_t kSmallGalaxy = 36, kLargeGalaxy = 254;

struct Sizes {
    std::int64_t stars, ships, fleets, leaders, travellers;
};
constexpr Sizes kSmall{.stars = kSmallGalaxy, .ships = 1, .fleets = 1, .leaders = 0, .travellers = 0};
// Of one of four empires: together as many ships as the largest game has places for.
constexpr Sizes kLarge{.stars = kLargeGalaxy, .ships = 500, .fleets = 100, .leaders = 8, .travellers = 25};

bool is(const Value& value, std::string_view word) {
    return std::get<std::string>(value) == word;
}

class Galaxy {
public:
    Galaxy(bool large, int empires) : large_(large), empires_(empires), size_(large ? kLarge : kSmall) {}

    [[nodiscard]] const Sizes& size() const noexcept { return size_; }
    [[nodiscard]] bool star(std::int64_t star) const noexcept { return star >= 1 && star <= size_.stars; }
    [[nodiscard]] bool planet(std::int64_t star, std::int64_t place) const noexcept {
        return this->star(star) && (star <= kSmallGalaxy || (star + place) % kPlaces != 0);
    }
    // Each planet to live on has a colony or an outpost in one of the two galaxies; some have none at all.
    [[nodiscard]] bool outpost(std::int64_t star, std::int64_t place) const noexcept {
        return planet(star, place) && large_ && star <= kSmallGalaxy;
    }
    [[nodiscard]] bool colony(std::int64_t star, std::int64_t place) const noexcept {
        return planet(star, place) && (large_ ? star > kSmallGalaxy && (star + place) % kPlaces != 1 : true);
    }
    [[nodiscard]] std::int64_t owner(std::int64_t star, std::int64_t place) const noexcept {
        return colony(star, place) || outpost(star, place) ? star % empires_ + 1 : 0;
    }
    // A number that is small in the one galaxy and large in the other.
    [[nodiscard]] Value number(std::int64_t most) const { return Value{large_ ? most : std::int64_t{0}}; }
    // A star that an entry of a list stands at: a different one for each.
    [[nodiscard]] std::int64_t star_of(std::int64_t entry) const noexcept { return entry % size_.stars + 1; }

private:
    static constexpr std::int64_t kPlaces = 5;
    bool large_;
    std::int64_t empires_;
    Sizes size_;
};

Value star_answer(const Galaxy& g, std::int64_t star, const Value& what) {
    constexpr std::int64_t kColour = 6, kSize = 2, kFar = 2000, kColonies = 3, kShips = 500;
    if (!g.star(star)) {
        return {};
    }
    return is(what, "owner")      ? Value{g.owner(star, 1)}
           : is(what, "colour")   ? g.number(kColour)
           : is(what, "size")     ? g.number(kSize)
           : is(what, "x")        ? Value{star * 7 % kFar}
           : is(what, "y")        ? Value{star * 3 % kFar}
           : is(what, "wormhole") ? g.number(star % g.size().stars + 1)
           : is(what, "colonies") ? g.number(kColonies)
           : is(what, "armed")    ? g.number(kShips)
                                  : g.number(1);
}

Value planet_answer(const Galaxy& g, std::int64_t star, std::int64_t place, const Value& what) {
    constexpr std::int64_t kClimate = 9, kMost = 4, kGravity = 2, kToLiveOn = 3, kAsteroids = 1;
    if (!g.planet(star, place)) {
        return {};
    }
    const bool lives = g.colony(star, place) || g.outpost(star, place);
    if (is(what, "kind")) {
        return Value{lives ? kToLiveOn : kAsteroids};
    }
    if (is(what, "owner") || is(what, "outpost")) {
        return is(what, "owner") ? Value{g.owner(star, place)} : Value{std::int64_t{g.outpost(star, place) ? 1 : 0}};
    }
    return !lives                ? Value{}
           : is(what, "climate") ? g.number(kClimate)
           : is(what, "gravity") ? g.number(kGravity)
                                 : g.number(kMost);
}

Value fleet_answer(const Galaxy& g, std::int64_t entry, const Value& what) {
    const bool flies = entry % 3 == 0;  // it always has a star or a way
    return is(what, "star")    ? Value{flies ? std::int64_t{0} : g.star_of(entry)}
           : is(what, "to")    ? Value{flies ? g.star_of(entry) : std::int64_t{0}}
           : is(what, "turns") ? Value{std::int64_t{flies ? 2 : 0}}
           : is(what, "ships") ? Value{g.size().ships / g.size().fleets}
                               : Value{std::int64_t{1}};
}

Value ship_answer(const Galaxy& g, std::int64_t entry, const Value& what) {
    constexpr std::int64_t kHull = 5, kPart = 5, kCost = 30'000;
    const std::int64_t fleet = (entry - 1) * g.size().fleets / g.size().ships + 1;
    if (is(what, "star") || is(what, "to") || is(what, "turns")) {
        return fleet_answer(g, fleet, what);
    }
    return is(what, "fleet")    ? Value{fleet}
           : is(what, "design") ? Value{entry % 6}
           : is(what, "kind")   ? Value{entry % 3}
           : is(what, "armed")  ? g.number(1)
           : is(what, "size")   ? g.number(kHull)
           : is(what, "cost")   ? g.number(kCost)
                                : g.number(kPart);
}

Value leader_answer(const Galaxy& g, std::int64_t entry, const Value& what) {
    constexpr std::int64_t kLevel = 5;
    const bool governs = entry > g.size().leaders / 2, waits = entry % 4 == 0;
    return is(what, "level")     ? g.number(kLevel)
           : is(what, "governs") ? Value{std::int64_t{governs ? 1 : 0}}
           : is(what, "star")    ? Value{waits ? std::int64_t{0} : g.star_of(entry)}
           : is(what, "ship")    ? Value{waits || governs ? std::int64_t{0} : entry}
                                 : Value{std::int64_t{0}};
}

Value traveller_answer(const Galaxy& g, std::int64_t entry, const Value& what) {
    return is(what, "star")     ? Value{g.star_of(entry)}
           : is(what, "planet") ? Value{entry % 5 + 1}
                                : Value{std::int64_t{1}};
}

}  // namespace

Expected<Value, std::string> made_up_sight(Function question, std::span<const Value> args, bool large, int empires) {
    constexpr std::int64_t kLastBuilding = 48, kMostPeople = 42, kMany = 1000, kGoods = 202, kList = 2;
    const Galaxy g(large, empires);
    const auto at = [&args](std::size_t i) { return std::get<std::int64_t>(args[i]); };
    const std::span<const scripting::Param> params = scripting::info(question).params;
    for (std::size_t i = 0; i < params.size(); ++i) {
        const bool empire =
            params[i].kind == scripting::Kind::empire || params[i].name == "who" || params[i].name == "race";
        if (empire && at(i) > empires) {
            return Unexpected{std::format("there is no empire {}: the game has {}", at(i), empires)};
        }
    }
    const auto in = [&](std::int64_t most, const auto& answer) {
        return at(1) <= most ? answer(g, at(1), args[2]) : Value{};
    };
    switch (question) {
        case Function::every_star:
            return Value{g.size().stars};
        case Function::any_star:
            return star_answer(g, at(0), args[1]);
        case Function::explored_by:
            return Value{large && g.star(at(1))};
        case Function::ships_in_orbit:
            return g.star(at(1)) ? g.number(kMany) : Value{std::int64_t{0}};
        case Function::planet:
            return planet_answer(g, at(0), at(1), args[2]);
        case Function::special:
            return g.planet(at(0), at(1)) ? Value{std::string{large ? scripting::kPlanetFinds.back() : "none"}}
                                          : Value{};
        case Function::colony_at:
            return !g.colony(at(0), at(1))          ? Value{}
                   : is(args[2], "population")      ? Value{large ? kMostPeople : std::int64_t{1}}
                   : is(args[2], "most_population") ? Value{large ? kMostPeople : std::int64_t{1}}
                                                    : g.number(kMany);
        case Function::workers_at:
        case Function::people_of:
            return g.colony(at(0), at(1)) ? g.number(kMostPeople / 3) : Value{};
        case Function::building_at:
            return Value{large && g.colony(at(0), at(1)) && at(2) <= kLastBuilding};
        case Function::item_at:
            return g.colony(at(0), at(1)) && large && at(2) <= kList ? Value{at(2) == kList ? kGoods : std::int64_t{1}}
                                                                     : Value{};
        case Function::empire_fleets:
            return Value{g.size().fleets};
        case Function::empire_fleet:
            return in(g.size().fleets, fleet_answer);
        case Function::empire_ships:
            return Value{g.size().ships};
        case Function::empire_ship:
            return in(g.size().ships, ship_answer);
        case Function::design:
            return ship_answer(g, 1, args[2]);
        case Function::empire_leaders:
            return Value{g.size().leaders};
        case Function::empire_leader:
            return in(g.size().leaders, leader_answer);
        case Function::leader_serves:
            return Value{large};
        case Function::between:
            return g.number(kMany);
        case Function::travellers:
            return Value{g.size().travellers};
        case Function::traveller:
            return in(g.size().travellers, traveller_answer);
        default:
            return Unexpected{std::string{"this is no question about a single thing"}};
    }
}

}  // namespace openmoo2::mods
