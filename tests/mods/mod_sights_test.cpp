// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Single stars, planets, colonies, ships, designs, leaders and people on their way for the rule script of a mod
// (#2951): each field once out of a record that was given its value, the order of the lists, what is not there, older
// games, damaged records, the largest galaxy. Made-up names, real rules.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../../src/mods/src/script_moments.hpp"
#include "../../src/mods/src/script_sights.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/sim/turn.hpp"
#include "script_play.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace script_play;
using scripting::Function;
using scripting::Value;

namespace {

constexpr int kColonyPlanet = 2, kColonyOutpost = 6, kPeople = 0x0A, kPeopleWords = 0x0C, kQueue = 0x115;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipTrip = 0x65, kShipX = 0x67, kShipY = 0x69, kShipTurns = 0x6D;
constexpr int kDesigns = 0x326, kDesignBytes = 99, kTravellers = 0x40, kTravellerList = 0x42;
constexpr std::uint32_t kAtWork = 0x200;

Value whole(std::int64_t value) {
    return Value{value};
}
Value text(std::string_view value) {
    return Value{std::string{value}};
}
const Value kNil{};

Value ask(const sim::TurnState& game, Function question, const std::vector<Value>& args) {
    mods::Sights sights(game, rules());
    auto answer = sights.ask(question, args);
    INFO((answer ? std::string{} : answer.error()));
    REQUIRE(answer);
    return *answer;
}
// The usual shape: some numbers, then what.
Value ask(const sim::TurnState& game, Function question, std::initializer_list<std::int64_t> numbers,
          std::string_view what = {}) {
    std::vector<Value> args;
    for (const std::int64_t n : numbers) {
        args.push_back(whole(n));
    }
    if (!what.empty()) {
        args.push_back(text(what));
    }
    return ask(game, question, args);
}

// The first colony of an empire, with its place: star and planet from 1 as scripts count, `record` of the planet.
struct Place {
    int colony = -1, record = -1;
    std::int64_t star = 0, planet = 0;
};
Place home_of(const sim::TurnState& game, int empire) {
    for (int star = 0; star < game.num_stars; ++star) {
        for (int orbit = 0; orbit < 5; ++orbit) {
            const int planet = mods::planet_at(game, star, orbit);
            const int colony = planet < 0 ? -1 : game.planets.i16(planet, 0);
            if (colony >= 0 && game.colonies.i8(colony, 0) == empire) {
                return {.colony = colony, .record = planet, .star = star + 1, .planet = orbit + 1};
            }
        }
    }
    FAIL("no home");
}

// A ship of this empire at a star, or on its way there; the other numbers are 0.
int put_ship(sim::TurnState& game, int owner, int mode, int trip, int turns = 0) {
    const int s = game.num_ships++;
    game.ships.grow(game.num_ships);
    for (int at = 0; at < game.ships.record_size(); ++at) {
        game.ships.w8(s, at, 0);
    }
    game.ships.w8(s, kShipOwner, owner);
    game.ships.w8(s, kShipMode, mode);
    game.ships.w16(s, kShipTrip, trip);
    game.ships.w8(s, kShipTurns, turns);
    return s;
}
void without_ships(sim::TurnState& game) {
    game.num_ships = 0;
}

// Every question about a single thing with every word and with numbers at, inside and beyond their ends.
template <class Each>
void each_question(const Each& each, std::initializer_list<std::int64_t> tried = {1, 2, 3, 40}) {
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        if (!scripting::is_sight(row.function)) {
            continue;
        }
        std::vector<std::vector<Value>> all{{}};
        for (const scripting::Param& param : row.params) {
            std::vector<Value> values;
            if (param.kind == scripting::Kind::choice) {
                for (const std::string_view word : param.choices) {
                    values.push_back(text(word));
                }
            } else if (param.name == "who" || param.name == "whom" || param.name == "race") {
                for (std::int64_t n = param.min; n <= 3; ++n) {  // those of the game; another one is a mistake
                    values.push_back(whole(n));
                }
            } else {
                for (const std::int64_t n : tried) {
                    values.push_back(whole(std::clamp(n, param.min, param.max)));
                }
                values.push_back(whole(param.min));
                values.push_back(whole(param.max));
            }
            std::vector<std::vector<Value>> next;
            for (const std::vector<Value>& begun : all) {
                for (const Value& value : values) {
                    next.push_back(begun);
                    next.back().push_back(value);
                }
            }
            all = std::move(next);
        }
        for (const std::vector<Value>& args : all) {
            each(row, args);
        }
    }
}

// Whether the list of functions allows this answer, asked as a script's question is.
bool allowed(const scripting::FunctionInfo& row, const Value& answer) {
    if (std::holds_alternative<std::monostate>(answer)) {
        return row.result.or_nil;
    }
    if (const auto* n = std::get_if<std::int64_t>(&answer)) {
        return row.result.kind == scripting::Kind::integer && *n >= row.result.min && *n <= row.result.max;
    }
    if (const auto* word = std::get_if<std::string>(&answer)) {
        return row.result.kind == scripting::Kind::choice &&
               std::ranges::find(row.result.choices, *word) != row.result.choices.end();
    }
    return std::holds_alternative<bool>(answer) && row.result.kind == scripting::Kind::boolean;
}

}  // namespace

// ---- each field once ----

TEST_CASE("mod sights: a star", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    game.options.tactical_combat_off = 0;  // a ship has what stands in its record
    without_ships(game);
    const Place home = home_of(game, 1);
    const int s = static_cast<int>(home.star) - 1;
    CHECK(ask(game, Function::every_star, {}) == whole(game.num_stars));
    game.stars.w8(s, 0x16, 5);
    game.stars.w8(s, 0x13, 2);
    game.stars.w16(s, 0x0F, 431);
    game.stars.w16(s, 0x11, 207);
    const auto star = [&](std::string_view what) { return ask(game, Function::any_star, {home.star}, what); };
    CHECK(star("colour") == whole(5));
    CHECK(star("size") == whole(2));
    CHECK(star("x") == whole(431));
    CHECK(star("y") == whole(207));
    game.stars.w8(s, 0x29, 0xFF);
    CHECK(star("wormhole") == whole(0));
    game.stars.w8(s, 0x29, 3);
    CHECK(star("wormhole") == whole(4));
    game.stars.w8(s, 0x6F, 0);
    CHECK(star("nebula") == whole(0));
    game.stars.w8(s, 0x6F, 1);
    CHECK(star("nebula") == whole(1));
    CHECK(star("owner") == whole(2));
    CHECK(star("colonies") == whole(1));
    game.colonies.w8(home.colony, kColonyOutpost, 1);
    CHECK(star("colonies") == whole(0));  // an outpost is none, but it holds the star
    CHECK(star("owner") == whole(2));
    game.colonies.w8(home.colony, 0, 0xFF);
    CHECK(star("owner") == whole(0));
    // Armed ships of everybody; a monster guards the star, the invaders only pass.
    CHECK(star("armed") == whole(0));
    const sim::EmpireLayout& layout = sim::layout_of(game.players);
    const int ship = put_ship(game, 0, 0, s);
    CHECK(star("armed") == whole(0));
    game.ships.w16(ship, 0x1C, 3);
    game.ships.w8(ship, 0x1C + 2, 1);
    CHECK(star("armed") == whole(1));
    CHECK(star("guarded") == whole(0));
    game.ships.w8(ship, kShipOwner, layout.code(sim::SpecialOwner::invaders));
    CHECK(star("guarded") == whole(0));
    game.ships.w8(ship, kShipOwner, layout.code(sim::SpecialOwner::monster_2));
    CHECK(star("guarded") == whole(1));
    // A damaged record without an owner, or with one that there is not, is nobody's ship and guards nothing (#3030).
    for (const int nobody : {0xFF, layout.code(sim::SpecialOwner::monster_5) + 1}) {
        game.ships.w8(ship, kShipOwner, nobody);
        CHECK(star("guarded") == whole(0));
        CHECK(star("armed") == whole(0));
        CHECK(ask(game, Function::empire_ships, {0}) == whole(0));
        CHECK(ask(game, Function::ships_in_orbit, {0, home.star}) == whole(0));
    }
    game.ships.w8(ship, kShipOwner, layout.code(sim::SpecialOwner::monster_5));
    CHECK(star("guarded") == whole(1));

    game.stars.set_mask(s, 0x33, 0);
    CHECK(ask(game, Function::explored_by, {2, home.star}) == Value{false});
    game.stars.add_to_mask(s, 0x33, 2);
    CHECK(ask(game, Function::explored_by, {2, home.star}) == Value{true});
    CHECK(ask(game, Function::explored_by, {1, home.star}) == Value{false});
}

TEST_CASE("mod sights: a planet", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    const Place home = home_of(game, 0);
    const auto planet = [&](std::string_view what) {
        return ask(game, Function::planet, {home.star, home.planet}, what);
    };
    game.planets.w8(home.record, 8, 7);
    game.planets.w8(home.record, 10, 3);
    game.planets.w8(home.record, 5, 4);
    game.planets.w8(home.record, 6, 2);
    CHECK(planet("kind") == whole(3));
    CHECK(planet("climate") == whole(7));
    CHECK(planet("minerals") == whole(3));
    CHECK(planet("size") == whole(4));
    CHECK(planet("gravity") == whole(2));
    CHECK(planet("owner") == whole(1));
    CHECK(planet("outpost") == whole(0));
    game.colonies.w8(home.colony, kColonyOutpost, 1);
    CHECK(planet("owner") == whole(1));
    CHECK(planet("outpost") == whole(1));
    for (const auto& [code, word] : std::vector<std::pair<int, std::string_view>>{{0, "none"},
                                                                                  {4, "gold"},
                                                                                  {5, "gems"},
                                                                                  {10, "artifacts"},
                                                                                  {6, "natives"},
                                                                                  {7, "lost_colony"},
                                                                                  {11, "guardian"},
                                                                                  {3, "other"},
                                                                                  {200, "other"}}) {
        game.planets.w8(home.record, 0x0F, code);
        CHECK(ask(game, Function::special, {home.star, home.planet}) == text(word));
    }
    // The words of the order mean the same as those of the answer.
    for (std::size_t i = 0; i < scripting::kPlanetSpecials.size(); ++i) {
        CHECK(scripting::kPlanetFinds.at(i) == scripting::kPlanetSpecials.at(i));
    }
    // Asteroids and gas giants have a kind and an owner, and nothing else.
    for (const int kind : {1, 2}) {
        game.planets.w8(home.record, 4, kind);
        CHECK(planet("kind") == whole(kind));
        CHECK(planet("outpost") == whole(1));
        for (const char* what : {"climate", "minerals", "size", "gravity"}) {
            CHECK(planet(what) == kNil);
        }
    }
    game.planets.w16(home.record, 0, 0xFFFF);
    CHECK(planet("owner") == whole(0));
    CHECK(planet("outpost") == whole(0));
}

TEST_CASE("mod sights: a colony, its people, buildings and list", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    const Place home = home_of(game, 1);
    const int c = home.colony;
    const auto colony = [&](std::string_view what) {
        return ask(game, Function::colony_at, {home.star, home.planet}, what);
    };
    game.colonies.w16(c, 0xE9, 17);
    game.colonies.w16(c, 0xE7, 21);
    game.colonies.w16(c, 0xEB, 13);
    game.colonies.w16(c, 0xED, 29);
    game.colonies.w8(c, 7, -4);
    CHECK(colony("production") == whole(17));
    CHECK(colony("food") == whole(21));
    CHECK(colony("research") == whole(13));
    CHECK(colony("income") == whole(29));
    CHECK(colony("morale") == whole(-20));
    CHECK(colony("population") == whole(game.colonies.u8(c, kPeople)));
    // With people of the empire's own race alone, those that are there and those that find room are the most.
    const auto room = sim::room_for_people(game, rules());
    CHECK(colony("most_population") ==
          whole(game.colonies.u8(c, kPeople) + room.at(static_cast<std::size_t>(home.record))));

    // Two farmers and a worker of race 2, a scientist and somebody without work of race 1, an android, a native.
    const sim::EmpireLayout& layout = sim::layout_of(game.players);
    const auto person = [](int kind, unsigned job, std::uint32_t work = kAtWork) {
        return static_cast<std::uint32_t>(kind) | job << 7U | work;
    };
    const std::array<std::uint32_t, 7> people{person(1, 0),
                                              person(1, 0),
                                              person(1, 1),
                                              person(0, 2),
                                              person(0, 2, 0),
                                              person(layout.android(), 1),
                                              person(layout.native(), 0)};
    game.colonies.w8(c, kPeople, static_cast<int>(people.size()));
    for (std::size_t k = 0; k < people.size(); ++k) {
        game.colonies.w32(c, kPeopleWords + 4 * static_cast<int>(k), people.at(k));
    }
    const auto at_work = [&](std::string_view job) {
        return ask(game, Function::workers_at, {home.star, home.planet}, job);
    };
    CHECK(at_work("farmers") == whole(3));
    CHECK(at_work("workers") == whole(2));
    CHECK(at_work("scientists") == whole(1));
    const auto of_race = [&](std::int64_t race, std::string_view job) {
        return ask(game, Function::people_of, {home.star, home.planet, race}, job);
    };
    CHECK(of_race(2, "farmers") == whole(2));
    CHECK(of_race(2, "workers") == whole(1));
    CHECK(of_race(1, "scientists") == whole(1));
    CHECK(of_race(3, "farmers") == whole(0));
    CHECK(of_race(0, "farmers") == whole(1));
    CHECK(of_race(0, "workers") == whole(1));

    game.colonies.w8(c, 0x136 + 9, 1);
    CHECK(ask(game, Function::building_at, {home.star, home.planet, 9}) == Value{true});
    game.colonies.w8(c, 0x136 + 9, 0);
    CHECK(ask(game, Function::building_at, {home.star, home.planet, 9}) == Value{false});
    CHECK(ask(game, Function::building_at, {home.star, home.planet, 999}) == Value{false});
    // The list: 7, trade goods, a design, a ship that is being built, "again", an android; a gap does not count.
    const std::array<int, 7> list{7, -1, -2, -51, -140, -10, -4};
    for (std::size_t i = 0; i < list.size(); ++i) {
        game.colonies.w16(c, kQueue + 2 * static_cast<int>(i), list.at(i));
    }
    const std::array<Value, 7> shown{whole(7), whole(202), whole(251), whole(300), whole(210), whole(204), kNil};
    for (std::size_t i = 0; i < shown.size(); ++i) {
        CHECK(ask(game, Function::item_at, {home.star, home.planet, static_cast<std::int64_t>(i) + 1}) == shown.at(i));
    }

    // An outpost has none of it.
    game.colonies.w8(c, 0x136 + 9, 1);
    game.colonies.w8(c, kColonyOutpost, 1);
    CHECK(colony("population") == kNil);
    CHECK(at_work("farmers") == kNil);
    CHECK(of_race(2, "farmers") == kNil);
    CHECK(ask(game, Function::item_at, {home.star, home.planet, 1}) == kNil);
    CHECK(ask(game, Function::building_at, {home.star, home.planet, 9}) == Value{false});
}

TEST_CASE("mod sights: ships and fleets, always in the same order", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    game.options.tactical_combat_off = 0;
    without_ships(game);
    const sim::EmpireLayout& layout = sim::layout_of(game.players);
    const auto at_star = [&game](int ship, int star) {
        game.ships.w16(ship, kShipX, game.stars.u16(star, 0x0F));
        game.ships.w16(ship, kShipY, game.stars.u16(star, 0x11));
    };
    // Empire 1, out of order on purpose: under way to star 3 (two turns), in orbit of star 5, in orbit of star 2, told
    // to fly from star 2 to star 4, again in orbit of star 2; and records that are no ships of the map.
    const int away = put_ship(game, 0, 1, 500 + 2, 2);
    const int at_five = put_ship(game, 0, 0, 4);
    const int at_two = put_ship(game, 0, 0, 1);
    const int leaves = put_ship(game, 0, 2, 1000 + 3, 6);
    at_star(leaves, 1);
    const int also_two = put_ship(game, 0, 0, 1);
    for (const int mode : {4, 5, 6, 7, 8}) {
        (void)put_ship(game, 0, mode, 1);
    }
    const int other = put_ship(game, 1, 0, 1);
    const int monster = put_ship(game, layout.code(sim::SpecialOwner::monster_1), 0, 1);
    for (const auto& [ship, cost] :
         {std::pair{away, 1}, std::pair{at_five, 2}, std::pair{at_two, 3}, std::pair{leaves, 4}, std::pair{also_two, 5},
          std::pair{other, 6}, std::pair{monster, 7}}) {
        game.ships.w16(ship, 0x5E, cost);
    }
    const auto ship = [&](std::int64_t n, std::string_view what, std::int64_t who = 1) {
        return ask(game, Function::empire_ship, {who, n}, what);
    };
    CHECK(ask(game, Function::empire_ships, {1}) == whole(5));
    const std::array<std::int64_t, 5> costs{3, 5, 4, 2, 1}, stars{2, 2, 2, 5, 0}, to{0, 0, 4, 0, 3},
        turns{0, 0, 6, 0, 2}, fleets{1, 1, 2, 3, 4};
    for (std::size_t i = 0; i < costs.size(); ++i) {
        const auto n = static_cast<std::int64_t>(i) + 1;
        INFO("ship " << n);
        CHECK(ship(n, "cost") == whole(costs.at(i)));
        CHECK(ship(n, "star") == whole(stars.at(i)));
        CHECK(ship(n, "to") == whole(to.at(i)));
        CHECK(ship(n, "turns") == whole(turns.at(i)));
        CHECK(ship(n, "fleet") == whole(fleets.at(i)));
    }
    CHECK(ship(6, "star") == kNil);
    CHECK(ask(game, Function::empire_ships, {2}) == whole(1));
    CHECK(ship(1, "cost", 2) == whole(6));
    CHECK(ask(game, Function::empire_ships, {3}) == whole(0));
    CHECK(ask(game, Function::empire_ships, {0}) == whole(1));  // of no empire
    CHECK(ship(1, "cost", 0) == whole(7));

    // Who is in orbit: the one that is about to leave, too.
    CHECK(ask(game, Function::ships_in_orbit, {1, 2}) == whole(3));
    CHECK(ask(game, Function::ships_in_orbit, {2, 2}) == whole(1));
    CHECK(ask(game, Function::ships_in_orbit, {0, 2}) == whole(1));
    CHECK(ask(game, Function::ships_in_orbit, {3, 2}) == whole(0));
    CHECK(ask(game, Function::ships_in_orbit, {1, 3}) == whole(0));

    // What a ship is.
    game.ships.w8(at_five, 0x10, 4);
    game.ships.w8(at_five, 0x12, 3);
    game.ships.w8(at_five, 0x15, 2);
    game.ships.w8(at_five, 0x16, 6);
    CHECK(ship(4, "size") == whole(4));
    CHECK(ship(4, "shield") == whole(3));
    CHECK(ship(4, "computer") == whole(2));
    CHECK(ship(4, "armour") == whole(6));
    CHECK(ship(4, "kind") == whole(0));
    CHECK(ship(4, "armed") == whole(0));
    game.ships.w16(at_five, 0x1C + 8, 0x100);  // the second place, a number of two bytes
    CHECK(ship(4, "armed") == whole(0));       // no weapon without a count
    game.ships.w8(at_five, 0x1C + 8 + 2, 2);
    CHECK(ship(4, "armed") == whole(1));
    for (const auto& [n, kind] : {std::pair{at_two, 1}, std::pair{also_two, 4}, std::pair{leaves, 2}}) {
        game.ships.w8(n, 0x11, kind);
    }
    CHECK(ship(1, "kind") == whole(1));
    CHECK(ask(game, Function::empire_fleets, {1}) == whole(4));
    const auto fleet = [&](std::int64_t n, std::string_view what) {
        return ask(game, Function::empire_fleet, {1, n}, what);
    };
    CHECK(fleet(1, "star") == whole(2));
    CHECK(fleet(1, "ships") == whole(2));
    CHECK(fleet(1, "settlers") == whole(2));
    CHECK(fleet(1, "transports") == whole(0));
    CHECK(fleet(1, "to") == whole(0));
    CHECK(fleet(2, "transports") == whole(1));
    CHECK(fleet(2, "to") == whole(4));
    CHECK(fleet(2, "turns") == whole(6));
    CHECK(fleet(3, "armed") == whole(1));
    CHECK(fleet(4, "star") == whole(0));
    CHECK(fleet(5, "ships") == kNil);
}

TEST_CASE("mod sights: a design, and the ships that were built after it", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    game.options.tactical_combat_off = 0;
    without_ships(game);
    const int design = kDesigns + 2 * kDesignBytes;  // the third one of empire 2
    for (const auto& [at, value] : std::vector<std::pair<int, int>>{
             {0x10, 3}, {0x11, 0}, {0x12, 1}, {0x15, 4}, {0x16, 5}, {0x1C, 9}, {0x1E, 2}, {0x5E, 210}}) {
        game.players.w8(1, design + at, value);
    }
    const auto third = [&](std::string_view what) { return ask(game, Function::design, {2, 3}, what); };
    CHECK(third("size") == whole(3));
    CHECK(third("shield") == whole(1));
    CHECK(third("computer") == whole(4));
    CHECK(third("armour") == whole(5));
    CHECK(third("armed") == whole(1));
    CHECK(third("cost") == whole(game.players.u16(1, design + 0x5E)));
    const int ship = put_ship(game, 1, 0, 1);
    for (int at = 0x10; at < 0x5C; ++at) {
        game.ships.w8(ship, at, game.players.u8(1, design + at));
    }
    const auto its_design = [&] { return ask(game, Function::empire_ship, {2, 1}, "design"); };
    CHECK(its_design() == whole(3));
    // A battle has shot its weapons away, and the turn has put a better drive into ship and design, but the parsecs of
    // it into the design alone (#3030): it is the same design.
    game.ships.w8(ship, 0x1C + 3, game.ships.u8(ship, 0x1C + 3) + 1);
    CHECK(its_design() == whole(3));
    game.ships.w8(ship, 0x14, game.ships.u8(ship, 0x14) + 1);
    CHECK(its_design() == whole(3));
    for (const int at : {0x10, 0x12, 0x13, 0x15, 0x16, 0x17, 0x1C, 0x1E, 0x21}) {  // all of these make a design
        INFO(at);
        game.ships.w8(ship, at, game.ships.u8(ship, at) ^ 1);
        CHECK(its_design() == whole(0));
        game.ships.w8(ship, at, game.ships.u8(ship, at) ^ 1);
    }
    CHECK(its_design() == whole(3));

    // The sixth place of an empire is a scratch place, in which the game notes ships while it makes them: nothing that
    // stands there is a design.
    for (int at = 0; at < kDesignBytes; ++at) {
        game.players.w8(1, kDesigns + 5 * kDesignBytes + at, game.ships.u8(ship, at) + (at == 0x16 ? 2 : 0));
    }
    game.ships.w8(ship, 0x16, 7);
    CHECK(its_design() == whole(0));
}

// Without Tactical Combat every warship has the newest equipment of its owner, as the ship window shows it, whatever
// was built into it (#3030); there is one design for each size but the largest.
TEST_CASE("mod sights: without Tactical Combat a ship has what its window shows", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    REQUIRE(game.options.tactical_combat_off != 0);
    without_ships(game);
    for (int size = 0; size < 6; ++size) {
        const int ship = put_ship(game, 0, 0, size);
        game.ships.w8(ship, 0x10, size);
        game.ships.w8(ship, 0x13, 1);
    }
    const int settlers = put_ship(game, 0, 0, 7);
    game.ships.w8(settlers, 0x11, 1);
    // What the window shows of it, as the script says it.
    const auto as_shown = [&game](std::int64_t n) {
        const auto said = [&](std::string_view what) { return ask(game, Function::empire_ship, {1, n}, what); };
        sim::TurnState copy = game;
        const sim::ShipWindowView window = sim::campaign_ship_window(copy, rules(), static_cast<int>(n) - 1);
        INFO("ship " << n);
        CHECK(said("shield") == whole(window.record.u8(0, sim::sf::shield_type)));
        CHECK(said("computer") == whole(window.record.u8(0, sim::sf::computer)));
        CHECK(said("armour") == whole(window.record.u8(0, sim::sf::armour_type)));
        bool armed = false;
        for (int k = 0; k < 8; ++k) {
            armed = armed || (window.record.u16(0, sim::sf::weapon(k, sim::sf::w_id)) != 0 &&
                              window.record.u8(0, sim::sf::weapon(k, sim::sf::w_count)) != 0);
        }
        CHECK(said("armed") == whole(armed ? 1 : 0));
    };
    const auto all_as_shown = [&] {
        for (std::int64_t n = 1; n <= 7; ++n) {
            as_shown(n);
        }
    };
    all_as_shown();
    const Value before = ask(game, Function::empire_ship, {1, 1}, "shield");
    // A better shield, computer and armour come by technologies that a script gives.
    const sim::Mission no_map;
    sim::MissionState state = sim::start_mission(no_map, {});
    int given = 0;
    for (int technology = 1; technology < 212; ++technology) {
        const sim::CampaignOrder order{
            .kind = sim::CampaignOrderKind::give_technology, .who = 0, .number = technology, .script = true};
        given += sim::apply_campaign_order(game, no_map, state, order, nullptr, &rules()).empty() ? 1 : 0;
    }
    REQUIRE(given > 50);
    CHECK(ask(game, Function::empire_ship, {1, 1}, "shield") != before);
    all_as_shown();
    CHECK(ask(game, Function::empire_ship, {1, 6}, "size") == whole(5));
    CHECK(ask(game, Function::empire_ship, {1, 6}, "design") == whole(0));
    for (std::int64_t n = 1; n <= 5; ++n) {
        CHECK(ask(game, Function::empire_ship, {1, n}, "design") == whole(n));
        CHECK(ask(game, Function::design, {1, n}, "size") == whole(n - 1));
        CHECK(ask(game, Function::empire_ship, {1, n}, "armour") == ask(game, Function::design, {1, n}, "armour"));
    }
    CHECK(ask(game, Function::empire_ship, {1, 7}, "design") == whole(0));
    CHECK(ask(game, Function::empire_fleet, {1, 1}, "armed") == whole(1));
    CHECK(ask(game, Function::any_star, {1}, "armed") == whole(1));
}

TEST_CASE("mod sights: leaders", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    without_ships(game);
    const auto leader_is = [&game](int l, int governs, int status, int employer, int at, int experience, int turns) {
        game.leaders.w8(l, 0x23, governs);
        game.leaders.w16(l, 0x24, experience);
        game.leaders.w16(l, 0x35, at);
        game.leaders.w8(l, 0x37, turns);
        game.leaders.w8(l, 0x39, status);
        game.leaders.w8(l, 0x3A, employer);
    };
    for (int l = 0; l < game.leaders.count(); ++l) {
        leader_is(l, l % 2, 0xFF, 0xFF, -1, 0, 0);
    }
    const int first = put_ship(game, 0, 0, 2), his = put_ship(game, 0, 0, 6);
    REQUIRE(first != his);
    leader_is(3, 1, 1, 0, 4, 200, 2);     // governs at star 5, there in two turns
    leader_is(10, 0, 1, 0, his, 0, 0);    // on the second ship
    leader_is(20, 1, 0, 0, -1, 400, 0);   // in the pool
    leader_is(21, 1, 4, 0, -1, 0, 7);     // only offered
    leader_is(22, 0, 0xFE, 0, -1, 0, 0);  // dead
    leader_is(23, 0, 1, 1, -1, 0, 0);     // of somebody else
    CHECK(ask(game, Function::empire_leaders, {1}) == whole(3));
    CHECK(ask(game, Function::empire_leaders, {2}) == whole(1));
    CHECK(ask(game, Function::empire_leaders, {3}) == whole(0));
    const auto leader = [&](std::int64_t n, std::string_view what) {
        return ask(game, Function::empire_leader, {1, n}, what);
    };
    // Those of ships first.
    const std::array<std::int64_t, 3> governs{0, 1, 1}, level{0, 2, 3}, star{7, 5, 0}, ship{2, 0, 0}, turns{0, 2, 0};
    for (std::size_t i = 0; i < governs.size(); ++i) {
        const auto n = static_cast<std::int64_t>(i) + 1;
        INFO("leader " << n);
        CHECK(leader(n, "governs") == whole(governs.at(i)));
        CHECK(leader(n, "level") == whole(level.at(i)));
        CHECK(leader(n, "star") == whole(star.at(i)));
        CHECK(leader(n, "ship") == whole(ship.at(i)));
        CHECK(leader(n, "turns") == whole(turns.at(i)));
    }
    // A number of turns above 127 is below 0 for the game: he is there (#3030).
    game.leaders.w8(3, 0x37, 0xFF);
    CHECK(leader(2, "turns") == whole(0));
    game.leaders.w8(3, 0x37, 127);
    CHECK(leader(2, "turns") == whole(127));
    CHECK(leader(4, "level") == kNil);
    CHECK(ask(game, Function::leader_serves, {1, 3}) == Value{true});
    CHECK(ask(game, Function::leader_serves, {1, 21}) == Value{false});
    CHECK(ask(game, Function::leader_serves, {2, 3}) == Value{false});
    CHECK(ask(game, Function::leader_serves, {1, 999}) == Value{false});
}

TEST_CASE("mod sights: spies, treaties and people on their way", "[mods][script][sights]") {
    sim::TurnState game = new_game();
    game.players.w8_of(0, 0xE57, 1, 0xC0 | 7);  // the two high bits are what they do there
    game.players.w8_of(0, 0xE57, 0, 3);
    game.players.w16_of(0, 0x5A4, 1, -4);
    game.players.w16_of(0, 0x5C6, 1, 9);
    const auto between = [&](std::int64_t who, std::int64_t whom, std::string_view what) {
        return ask(game, Function::between, {who, whom}, what);
    };
    CHECK(between(1, 2, "spies") == whole(7));
    CHECK(between(2, 1, "spies") == whole(0));
    CHECK(between(1, 1, "spies") == whole(3));  // at home
    CHECK(between(1, 2, "trade") == whole(0));  // no treaty, whatever number is left there
    CHECK(between(1, 2, "research") == whole(0));
    game.players.w8_of(0, 0x62F, 1, 1);
    CHECK(between(1, 2, "trade") == whole(-4));
    CHECK(between(1, 2, "research") == whole(0));
    game.players.w8_of(0, 0x637, 1, 1);
    CHECK(between(1, 2, "research") == whole(9));
    CHECK(between(1, 1, "trade") == whole(0));

    const Place there = home_of(game, 1);
    const auto word = [&there](std::uint32_t turns) {
        return static_cast<std::uint32_t>(there.record) << 8U | turns << 20U;
    };
    CHECK(ask(game, Function::travellers, {1}) == whole(0));
    game.players.w16(0, kTravellers, 3);
    game.players.w32(0, kTravellerList, word(4));
    game.players.w32(0, kTravellerList + 4, word(2));
    game.players.w32(0, kTravellerList + 8, word(4));
    CHECK(ask(game, Function::travellers, {1}) == whole(2));  // groups: the next one first
    const auto group = [&](std::int64_t n, std::string_view what) {
        return ask(game, Function::traveller, {1, n}, what);
    };
    CHECK(group(1, "turns") == whole(2));
    CHECK(group(1, "people") == whole(1));
    CHECK(group(2, "turns") == whole(4));
    CHECK(group(2, "people") == whole(2));
    CHECK(group(2, "star") == whole(there.star));
    CHECK(group(2, "planet") == whole(there.planet));
    CHECK(group(3, "people") == kNil);
    CHECK(ask(game, Function::travellers, {2}) == whole(0));
}

// ---- what is not there, what is wrong ----

TEST_CASE("mod sights: what is not there has no answer, an empire that is not there is a mistake",
          "[mods][script][sights][security]") {
    const sim::TurnState& game = new_game();
    for (const std::int64_t star : {std::int64_t{0}, std::int64_t{game.num_stars} + 1, std::int64_t{999}}) {
        CHECK(ask(game, Function::any_star, {star}, "x") == kNil);
        CHECK(ask(game, Function::planet, {star, 1}, "kind") == kNil);
        CHECK(ask(game, Function::special, {star, 1}) == kNil);
        CHECK(ask(game, Function::colony_at, {star, 1}, "food") == kNil);
        CHECK(ask(game, Function::explored_by, {1, star}) == Value{false});
        CHECK(ask(game, Function::ships_in_orbit, {1, star}) == whole(0));
        CHECK(ask(game, Function::building_at, {star, 1, 1}) == Value{false});
    }
    // Each place of an empire among the arguments, one beyond the last one.
    int asked = 0;
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        for (std::size_t i = 0; scripting::is_sight(row.function) && i < row.params.size(); ++i) {
            const std::string_view name = row.params[i].name;
            if (name != "who" && name != "whom" && name != "race") {
                continue;
            }
            std::vector<Value> args;
            for (const scripting::Param& param : row.params) {
                args.push_back(param.kind == scripting::Kind::choice ? text(param.choices.front()) : whole(1));
            }
            args[i] = whole(4);
            mods::Sights sights(game, rules());
            const auto answer = sights.ask(row.function, args);
            INFO(row.name << " " << name);
            REQUIRE_FALSE(answer);
            CHECK_THAT(answer.error(), ContainsSubstring("there is no empire 4"));
            ++asked;
        }
    }
    CHECK(asked == 15);
    // And it ends a script, as every other question does.
    Played p(on_end("local n = game.ships(4)"));
    (void)p.turn();
    CHECK(p.stopped());
}

TEST_CASE("mod sights: whatever stands in the records, each answer is one of the list",
          "[mods][script][sights][security]") {
    sim::TurnState game = new_game();
    std::mt19937 dice(2951);  // the same numbers everywhere
    for (int round = 0; round < 40; ++round) {
        INFO("round " << round);
        game = new_game();
        for (sim::RecordTable* table :
             {&game.players, &game.colonies, &game.planets, &game.stars, &game.leaders, &game.ships}) {
            std::vector<std::uint8_t>& bytes = table->bytes();
            for (std::size_t i = 0; i < bytes.size(); i += round % 2 == 0 ? 1U : 1U + dice() % 40U) {
                bytes[i] = static_cast<std::uint8_t>(dice() & 0xFFU);
            }
        }
        game.num_ships = round % 3 == 0 ? std::numeric_limits<int>::max() : game.ships.count();
        game.num_colonies = game.colonies.count();
        mods::Sights sights(game, rules());
        // The rules work out how many people find room, and they take the number of ships for true: a save has it
        // checked.
        sim::TurnState counted = game;
        counted.num_ships = game.ships.count();
        mods::Sights by_rules(counted, rules());
        each_question([&](const scripting::FunctionInfo& row, const std::vector<Value>& args) {
            const bool most = row.function == Function::colony_at && args.back() == text("most_population");
            const auto answer = (most ? by_rules : sights).ask(row.function, args);
            if (!answer || !allowed(row, *answer)) {
                INFO(row.name);
                INFO((answer ? std::string{"an answer that is not allowed"} : answer.error()));
                CHECK(false);
            }
        });
    }
}

TEST_CASE("mod sights: only questions: asking everything changes nothing", "[mods][script][sights]") {
    const sim::TurnState before = new_game();
    sim::TurnState game = before;
    mods::Sights sights(game, rules());
    std::size_t asked = 0;
    each_question([&](const scripting::FunctionInfo& row, const std::vector<Value>& args) {
        CHECK_FALSE(row.command);
        const auto answer = sights.ask(row.function, args);
        const auto again = sights.ask(row.function, args);
        REQUIRE(answer.has_value() == again.has_value());
        CHECK((!answer || *answer == *again));
        asked += answer ? std::size_t{1} : std::size_t{0};
    });
    CHECK(asked > 1000);
    CHECK(same_game(game, before));
}

// ---- in a turn ----

TEST_CASE("mod sights: a script walks through them, and sees what an order has changed", "[mods][script][sights]") {
    const auto mod = mod_of(R"(
on('turn_start', function()
  local own = 0
  for star = 1, game.stars() do
    for planet = 1, 5 do
      if game.planet(star, planet, 'owner') == 1 then
        own = own + game.colony(star, planet, 'population')
        act.set_special(star, planet, 'gems')
        if game.special(star, planet) ~= 'none' then error('an order works only afterwards') end
      end
    end
  end
  if own ~= game.population(1) then error('people') end
  act.set_flag('seen', true)
end)
on('turn_end', function()
  for star = 1, game.stars() do
    for planet = 1, 5 do
      if game.planet(star, planet, 'owner') == 1 and game.special(star, planet) == 'gems' then act.add('count', 1) end
    end
  end
end))");
    // The second one sees in the same moment what the first one has done.
    const auto after = mod_of(R"(
on('turn_start', function()
  for star = 1, game.stars() do
    if game.star(star, 'owner') == 1 and game.special(star, 1) == 'gems' then act.add('count', 1) end
    for planet = 2, 5 do
      if game.planet(star, planet, 'owner') == 1 and game.special(star, planet) == 'gems' then act.add('count', 1) end
    end
  end
end))",
                              "test.after");
    Played p(std::vector{mod, after});
    const Place home = home_of(p.game, 0);
    p.game.planets.w8(home.record, 0x0F, 0);
    p.game.stars.w8(static_cast<int>(home.star) - 1, 0x28, 0);
    (void)p.begin();
    CHECK_FALSE(p.stopped(0));
    CHECK_FALSE(p.stopped(1));
    CHECK(p.value("seen") == 1);
    CHECK(p.value("count", 1) == 4);
    (void)p.turn();
    CHECK(p.value("count") == 4);
}

// The lists are made once for all scripts of a turn. How many people find room is such a list, and a technology changes
// it: the next script must not be told the number of before.
TEST_CASE("mod sights: an order throws away what was kept for the next question", "[mods][script][sights]") {
    constexpr int kMorePeople = 3, kKnown = 3;  // the technology, and how the game notes that an empire knows it
    Played place(on_end(""));
    const Place home = home_of(place.game, 0);
    REQUIRE(place.game.players.u8(0, 0x117 + kMorePeople) != kKnown);
    const std::string most = std::format("game.colony({}, {}, 'most_population')", home.star, home.planet);
    Played p(std::vector{mod_of(on_end("act.add('count', " + most + ") act.give_technology(1, 3)"), "test.first"),
                         mod_of(on_end("act.add('count', " + most + ")"), "test.second")});
    (void)p.turn();
    CHECK_FALSE(p.stopped(0));
    CHECK_FALSE(p.stopped(1));
    REQUIRE(p.game.players.u8(0, 0x117 + kMorePeople) == kKnown);
    CHECK(p.value("count", 0) > 3);
    CHECK(p.value("count", 1) == p.value("count", 0) + 5);
}

TEST_CASE("mod sights: Classic never asks", "[mods][script][sights][classic]") {
    Played p(on_end("act.add('count', game.stars())"));
    const sim::TurnState before = p.game;
    (void)mods::run_scripts(p.scripts, p.game, rules(), GameMode::classic);
    CHECK(p.value("count") == 3);
    CHECK(same_game(p.game, before));
    (void)p.turn();
    CHECK(p.value("count") == 3 + p.game.num_stars);
}

// A game that was begun with the third list goes on with it: none of them is there, in this turn and after a save.
TEST_CASE("mod sights: a game begun with an older program goes on without them", "[mods][script][sights][saves]") {
    std::string none;
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        none += scripting::is_sight(row.function) ? std::format("if game.{} then error('{}') end ", row.name, row.name)
                                                  : std::string{};
    }
    const auto mod = mod_of(on_end("if API_VERSION ~= 3 then error('version') end " + none + "act.add('count', 1)"));
    Played p(std::vector{mod});
    std::vector<std::string> lines = mods::script_lines(p.scripts);
    REQUIRE(lines.at(0) == std::format("script {} 4 runs 0 0 0 0", mods::script_mark(*mod)));
    lines[0] = std::format("script {} 3 runs 0 0 0 0", mods::script_mark(*mod));
    auto read = mods::read_scripts(mods::script_files(p.scripts), lines, *test::shipped_rules().numbers,
                                   test::shipped_limits());
    REQUIRE(read.scripts.size() == 1);
    p.scripts = std::move(read.scripts);
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("count") == 4);
    p.scripts = again(p.scripts).scripts;
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("count") == 5);
    Played now(on_end("if API_VERSION ~= 4 or not game.ship then error('new') end act.add('count', 1)"));
    (void)now.turn();
    CHECK(now.value("count") == 4);
}

// ---- the largest game ----

namespace {

constexpr int kStars = 254, kColonies = 1270, kShips = 2000, kEmpires = 13;

// As many stars, colonies and ships as a game has places for: each star five planets, each planet a colony.
sim::TurnState largest_game() {
    sim::NewGameSettings settings;
    settings.players = kEmpires;
    settings.galaxy_size = 3;
    settings.tech_level = 1;
    const auto save = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "large");
    REQUIRE(save.has_value());
    auto state = save::to_turn_state(*save, "large");
    REQUIRE(state.has_value());
    sim::TurnState game = std::move(*state);
    const Place home = home_of(game, 0);
    const auto copy = [](sim::RecordTable& table, int from, int to) {
        for (int at = 0; at < table.record_size(); ++at) {
            table.w8(to, at, table.u8(from, at));
        }
    };
    game.stars.grow(kStars);
    game.planets.grow(kColonies);
    game.colonies.grow(kColonies);
    game.ships.grow(kShips);
    for (int s = 0; s < kStars; ++s) {
        if (s >= game.num_stars) {
            copy(game.stars, 0, s);
            game.stars.w16(s, 0x0F, 20 * (s % 40));
            game.stars.w16(s, 0x11, 30 * (s / 40));
        }
        for (int k = 0; k < 5; ++k) {
            const int n = 5 * s + k;
            if (n != home.record) {
                copy(game.planets, home.record, n);
            }
            if (n != home.colony) {
                copy(game.colonies, home.colony, n);
            }
        }
    }
    for (int n = 0; n < kColonies; ++n) {
        game.stars.w16(n / 5, 0x4A + 2 * (n % 5), n);
        game.planets.w16(n, 0, n);
        game.planets.w8(n, 2, n / 5);
        game.planets.w8(n, 3, n % 5);
        game.colonies.w8(n, 0, n % kEmpires);
        game.colonies.w16(n, kColonyPlanet, n);
    }
    game.num_stars = kStars;
    game.num_planets = game.num_colonies = kColonies;
    game.num_ships = 0;
    for (int s = 0; s < kShips; ++s) {
        (void)put_ship(game, s % kEmpires, s % 3 == 0 ? 1 : 0, s % 3 == 0 ? 500 + s % kStars : s % kStars, 3);
    }
    return game;
}

// A walk through everything of one kind, as an author writes it.
const std::vector<std::pair<std::string, std::string>>& walks() {
    static const std::vector<std::pair<std::string, std::string>> kWalks{
        {"stars",
         "for s = 1, game.stars() do for _, w in ipairs({'owner', 'colonies', 'armed', 'guarded'}) do "
         "if game.star(s, w) > 0 then n = n + 1 end end end"},
        {"planets",
         "for s = 1, game.stars() do for p = 1, 5 do if game.planet(s, p, 'kind') == 3 and "
         "game.planet(s, p, 'climate') >= 0 and game.planet(s, p, 'owner') > 0 then n = n + 1 end end end"},
        {"colonies",
         "for s = 1, game.stars() do for p = 1, 5 do if game.colony(s, p, 'population') and "
         "game.colony(s, p, 'most_population') > 0 and game.people(s, p, 'farmers') >= 0 then n = n + 1 "
         "end end end"},
        {"ships",
         "for who = 1, game.empires() do for i = 1, game.ships(who) do if game.ship(who, i, 'star') >= 0 and "
         "game.ship(who, i, 'size') >= 0 then n = n + 1 end end end"},
        {"fleets",
         "for who = 1, game.empires() do for i = 1, game.fleets(who) do if game.fleet(who, i, 'ships') > 0 "
         "and game.fleet(who, i, 'star') >= 0 then n = n + 1 end end end"}};
    return kWalks;
}

}  // namespace

TEST_CASE("mod sights: in the largest galaxy a script walks through each kind in one moment",
          "[mods][script][sights][security]") {
    const sim::TurnState game = largest_game();
    const std::array<std::int64_t, 5> found{kStars, kColonies, kColonies, kShips, 1};
    for (std::size_t i = 0; i < walks().size(); ++i) {
        const auto& [kind, walk] = walks().at(i);
        INFO(kind);
        Played p(std::vector{mod_of(on_end("local n = 0 " + walk + " act.add('count', n)"), "test.walk",
                                    R"("variables": [{"id": "count", "type": "counter", "max": 1000000}])")});
        p.game = game;
        (void)p.turn();
        INFO(p.scripts[0].state.instructions);
        CHECK_FALSE(p.stopped());
        CHECK(p.value("count") >= found.at(i));
        CHECK(p.scripts[0].state.instructions < scripting::kModLimits.instructions + scripting::kEventCost);
    }
    // And whoever asks without an end is stopped as before.
    Played p(std::vector{mod_of(on_end("while true do local x = game.ship(1, 1, 'star') end"), "test.loop")});
    p.game = game;
    (void)p.turn();
    REQUIRE(p.stopped());
    CHECK(p.scripts[0].state.stop->fault == scripting::Fault::instructions);
}

TEST_CASE("mod sights: a look at one thing has its price, what was there before costs as before",
          "[mods][script][sights][security]") {
    const auto cost = [](const std::string& body) {
        Played p(on_end(body));
        (void)p.turn();
        REQUIRE_FALSE(p.stopped());
        return static_cast<std::int64_t>(p.scripts[0].state.instructions);
    };
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        CHECK(row.price == (scripting::is_sight(row.function) && !row.params.empty() && row.params.size() > 1
                                ? scripting::kLookPrice
                            : row.function == Function::every_star ? scripting::kLookPrice
                                                                   : scripting::kQuestionPrice));
    }
    const std::string head = "for i = 1, 100 do local x = ";
    const std::int64_t treasury = cost(head + "game.treasury(1) end"), ships = cost(head + "game.ships(1) end");
    CHECK(ships - treasury < 200);  // the same price; only the text has another length
    CHECK(treasury - ships < 200);
    const std::int64_t look = cost(head + "game.ship(1, 1, 'star') end");
    CHECK(treasury - look > 100 * 140);
}

// ---- the trial of the tool ----

TEST_CASE("mod sights: the trial of the tool knows all of them", "[mods][script][sights]") {
    const auto tried = [](const std::string& body) { return mods::try_script(*mod_of(on_end(body))); };
    for (const auto& [kind, walk] : walks()) {
        INFO(kind);
        const mods::ScriptReport report = tried("local n = 0 " + walk);
        INFO((report.problems.empty() ? std::string{} : report.problems.front().sentence(Language::english)));
        CHECK(report.problems.empty());
        CHECK_FALSE(report.cut_short);
    }
    // Every function with every word: an answer that the list allows, in both galaxies, and the same one twice.
    for (const bool large : {false, true}) {
        each_question([&](const scripting::FunctionInfo& row, const std::vector<Value>& args) {
            const auto answer = mods::made_up_sight(row.function, args, large, 4);
            INFO(row.name);
            REQUIRE(answer);
            CHECK(allowed(row, *answer));
            CHECK(*answer == *mods::made_up_sight(row.function, args, large, 4));
        });
    }
    // What an author forgets: a place without a planet, an outpost, an empire too many, a word that is none.
    const auto problem = [&](const std::string& body) {
        const mods::ScriptReport report = tried(body);
        REQUIRE_FALSE(report.problems.empty());
        return report.problems.front();
    };
    // Only the large galaxy has such places, so both are notes with their turn and no mistakes.
    CHECK(problem("for s = 1, game.stars() do if game.planet(s, 2, 'climate') > 5 then end end").warning);
    CHECK(problem("for s = 1, game.stars() do local n = game.colony(s, 1, 'food') + 1 end").warning);
    CHECK_THAT(problem("local n = game.ships(5)").text.en, ContainsSubstring("there is no empire 5"));
    CHECK_THAT(problem("local n = game.star(1, 'color')").text.en, ContainsSubstring("must be one of"));
    CHECK(tried("for s = 1, game.stars() do if (game.planet(s, 2, 'climate') or 0) > 5 then end end").problems.empty());
    // A colony that was founded just now is there, unless it is an outpost.
    CHECK(mods::try_script(*mod_of("on('colony_founded', function(e) if not e.outpost then local n = "
                                   "game.colony(e.star, e.planet, 'population') + 1 end end)"))
              .problems.empty());
    CHECK_FALSE(mods::try_script(*mod_of("on('colony_founded', function(e) local n = game.colony(e.star, e.planet, "
                                         "'population') + 1 end)"))
                    .problems.empty());
    // What would be too much in the largest galaxy is found here.
    CHECK_FALSE(tried("for i = 1, 30 do for s = 1, game.stars() do local x = game.star(s, 'owner') + "
                      "game.star(s, 'x') end end")
                    .problems.empty());
}

// A correct script must get no note: whatever can be asked in two ways has one answer, in both galaxies.
TEST_CASE("mod sights: the made-up galaxy of the trial does not contradict itself", "[mods][script][sights]") {
    constexpr int kEmpiresThere = 4;
    for (const bool large : {false, true}) {
        INFO("large " << large);
        const auto made = [large](Function f, std::initializer_list<std::int64_t> numbers, std::string_view what = {}) {
            std::vector<Value> args;
            for (const std::int64_t n : numbers) {
                args.push_back(whole(n));
            }
            if (!what.empty()) {
                args.push_back(text(what));
            }
            const auto answer = mods::made_up_sight(f, args, large, kEmpiresThere);
            REQUIRE(answer);
            return *answer;
        };
        const auto n_of = [](const Value& v) { return std::get<std::int64_t>(v); };
        const std::int64_t stars = n_of(made(Function::every_star, {}));
        std::vector<std::int64_t> ships_at(static_cast<std::size_t>(stars) + 1), armed_at = ships_at;
        const std::int64_t ships = n_of(made(Function::empire_ships, {1})),
                           fleets = n_of(made(Function::empire_fleets, {1}));
        std::vector<std::int64_t> in_fleet(static_cast<std::size_t>(fleets) + 1),
            armed_in = in_fleet, settlers_in = in_fleet, transports_in = in_fleet;
        for (std::int64_t n = 1; n <= ships; ++n) {
            const auto ship = [&](std::string_view what) { return n_of(made(Function::empire_ship, {1, n}, what)); };
            const std::int64_t fleet = ship("fleet"), kind = ship("kind"), armed = ship("armed");
            CHECK((armed == 0 || kind == 0));
            CHECK((ship("star") == 0) == (ship("to") != 0));
            for (std::int64_t who = 0; who <= kEmpiresThere; ++who) {  // who 1 is the person
                const std::int64_t design = n_of(made(Function::empire_ship, {who, n}, "design"));
                CHECK((design == 0 || (who > 0 && kind == 0)));
                for (const char* what : {"size", "armed", "armour", "shield", "computer", "cost"}) {
                    CHECK((design == 0 || made(Function::design, {who, design}, what) == whole(ship(what))));
                }
            }
            for (const char* what : {"star", "to", "turns"}) {
                CHECK(ship(what) == n_of(made(Function::empire_fleet, {1, fleet}, what)));
            }
            ships_at.at(static_cast<std::size_t>(ship("star"))) += 1;
            armed_at.at(static_cast<std::size_t>(ship("star"))) += armed;
            const auto f = static_cast<std::size_t>(fleet);
            in_fleet.at(f) += 1;
            armed_in.at(f) += armed;
            settlers_in.at(f) += kind == 1 ? 1 : 0;
            transports_in.at(f) += kind == 2 ? 1 : 0;
        }
        for (std::int64_t n = 1; n <= fleets; ++n) {
            const auto f = static_cast<std::size_t>(n);
            const auto fleet = [&](std::string_view what) { return n_of(made(Function::empire_fleet, {1, n}, what)); };
            CHECK(fleet("ships") == in_fleet.at(f));
            CHECK(fleet("armed") == armed_in.at(f));
            CHECK(fleet("settlers") == settlers_in.at(f));
            CHECK(fleet("transports") == transports_in.at(f));
        }
        for (std::int64_t s = 1; s <= stars; ++s) {
            INFO("star " << s);
            const auto at = static_cast<std::size_t>(s);
            const auto star = [&](std::string_view what) { return n_of(made(Function::any_star, {s}, what)); };
            std::int64_t colonies = 0;
            for (std::int64_t place = 1; place <= 5; ++place) {
                const Value owner = made(Function::planet, {s, place}, "owner");
                const bool lives = made(Function::colony_at, {s, place}, "population") != kNil;
                colonies += lives ? 1 : 0;
                CHECK((owner == kNil || owner == whole(0) || owner == whole(star("owner"))));
                CHECK((!lives || n_of(owner) > 0));
                CHECK((!lives || made(Function::planet, {s, place}, "outpost") == whole(0)));
                std::int64_t at_work = 0;
                for (const char* job : {"farmers", "workers", "scientists"}) {
                    std::int64_t all = 0;
                    for (std::int64_t race = 0; lives && race <= kEmpiresThere; ++race) {
                        all += n_of(made(Function::people_of, {s, place, race}, job));
                    }
                    at_work += all;
                    CHECK((!lives || made(Function::workers_at, {s, place}, job) == whole(all)));
                }
                CHECK((!lives || at_work <= n_of(made(Function::colony_at, {s, place}, "population"))));
            }
            CHECK(star("colonies") == colonies);
            CHECK(n_of(made(Function::ships_in_orbit, {1, s})) == ships_at.at(at));
            CHECK(star("armed") == armed_at.at(at) * (kEmpiresThere + 1));
            CHECK((star("guarded") == 1) == (ships_at.at(at) > 0));
            CHECK((star("guarded") == 0 || star("armed") > 0));
            const std::int64_t other = star("wormhole");
            CHECK((other == 0 || n_of(made(Function::any_star, {other}, "wormhole")) == s));
        }
        for (std::int64_t l = 1; l <= n_of(made(Function::empire_leaders, {1})); ++l) {
            const auto leader = [&](std::string_view what) {
                return n_of(made(Function::empire_leader, {1, l}, what));
            };
            const std::int64_t ship = leader("ship");
            CHECK((ship == 0 || leader("star") == n_of(made(Function::empire_ship, {1, ship}, "star"))));
            CHECK((ship == 0 || leader("governs") == 0));
        }
    }
    // One leader serves one empire, and there are as many as the list says; treaties and spies as a game can have them.
    for (const bool large : {false, true}) {
        const auto made = [large](Function f, const std::vector<Value>& args) {
            const auto answer = mods::made_up_sight(f, args, large, kEmpiresThere);
            REQUIRE(answer);
            return *answer;
        };
        std::vector<int> serves(1000);
        for (std::int64_t who = 1; who <= kEmpiresThere; ++who) {
            std::int64_t his = 0;
            for (std::int64_t l = 0; l < 1000; ++l) {
                const bool yes = std::get<bool>(made(Function::leader_serves, {whole(who), whole(l)}));
                his += yes ? 1 : 0;
                serves[static_cast<std::size_t>(l)] += yes ? 1 : 0;
                CHECK((!yes || l < 67));
            }
            CHECK(whole(his) == made(Function::empire_leaders, {whole(who)}));
            for (std::int64_t whom = 1; whom <= kEmpiresThere; ++whom) {
                for (const char* what : {"trade", "research"}) {
                    const Value sum = made(Function::between, {whole(who), whole(whom), text(what)});
                    CHECK((who != whom || sum == whole(0)));
                }
                CHECK(std::get<std::int64_t>(made(Function::between, {whole(who), whole(whom), text("spies")})) <= 63);
            }
        }
        CHECK(std::ranges::max(serves) <= 1);
    }
    // A planet belongs to him who has founded there, and no longer to him who has lost it.
    for (const auto& [event, sign] : {std::pair{"colony_founded", "~="}, std::pair{"colony_lost", "=="}}) {
        INFO(event);
        const mods::ScriptReport moment = mods::try_script(
            *mod_of(std::format("on('{}', function(e) if game.planet(e.star, e.planet, 'owner') {} e.who then "
                                "error('owner') end end)",
                                event, sign)));
        CHECK(moment.problems.empty());
    }
    const mods::ScriptReport report = mods::try_script(*mod_of(on_end(
        "for s = 1, game.stars() do if game.star(s, 'colonies') > 0 then local at for p = 1, 5 do "
        "if game.colony(s, p, 'population') then at = p end end local n = game.colony(s, at, 'food') + 1 end end")));
    INFO((report.problems.empty() ? std::string{} : report.problems.front().sentence(Language::english)));
    CHECK(report.problems.empty());
}

// ---- a measure ----

// openmoo2_tests "[.sights-perf]": eight scripts that ask as much as they may in the largest game, and one that changes
// the game before every moment, so that the lists are made anew each time.
TEST_CASE("mod sights: how long a full turn takes", "[.sights-perf]") {
    const sim::TurnState game = largest_game();
    std::vector<std::pair<std::string, std::string>> kinds{{"nothing", "local n = 0"}};
    for (const auto& [kind, walk] : walks()) {
        kinds.emplace_back(kind, "local n = 0 " + walk);
    }
    kinds.emplace_back("design", "local n = 0 for i = 1, 6000 do local x = game.ship(1, 1, 'design') end");
    kinds.emplace_back("leaders", "local n = 0 for i = 1, 6000 do local x = game.leader(1, 1, 'ship') end");
    kinds.emplace_back("most", "local x = game.colony(1, 1, 'most_population') act.give_money(1, 1)");
    kinds.emplace_back("most, full turn",
                       "local x = game.colony(1, 1, 'most_population') act.give_money(1, 1) act.add('count', 1)");
    for (const auto& [name, walk] : kinds) {
        // "most, full turn": as often as there can be moments in a turn, an order before each.
        const bool full = name == "most, full turn";
        const std::string work = "local function work() " + walk + " end on('turn_end', work) on('turn_start', work)" +
                                 (full ? " on('battle_fought', work)" : "");
        std::vector<std::shared_ptr<const mods::Mod>> eight;
        for (int n = 0; n < 8; ++n) {
            eight.push_back(mod_of(work, std::format("test.m{}", n)));
        }
        double fastest = 1e9;
        bool stopped = false;
        for (int round = 0; round < 3; ++round) {
            Played p(eight);
            p.game = game;
            for (int n = 0; full && n < 40; ++n) {  // as the turn reports a battle that nobody has won
                p.game.effects.push_back({25, "battles", {1, 0, 1, n, -1, 0}});
                p.game.effects.push_back({25, sim::kMapCountEffect, {1, 0, 1, n, -1, 1}});
            }
            const auto from = std::chrono::steady_clock::now();
            (void)p.turn();
            fastest = std::min(
                fastest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
            stopped = stopped || p.stopped();
            if (full && round == 0) {
                WARN("moments of the first script: " << p.value("count") - 3);
            }
        }
        WARN(name << ": eight scripts, " << (full ? "up to 144" : "16") << " moments, the best of three " << fastest
                  << " ms, stopped " << stopped);
    }
}
