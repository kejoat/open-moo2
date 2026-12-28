// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI data pass tables of the fleet planner (turn step 5, issue #192; docs/re/ai-fleet-planner.md section 2): a
// small synthetic world, and the data-gated comparison with the model original/tools/ai_fleet_data.py (equal to the
// original by oracle/check_ai_fleet_data.py) on the player's saves: OPENMOO2_AI_FLEET_CASES names a case file written
// by original/tools/ai_fleet_data_cases.py, MOO2_SAVE_DIR the folder with the saves. Neither is in the repository.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/research_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
namespace fs = std::filesystem;

namespace {

// The rule groups the data pass reads.
struct Rules {
    MovementRules movement;
    LeaderRules leaders;
    DesignRules design;
    CombatRules combat;
    ResearchRules research;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto m = MovementRules::from_rule_file(*file);
    auto l = LeaderRules::from_rule_file(*file);
    auto d = DesignRules::from_rule_file(*file);
    auto c = CombatRules::from_rule_file(*file);
    auto r = ResearchRules::from_rule_file(*file);
    REQUIRE((m && l && d && c && r));
    return {*m, *l, *d, *c, *r};
}

// Unsigned 16-bit little-endian value at an offset.
int u16_at(const ByteTable& t, std::size_t off) {
    return t[off] | (t[off + 1] << 8);
}

// Signed 16-bit little-endian value at an offset.
int s16_at(const ByteTable& t, std::size_t off) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(u16_at(t, off)));
}

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

}  // namespace

TEST_CASE("ai fleet data: warship list, fleet index, sighting and ship turns of a small world", "[ai][fleets]") {
    const Rules r = classic_rules();
    const EconomyRules er = test::classic_economy_rules();
    const AiRules ar = test::classic_ai_rules();
    EconomyState s;
    test::init_base(s);
    s.num_players = 2;
    s.num_ships = 4;
    s.players.w8(0, 0x28, 100);  // empire 0 human, 1 AI
    s.players.w8(1, 0x28, 3);
    const int stars = 3;
    for (int k = 0; k < stars; ++k) {
        s.stars.w16(k, 0xF, 100 + 60 * k);
        s.stars.w16(k, 0x11, 100);
        for (int j = 0; j < 5; ++j) {
            s.stars.w16(k, 0x4A + 2 * j, 0xFFFF);
        }
    }
    const auto ship = [&s](int i, int owner, int mode, int loc, int kind) {
        s.ships.w8(i, 0x63, owner);
        s.ships.w8(i, 0x64, mode);
        s.ships.w16(i, 0x65, loc);
        s.ships.w8(i, 0x11, kind);
    };
    ship(0, 1, 0, 0, 0);    // AI warship at star 0
    ship(1, 1, 0, 2, 0);    // AI warship at star 2
    ship(2, 0, 1, 501, 0);  // human warship on its way to star 1
    s.ships.w8(2, 0x6D, 2);
    ship(3, 1, 0, 0, 1);  // AI colony ship (no warship)
    Ai ai(s, er, ar);
    ai.set_num_stars(stars);
    ai.data_pass(stars, r.movement.black_hole_radius);
    ai.strengths() = ai.strength_pass();
    MovementState ms;
    AiFleetData fd;
    AiFleetEnv env;
    env.num_stars = stars;
    AiFleets fleets(ai, ms, r.movement, r.leaders, fd, env);
    fleets.data_tables();
    // owner 0 first, then owner 1 by star
    REQUIRE(fd.ship_list_count == 3);
    CHECK(s16_at(fd.ship_list, 0) == 2);
    CHECK(s16_at(fd.ship_list, 2) == 0);
    CHECK(s16_at(fd.ship_list, 4) == 1);
    CHECK(s16_at(fd.fleet, 0x92 * 0 + 2 * stars) == 0);  // "elsewhere" of empire 0
    CHECK(s16_at(fd.fleet, 0x92 * 1 + 0) == 1);
    CHECK(s16_at(fd.fleet, 0x92 * 1 + 4) == 2);
    CHECK(s16_at(fd.fleet, 0x92 * 1 + 2) == -1);
    // ships without a hiding special are seen at their star (the ship on its way at its destination)
    CHECK(fd.visible[0 * 8 + 1] == 1);
    CHECK(fd.visible[2 * 8 + 1] == 1);
    CHECK(fd.visible[1 * 8 + 0] == 1);
    CHECK(fd.visible[1 * 8 + 1] == 0);
    // the ship on its way: turns left to its destination
    CHECK(fd.ship_turns[2 * 0x48 + 1] == 2);
    CHECK(fd.ship_turns[2 * 0x48 + 0] == 0xFF);
    CHECK(fd.ship_turns2[0] == 0xFF);
    CHECK(fd.stop_cache[0] == 0xFF);
    // no ranges (no colonies): no travel turns, no reach
    CHECK(fd.turns[0] == 0xFF);
    CHECK(u16_at(fd.reach, 0) == 0);

    // A campaign holds the second warship: it takes no order, but everybody counts it at its star, now and later.
    const auto at_star_2 = [&](int turn) { return u16_at(fd.reach, 4 * fd.rows.foe_turn(2, 1, 0, turn)); };
    ai.strengths().assign(fd.rows.at(s.num_ships, 0), 7);  // every ship as strong as that against everybody
    s.ships.set_mark(1, ship_mark(0, true));
    fleets.data_tables();
    CHECK(fd.ship_list_count == 2);
    CHECK(at_star_2(0) == 7);
    CHECK(at_star_2(9) == 7);
}

TEST_CASE("ai fleet data: a colony worth more than 32,767 is not below zero (#2031)", "[ai][fleets][fixes]") {
    const Rules r = classic_rules();
    const EconomyRules er = test::classic_economy_rules();
    constexpr int kWorth = 0x9000;
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        AiRules ar = test::classic_ai_rules();
        ar.fix_strong_ships = fix;
        EconomyState s;
        test::init_base(s);
        s.num_players = 2;
        s.players.w8(1, 0x28, 3);
        const int stars = 1;
        s.stars.w16(0, 0xF, 100);
        s.stars.w16(0, 0x11, 100);
        s.stars.w8(0, 0x29, 0xFF);  // no wormhole
        for (int j = 0; j < 5; ++j) {
            s.stars.w16(0, 0x4A + 2 * j, 0xFFFF);
        }
        s.stars.w16(0, 0x4A, 0);
        s.stars.w8(0, 0x38, 0x02);
        s.planets.w16(0, 0, 0);
        s.planets.w8(0, 2, 0);
        s.planets.w8(0, 4, 3);
        s.num_colonies = 1;
        s.colonies.w8(0, 0, 1);
        s.colonies.w16(0, 2, 0);
        s.colonies.w8(0, 0x0A, 8);
        Ai ai(s, er, ar);
        ai.set_num_stars(stars);
        ai.set_num_planets(1);
        ai.data_pass(stars, r.movement.black_hole_radius);
        ai.data().planet_base_worth[static_cast<std::size_t>(ai.data().planet_slots)] = kWorth;  // empire 1, planet 0
        MovementState ms;
        AiFleetData fd;
        AiFleetEnv around;
        around.num_stars = stars;
        around.num_planets = 1;
        AiFleets fleets(ai, ms, r.movement, r.leaders, fd, around);
        fleets.data_tables();
        const std::size_t at = 4 * fd.rows.at(0, 1);
        const auto value = static_cast<std::uint32_t>(u16_at(fd.star_value, at)) |
                           (static_cast<std::uint32_t>(u16_at(fd.star_value, at + 2)) << 16);
        CHECK(value == (fix ? std::uint32_t{kWorth} : static_cast<std::uint32_t>(kWorth - 0x10000)));
    }
}

TEST_CASE("ai fleet data: the threat of a star does not begin again at 0 (#1735)", "[ai][fleets][fixes]") {
    const Rules r = classic_rules();
    const EconomyRules er = test::classic_economy_rules();
    constexpr int kWarships = 200, kStrength = 65535;
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        AiRules ar = test::classic_ai_rules();
        ar.fix_strong_ships = fix;
        EconomyState s;
        test::init_base(s);
        s.num_players = 2;
        s.num_ships = kWarships;
        s.players.w8(0, 0x28, 100);  // empire 0 human, 1 AI
        s.players.w8(1, 0x28, 3);
        s.players.w16(1, 0x324, 20);  // supply range
        const int stars = 3;
        for (int k = 0; k < stars; ++k) {
            s.stars.w16(k, 0xF, 100 + 60 * k);
            s.stars.w16(k, 0x11, 100);
            s.stars.w8(k, 0x29, 0xFF);  // no wormhole
            for (int j = 0; j < 5; ++j) {
                s.stars.w16(k, 0x4A + 2 * j, 0xFFFF);
            }
        }
        // The computer's colony at star 0 and the human's warships there; the human's colony at star 1 gives the
        // ships a range.
        s.players.w16(0, 0x324, 20);
        s.players.w8(0, 0x5A0, 3);  // speed
        s.players.w8(1, 0x5A0, 3);
        s.stars.w16(1, 0x4A, 5);
        s.stars.w8(1, 0x38, 0x01);
        s.planets.w16(5, 0, 1);
        s.planets.w8(5, 2, 1);
        s.planets.w8(5, 4, 3);
        s.stars.w16(0, 0x4A, 0);
        s.stars.w8(0, 0x38, 0x02);
        s.planets.w16(0, 0, 0);
        s.planets.w8(0, 2, 0);
        s.planets.w8(0, 4, 3);
        s.num_colonies = 2;
        s.colonies.w8(1, 0, 0);
        s.colonies.w16(1, 2, 5);
        s.colonies.w8(1, 0x0A, 8);
        s.colonies.w8(0, 0, 1);
        s.colonies.w16(0, 2, 0);
        s.colonies.w8(0, 0x0A, 8);
        for (int i = 0; i < kWarships; ++i) {
            s.ships.w8(i, 0x63, 0);
            s.ships.w8(i, 0x64, 0);
            s.ships.w16(i, 0x65, 0);
        }
        Ai ai(s, er, ar);
        ai.set_num_stars(stars);
        ai.set_num_planets(6);
        ai.data_pass(stars, r.movement.black_hole_radius);
        ai.data().planet_base_worth[static_cast<std::size_t>(ai.data().planet_slots)] = 0x7FFF;  // empire 1, planet 0
        ai.strengths().assign(AiRows{}.at(kWarships, 0), kStrength);
        MovementState ms;
        AiFleetData fd;
        AiFleetEnv around;
        around.num_stars = stars;
        around.num_planets = 6;
        AiFleets fleets(ai, ms, r.movement, r.leaders, fd, around);
        fleets.data_tables();
        const auto u32_of = [](const ByteTable& t, std::size_t at) {
            return static_cast<std::uint64_t>(u16_at(t, at)) | (static_cast<std::uint64_t>(u16_at(t, at + 2)) << 16);
        };
        const std::uint64_t threat = u32_of(fd.reach, 4 * fd.rows.foe_turn(0, 0, 1, 0));
        const std::uint64_t value = u32_of(fd.star_value, 4 * fd.rows.at(0, 1));
        const std::uint64_t product = ((threat + 7) / 8) * ((value + 7) / 8);
        INFO("threat " << threat << ", value " << value);
        REQUIRE(product > 0xFFFFFFFFULL);
        CHECK(u32_of(fd.star_threat, 4 * fd.rows.at(0, 1)) == (fix ? 0xFFFFFFFFULL : product & 0xFFFFFFFFULL));
    }
}

TEST_CASE("ai fleet data: the C++ data pass tables reproduce the model on the player's saves", "[ai][fleets][data]") {
    const std::string cases_path = env_value("OPENMOO2_AI_FLEET_CASES");
    const std::string save_dir = env_value("MOO2_SAVE_DIR");
    if (cases_path.empty() || save_dir.empty()) {
        SKIP("OPENMOO2_AI_FLEET_CASES and MOO2_SAVE_DIR are not set");
    }
    const Rules r = classic_rules();
    const EconomyRules er = test::classic_economy_rules();
    const AiRules ar = test::classic_ai_rules();
    std::ifstream in(cases_path);
    REQUIRE(in.good());
    std::string line;
    int compared = 0;
    std::string name;
    int stars = 0;
    int planets = 0;
    int count = 0;
    std::uint32_t rng = 0;
    std::map<std::string, std::vector<std::uint8_t>> want;
    std::vector<ai_cases::Diff> diffs;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "save") {
            ls >> name;
            want.clear();
            diffs.clear();
        } else if (key == "stars") {
            ls >> stars;
        } else if (key == "planets") {
            ls >> planets;
        } else if (key == "count") {
            ls >> count;
        } else if (key == "rng") {
            ls >> rng;
        } else if (key == "t") {
            std::string table;
            int fill = 0;
            ls >> table >> fill;
            std::vector<std::uint8_t> bytes(0x30000, static_cast<std::uint8_t>(fill));
            std::string run;
            while (ls >> run) {
                const auto colon = run.find(':');
                const auto at = static_cast<std::size_t>(std::stoul(run.substr(0, colon)));
                const auto hex = test::from_hex(run.substr(colon + 1));
                std::copy(hex.begin(), hex.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at));
            }
            want[table] = bytes;
        } else if (key == "d") {
            int table = 0;
            int rec = 0;
            int off = 0;
            int value = 0;
            ls >> table >> rec >> off >> value;
            diffs.push_back({static_cast<std::uint8_t>(table), static_cast<std::uint16_t>(rec),
                             static_cast<std::uint16_t>(off), static_cast<std::uint8_t>(value)});
        } else if (key == "end") {
            INFO(name);
            const auto saved = save::read_save_file(fs::path(save_dir) / name);
            REQUIRE(saved.has_value());
            auto loaded = save::to_economy_state(*saved, name);
            REQUIRE(loaded.has_value());
            std::ifstream raw_in(fs::path(save_dir) / name, std::ios::binary);
            const std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(raw_in)),
                                                std::istreambuf_iterator<char>());
            REQUIRE(raw.size() == 208000);
            const EconomyState start = *loaded;
            EconomyState s = start;
            AiDesignEnv denv;
            denv.design = &r.design;
            denv.crew = &r.combat.crew;
            denv.tactical_off = raw[0x106];
            Ai ai(s, er, ar);
            ai.set_design_env(&denv);
            ai.set_num_planets(planets);
            ai.set_num_stars(stars);
            ai.data_pass(stars, r.movement.black_hole_radius);
            ai.strengths() = ai.strength_pass();
            MovementState ms;
            AiFleetData fd;
            AiFleetEnv env;
            env.num_stars = stars;
            env.num_planets = planets;
            env.difficulty = s.difficulty;
            env.design = &r.design;
            env.combat = &r.combat;
            env.research = &r.research;
            AiFleets fleets(ai, ms, r.movement, r.leaders, fd, env);
            fleets.data_tables();
            CHECK(fd.ship_list_count == count);
            const std::map<std::string, const ByteTable*> got = {{"strength_neb", &fd.strength_neb},
                                                                 {"bomb", &fd.bomb},
                                                                 {"colony_worth", &fd.colony_worth},
                                                                 {"star_value", &fd.star_value},
                                                                 {"star_threat", &fd.star_threat},
                                                                 {"turns", &fd.turns},
                                                                 {"stop_cache", &fd.stop_cache},
                                                                 {"ship_turns", &fd.ship_turns},
                                                                 {"ship_turns2", &fd.ship_turns2},
                                                                 {"reach", &fd.reach},
                                                                 {"at_star", &fd.at_star},
                                                                 {"visible", &fd.visible},
                                                                 {"ship_list", &fd.ship_list},
                                                                 {"fleet", &fd.fleet},
                                                                 {"tech", &fd.tech},
                                                                 {"refit_list", &fd.refit_list},
                                                                 {"refit_gain", &fd.refit_gain}};
            for (const auto& [table, mine] : got) {
                const auto it = want.find(table);
                REQUIRE(it != want.end());
                std::size_t first = mine->size();
                for (std::size_t i = 0; i < mine->size(); ++i) {
                    if ((*mine)[i] != it->second[i]) {
                        first = i;
                        break;
                    }
                }
                std::ostringstream around;
                for (std::size_t i = first < 8 ? 0 : first - 8; i < first + 24 && i < mine->size(); ++i) {
                    around << ' ' << static_cast<int>((*mine)[i]) << '/' << static_cast<int>(it->second[i]);
                }
                INFO(table << " first difference at " << first << " (got/model from " << (first < 8 ? 0 : first - 8)
                           << "):" << around.str());
                CHECK(first == mine->size());
            }
            ai_cases::Stage stage{diffs, rng, {}, ""};
            CHECK(test::count_table_mismatches(start, s, stage, name + " fleet data") == 0);
            CHECK(s.rng.seed() == rng);
            ++compared;
        }
    }
    REQUIRE(compared > 0);
    std::cout << "ai fleet data parity: " << compared << " saves compared\n";
}
