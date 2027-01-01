// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What an author gives at the start of a map, in whole new games of every kind of start: colonies, the end of treaties
// and the weapons of his designs. Made-up names, no player data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using Order = sim::CampaignOrderKind;
using sim::CampaignOrder;

namespace {

constexpr int kOwner = 0, kReserved = 1, kPlanet = 2, kOutpost = 6, kPeople = 0x0A;  // of a colony
constexpr int kPlanetColony = 0, kPlanetKind = 4, kNormalPlanet = 3;
constexpr int kOrbits = 0x4A, kOrbitCount = 5;  // of a star
constexpr int kTreaty = 0x627, kTrade = 0x62F, kResearch = 0x637;

// All rule tables.
const sim::TurnRules& all_rules() {
    static const sim::TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        return *rules;
    }();
    return r;
}

// A new game of three empires with a start of this kind: 0 before the first ships, 1 average, 2 advanced.
std::unique_ptr<sim::TurnState> new_game(std::uint8_t start, std::uint32_t seed = 77) {
    sim::NewGameSettings s;
    s.players = 3;
    s.galaxy_size = 1;
    s.tech_level = start;
    s.difficulty = 1;
    auto built = save::build_new_game_save(test::make_input(s, seed, test::plain_picks()), "campaign");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "campaign");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    state->colony_ship_name = "Settler";
    state->transport_name = "Troops";
    return std::make_unique<sim::TurnState>(std::move(*state));
}

// A map with one design, and its orders.
struct Map {
    explicit Map(sim::TurnState& game, const sim::CampaignDesign& design = {}) : s(game) {
        m.groups = 1;
        m.designs = {design};
        state = sim::start_mission(m, {});
    }
    std::string order(const CampaignOrder& o) {
        return sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules());
    }
    void must(const CampaignOrder& o) {
        const std::string refusal = order(o);
        INFO(refusal);
        REQUIRE(refusal.empty());
    }
    sim::TurnState& s;
    sim::Mission m{};
    sim::MissionState state{};
};

// The colony or outpost of the empire on the planet, -1 none.
int colony_on(const sim::TurnState& s, int planet, int empire) {
    const int c = s.planets.i16(planet, kPlanetColony);
    return c >= 0 && s.colonies.i8(c, kOwner) == empire && s.colonies.i16(c, kPlanet) == planet ? c : -1;
}

struct Place {
    int star = -1, orbit = -1, planet = -1;
};
// Whether a ship is in orbit at the star. A monster there would soon end a colony.
bool ship_at(const sim::TurnState& s, int star) {
    constexpr int kShipMode = 0x64, kShipStar = 0x65;
    for (int i = 0; i < s.num_ships; ++i) {
        if (s.ships.u8(i, kShipMode) == 0 && s.ships.i16(i, kShipStar) == star) {
            return true;
        }
    }
    return false;
}
// Planets nobody lives on, each at another star without any colony or ship.
std::vector<Place> free_places(const sim::TurnState& s) {
    std::vector<Place> out;
    for (int star = 0; star < s.num_stars; ++star) {
        if (s.stars.mask(star, 0x38) != 0 || ship_at(s, star)) {
            continue;
        }
        for (int k = 0; k < kOrbitCount; ++k) {
            const int planet = s.stars.i16(star, kOrbits + 2 * k);
            if (planet >= 0 && s.planets.u8(planet, kPlanetKind) == kNormalPlanet &&
                s.planets.i16(planet, kPlanetColony) < 0) {
                out.push_back({.star = star, .orbit = k, .planet = planet});
                break;
            }
        }
    }
    return out;
}

CampaignOrder settle(int who, const Place& at) {
    return {.kind = Order::create_colony, .who = who, .star = at.star, .orbit = at.orbit, .amount = 2};
}
int reserved_for(const sim::TurnState& s, int empire) {
    int n = 0;
    for (int c = 0; c < s.colonies.count(); ++c) {
        n += s.colonies.i8(c, kReserved) == empire ? 1 : 0;
    }
    return n;
}

// What the weapon is like on a ship of a design that has only this one.
sim::DesignWeaponSpec built(sim::TurnState& game, const sim::DesignWeaponSpec& weapon) {
    sim::CampaignDesign design;
    design.hull = 3;
    design.weapons[0] = weapon;
    Map map(game, design);
    map.must({.kind = Order::create_ships, .who = 0, .star = 0, .index = 0, .number = 0, .amount = 1});
    int slot = 0;
    while (slot < game.num_ships && game.ships.mark(slot) == 0) {
        ++slot;
    }
    REQUIRE(slot < game.num_ships);
    const sim::DesignWeaponSpec out = sim::fleet_record(game.ships, slot).design.weapons[0];
    map.must({.kind = Order::remove_group, .index = 0});
    return out;
}

}  // namespace

TEST_CASE("campaign presents: the colonies an author gives are there with every kind of start", "[save][campaign]") {
    for (const std::uint8_t start : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        INFO("start " << static_cast<int>(start));
        auto game = new_game(start);
        sim::TurnState& s = *game;
        Map map(s);
        const std::vector<Place> places = free_places(s);
        constexpr std::size_t kGiven = 6;
        REQUIRE(places.size() >= kGiven);
        const int before = reserved_for(s, 0), others = reserved_for(s, 1);
        for (std::size_t n = 0; n < kGiven; ++n) {
            INFO("colony " << n);
            const int who = n < 4 ? 0 : 1;
            CHECK(map.order(settle(who, places[n])) == "");
            const int c = colony_on(s, places[n].planet, who);
            REQUIRE(c >= 0);
            CHECK(c < s.num_colonies);
            CHECK(s.colonies.u8(c, kPeople) >= 1);
        }
        // What was kept for the colony ships of the empires is still kept.
        CHECK(reserved_for(s, 0) >= before);
        CHECK(reserved_for(s, 1) >= others);
        // No record between them is taken for a colony, and the turns go on with all of them.
        for (int turn = 0; turn < 5; ++turn) {
            const sim::TurnReport report = sim::run_turn(s, all_rules());
            INFO("turn " << turn << ": " << report.error);
            REQUIRE(report.ok);
        }
        for (std::size_t n = 0; n < kGiven; ++n) {
            INFO("colony " << n << " after the turns");
            CHECK(colony_on(s, places[n].planet, n < 4 ? 0 : 1) >= 0);
        }
        for (int c = 0; c < s.num_colonies; ++c) {
            const int planet = s.colonies.i16(c, kPlanet);
            INFO("colony record " << c << " on planet " << planet);
            CHECK((planet < 0 || s.planets.i16(planet, kPlanetColony) == c));
        }
    }
}

TEST_CASE("campaign presents: an own outpost becomes a colony without a free place in the table", "[save][campaign]") {
    auto game = new_game(1);
    sim::TurnState& s = *game;
    Map map(s);
    const std::vector<Place> places = free_places(s);
    REQUIRE(places.size() >= 2);
    map.must(settle(0, places[0]));
    const int c = colony_on(s, places[0].planet, 0);
    REQUIRE(c >= 0);
    s.colonies.w8(c, kOutpost, 1);
    s.colonies.w8(c, kPeople, 0);
    for (int k = 0; k < s.colonies.count(); ++k) {
        s.colonies.w8(k, kReserved, 0xFF);
    }
    CHECK(map.order(settle(0, places[0])) == "");
    CHECK(colony_on(s, places[0].planet, 0) == c);
    CHECK(s.colonies.u8(c, kOutpost) == 0);
    CHECK(s.colonies.u8(c, kPeople) >= 1);
}

TEST_CASE("campaign presents: a full table of colonies refuses one more and changes nothing", "[save][campaign]") {
    auto game = new_game(1);
    sim::TurnState& s = *game;
    Map map(s);
    const std::vector<Place> places = free_places(s);
    REQUIRE_FALSE(places.empty());
    for (int c = s.num_colonies; c < s.colonies.count(); ++c) {  // every free place is another empire's
        s.colonies.w8(c, kReserved, 1);
    }
    const auto before = std::vector{s.colonies.bytes(), s.planets.bytes(), s.stars.bytes(), s.players.bytes()};
    CHECK_FALSE(map.order(settle(0, places.front())).empty());
    CHECK(before == std::vector{s.colonies.bytes(), s.planets.bytes(), s.stars.bytes(), s.players.bytes()});
}

TEST_CASE("campaign presents: no treaty means neither trade nor research", "[save][campaign]") {
    for (const bool war : {false, true}) {
        INFO("with a war in between " << war);
        auto game = new_game(1);
        sim::TurnState& s = *game;
        Map map(s);
        const auto treaty = [&](sim::TreatyKind kind) {
            map.must({.kind = Order::set_treaty, .who = 0, .whom = 1, .treaty = kind});
        };
        const auto stands = [&](int field) {
            CHECK(s.players.u8_of(0, field, 1) == s.players.u8_of(1, field, 0));
            return static_cast<int>(s.players.u8_of(0, field, 1));
        };
        treaty(sim::TreatyKind::non_aggression);
        treaty(sim::TreatyKind::trade);
        treaty(sim::TreatyKind::research);
        CHECK(stands(kTreaty) == 1);  // trade and research stand beside a pact
        CHECK(stands(kTrade) == 1);
        CHECK(stands(kResearch) == 1);
        treaty(sim::TreatyKind::alliance);  // and another pact leaves them alone
        CHECK(stands(kTrade) == 1);
        CHECK(stands(kResearch) == 1);
        if (war) {
            map.must({.kind = Order::declare_war, .who = 0, .whom = 1});
        }
        treaty(sim::TreatyKind::none);
        CHECK(stands(kTreaty) == 0);
        CHECK(stands(kTrade) == 0);
        CHECK(stands(kResearch) == 0);
        sim::MissionCondition asks;
        asks.kind = sim::ConditionKind::treaty;
        asks.who = 0;
        asks.whom = 1;
        for (const sim::TreatyKind kind : {sim::TreatyKind::trade, sim::TreatyKind::research}) {
            asks.treaty = kind;
            CHECK_FALSE(sim::holds(s, map.m, map.state, asks));
        }
        treaty(sim::TreatyKind::trade);  // it can begin again
        CHECK(stands(kTrade) == 1);
        const sim::TurnReport report = sim::run_turn(s, all_rules());
        INFO(report.error);
        CHECK(report.ok);
    }
}

TEST_CASE("campaign presents: a rack of a design is one the game has", "[save][campaign]") {
    auto game = new_game(1);
    int racks = 0;
    for (std::uint8_t number = 1; number <= 39; ++number) {
        INFO("weapon " << static_cast<int>(number));
        const auto with_ammo = [&](int ammo) {
            return static_cast<int>(
                built(*game, {.weapon = number, .count = 1, .arc = 1, .ammo = static_cast<std::uint8_t>(ammo)}).ammo);
        };
        if (with_ammo(0) != 5) {
            continue;  // no missile
        }
        ++racks;
        for (const int ammo : {2, 5, 10, 15, 20}) {
            CHECK(with_ammo(ammo) == ammo);
        }
        for (const int ammo : {1, 7, 14, 19}) {
            CHECK(with_ammo(ammo) == 5);
        }
    }
    CHECK(racks > 0);
}

TEST_CASE("campaign presents: a beam of a design is heavy mount or point defence", "[save][campaign]") {
    auto game = new_game(1);
    int mounts = 0;
    for (std::uint8_t number = 1; number <= 39; ++number) {
        INFO("weapon " << static_cast<int>(number));
        const auto with_mods = [&](std::uint16_t mods) {
            return built(*game, {.weapon = number, .count = 1, .arc = 1, .mods = mods}).mods & 6;
        };
        if (with_mods(2) == 2 && with_mods(4) == 4) {  // one that can be either
            ++mounts;
            CHECK(with_mods(6) == 2);
        }
    }
    CHECK(mounts > 0);
}
