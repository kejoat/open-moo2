// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet planner's colony ship and attack parts (docs/re/ai-fleet-planner.md sections 3 and 4): unit cases with
// invented values, and a data-gated comparison with the models original/tools/ai_fleet_colony.py / ai_fleet_attack.py
// on case files written by original/tools/ai_fleet_cases.py (OPENMOO2_FLEET_CASES; never in the repository).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/combat_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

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

// The classic rule tables the fleet planner needs besides the AI's own.
struct Rules {
    EconomyRules economy = test::classic_economy_rules();
    AiRules ai = test::classic_ai_rules();
    DesignRules design{};
    RuleMatrix<5, 4> crew{};
    MovementRules movement{};
    LeaderRules leaders{};
    Rules() {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto d = DesignRules::from_rule_file(*file);
        const auto c = CombatRules::from_rule_file(*file);
        const auto m = MovementRules::from_rule_file(*file);
        const auto l = LeaderRules::from_rule_file(*file);
        REQUIRE((d && c && m && l));
        design = *d;
        crew = c->crew;
        movement = *m;
        leaders = *l;
    }
};

const Rules& rules() {
    static const Rules r;
    return r;
}

// One planner world: the economy tables, the AI with its design environment, the movement shell, the data tables.
struct World {
    EconomyState s{};
    AiDesignEnv design_env{};
    Ai ai;
    MovementState ms{};
    AiFleetData fd{};
    AiFleetEnv env{};
    explicit World(int tactical_off) : ai(s, rules().economy, rules().ai) {
        test::init_base(s);
        design_env.design = &rules().design;
        design_env.crew = &rules().crew;
        design_env.tactical_off = tactical_off;
        ai.set_design_env(&design_env);
    }
    AiFleets fleets() { return {ai, ms, rules().movement, rules().leaders, fd, env}; }
};

}  // namespace

TEST_CASE("ai fleets: the colonisable list is sorted by worth and drops the planets of outpost bases", "[ai][fleets]") {
    World w(1);
    auto& s = w.s;
    s.num_players = 2;
    s.num_colonies = 1;
    const int p = 1;
    w.ai.set_num_planets(4);
    for (int k = 0; k < 4; ++k) {
        s.planets.w16(k, 0, -1);
        s.planets.w8(k, 2, k);  // planet k at star k
        s.planets.w8(k, 4, 3);
        w.ai.data().range_ext[static_cast<std::size_t>(k)] = 1 << p;
        w.ai.data().planet_worth[static_cast<std::size_t>(p * kAiPlanetSlots + k)] =
            static_cast<std::uint16_t>(10 * (4 - k));
    }
    w.ai.data().range_ext[3] = 0;  // planet 3 is outside the extended range
    auto list = w.ai.free_planets(p);
    REQUIRE(list.size() == 3);
    CHECK(list.back().planet == 0);  // the best last
    CHECK(list.front().worth == 20);
    // an outpost base (queue head 0x0B) at the star of planet 1 claims it; one at star 3 finds no free planet there
    s.colonies.w8(0, 0, p);
    s.colonies.w16(0, 2, 1);
    s.colonies.w16(0, 0x115, 0x0B);
    w.ai.drop_claimed_planets(p, list);
    CHECK(list.size() == 2);
    s.colonies.w16(0, 2, 3);
    s.colonies.w16(0, 0x115, 0x0B);
    w.ai.drop_claimed_planets(p, list);
    CHECK(list.size() == 2);
    CHECK(s.colonies.u16(0, 0x115) == 0xFFFE);
}

TEST_CASE("ai fleets: the ground defences with Tactical Combat off are the fixed values", "[ai][fleets]") {
    World w(1);
    auto& s = w.s;
    s.num_players = 2;
    s.num_colonies = 1;
    s.colonies.w8(0, 0, 0);
    CHECK(w.ai.planet_defence(0, 1) == 0);
    CHECK(w.ai.orbital_base(0, 1) == 0);
    for (const int b : {26, 27, 42, 47}) {
        s.colonies.w8(0, 0x136 + b, 1);
    }
    CHECK(w.ai.planet_defence(0, 1) == 90 + 120 + 200 + 120);
}

TEST_CASE("ai fleets: no colony ships and no fleets change nothing", "[ai][fleets]") {
    World w(1);
    auto& s = w.s;
    s.num_players = 2;
    w.env.num_stars = 4;
    std::fill(w.fd.fleet.begin(), w.fd.fleet.end(), std::uint8_t{0xFF});
    const EconomyState before = s;
    AiFleets f = w.fleets();
    f.set_empire(1);
    f.colony_ships();
    f.attack_fleets(1, 2);
    CHECK(s.ships.bytes() == before.ships.bytes());
    CHECK(s.rng.seed() == before.rng.seed());
}

namespace {

// One case of the case file: stage, inputs, expected generator state and the changed bytes.
struct FleetCase {
    std::string stage;
    int p = 0, difficulty = 0, tactical_off = 0, kind = 0, x = 0, star = 0;
    std::uint32_t seed = 0, rng_out = 0;
    int ships = 0, colonies = 0, players = 0, stars = 0, planets = 0, list_count = 0, list_out = 0;
    std::map<std::string, std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>>> before, data, after;
};

// Offset and bytes pairs up to the end of the line.
std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>> read_spans(std::istringstream& ls) {
    std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>> out;
    std::string tok;
    while (ls >> tok) {
        if (tok == "-") {
            break;
        }
        const auto colon = tok.find(':');
        out.emplace_back(std::stoul(tok.substr(0, colon)), test::from_hex(tok.substr(colon + 1)));
    }
    return out;
}

// Parses the case file.
std::vector<FleetCase> read_fleet_cases(const std::string& path) {
    std::ifstream in(path);
    std::vector<FleetCase> out;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "case") {
            out.emplace_back();
            auto& c = out.back();
            ls >> c.stage >> c.p >> c.difficulty >> c.tactical_off >> c.seed >> c.kind >> c.x >> c.star;
        } else if (out.empty()) {
            continue;
        } else if (key == "counts") {
            auto& c = out.back();
            ls >> c.ships >> c.colonies >> c.players >> c.stars >> c.planets >> c.list_count;
        } else if (key == "t" || key == "d" || key == "x") {
            std::string name;
            ls >> name;
            auto& m = key == "t" ? out.back().before : key == "d" ? out.back().data : out.back().after;
            m[name] = read_spans(ls);
        } else if (key == "out") {
            ls >> out.back().rng_out >> out.back().list_out;
        }
    }
    return out;
}

// Zeroes a table and writes the spans into it.
template <class Table>
void fill(Table& t, const std::vector<std::pair<std::size_t, std::vector<std::uint8_t>>>& spans) {
    std::fill(t.begin(), t.end(), std::uint8_t{0});
    for (const auto& [off, bytes] : spans) {
        for (std::size_t i = 0; i < bytes.size() && off + i < t.size(); ++i) {
            t[off + i] = bytes[i];
        }
    }
}

// The state's table with the case file's name.
RecordTable& table(EconomyState& s, const std::string& name) {
    return name == "colony"   ? s.colonies
           : name == "planet" ? s.planets
           : name == "star"   ? s.stars
           : name == "leader" ? s.leaders
           : name == "player" ? s.players
                              : s.ships;
}

}  // namespace

TEST_CASE("ai fleets: the C++ colony ship and attack parts reproduce the models", "[ai][fleets][data]") {
    const std::string path = env_value("OPENMOO2_FLEET_CASES");
    if (path.empty()) {
        SKIP("OPENMOO2_FLEET_CASES is not set");
    }
    const auto cases = read_fleet_cases(path);
    REQUIRE_FALSE(cases.empty());
    int compared = 0;
    int failed = 0;
    for (const auto& c : cases) {
        World w(c.tactical_off);
        auto& s = w.s;
        for (const char* name : {"colony", "planet", "star", "leader", "player", "ship"}) {
            fill(table(s, name).bytes(), c.before.at(name));
        }
        s.num_ships = c.ships;
        s.num_colonies = c.colonies;
        s.num_players = c.players;
        s.rng.set_seed(c.seed);
        w.ai.set_num_planets(c.planets);
        w.ai.set_num_stars(c.stars);
        AiData& d = w.ai.data();
        const auto into = [&c](auto& arr, const char* name) {
            std::vector<std::uint8_t> t(arr.size());
            fill(t, c.data.at(name));
            std::copy(t.begin(), t.end(), arr.begin());
        };
        into(d.range, "range");
        into(d.range_ext, "range_ext");
        into(d.star, "star_info");
        into(d.empire, "info");
        std::vector<std::uint8_t> raw(8000);
        fill(raw, c.data.at("worth"));
        for (std::size_t i = 0; i < d.planet_worth.size(); ++i) {
            d.planet_worth[i] = static_cast<std::uint16_t>(raw[2 * i] | raw[2 * i + 1] << 8);
        }
        fill(raw, c.data.at("strength"));
        auto& str = w.ai.strengths();
        str.assign(static_cast<std::size_t>(c.ships) * 8, 0);
        for (std::size_t i = 0; i < str.size(); ++i) {
            str[i] = static_cast<std::uint16_t>(raw[2 * i] | raw[2 * i + 1] << 8);
        }
        fill(w.fd.strength_neb, c.data.at("strength_neb"));
        fill(w.fd.bomb, c.data.at("bomb"));
        fill(w.fd.reach, c.data.at("reach"));
        fill(w.fd.ship_list, c.data.at("ship_list"));
        fill(w.fd.fleet, c.data.at("fleet"));
        fill(w.fd.base_worth, c.data.at("base_worth"));
        w.fd.ship_list_count = c.list_count;
        w.env.difficulty = c.difficulty;
        w.env.num_planets = c.planets;
        w.env.num_stars = c.stars;
        AiFleets f = w.fleets();
        f.set_empire(c.p);
        std::vector<std::uint8_t> mons(72);
        fill(mons, c.data.at("monsters"));
        std::copy(mons.begin(), mons.end(), f.monster_at().begin());
        std::array<std::uint8_t, 10> target{};
        std::vector<std::uint8_t> tv(10);
        fill(tv, c.data.at("target"));
        std::copy(tv.begin(), tv.end(), target.begin());
        if (c.stage == "dispatch") {
            f.colonisable_planets();
            f.drop_assigned_planets();
            f.colony_ships();
        } else if (c.stage == "attack") {
            f.attack_fleets(c.kind, c.x);
        } else {
            f.attack_from(c.star, &target, c.kind, c.x);
        }
        std::vector<std::string> errs;
        for (const char* name : {"colony", "planet", "star", "leader", "player", "ship"}) {
            const std::string key(name);
            const auto& got = table(s, key).bytes();
            std::vector<std::uint8_t> want(got.size());
            fill(want, c.after.at(name));
            if (got != want) {
                const auto i =
                    static_cast<std::size_t>(std::mismatch(got.begin(), got.end(), want.begin()).first - got.begin());
                errs.push_back(std::string(name) + " byte " + std::to_string(i) + ": got " + std::to_string(got[i]) +
                               " want " + std::to_string(want[i]));
            }
        }
        std::vector<std::uint8_t> want_fleet(w.fd.fleet.size());
        fill(want_fleet, c.after.at("fleet"));
        if (want_fleet != w.fd.fleet.values()) {
            errs.emplace_back("fleet index");
        }
        std::vector<std::uint8_t> want_marks(720);
        fill(want_marks, c.after.at("marks"));
        if (!std::equal(want_marks.begin(), want_marks.end(), f.star_marks().begin())) {
            errs.emplace_back("star marks");
        }
        if (c.stage == "target") {
            fill(tv, c.after.at("target"));
            if (!std::equal(tv.begin(), tv.end(), target.begin())) {
                errs.emplace_back("target structure");
            }
        }
        if (s.rng.seed() != c.rng_out) {
            errs.push_back("generator " + std::to_string(s.rng.seed()) + " want " + std::to_string(c.rng_out));
        }
        if (c.stage == "dispatch" && static_cast<int>(f.colonisable().size()) != c.list_out) {
            errs.emplace_back("list count");
        }
        if (!errs.empty()) {
            ++failed;
            std::string all;
            for (const auto& e : errs) {
                all += e + "; ";
            }
            UNSCOPED_INFO("case " << compared << " stage " << c.stage << " empire " << c.p << ": " << all);
        }
        ++compared;
    }
    std::cout << "ai fleets parity: " << compared << " cases, " << failed << " mismatching\n";
    CHECK(failed == 0);
}
