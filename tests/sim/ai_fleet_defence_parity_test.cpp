// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the C++ defence moves (#192) with the model original/tools/ai_fleet_defence.py, which equals
// the original (routine oracle). Runs only when OPENMOO2_FLEET_DEFENCE_CASES names a cases.txt written by
// `oracle/check_ai_fleet_defence.py --write-cases DIR` (the save images of the cases lie next to it). Neither is in the
// repository; the test runs on the owner's PC only.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/combat_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
namespace fs = std::filesystem;

namespace {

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

// One case: empire, settings, save image and the model's result.
struct DefenceCase {
    std::string name;
    int p = 0;
    int tactical = 0;
    int stars = 0;
    int list_count = 0;
    std::vector<std::uint8_t> stale, marks;
    std::map<std::string, std::vector<std::uint8_t>> tables, want;
    std::uint64_t hash_turns2 = 0;
    std::uint64_t hash_cache = 0;
};

// Parses the case file.
std::vector<DefenceCase> read_cases(const fs::path& path) {
    std::ifstream in(path);
    std::vector<DefenceCase> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "case") {
            out.emplace_back();
            auto& c = out.back();
            ls >> c.name >> c.p >> c.tactical >> c.stars >> c.list_count;
        } else if (out.empty()) {
            continue;
        } else if (key == "stale" || key == "marks") {
            std::string h;
            ls >> h;
            (key == "stale" ? out.back().stale : out.back().marks) = test::from_hex(h);
        } else if (key == "t" || key == "want") {
            std::string name;
            std::string h;
            ls >> name;
            if (name == "hashes") {
                ls >> out.back().hash_turns2 >> out.back().hash_cache;
                continue;
            }
            ls >> h;
            (key == "t" ? out.back().tables : out.back().want)[name] = test::from_hex(h);
        }
    }
    return out;
}

// FNV-1a hash, to compare a table with the hash of the case file.
std::uint64_t fnv64(const std::vector<std::uint8_t>& b) {
    std::uint64_t h = 0xCBF29CE484222325ULL;
    for (const std::uint8_t x : b) {
        h = (h ^ x) * 0x100000001B3ULL;
    }
    return h;
}

// Fills a fixed array from the case's bytes.
template <typename A>
void copy_into(A& dst, const std::vector<std::uint8_t>& src) {
    REQUIRE(src.size() >= dst.size());
    std::copy(src.begin(), src.begin() + static_cast<std::ptrdiff_t>(dst.size()), dst.begin());
}

}  // namespace

TEST_CASE("defence: the C++ port reproduces the model on the player's saves", "[ai][fleets][data]") {
    const std::string cases_path = env_value("OPENMOO2_FLEET_DEFENCE_CASES");
    if (cases_path.empty()) {
        SKIP("OPENMOO2_FLEET_DEFENCE_CASES is not set");
    }
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto design = DesignRules::from_rule_file(*file);
    const auto combat = CombatRules::from_rule_file(*file);
    const auto movement_rules = MovementRules::from_rule_file(*file);
    const auto leader_rules = LeaderRules::from_rule_file(*file);
    REQUIRE((design && combat && movement_rules && leader_rules));
    const EconomyRules er = test::classic_economy_rules();
    const AiRules rules = test::classic_ai_rules();
    const auto cases = read_cases(cases_path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    for (const auto& c : cases) {
        INFO(c.name << " empire " << c.p);
        const auto saved = save::read_save_file(fs::path(cases_path).parent_path() / c.name);
        REQUIRE(saved.has_value());
        auto loaded = save::to_economy_state(*saved, c.name);
        REQUIRE(loaded.has_value());
        EconomyState s = *loaded;
        Ai ai(s, er, rules);
        AiDesignEnv denv;
        denv.design = &*design;
        denv.crew = &combat->crew;
        denv.tactical_off = c.tactical;
        ai.set_design_env(&denv);
        ai.set_num_stars(c.stars);
        AiData& d = ai.data();
        copy_into(d.enroute, c.tables.at("enroute"));
        copy_into(d.range, c.tables.at("range"));
        copy_into(d.range_ext, c.tables.at("range_ext"));
        copy_into(d.empire, c.tables.at("info"));
        const auto& sb = c.tables.at("strength");
        ai.strengths().assign(sb.size() / 2, 0);
        for (std::size_t i = 0; i + 1 < sb.size(); i += 2) {
            ai.strengths()[i / 2] = static_cast<std::uint16_t>(sb[i] | (sb[i + 1] << 8));
        }
        AiFleetData fd;
        fd.turns = c.tables.at("turns");
        fd.stop_cache = c.tables.at("stop_cache");
        fd.ship_turns = c.tables.at("ship_turns");
        fd.ship_turns2 = c.tables.at("ship_turns2");
        fd.reach = c.tables.at("reach");
        fd.at_star = c.tables.at("at_star");
        fd.visible = c.tables.at("visible");
        fd.ship_list = c.tables.at("ship_list");
        fd.fleet = c.tables.at("fleet");
        fd.strength_neb = c.tables.at("strength_neb");
        fd.ship_list_count = c.list_count;
        AiFleetEnv fenv;
        fenv.num_stars = c.stars;
        MovementState ms;
        AiFleets fleets(ai, ms, *movement_rules, *leader_rules, fd, fenv);
        fleets.set_empire(c.p);
        std::array<std::uint8_t, 72> stale{};
        copy_into(stale, c.stale);
        fleets.set_defence_stale_bytes(stale);
        copy_into(fleets.star_marks(), c.marks);
        fleets.defence();
        const auto& want_ships = c.want.at("ships");
        const std::vector<std::uint8_t> got_ships(
            s.ships.bytes().begin(), s.ships.bytes().begin() + static_cast<std::ptrdiff_t>(want_ships.size()));
        CHECK(got_ships == want_ships);
        CHECK(fd.fleet == c.want.at("fleet"));
        CHECK(std::vector<std::uint8_t>(fleets.star_marks().begin(), fleets.star_marks().end()) == c.want.at("marks"));
        CHECK(fnv64(fd.ship_turns2) == c.hash_turns2);
        CHECK(fnv64(fd.stop_cache) == c.hash_cache);
        ++compared;
    }
    std::cout << "fleet defence parity: " << compared << " cases compared\n";
}
