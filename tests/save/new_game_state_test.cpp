// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game state of a new game with synthetic inputs (no game data; issue #182): structure, cross links, the original's
// layout, the turn loop on the result and the writer round trip. The comparison with saves the original wrote after a
// new game is data-gated: new_game_state_parity_test.cpp.
#include "openmoo2/save/new_game_state.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using test::make_input;
using test::plain_picks;
using test::rules;

namespace {

constexpr std::size_t kApps = 0x117;         // the state of every technology in the player record
constexpr std::size_t kBuildings = 0x136;    // the building flags in the colony record
constexpr std::size_t kArtifactMark = 0x70;  // star: its artifacts are used up

// The star of an empire's home planet.
std::size_t home_star(const save::NewGameStateInput& in, std::size_t empire) {
    return in.galaxy.planets.at(static_cast<std::size_t>(in.galaxy.home_planets.at(empire))).star;
}

}  // namespace

TEST_CASE("new game state: every empire has a home colony, its star marks and its start fleet", "[newgame][save]") {
    const auto in = make_input(5, 1, 1, 0x13572468);
    const auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    const save::SaveFile& s = *built;
    CHECK(s.player_count == 5);
    CHECK(s.star_count == in.galaxy.stars.size());
    CHECK(s.planet_count == in.galaxy.planets.size());
    CHECK(s.header.stardate_x10 == 35000);
    CHECK_FALSE(save::check_original_layout(s, "test").has_value());
    // planet <-> colony links both ways, one colony per empire at the start
    std::set<int> owners;
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        const auto& col = s.colonies[c];
        if (!col.used()) {
            continue;
        }
        owners.insert(col.owner);
        REQUIRE(col.planet < s.planet_count);
        CHECK(s.planets[col.planet].colony == c);
        CHECK(col.population == 8);
    }
    CHECK(owners.size() == 5);
    // three ships per empire (two warships and the colony ship) and the guardian of the special star
    int mine = 0;
    int guardians = 0;
    for (const auto& ship : s.ships) {
        if (ship.used()) {
            (ship.owner < 5 ? mine : guardians) += 1;
        }
    }
    CHECK(mine == 15);
    CHECK(guardians >= 1);
    // the players: names, colour, treasury
    CHECK(s.players[0].leader == "Ruler");
    CHECK(s.players[0].treasury_bc == 50);
    CHECK(s.players[0].raw[0x28] == 100);
    for (std::size_t p = 1; p < 5; ++p) {
        CHECK(s.players[p].raw[0x28] != 100);
    }
}

TEST_CASE("new game state: the turn loop runs on it and the result writes and reads back", "[newgame][save]") {
    const auto in = make_input(5, 1, 1, 0x2468ACE0);
    auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "test");
    REQUIRE(state.has_value());
    const sim::TurnRules turn_rules = test::turn_rules();
    for (int turn = 0; turn < 3; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, turn_rules);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stardate == 35003);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "test").has_value());
    const auto bytes = save::serialize_original_save(*built, "test");
    REQUIRE(bytes.has_value());
    CHECK(bytes->size() == save::kStandardSize);
    const auto again = save::parse_save(*bytes, "again");
    REQUIRE(again.has_value());
    CHECK(again->header.stardate_x10 == 35003);
    const auto bytes2 = save::serialize_original_save(*again, "again");
    REQUIRE(bytes2.has_value());
    CHECK(*bytes == *bytes2);
}

TEST_CASE("new game state: the name typed for a custom race is the race's name, also an empty one (#801)",
          "[newgame][save]") {
    const std::vector<sim::HumanSetup> humans{{.race = 2, .banner = 1}, {.race = 4, .banner = 3}, {.race = 5}};
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 1;
    settings.tech_level = 1;
    auto in = make_input(settings, 0x2468ACE0, plain_picks(), humans);
    const auto names = [&in] {
        const auto built = save::build_new_game_save(in, "test");
        REQUIRE(built.has_value());
        const auto bytes = save::serialize_original_save(*built, "test");
        REQUIRE(bytes.has_value());
        const auto again = save::parse_save(*bytes, "again");
        REQUIRE(again.has_value());
        std::vector<std::string> out;
        for (std::size_t p = 0; p < 3; ++p) {
            CHECK(again->players[p].raw[0x25] == in.start.players[p].race);
            CHECK(again->players[p].raw[0x24] == 0);
            out.push_back(again->players[p].race);
        }
        return out;
    };
    CHECK(names() == std::vector<std::string>{"Race2", "Race4", "Race5"});
    const std::string longest = "abcdefghijklmn";
    in.custom_race_names = {longest + "op", std::nullopt, std::string{}};  // the record has room for 14 characters
    CHECK(names() == std::vector<std::string>{longest, "Race4", ""});
}

TEST_CASE("new game state: the same inputs give the same state; the options decide the fleets", "[newgame][save]") {
    const auto a = save::build_new_game_save(make_input(3, 0, 1, 77), "a");
    const auto b = save::build_new_game_save(make_input(3, 0, 1, 77), "b");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(save::serialize_save(*a)->size() == save::serialize_save(*b)->size());
    CHECK(*save::serialize_save(*a) == *save::serialize_save(*b));
    // pre-warp: no ships of the empires; advanced: more colonies than empires
    const auto pre = save::build_new_game_save(make_input(3, 0, 0, 77), "pre");
    REQUIRE(pre.has_value());
    int ships = 0;
    for (const auto& ship : pre->ships) {
        ships += ship.used() && ship.owner < 3 ? 1 : 0;
    }
    CHECK(ships == 0);
    const auto adv = save::build_new_game_save(make_input(3, 0, 2, 77), "adv");
    REQUIRE(adv.has_value());
    int colonies = 0;
    for (const auto& col : adv->colonies) {
        colonies += col.used() ? 1 : 0;
    }
    CHECK(colonies > 3);
}

TEST_CASE("new game state: the first turn starts with the generator on the galaxy seed (#946)", "[newgame][save]") {
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        INFO("start level " << int{tech});
        std::uint32_t setup_end = 0;
        const auto built = save::build_new_game_save(make_input(4, 1, tech, 0x13572468), "seed", &setup_end);
        REQUIRE(built.has_value());
        CHECK(built->header.rng_seed == 0x13572468U);
        CHECK(setup_end != 0x13572468U);  // the set-up did draw
        CHECK(setup_end != 0);
    }
}

TEST_CASE("new game state: missing rule tables and bad counts are errors with the values", "[newgame][save]") {
    auto in = make_input(3, 0, 1, 5);
    in.ai = nullptr;
    const auto no_rules = save::build_new_game_save(in, "x");
    REQUIRE_FALSE(no_rules.has_value());
    CHECK(no_rules.error().message.find("rule table") != std::string::npos);
    in = make_input(3, 0, 1, 5);
    in.leader_pool.resize(5);
    const auto bad_pool = save::build_new_game_save(in, "x");
    REQUIRE_FALSE(bad_pool.has_value());
    CHECK(bad_pool.error().message.find("5 records") != std::string::npos);
}

TEST_CASE("new game state: an ability of no research field sets the drawn leader's hire value to 1",
          "[newgame][save]") {
    constexpr std::size_t kLeader = 65, kLeaderTable = 0x19A9B, kLeaderBytes = 0x3B, kHireValue = 0x32;
    constexpr std::uint8_t kFieldless = 125, kStartTech = 32;
    auto in = make_input(3, 0, 1, 5);
    REQUIRE(in.research->app_field[kFieldless] == -1);
    in.leader_pool[kLeader][0x2E] = 0;
    in.start.leaders.tech_a = kStartTech;
    const auto value = [&in](std::uint8_t second) {
        in.start.leaders.tech_b = second;
        const auto s = save::build_new_game_save(in, "x");
        REQUIRE(s.has_value());
        const auto bytes = save::serialize_original_save(*s, "x");
        REQUIRE(bytes.has_value());
        return static_cast<int>((*bytes)[kLeaderTable + (kLeader * kLeaderBytes) + kHireValue]);
    };
    CHECK(value(kFieldless) == 1);
    CHECK(value(kStartTech) >= 2);
}

TEST_CASE("new game state: a post-warp start knows more technologies, only at an average start", "[newgame][save]") {
    const auto known = [](const save::SaveFile& s, std::size_t p) {
        int n = 0;
        for (std::size_t a = 0; a < 204; ++a) {
            n += s.players[p].raw[0x117 + a] == 3 ? 1 : 0;  // the state of every technology
        }
        return n;
    };
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        save::NewGameStateInput in = make_input(3, 1, tech, 0x5150);
        in.settings.tactical_combat = true;
        const auto plain = save::build_new_game_save(in, "plain");
        in.post_warp_start = true;
        const auto post = save::build_new_game_save(in, "post");
        REQUIRE(plain.has_value());
        REQUIRE(post.has_value());
        for (std::size_t p = 0; p < 3; ++p) {
            INFO("level " << int{tech} << " player " << p << ": " << known(*plain, p) << " -> " << known(*post, p));
            CHECK((known(*post, p) > known(*plain, p) + 10) == (tech == 1));
            CHECK((known(*post, p) == known(*plain, p)) == (tech != 1));
            if (tech != 1) {
                continue;
            }
            // What the help and the website say: all technologies up to 250 research points but one.
            std::vector<std::size_t> missing;
            for (std::size_t a = 0; a < 204; ++a) {
                const auto field = in.research->app_field[a];
                if (field <= 0) {
                    continue;
                }
                const auto cost = in.research->field_cost[static_cast<std::size_t>(field)];
                if (cost > 0 && cost <= 250 && post->players[p].raw[0x117 + a] != 3) {
                    missing.push_back(a);
                }
            }
            CHECK(missing == std::vector<std::size_t>{66});
        }
    }
}

TEST_CASE("new game state: every empire starts with ready ship designs, with Tactical Combat on and off",
          "[save][newgame]") {
    constexpr std::size_t kDesigns = 0x326;
    constexpr std::size_t kRecord = 99;
    const auto byte = [](const save::SaveFile& s, std::size_t p, std::size_t slot, std::size_t b) {
        return static_cast<int>(s.players[p].raw[kDesigns + slot * kRecord + b]);
    };
    const auto name = [&](const save::SaveFile& s, std::size_t p, std::size_t slot) {
        std::string n;
        for (std::size_t b = 0; b < 16 && byte(s, p, slot, b) != 0; ++b) {
            n += static_cast<char>(byte(s, p, slot, b));
        }
        return n;
    };
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        for (const bool tactical : {false, true}) {
            save::NewGameStateInput in = make_input(3, 1, tech, 0x5150);
            in.settings.tactical_combat = tactical;
            const auto s = save::build_new_game_save(in, "designs");
            REQUIRE(s.has_value());
            for (std::size_t p = 0; p < 3; ++p) {
                INFO("level " << int{tech} << " tactical " << tactical << " player " << p);
                const bool human = p == 0;
                for (std::size_t slot = 0; slot < 5; ++slot) {
                    INFO("design " << slot);
                    // a human below the advanced start: the scout, then the hull classes 0..3
                    const std::size_t hull = tactical && human && tech != 2 && slot > 0 ? slot - 1 : slot;
                    CHECK(byte(*s, p, slot, 0x10) == static_cast<int>(hull));
                    CHECK(byte(*s, p, slot, 0x16) > 0);                                  // armour
                    CHECK(byte(*s, p, slot, 0x5E) + 256 * byte(*s, p, slot, 0x5F) > 0);  // cost
                    CHECK(byte(*s, p, slot, 0x5C) / 8 == static_cast<int>(hull));        // picture
                    CHECK((tech == 0 || byte(*s, p, slot, 0x13) > 0));                   // drive
                    if (!tactical) {
                        CHECK(name(*s, p, slot) == "Hull" + std::to_string(slot));
                    }
                }
                if (tactical && (tech != 2 || human)) {
                    CHECK(name(*s, p, 0) == "Eye");
                    CHECK(byte(*s, p, 0, 0x18) == 0x08 * (tech > 0 ? 1 : 0));  // extra fuel once it is known
                }
                if (tech == 1) {
                    CHECK(name(*s, p, 5) == "Settler");
                    CHECK(byte(*s, p, 5, 0x11) == 1);
                } else if (tactical && human) {
                    CHECK(name(*s, p, 5).empty());
                } else {
                    CHECK(byte(*s, p, 5, 0x10) == 5);
                    CHECK(byte(*s, p, 5, 0x5C) == 0x2B);
                }
            }
            if (tech == 1) {  // the two scouts are copies of the first design
                for (std::size_t i = 0; i < 2; ++i) {
                    const auto& ship = s->ships[i].raw;
                    CHECK(static_cast<int>(ship[0x5C]) == byte(*s, ship[0x63], 0, 0x5C));
                    CHECK(static_cast<int>(ship[0x18]) == byte(*s, ship[0x63], 0, 0x18));
                    CHECK(static_cast<int>(ship[0x1C]) == byte(*s, ship[0x63], 0, 0x1C));
                }
            }
        }
    }
}

TEST_CASE("new game state: an advanced start has settled colonies, equal fleets and explored stars",
          "[newgame][save]") {
    const auto in = make_input(5, 1, 2, 0x13572468);
    CHECK(in.galaxy.offers.size() == 10);  // two leaders for every empire of these plain races
    const auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    const save::SaveFile& s = *built;
    CHECK_FALSE(save::check_original_layout(s, "test").has_value());
    std::array<int, 5> colonies{};
    for (const auto& col : s.colonies) {
        if (!col.used()) {
            continue;
        }
        ++colonies.at(col.owner);
        CHECK(col.population >= 1);
        int buildings = 0;
        for (std::size_t id = 1; id < 49; ++id) {
            buildings += col.raw[0x136 + id] != 0 ? 1 : 0;
        }
        CHECK(buildings >= 1);
        CHECK(buildings <= 10);  // the list's cap and the capital
    }
    CHECK(std::all_of(colonies.begin(), colonies.end(), [&](int n) { return n == colonies[0] && n > 1; }));
    // the lowest command point total is the budget of every empire: a ship of design slot n costs n + 1
    std::array<int, 5> cost{};
    for (const auto& ship : s.ships) {
        if (ship.used() && ship.owner < 5) {
            cost.at(ship.owner) += ship.raw[0x10] + 1;
        }
    }
    CHECK(cost[0] > 0);
    CHECK(std::all_of(cost.begin(), cost.end(), [&](int n) { return n == cost[0]; }));
    for (std::size_t p = 0; p < 5; ++p) {
        const auto& raw = s.players[p].raw;
        CHECK(std::count(raw.begin() + 0xC5, raw.begin() + 0xC4 + 83, std::uint8_t{3}) == 25);
        CHECK(raw[0x36] >= 10);  // freighters
        CHECK(raw[0x36] % 5 == 0);
        CHECK(std::any_of(s.stars.begin(), s.stars.end(), [&](const save::Star& star) {
            return ((star.raw[0x33] >> p) & 1U) != 0 && ((star.raw[0x38] >> p) & 1U) == 0;
        }));
    }
    int offered = 0;
    for (std::size_t i = 0; i < save::kPoolLeaders; ++i) {
        offered += s.star_gap[i * save::kLeaderRecordBytes + 0x39] == 4 ? 1 : 0;
    }
    CHECK(offered == 10);
}

TEST_CASE("new game state: the technologies of every start level follow the personalities, empire by empire",
          "[newgame][save]") {
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        const auto in = make_input(4, 1, tech, 0x0BADCAFE);
        const auto built = save::build_new_game_save(in, "order");
        REQUIRE(built.has_value());
        // The same draws by hand: the stream goes on after the set-up of the empires; the designs draw nothing with
        // Tactical Combat off.
        sim::ResearchState rs;
        rs.num_players = 4;
        rs.options.tactical_combat_off = 1;
        rs.options.invader_attacks = in.settings.antarans ? 1 : 0;
        rs.options.civilization_level = tech;
        rs.options.difficulty = in.settings.difficulty;
        rs.options.stardate_x10 = rules().new_game.start_stardate_x10;
        rs.rng.set_seed(in.start.rng_after);
        for (int p = 0; p < 4; ++p) {
            const auto& empire = in.start.players[static_cast<std::size_t>(p)];
            rs.players.w8(p, 0x25, empire.race);
            rs.players.w8(p, 0x27, empire.personality);
            rs.players.w8(p, 0x28, empire.objective);
            rs.players.w8(p, 0x205, empire.class_mix);
            rs.players.w8(p, 0x206, empire.theme);
            for (std::size_t k = 0; k < sim::kPickCount; ++k) {
                rs.players.w8(p, 0x89F + static_cast<int>(k), static_cast<std::uint8_t>(empire.picks[k]));
            }
        }
        for (int p = 0; p < 4; ++p) {
            INFO("level " << int{tech} << " empire " << p);
            REQUIRE(sim::start_technologies(rs, rules().research, rules().new_game, p,
                                            rules().new_game.start_field_counts[tech]));
            int wrong = 0;
            for (int a = 1; a < sim::kResearchApps; ++a) {
                const int got = built->players[static_cast<std::size_t>(p)].raw[kApps + static_cast<std::size_t>(a)];
                wrong += got == rs.players.u8(p, static_cast<int>(kApps) + a) ? 0 : 1;
            }
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("new game state: the capital depends on the government, not on the Random-research trait",
          "[newgame][save]") {
    constexpr std::size_t kGovernment = 0, kRandomResearch = 0x8B4 - 0x89F;
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        for (const int government : {2, 6}) {
            for (const int random_research : {0, 1}) {
                auto picks = plain_picks();
                for (auto& block : picks) {
                    block[kGovernment] = static_cast<std::int8_t>(government);
                    block[kRandomResearch] = static_cast<std::int8_t>(random_research);
                }
                sim::NewGameSettings s;
                s.players = 3;
                s.tech_level = tech;
                const auto in = make_input(s, 0x42, picks);
                const auto built = save::build_new_game_save(in, "capital");
                REQUIRE(built.has_value());
                for (std::size_t p = 0; p < 3; ++p) {
                    INFO("level " << int{tech} << " government " << government << " random research " << random_research
                                  << " empire " << p);
                    const auto planet = static_cast<std::size_t>(in.galaxy.home_planets[p]);
                    const auto& home = built->colonies.at(built->planets[planet].colony);
                    CHECK((home.raw[kBuildings + 9] != 0) == (government < 6));
                }
            }
        }
    }
}

TEST_CASE("new game state: only the artifacts of a settled star are used up", "[newgame][save]") {
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        auto in = make_input(3, 1, tech, 0x1234);
        for (auto& star : in.galaxy.stars) {
            if (star.special != 11) {
                star.special = 10;
            }
        }
        for (auto& planet : in.galaxy.planets) {
            planet.special = 10;
        }
        const auto built = save::build_new_game_save(in, "artifacts");
        REQUIRE(built.has_value());
        int settled = 0;
        for (std::size_t s = 1; s < in.galaxy.stars.size(); ++s) {
            INFO("level " << int{tech} << " star " << s);
            const auto& raw = built->stars[s].raw;
            CHECK((raw[kArtifactMark] != 0) == (raw[0x38] != 0));
            settled += raw[0x38] != 0 ? 1 : 0;
        }
        CHECK(settled >= 3);
        CHECK(settled < static_cast<int>(in.galaxy.stars.size()) - 1);
    }
}

TEST_CASE("new game state: the human sees the owners of all settled stars only with the all-seeing pick",
          "[newgame][save]") {
    for (const int all_seeing : {0, 1}) {
        auto picks = plain_picks();
        for (auto& block : picks) {
            block[0x8BA - 0x89F] = static_cast<std::int8_t>(all_seeing);
        }
        sim::NewGameSettings s;
        s.players = 4;
        const auto in = make_input(s, 0x31337, picks);
        const auto built = save::build_new_game_save(in, "owners");
        REQUIRE(built.has_value());
        for (std::size_t p = 0; p < 4; ++p) {
            INFO("all-seeing " << all_seeing << " empire " << p);
            const int mark = built->stars[home_star(in, p)].raw[0x14];
            CHECK(mark == (p == 0 || all_seeing != 0 ? static_cast<int>(p) : 0xFF));
        }
    }
}

TEST_CASE("new game state: the empires start with the attitudes of their races", "[newgame][save]") {
    const auto in = make_input(8, 2, 1, 0x77);
    const auto built = save::build_new_game_save(in, "attitudes");
    REQUIRE(built.has_value());
    int other_than_zero = 0;
    for (std::size_t a = 0; a < 8; ++a) {
        for (std::size_t b = 0; b < 8; ++b) {
            INFO("empire " << a << " to " << b);
            const std::size_t row = in.start.players[a].race;
            const std::size_t col = in.start.players[b].race;
            const auto want = static_cast<std::uint8_t>(
                rules().diplomacy.race_attitude.at(row * static_cast<std::size_t>(sim::kDipRaces) + col) & 0xFF);
            CHECK(int{built->players[a].raw[0x617 + b]} == int{want});
            CHECK(int{built->players[a].raw[0x61F + b]} == int{want});
            CHECK(int{built->players[a].raw[0x627 + b]} == 0);  // no treaty yet
            other_than_zero += want != 0 ? 1 : 0;
        }
    }
    CHECK(other_than_zero > 0);
}

TEST_CASE("new game state: the guarded star and the home stars are renamed over their drawn names", "[newgame][save]") {
    const auto in = make_input(3, 1, 1, 0x99);
    const auto built = save::build_new_game_save(in, "names");
    REQUIRE(built.has_value());
    CHECK(built->stars[0].name == "Guard");
    for (std::size_t p = 0; p < 3; ++p) {
        const std::size_t star = home_star(in, p);
        const std::string home = "Home" + std::to_string(in.start.players[p].race);
        CHECK(built->stars[star].name == home);
        // the end of a longer drawn name stays behind the new one, as in the original
        const std::string& drawn = in.star_names.at(static_cast<std::size_t>(in.galaxy.stars[star].name_index));
        for (std::size_t i = home.size() + 1; i < drawn.size(); ++i) {
            CHECK(static_cast<char>(built->stars[star].raw[i]) == drawn[i]);
        }
    }
}

// Seen in the original's own routine (2026-12-26): it notes which races had their turn.
TEST_CASE("new game state: of two empires with the same race only the first gets the name of its home star (#1281)",
          "[newgame][save]") {
    auto in = make_input(3, 1, 1, 0x99);
    in.start.players[2].race = in.start.players[0].race;
    const auto built = save::build_new_game_save(in, "names");
    REQUIRE(built.has_value());
    const std::size_t second = home_star(in, 2);
    const std::string home = "Home" + std::to_string(in.start.players[0].race);
    CHECK(built->stars[home_star(in, 0)].name == home);
    CHECK(built->stars[second].name == in.star_names.at(static_cast<std::size_t>(in.galaxy.stars[second].name_index)));
}

// fix.design.own_prices reaches the very first designs (#938, #976): the government discount of an empire counts for
// its own ships. Without it all empires pay as the first human.
TEST_CASE("new game state: the first designs are paid by the empire that makes them (#938)", "[newgame][save][fixes]") {
    std::vector<sim::PickBlock> picks = plain_picks();
    for (std::size_t r = 0; r < picks.size(); ++r) {
        picks[r][0] = static_cast<std::int8_t>(r % 4);  // the governments
    }
    sim::DesignRules own = rules().design;
    sim::apply_rule_fixes(own, std::vector<std::string>{"fix.design.own_prices"});
    CHECK(own.fix_own_prices);
    const auto designs = [](const save::SaveFile& game, std::size_t empire) {
        const auto& raw = game.players.at(empire).raw;
        return std::vector<std::uint8_t>(raw.begin() + 0x326, raw.begin() + 0x326 + 5 * sim::kDesignBytes);
    };
    int changed = 0;
    for (const bool tactical : {false, true}) {
        for (std::uint32_t seed = 938; seed < 942; ++seed) {
            CAPTURE(tactical, seed);
            sim::NewGameSettings settings;
            settings.players = 8;
            settings.tech_level = 2;
            settings.tactical_combat = tactical;
            save::NewGameStateInput in = make_input(settings, seed, picks);
            const auto plain = save::build_new_game_save(in, "test");
            in.design = &own;
            const auto fixed = save::build_new_game_save(in, "test");
            REQUIRE((plain.has_value() && fixed.has_value()));
            CHECK(designs(*plain, 0) == designs(*fixed, 0));
            for (std::size_t empire = 1; empire < 8; ++empire) {
                changed += designs(*plain, empire) != designs(*fixed, empire) ? 1 : 0;
            }
        }
    }
    CHECK(changed > 0);
}

TEST_CASE("new game state: free slots wait for the colony ships of an average start", "[newgame][save]") {
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        const auto in = make_input(5, 1, tech, 0x13572468);
        const auto built = save::build_new_game_save(in, "slots");
        REQUIRE(built.has_value());
        std::array<int, 5> kept{};
        for (const auto& col : built->colonies) {
            if (col.raw[1] != 0xFF) {
                CHECK_FALSE(col.used());
                ++kept.at(col.raw[1]);
            }
        }
        for (std::size_t p = 0; p < 5; ++p) {
            INFO("level " << int{tech} << " empire " << p);
            int free = 0;
            bool room = false;  // a colony ship holds the star only when it could settle there
            for (const std::int16_t planet : in.galaxy.stars[home_star(in, p)].orbits) {
                if (planet >= 0 && built->planets[static_cast<std::size_t>(planet)].colony == 0xFFFF) {
                    ++free;
                    room = room || in.galaxy.planets[static_cast<std::size_t>(planet)].kind == 3;
                }
            }
            CHECK(kept.at(p) == (tech == 1 && room ? free : 0));
        }
        for (std::size_t k = 0; k < 8; ++k) {  // one date per empire, the other places stay empty
            CHECK((built->players[0].raw[0x229 + 4 * k] != 0) == (k < 5));
        }
    }
}

TEST_CASE("new game state: every size, age, empire count, start level and difficulty gives a valid game",
          "[newgame][save]") {
    // Every size with every age and start level; the other settings go round so that all their values take part.
    int n = 0;
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (std::uint8_t age = 0; age < 3; ++age) {
            for (std::uint8_t tech = 0; tech < 3; ++tech, ++n) {
                sim::NewGameSettings s;
                s.galaxy_size = size;
                s.galaxy_age = age;
                s.tech_level = tech;
                s.players = static_cast<std::uint8_t>(2 + n % 7);
                s.difficulty = static_cast<std::uint8_t>(n % 5);
                s.tactical_combat = n % 2 == 1;
                const auto in = make_input(s, 0x9E3779B9U * static_cast<std::uint32_t>(n + 1), plain_picks());
                INFO("size " << int{size} << " age " << int{age} << " level " << int{tech} << " empires "
                             << int{s.players} << " difficulty " << int{s.difficulty});
                const auto built = save::build_new_game_save(in, "sweep");
                REQUIRE(built.has_value());
                CHECK_FALSE(save::check_original_layout(*built, "sweep").has_value());
                CHECK(save::to_turn_state(*built, "sweep").has_value());
                const sim::GeneratedGalaxy& g = in.galaxy;
                REQUIRE(g.nebulae.size() <= g.nebula_slots.size());
                for (std::size_t k = 0; k < g.nebulae.size(); ++k) {  // the records in use come first
                    CHECK((g.nebulae[k].x == g.nebula_slots[k].x && g.nebulae[k].y == g.nebula_slots[k].y &&
                           g.nebulae[k].kind == g.nebula_slots[k].kind));
                }
                for (std::size_t p = 0; p < s.players; ++p) {
                    const auto planet = static_cast<std::size_t>(in.galaxy.home_planets[p]);
                    const auto& home = built->colonies.at(built->planets.at(planet).colony);
                    CHECK(home.owner == p);
                    CHECK(home.population >= 8);
                    const auto& raw = built->players[p].raw;
                    CHECK(std::count(raw.begin() + 0xC5, raw.begin() + 0xC4 + 83, std::uint8_t{3}) ==
                          rules().new_game.start_field_counts[tech]);
                }
            }
        }
    }
}

TEST_CASE("new game state: a computer ruler's name is one of its own race, however many the draw takes (#1992)",
          "[newgame][save]") {
    const std::vector<sim::HumanSetup> humans{{.race = 0, .banner = 1}};
    sim::NewGameSettings settings;
    settings.players = 7;
    settings.galaxy_size = 3;
    settings.tech_level = 1;
    auto in = make_input(settings, 0x2468ACE0, plain_picks(), humans);
    // Tables whose draw takes the first name only; the data still has eight names for each race.
    sim::NewGameRules one = *in.new_game;
    one.names_per_race = 1;
    in.new_game = &one;
    in.start = sim::new_game_start(one, settings, humans, 0x2468ACE0, plain_picks());
    const auto built = save::build_new_game_save(in, "test");
    REQUIRE(built.has_value());
    for (std::size_t p = 1; p < 7; ++p) {
        CAPTURE(p);
        const int race = in.start.players[p].race;
        CHECK(built->players[p].leader == "Ruler" + std::to_string(race) + "-0");
    }
}
