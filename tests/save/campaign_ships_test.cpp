// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Ships, presents and treaties of a campaign in whole games (#621): a held ship is where it was after 50 turns, it
// never flees from a battle, a locked treaty stays, and the same start gives the same game. Made-up names, no player
// data.
#include <algorithm>
#include <array>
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
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using Order = sim::CampaignOrderKind;
using sim::CampaignOrder;

namespace {

constexpr int kEliminated = 0x24, kTreasury = 0x32, kTreaty = 0x627, kTrade = 0x62F, kContact = 0x584;
constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65, kKind = 0x11, kDrive = 0x13;

// All rule tables, those of the battles too.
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

// A new game of `players` empires in a small galaxy; the human is empire 0.
std::unique_ptr<sim::TurnState> new_game(std::uint32_t seed, std::uint8_t players, std::uint8_t difficulty = 1,
                                         bool tactical = false) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = 0;
    s.tech_level = 1;
    s.difficulty = difficulty;
    s.tactical_combat = tactical;
    auto built = save::build_new_game_save(test::make_input(s, seed, test::plain_picks()), "campaign");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "campaign");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    state->colony_ship_name = "Settler";
    state->transport_name = "Troops";
    return std::make_unique<sim::TurnState>(std::move(*state));
}

int home_star(const sim::TurnState& s, int empire) {
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) == empire) {
            return s.planets.u8(s.colonies.i16(c, 2), 2);
        }
    }
    FAIL("empire " << empire << " has no colony");
}

int distance2(const sim::TurnState& s, int a, int b) {
    const int dx = s.stars.i16(a, 0x0F) - s.stars.i16(b, 0x0F), dy = s.stars.i16(a, 0x11) - s.stars.i16(b, 0x11);
    return dx * dx + dy * dy;
}

// The star without ships and colonies that is farthest from the empire's home, out of its supply; or the nearest one.
int far_star(const sim::TurnState& s, int empire, bool near = false) {
    int best = -1;
    for (int k = 0; k < s.num_stars; ++k) {
        bool empty = s.stars.mask(k, 0x38) == 0;
        for (int i = 0; i < s.num_ships; ++i) {
            empty = empty && !(s.ships.u8(i, kMode) == 0 && s.ships.i16(i, kStar) == k);
        }
        const int home = home_star(s, empire);
        if (empty && (best < 0 || (distance2(s, k, home) > distance2(s, best, home)) != near)) {
            best = k;
        }
    }
    REQUIRE(best >= 0);
    return best;
}

// Designs: 0 a ship nothing beats soon, 1 the same without drive, 2 a colony ship, 3 a transport, 4 a tiny scout
// without weapons, 5 a small ship with one weak beam, 6 the player's own warship.
sim::Mission map_with_ships() {
    sim::Mission m;
    m.groups = 3;
    m.designs.resize(7);
    sim::CampaignDesign& strong = m.designs[0];
    strong.hull = 5;
    strong.drive = 6;
    strong.armour = 6;
    strong.shield = 5;
    strong.computer = 5;
    strong.weapons[0] = {.weapon = 11, .count = 50, .arc = 16};
    m.designs[1] = strong;
    m.designs[1].drive = 0;
    m.designs[2].kind = sim::CampaignDesign::Kind::colony_ship;
    m.designs[3].kind = sim::CampaignDesign::Kind::transport;
    m.designs[4].hull = 0;
    m.designs[5].hull = 0;
    m.designs[5].weapons[0] = {.weapon = 3, .count = 1, .arc = 1};
    m.designs[6].hull = 1;
    m.designs[6].armour = 4;
    m.designs[6].shield = 3;
    m.designs[6].weapons[0] = {.weapon = 9, .count = 6, .arc = 16};
    return m;
}

CampaignOrder ships(int who, int star, int design, int group, bool hold, int count = 1) {
    return {.kind = Order::create_ships,
            .who = who,
            .star = star,
            .index = group,
            .number = design,
            .amount = count,
            .hold = hold};
}

std::vector<int> group_of(const sim::TurnState& s, int group) {
    std::vector<int> out;
    for (int i = 0; i < s.num_ships; ++i) {
        if (sim::ship_group(s.ships, i) == group) {
            out.push_back(i);
        }
    }
    return out;
}

void must(const std::string& refusal) {
    INFO(refusal);
    REQUIRE(refusal.empty());
}

}  // namespace

TEST_CASE("campaign ships: held ships are where they were after 50 turns in 100 galaxies (#621)",
          "[save][campaign][held]") {
    const sim::Mission m = map_with_ships();
    int free_moved = 0, free_gone = 0, battles_there = 0, scrapped = 0, fallen = 0;
    for (std::uint32_t n = 0; n < 100; ++n) {
        const std::uint32_t seed = 1000U + n * 7919U;
        INFO("seed " << seed);
        auto game = new_game(seed, 3, static_cast<std::uint8_t>(n % 5), n % 2 == 0);
        sim::TurnState& s = *game;
        const int who = 1 + static_cast<int>(n % 2);
        // Where they are held: far out of supply, at the empire's own home, near it, or at the human's home in a war.
        const int where = static_cast<int>(n / 2 % 4);
        const int star = where == 0   ? far_star(s, who)
                         : where == 1 ? home_star(s, who)
                         : where == 2 ? far_star(s, who, true)
                                      : home_star(s, 0);
        sim::MissionState state = sim::start_mission(m, {});
        const auto order = [&](const CampaignOrder& o) {
            return sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules());
        };
        // Held: two warships, one without drive, a colony ship and a transport. The same warship, free, beside them.
        const std::uint32_t draws = s.rng.seed();
        for (int design = 0; design < 4; ++design) {
            must(order(ships(who, star, design, 0, true)));
        }
        must(order(ships(who, star, 0, 1, false)));
        must(order({.kind = where == 3 ? Order::declare_war : Order::set_treaty,
                    .who = who,
                    .whom = 0,
                    .treaty = sim::TreatyKind::non_aggression}));
        CHECK(s.rng.seed() == draws);  // the game's own random stream does not notice
        const std::vector<int> held = group_of(s, 0);
        REQUIRE(held.size() == 4);
        const int free_ship = group_of(s, 1).front();
        // A council that votes, so that its end is part of the turns.
        sim::TurnHooks hooks;
        hooks.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) { return sim::CouncilPlan{}; };
        bool moved = false, gone = false;
        for (int turn = 1; turn <= 50; ++turn) {
            INFO("turn " << turn);
            if (turn == 2 || turn == 30) {
                s.players.w32(who, kTreasury, -2000);  // no money: everything that can be is scrapped
            }
            if (turn == 25 && s.players.u8(0, kEliminated) == 0) {  // peace
                must(order({.kind = Order::set_treaty, .who = 0, .whom = who, .treaty = sim::TreatyKind::none}));
            }
            const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
            INFO(report.error);
            REQUIRE(report.ok);
            for (const sim::TurnEffect& e : s.effects) {
                battles_there += e.source == "battles" && e.v.at(0) == 1 && e.v.at(3) == star ? 1 : 0;
                scrapped += e.source == "deficit" && e.v.at(0) == who && e.v.at(1) == 6 ? 1 : 0;
            }
            s.effects.clear();
            s.notes.clear();
            if (s.players.u8(who, kEliminated) != 0) {
                break;  // the ships of an empire go with it
            }
            for (const int ship : held) {
                INFO("held ship " << ship << " kind " << s.ships.u8(ship, kKind) << " mode " << s.ships.u8(ship, kMode)
                                  << " at " << s.ships.i16(ship, kStar) << " instead of " << star);
                REQUIRE(sim::ship_held(s.ships, ship));
                REQUIRE(s.ships.u8(ship, kMode) == 0);
                REQUIRE(s.ships.i16(ship, kStar) == star);
                REQUIRE(s.ships.i8(ship, kOwner) == who);
            }
            gone = gone || sim::ship_group(s.ships, free_ship) != 1;
            moved = moved || (!gone && (s.ships.u8(free_ship, kMode) != 0 || s.ships.i16(free_ship, kStar) != star));
        }
        fallen += s.players.u8(who, kEliminated) != 0 ? 1 : 0;  // chance: 0 or 1 of 100 galaxies
        free_moved += moved ? 1 : 0;
        free_gone += gone ? 1 : 0;
    }
    WARN("100 galaxies, 50 turns: every held ship in its place; the free ship beside them left in "
         << free_moved << " and was lost or scrapped in " << free_gone << "; " << battles_there
         << " battles at the held ships; the empires scrapped " << scrapped << " other ships for want of money");
    // So the turns do bite, and in nearly every galaxy for all of them. The battles are chance: 24 to 28 with four
    // other rows of seeds.
    CHECK(fallen < 10);
    CHECK(free_moved + free_gone > 90);
    CHECK(battles_there > 10);
    CHECK(scrapped > 50);
}

TEST_CASE("campaign ships: a weak held ship fights to the end where a free one flees (#621)",
          "[save][campaign][held]") {
    // The end of the tutorial: a tiny enemy ship and a second one at a colony of the enemy, the player attacks with
    // one good ship. Played by AUTO on both sides, on the tactical and on the computed battle.
    const sim::Mission m = map_with_ships();
    for (const bool tactical : {true, false}) {
        std::array<int, 2> fled{}, beaten{}, lost{};
        for (const bool hold : {false, true}) {
            for (std::uint32_t n = 0; n < 100; ++n) {
                INFO("tactical " << tactical << " hold " << hold << " galaxy " << n);
                auto game = new_game(50U + n * 104729U, 2, 0, tactical);
                sim::TurnState& s = *game;
                const int star = far_star(s, 1);
                sim::MissionState state = sim::start_mission(m, {});
                const auto order = [&](const CampaignOrder& o) {
                    must(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()));
                };
                order({.kind = Order::declare_war, .who = 0, .whom = 1});
                order(ships(1, star, 4, 0, hold));
                order(ships(1, star, 5, 0, hold));
                order(ships(0, star, 6, 1, false));
                sim::TurnHooks hooks;
                hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{1, -1}; };
                // Without the hold the planner sends them away before anybody arrives: only the battle is asked here.
                hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};
                hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
                const std::vector<int> enemy = group_of(s, 0);
                const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
                INFO(report.error);
                REQUIRE(report.ok);
                const auto left = group_of(s, 0);
                const bool away = std::ranges::any_of(
                    left, [&](int i) { return s.ships.u8(i, kMode) != 0 || s.ships.i16(i, kStar) != star; });
                fled[hold ? 1 : 0] += away ? 1 : 0;
                beaten[hold ? 1 : 0] += left.empty() ? 1 : 0;
                lost[hold ? 1 : 0] += group_of(s, 1).empty() ? 1 : 0;
                if (left.empty()) {
                    sim::MissionCondition gone;
                    gone.kind = sim::ConditionKind::group_lost;
                    gone.index = 0;
                    CHECK(sim::holds(s, m, state, gone));
                }
            }
        }
        WARN((tactical ? "tactical" : "computed")
             << " battle, 100 galaxies: free enemies fled in " << fled[0] << ", destroyed in " << beaten[0]
             << "; held ones fled in " << fled[1] << ", destroyed in " << beaten[1] << "; the player's ship lost in "
             << lost[0] << " and " << lost[1]);
        CHECK(fled[1] == 0);
        if (tactical) {  // the computed battle asks other numbers of a ship; the tutorial does not use it
            CHECK(fled[0] > 50);
            CHECK(beaten[1] == 100);
            CHECK(lost[1] == 0);
        }
    }
}

TEST_CASE("campaign ships: the orders check first and change nothing when refused (#621)", "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    auto game = new_game(77, 3);
    sim::TurnState& s = *game;
    sim::MissionState state = sim::start_mission(m, {});
    const auto order = [&](const CampaignOrder& o, sim::MissionStep* step = nullptr) {
        return sim::apply_campaign_order(s, m, state, o, step, &all_rules());
    };
    const int home = home_star(s, 1), empty = far_star(s, 1);
    const auto all_bytes = [&] {
        return std::vector{s.players.bytes(), s.ships.bytes(), s.colonies.bytes(), s.planets.bytes(), s.stars.bytes()};
    };
    const auto before = all_bytes();
    const auto refused = [&](const CampaignOrder& o) {
        const std::string why = order(o);
        INFO(why);
        CHECK(all_bytes() == before);
        return !why.empty();
    };
    CHECK(refused(ships(9, empty, 0, 0, false)));      // no such empire
    CHECK(refused(ships(1, 200, 0, 0, false)));        // no such star
    CHECK(refused(ships(1, empty, 99, 0, false)));     // no such design
    CHECK(refused(ships(1, empty, 0, 9, false)));      // no such group
    CHECK(refused(ships(1, empty, 0, -1, true)));      // held without a group
    CHECK(refused(ships(0, empty, 0, 0, true)));       // nobody holds the human's ships
    CHECK(refused(ships(1, empty, 0, 0, false, 21)));  // too many at once
    CHECK(refused({.kind = Order::remove_group, .index = 0}));
    CHECK(refused({.kind = Order::hold_group, .index = 0, .hold = true}));
    CHECK(refused({.kind = Order::give_technology, .who = 1, .number = 300}));
    CHECK(refused({.kind = Order::give_building, .who = 1, .star = empty, .number = 7}));  // no colony there
    CHECK(refused({.kind = Order::give_building, .who = 1, .star = home, .number = 11}));  // does not stay
    CHECK(refused({.kind = Order::set_treaty, .who = 1, .whom = 1}));
    CHECK(refused({.kind = Order::lock_treaty, .who = 0, .whom = 1, .amount = 0}));
    CHECK_FALSE(sim::apply_campaign_order(s, m, state, ships(1, empty, 0, 0, false)).empty());  // no rules at hand
    CHECK(all_bytes() == before);

    // What is not refused, one after the other.
    sim::MissionStep step;
    must(order(ships(1, empty, 1, 0, true, 3), &step));
    CHECK(step.game_changed);
    REQUIRE(step.journal.size() == 1);
    CHECK(step.journal[0].starts_with("campaign create_ships who=1"));
    CHECK(state.groups[0] == 3);
    REQUIRE(group_of(s, 0).size() == 3);
    CHECK(s.ships.u8(group_of(s, 0).front(), kDrive) == 0);
    must(order({.kind = Order::hold_group, .index = 0, .hold = false}));
    CHECK_FALSE(sim::ship_held(s.ships, group_of(s, 0).front()));
    must(order({.kind = Order::remove_group, .index = 0}));
    CHECK(group_of(s, 0).empty());
    sim::MissionCondition gone;
    gone.kind = sim::ConditionKind::group_lost;
    gone.index = 0;
    CHECK(sim::holds(s, m, state, gone));
    gone.index = 1;
    CHECK_FALSE(sim::holds(s, m, state, gone));  // it never was
    // The ships of the new game go, those of a group stay, and nobody else's go.
    must(order(ships(1, empty, 1, 0, true, 2)));
    const auto count_of = [&s](int who) {
        int n = 0;
        for (int i = 0; i < s.num_ships; ++i) {
            n += s.ships.i8(i, kOwner) == who && s.ships.u8(i, kMode) < 5 ? 1 : 0;
        }
        return n;
    };
    const int others = count_of(0);
    REQUIRE(count_of(1) > 2);
    must(order({.kind = Order::remove_ships, .who = 1}));
    CHECK(count_of(1) == 2);
    CHECK(count_of(0) == others);
    must(order({.kind = Order::remove_ships, .who = 1}));  // nothing left to take
    CHECK_FALSE(order({.kind = Order::remove_ships, .who = 9}).empty());
    must(order({.kind = Order::remove_group, .index = 0}));

    constexpr int kTechState = 0x117, kBuildings = 0x136;
    must(order({.kind = Order::give_technology, .who = 1, .number = 100}));
    CHECK(s.players.u8(1, kTechState + 100) == 3);
    must(order({.kind = Order::give_technology, .who = 1, .number = 100}));  // once more: nothing happens
    must(order({.kind = Order::give_building, .who = 1, .star = home, .number = 7}));
    const auto colony = [&](int empire, int star) {
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) == empire && s.planets.u8(s.colonies.i16(c, 2), 2) == star) {
                return c;
            }
        }
        return -1;
    };
    CHECK(s.colonies.u8(colony(1, home), kBuildings + 7) == 1);
    // A planet nobody lives on becomes another one (#1809); an inhabited one, or none, is refused.
    int changed = 0;
    for (int star = 0; star < s.num_stars && changed == 0; ++star) {
        for (int k = 0; k < 5 && changed == 0; ++k) {
            const int planet = s.stars.i16(star, 0x4A + 2 * k);
            if (planet < 0 || s.planets.u8(planet, 4) != 3 || s.planets.i16(planet, 0) >= 0) {
                continue;
            }
            const auto to = [&](int climate, int minerals) {
                return order(
                    {.kind = Order::change_planet, .star = star, .orbit = k, .number = climate, .amount = minerals});
            };
            const int size = s.planets.u8(planet, 5);
            must(to(2, 0));
            const int bare = s.planets.u8(planet, 0x0B);
            must(to(8, 3));
            CHECK(s.planets.u8(planet, 8) == 8);
            CHECK(s.planets.u8(planet, 0x0A) == 3);
            CHECK(s.planets.u8(planet, 0x0B) == bare + 2);
            CHECK(s.planets.u8(planet, 5) == size);
            // Another size, with the places for farms that belong to it.
            const auto sized = [&](int wanted) {
                return order({.kind = Order::change_planet,
                              .star = star,
                              .orbit = k,
                              .index = wanted,
                              .number = 8,
                              .amount = 3});
            };
            must(sized(0));
            const int farms = s.planets.u8(planet, 0x0D);
            must(sized(4));
            CHECK(s.planets.u8(planet, 5) == 4);
            CHECK((farms == 0 || s.planets.u8(planet, 0x0D) > farms));
            CHECK_FALSE(sized(5).empty());
            CHECK_FALSE(to(10, 3).empty());
            CHECK_FALSE(to(8, 5).empty());
            CHECK_FALSE(to(-1, 3).empty());
            ++changed;
        }
    }
    CHECK(changed == 1);
    for (int k = 0; k < 5; ++k) {
        const int planet = s.stars.i16(home, 0x4A + 2 * k);
        if (planet >= 0 && s.planets.i16(planet, 0) >= 0) {
            CHECK_FALSE(
                order({.kind = Order::change_planet, .star = home, .orbit = k, .number = 8, .amount = 3}).empty());
        }
    }
    CHECK_FALSE(order({.kind = Order::change_planet, .star = 999, .orbit = 0, .number = 8, .amount = 3}).empty());
    int founded = 0;
    for (int star = 0; star < s.num_stars && founded == 0; ++star) {
        if (s.stars.mask(star, 0x38) == 0 &&
            order({.kind = Order::create_colony, .who = 1, .star = star, .amount = 3}).empty()) {
            const int c = colony(1, star);
            REQUIRE(c >= 0);
            CHECK(s.colonies.u8(c, 0x0A) >= 1);
            ++founded;
        }
    }
    CHECK(founded == 1);
    const auto after = sim::run_turn(s, all_rules());
    CHECK(after.ok);
}

namespace {

constexpr int kQueue = 0x115, kProgress = 0x125, kFreighters = -15, kRepeat = -10;
constexpr int kInRefit = 4, kGone = 5, kUnderConstruction = 6;

// The first colony of the empire.
int colony_of(const sim::TurnState& s, int empire) {
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) == empire) {
            return c;
        }
    }
    FAIL("empire " << empire << " has no colony");
}
// The build list's item of a ship.
int code_of(int ship) {
    return -(ship + 100);
}
std::vector<int> queue_of(const sim::TurnState& s, int colony) {
    std::vector<int> out;
    for (int k = 0; k < 7; ++k) {
        if (const int item = s.colonies.i16(colony, kQueue + 2 * k); item != -1) {
            out.push_back(item);
        }
    }
    return out;
}
void set_queue(sim::TurnState& s, int colony, const std::vector<int>& items) {
    for (std::size_t k = 0; k < 7; ++k) {
        s.colonies.w16(colony, kQueue + 2 * static_cast<int>(k), k < items.size() ? items[k] : -1);
    }
}
// Puts the ship into the yard of the colony, as an order for a refit or a new ship leaves it.
void put_in_yard(sim::TurnState& s, int colony, int ship, int mode) {
    s.ships.w8(ship, kMode, mode);
    s.ships.w16(ship, kStar, s.planets.u8(s.colonies.i16(colony, 2), 2));
    s.ships.w8(ship, kOwner, s.colonies.i8(colony, 0));
}

}  // namespace

TEST_CASE("campaign ships: a ship in refit that the campaign takes away leaves the build list of its yard (#2264)",
          "[save][campaign][yard]") {
    const sim::Mission m = map_with_ships();
    for (const bool by_group : {true, false}) {
        INFO("remove_group " << by_group);
        auto game = new_game(77, 2);
        sim::TurnState& s = *game;
        sim::MissionState state = sim::start_mission(m, {});
        const auto order = [&](const CampaignOrder& o) {
            must(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()));
        };
        const int c = colony_of(s, 0);
        order({.kind = Order::remove_ships, .who = 0});
        order(ships(0, home_star(s, 0), 6, by_group ? 0 : -1, false, 2));
        std::vector<int> own;
        for (int i = 0; i < s.num_ships; ++i) {
            if (s.ships.i8(i, kOwner) == 0 && s.ships.u8(i, kMode) == 0) {
                own.push_back(i);
            }
        }
        REQUIRE(own.size() == 2);
        const int ship = own.back();
        put_in_yard(s, c, ship, kInRefit);
        s.ships.w16(ship, 0x5E, 1);  // its refit is paid with the next production
        set_queue(s, c, {code_of(ship), kFreighters, kRepeat});
        s.colonies.w16(c, kProgress, 20);

        order(by_group ? CampaignOrder{.kind = Order::remove_group, .index = 0}
                       : CampaignOrder{.kind = Order::remove_ships, .who = 0});
        CHECK(s.ships.u8(ship, kMode) == kGone);
        CHECK(queue_of(s, c) == std::vector<int>{kFreighters, kRepeat});
        CHECK(s.colonies.i16(c, kProgress) == 20);  // the next item gets what was worked on

        // The turn reports no such ship and takes no price for it.
        const sim::TurnReport report = sim::run_turn(s, all_rules());
        INFO(report.error);
        REQUIRE(report.ok);
        CHECK(s.ships.u8(ship, kMode) == kGone);
        CHECK(queue_of(s, c) == std::vector<int>{kFreighters, kRepeat});
    }
}

TEST_CASE("campaign ships: a yard whose only order was the ship that is gone makes trade goods (#2264)",
          "[save][campaign][yard]") {
    constexpr int kTradeGoods = -2;
    const sim::Mission m = map_with_ships();
    for (const bool left_behind : {false, true}) {  // taken away now, or left in the list by an older program
        for (const int who : {0, 1}) {              // a person, a computer player who plans for himself
            INFO("left behind " << left_behind << ", empire " << who);
            auto game = new_game(80, 2);
            sim::TurnState& s = *game;
            sim::MissionState state = sim::start_mission(m, {});
            const int c = colony_of(s, who);
            must(sim::apply_campaign_order(s, m, state, ships(who, home_star(s, who), 6, 0, false), nullptr,
                                           &all_rules()));
            const int ship = group_of(s, 0).front();
            put_in_yard(s, c, ship, left_behind ? kGone : kInRefit);
            set_queue(s, c, {code_of(ship), kRepeat});
            if (left_behind) {
                CHECK(sim::tidy_ship_orders(s) == 1);
            } else {
                must(sim::apply_campaign_order(s, m, state, {.kind = Order::remove_group, .index = 0}, nullptr,
                                               &all_rules()));
            }
            CHECK(queue_of(s, c) == (who == 0 ? std::vector<int>{kTradeGoods} : std::vector<int>{}));
        }
    }
}

TEST_CASE("campaign ships: an order whose ship is not in the yard goes, one whose ship is there stays (#2264)",
          "[save][campaign][yard]") {
    const sim::Mission m = map_with_ships();
    auto game = new_game(78, 2);
    sim::TurnState& s = *game;
    sim::MissionState state = sim::start_mission(m, {});
    const int c = colony_of(s, 0), other = colony_of(s, 1);
    must(sim::apply_campaign_order(s, m, state, ships(0, home_star(s, 0), 6, 0, false, 6), nullptr, &all_rules()));
    const std::vector<int> own = group_of(s, 0);
    REQUIRE(own.size() == 6);
    put_in_yard(s, c, own[0], kInRefit);
    put_in_yard(s, c, own[1], kUnderConstruction);
    put_in_yard(s, other, own[2], kUnderConstruction);  // its record is another empire's by now
    s.ships.w8(own[3], kMode, kGone);
    // own[4] is in orbit, own[5] is being built for the empire at another star.
    s.ships.w8(own[5], kMode, kUnderConstruction);
    s.ships.w16(own[5], kStar, home_star(s, 1));
    set_queue(s, c,
              {code_of(own[3]), kRepeat, code_of(own[4]), code_of(own[0]), code_of(own[2]), code_of(own[5]),
               code_of(own[1])});
    set_queue(s, other, {code_of(own[2])});
    const auto ships_before = s.ships.bytes();

    CHECK(sim::tidy_ship_orders(s) == 4);
    CHECK(queue_of(s, c) == std::vector<int>{code_of(own[0]), code_of(own[1])});
    CHECK(queue_of(s, other) == std::vector<int>{code_of(own[2])});
    CHECK(s.ships.bytes() == ships_before);  // no ship is touched
    CHECK(sim::tidy_ship_orders(s) == 0);

    // The campaign looks at the end of every turn, too.
    set_queue(s, c, {code_of(own[4]), kFreighters});
    (void)sim::evaluate_mission(s, m, state, sim::UsualEnd::none, &all_rules());
    CHECK(queue_of(s, c) == std::vector<int>{kFreighters});
}

TEST_CASE("build list: an item taken out frees its ship only when that is in this yard (#2264)",
          "[save][commands][yard]") {
    const sim::Mission m = map_with_ships();
    auto game = new_game(79, 2);
    sim::TurnState& s = *game;
    sim::MissionState state = sim::start_mission(m, {});
    const int c = colony_of(s, 0);
    must(sim::apply_campaign_order(s, m, state, ships(0, home_star(s, 0), 6, 0, false, 1), nullptr, &all_rules()));
    const int ship = group_of(s, 0).front();
    const auto empty_list = [&](int colony) {
        const auto result = sim::apply_command(
            s, all_rules(), {.player = 0, .order = sim::SetBuildQueue{.colony = static_cast<std::uint16_t>(colony)}});
        INFO(result.message);
        REQUIRE(result.ok());
        CHECK(queue_of(s, colony).empty());
    };

    // A healthy ship in orbit that has the record of the one the old order was for.
    set_queue(s, c, {code_of(ship)});
    empty_list(c);
    CHECK(s.ships.u8(ship, kMode) == 0);
    CHECK(s.ships.i16(ship, kStar) == home_star(s, 0));

    // A new ship of a second colony at the same star: the old order goes without it, its own one takes it along.
    REQUIRE(s.num_colonies < s.colonies.count());
    const int second = s.num_colonies++;
    for (int k = 0; k < s.colonies.record_size(); ++k) {
        s.colonies.w8(second, k, s.colonies.u8(c, k));
    }
    put_in_yard(s, second, ship, kUnderConstruction);
    set_queue(s, c, {code_of(ship)});
    set_queue(s, second, {code_of(ship)});
    empty_list(c);
    CHECK(s.ships.u8(ship, kMode) == kUnderConstruction);
    empty_list(second);
    CHECK(s.ships.u8(ship, kMode) == kGone);
}

TEST_CASE("campaign ships: a building given to a rival that slows foreign ships changes the turns they show (#2262)",
          "[save][campaign]") {
    constexpr int kX = 0x67, kY = 0x69, kFree = 0x6B, kSpeed = 0x6C, kLeft = 0x6D, kStarX = 0x0F, kStarY = 0x11;
    constexpr int kSlowsForeigners = 45, kParsec = 30, kPace = 3;
    const sim::Mission m = map_with_ships();
    auto game = new_game(9U, 3);
    sim::TurnState& s = *game;
    s.movement_shell.nebulae_asked = true;  // counted without them, before and after
    const int from = home_star(s, 0), goal = home_star(s, 1);
    int plain = 0;
    while (kParsec * kPace * plain * kParsec * kPace * plain < distance2(s, from, goal)) {
        ++plain;
    }
    // Ships on the way from home 0 to home 1: one of each empire, and one of empire 0 that jumps.
    std::array<int, 3> fleet{-1, -1, -1};
    for (int i = 0; i < s.num_ships; ++i) {
        const int owner = s.ships.i8(i, kOwner);
        if (s.ships.u8(i, kMode) == 0 && s.ships.u8(i, kKind) == 0 && (owner == 0 || owner == 1)) {
            const std::size_t at = owner == 1 ? 1 : fleet[0] < 0 ? 0 : 2;
            fleet[at] = i;
        }
    }
    for (const int ship : fleet) {
        REQUIRE(ship >= 0);
        s.ships.w8(ship, kMode, 1);
        s.ships.w16(ship, kStar, 500 + goal);
        s.ships.w16(ship, kX, s.stars.u16(from, kStarX));
        s.ships.w16(ship, kY, s.stars.u16(from, kStarY));
        s.ships.w8(ship, kFree, 0);
        s.ships.w8(ship, kSpeed, ship == fleet[2] ? 0xFF : kPace);
        s.ships.w8(ship, kLeft, ship == fleet[2] ? 1 : plain);
    }
    sim::MissionState state = sim::start_mission(m, {});
    must(sim::apply_campaign_order(s, m, state,
                                   {.kind = Order::give_building, .who = 1, .star = goal, .number = kSlowsForeigners},
                                   nullptr, &all_rules()));
    const int shown = s.ships.u8(fleet[0], kLeft);
    CHECK(shown > plain);
    CHECK(s.ships.u8(fleet[1], kLeft) == plain);
    CHECK(s.ships.u8(fleet[2], kLeft) == 1);
    int turns = 0;
    while (s.ships.u8(fleet[0], kMode) == 1 && s.ships.i16(fleet[0], kStar) == 500 + goal && turns < 40) {
        REQUIRE(sim::run_turn(s, all_rules()).ok);
        ++turns;
    }
    CHECK(turns == shown);
}

TEST_CASE("campaign ships: a locked treaty stays, whoever wants to change it (#621)", "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    int free_changed = 0;
    for (std::uint32_t n = 0; n < 30; ++n) {
        INFO("galaxy " << n);
        auto game = new_game(9U + n * 7919U, 4, static_cast<std::uint8_t>(n % 5));
        sim::TurnState& s = *game;
        sim::MissionState state = sim::start_mission(m, {});
        const auto order = [&](const CampaignOrder& o) {
            must(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()));
        };
        const auto treaty = [&](int a, int b) { return s.players.u8_of(a, kTreaty, b); };
        // War between 0 and 1 and a pact between 0 and 2, locked for 40 turns; the same between 1, 2 and 3, not locked.
        order({.kind = Order::declare_war, .who = 1, .whom = 0});
        order({.kind = Order::set_treaty, .who = 0, .whom = 2, .treaty = sim::TreatyKind::non_aggression});
        order({.kind = Order::set_treaty, .who = 1, .whom = 2, .treaty = sim::TreatyKind::alliance});
        order({.kind = Order::set_treaty, .who = 1, .whom = 3, .treaty = sim::TreatyKind::trade});
        CHECK(s.players.u8_of(3, kTrade, 1) == 1);
        s.players.w8_of(1, 0x657, 0, 0x39);  // "this is war", still to be told: the lock takes it back (#1536)
        order({.kind = Order::lock_treaty, .who = 1, .whom = 0, .amount = 40});
        CHECK(s.players.u8_of(1, 0x657, 0) == 0);
        order({.kind = Order::lock_treaty, .who = 2, .whom = 0, .amount = 40});
        for (int turn = 0; turn < 40; ++turn) {
            INFO("turn " << turn);
            // The player tries it every turn, too.
            for (const int other : {1, 2}) {
                s.players.w8_of(0, kContact, other, 1);
                CHECK_FALSE(sim::apply_command(
                                s, all_rules(),
                                {.player = 0,
                                 .order = sim::DeclareWar{.other = static_cast<std::uint8_t>(other), .at_once = false}})
                                .ok());
            }
            s.players.w8_of(0, 0x897, 1, 1);  // peace agreed for the next turn change: it does not come
            REQUIRE(sim::run_turn(s, all_rules()).ok);
            s.effects.clear();
            if (s.players.u8(1, kEliminated) == 0) {
                REQUIRE(treaty(0, 1) >= 4);
            }
            if (s.players.u8(2, kEliminated) == 0) {
                REQUIRE(treaty(0, 2) == 1);
            }
        }
        free_changed += treaty(1, 2) != 2 ? 1 : 0;
        // After the last turn it is the player's again.
        if (s.players.u8(2, kEliminated) == 0) {
            s.players.w8_of(0, kContact, 2, 1);
            CHECK(sim::apply_command(s, all_rules(),
                                     {.player = 0, .order = sim::DeclareWar{.other = 2, .at_once = false}})
                      .ok());
        }
    }
    WARN("the alliance that was not locked had ended in " << free_changed << " of 30 galaxies");
}

TEST_CASE("campaign: an explicit treaty replaces the council war kept by a lock (#2326)", "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    sim::MissionState state = sim::start_mission(m, {});
    auto game = new_game(4242, 3);
    const auto order = [&](const CampaignOrder& o) {
        must(sim::apply_campaign_order(*game, m, state, o, nullptr, &all_rules()));
    };
    order({.kind = Order::lock_treaty, .who = 0, .whom = 1, .amount = 9});
    sim::owe_council_war(game->players, 1, 0);
    order({.kind = Order::lock_treaty, .who = 0, .whom = 1, .amount = 20});
    CHECK(game->players.mark(sim::kCouncilWars + 1) == 1);
    order({.kind = Order::set_treaty, .who = 0, .whom = 1, .treaty = sim::TreatyKind::alliance});
    CHECK(game->players.mark(sim::kCouncilWars + 1) == 0);
    CHECK(game->players.u8_of(0, kTreaty, 1) == 2);
}

TEST_CASE("campaign ships: the marks live in the save and the same start gives the same game (#621)",
          "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    const auto play = [&](bool through_save) {
        auto built = save::build_new_game_save(test::make_input(3, 0, 1, 4242), "marks");
        REQUIRE(built.has_value());
        save::SaveFile game = std::move(*built);
        sim::MissionState state = sim::start_mission(m, {});
        auto s = std::make_unique<sim::TurnState>(std::move(*save::to_turn_state(game, "marks")));
        const int star = far_star(*s, 1);
        must(sim::apply_campaign_order(*s, m, state, ships(1, star, 0, 0, true, 2), nullptr, &all_rules()));
        must(sim::apply_campaign_order(*s, m, state, {.kind = Order::lock_treaty, .who = 0, .whom = 1, .amount = 9},
                                       nullptr, &all_rules()));
        for (int turn = 0; turn < 12; ++turn) {
            REQUIRE(sim::run_turn(*s, all_rules()).ok);
            if (through_save) {
                REQUIRE_FALSE(save::apply_turn_state(game, *s, "marks").has_value());
                CHECK(game.campaign_marks.ships == s->ships.marks());
                CHECK(game.campaign_marks.players == s->players.marks());
                const auto prices = s->invaders.prices;
                const int current = s->council.winner;
                s = std::make_unique<sim::TurnState>(std::move(*save::to_turn_state(game, "marks")));
                s->invaders.prices = prices;
                s->council.winner = current;
            }
            CHECK(group_of(*s, 0).size() == 2);
        }
        REQUIRE_FALSE(save::apply_turn_state(game, *s, "marks").has_value());
        const auto bytes = save::serialize_save(game, "marks");
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    const auto once = play(false);
    CHECK(once == play(false));
    CHECK(once == play(true));
}

TEST_CASE("campaign: given races and banners stand, the others are drawn around them (#621)", "[save][campaign]") {
    const auto& rules = test::rules().new_game;
    const auto picks = test::plain_picks();
    const std::array<sim::HumanSetup, 1> human{sim::HumanSetup{.race = 3, .banner = 2}};
    for (std::uint32_t seed = 1; seed <= 500; ++seed) {
        INFO("seed " << seed);
        sim::NewGameSettings s;
        s.players = 8;
        s.given = {{}, {.race = 7, .banner = 5, .personality = 4}, {.race = 0}, {.banner = 1}};
        const auto start = sim::new_game_start(rules, s, human, seed * 2654435761U, picks);
        REQUIRE(start.players.size() == 8);
        CHECK(start.players[2].race == 7);
        CHECK(start.players[2].banner == 5);
        CHECK(start.players[2].personality == 4);
        CHECK(start.players[3].race == 0);
        CHECK(start.players[4].banner == 1);
        std::vector<int> races, banners;
        for (const sim::PlayerSetup& p : start.players) {
            races.push_back(p.race);
            banners.push_back(p.banner);
        }
        std::ranges::sort(races);
        std::ranges::sort(banners);
        CHECK(std::ranges::adjacent_find(races) == races.end());
        CHECK(std::ranges::adjacent_find(banners) == banners.end());
        // Nothing given: every draw as in an ordinary game.
        sim::NewGameSettings plain = s, empty = s;
        plain.given.clear();
        empty.given = {{}, {}};
        const auto a = sim::new_game_start(rules, plain, human, seed, picks);
        const auto b = sim::new_game_start(rules, empty, human, seed, picks);
        CHECK(a.rng_after == b.rng_after);
        CHECK(a.players[5].race == b.players[5].race);
    }
}

TEST_CASE("campaign ships: a trade or research treaty ends a war as every treaty does (#621)", "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    for (const sim::TreatyKind kind : {sim::TreatyKind::trade, sim::TreatyKind::research}) {
        auto game = new_game(77, 3);
        sim::TurnState& s = *game;
        sim::MissionState state = sim::start_mission(m, {});
        const auto order = [&](const CampaignOrder& o) {
            must(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()));
        };
        order({.kind = Order::declare_war, .who = 1, .whom = 0});
        REQUIRE(s.players.u8_of(0, kTreaty, 1) >= 4);
        order({.kind = Order::set_treaty, .who = 0, .whom = 1, .treaty = kind});
        CHECK(s.players.u8_of(0, kTreaty, 1) < 4);
        CHECK(s.players.u8_of(1, kTreaty, 0) < 4);
        CHECK(s.players.u8_of(0, kind == sim::TreatyKind::trade ? kTrade : 0x637, 1) == 1);
    }
}

TEST_CASE("campaign ships: a ship keeps the drive its author gave it (#621)", "[save][campaign]") {
    const sim::Mission m = map_with_ships();
    for (const bool tactical : {true, false}) {
        INFO("battles by hand " << tactical);
        auto game = new_game(77, 3, 1, tactical);
        sim::TurnState& s = *game;
        sim::MissionState state = sim::start_mission(m, {});
        const int star = far_star(s, 1);
        const auto order = [&](const CampaignOrder& o) {
            must(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()));
        };
        order(ships(1, star, 0, 0, true));
        order(ships(1, star, 1, 1, true));
        order(ships(1, star, 4, 2, true));  // with the best drive the empire knows
        const int fast = group_of(s, 0).front(), fixed = group_of(s, 1).front(), plain = group_of(s, 2).front();
        CHECK(s.ships.u8(fast, kDrive) == 6);
        CHECK(s.ships.u8(fixed, kDrive) == 0);
        const int usual = s.ships.u8(plain, kDrive);
        REQUIRE(usual > 0);
        REQUIRE(usual < 6);
        for (int turn = 0; turn < 3; ++turn) {
            REQUIRE(sim::run_turn(s, all_rules()).ok);
        }
        REQUIRE(group_of(s, 0).size() == 1);
        REQUIRE(group_of(s, 1).size() == 1);
        // Without battles by hand the game itself gives every ship the parts of its class (documented).
        CHECK(s.ships.u8(fast, kDrive) == (tactical ? 6 : usual));
        CHECK(s.ships.u8(fixed, kDrive) == (tactical ? 0 : usual));
        CHECK(s.ships.u8(plain, kDrive) == usual);
    }
}
