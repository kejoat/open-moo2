// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test (issue #187): battles captured from the running original (and variants of them with the
// ships moved, specials and marines handed out) are played by the C++ port with AUTO for both sides and must end like
// the original's own code played them (oracle/tactical_ref.py): same result, rounds, random state, records, grid and
// globals. The case files hold the player's game data: they are made by original/tools/tactical_cases.py, stay under
// local/ and are never committed. The test runs only when OPENMOO2_TACTICAL_BATTLES names the folder with the *.case
// files; otherwise it is skipped (CI never has one). OPENMOO2_TACTICAL_DRAWS=FILE writes the random draws of the last
// case played ("n state-after" per line), to be compared with the original's draws (tactical_ref.py).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"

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

// A case: start and end state and the result of the original's code.
struct Case {
    std::string start;
    std::string end;
    int result = 0;
    int rounds = 0;
};

// Parses one case file.
Case read_case(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    Case c;
    bool in_end = false;
    for (std::string line; std::getline(in, line);) {
        if (line == "=== end") {
            in_end = true;
        } else if (line.rfind("expect result ", 0) == 0) {
            c.result = std::stoi(line.substr(14));
        } else if (line.rfind("expect rounds ", 0) == 0) {
            c.rounds = std::stoi(line.substr(14));
        } else {
            (in_end ? c.end : c.start) += line + "\n";
        }
    }
    return c;
}

// Plays one case; "" when it ends like the original, else the first difference.
std::string replay(const Case& c, const CombatRules& rules, const TacticalRules& tactical, std::uint32_t seed_delta) {
    auto start = parse_tactical_state(c.start);
    auto end = parse_tactical_state(c.end);
    if (!start || !end) {
        return "parse: " + (start ? end.error() : start.error());
    }
    start->state.combat.rng.set_seed(start->state.combat.rng.seed() + seed_delta);
    std::vector<Draw> draws;
    const std::string draw_file = seed_delta == 0 ? env_value("OPENMOO2_TACTICAL_DRAWS") : std::string{};
    if (!draw_file.empty()) {
        start->state.combat.rng.set_log(&draws);
    }
    TacticalBattle b(start->state, rules, tactical, start->pictures, {});
    const auto out = b.play(100);
    if (!draw_file.empty()) {
        std::ofstream log(draw_file);
        for (const Draw& d : draws) {
            log << d.n << ' ' << d.state << '\n';
        }
        start->state.combat.rng.set_log(nullptr);
    }
    std::string err;
    if (!b.unsupported().empty()) {
        err += " unsupported: " + b.unsupported();
    }
    if (out.result != c.result || out.rounds != c.rounds) {
        err += " result " + std::to_string(out.result) + " after " + std::to_string(out.rounds) + " rounds, want " +
               std::to_string(c.result) + " after " + std::to_string(c.rounds);
    }
    const std::string diff = compare_tactical_states(start->state, end->state);
    if (!diff.empty()) {
        err += " " + diff;
    }
    if (b.faults() != 0) {
        err += " faults " + std::to_string(b.faults());
    }
    return err;
}

// With both fixes (Q8, Q9) the battle must play without an unmodelled path and end the same with the effects on and
// off and at both speeds of the animations; "" when it does, else the difference.
std::string fixed_replay(const Case& c, const CombatRules& rules, const TacticalRules& tactical) {
    auto on = parse_tactical_state(c.start);
    auto off = parse_tactical_state(c.start);
    if (!on || !off) {
        return "parse";
    }
    off->state.effects = 0;
    const TacticalOptions fixes{true, true};
    TacticalBattle a(on->state, rules, tactical, on->pictures, fixes);
    TacticalBattle b(off->state, rules, tactical, on->pictures, fixes);
    const auto ra = a.play(100);
    const auto rb = b.play(100);
    if (!a.unsupported().empty() || !b.unsupported().empty() || a.faults() != 0 || b.faults() != 0) {
        return "unsupported or faults: " + a.unsupported() + b.unsupported();
    }
    if (ra.result != rb.result || ra.rounds != rb.rounds ||
        on->state.combat.rng.seed() != off->state.combat.rng.seed() ||
        on->state.combat.ships.bytes() != off->state.combat.ships.bytes()) {
        return "the effects setting changes the battle";
    }
    // Nor does the speed of the animations (#744).
    auto speed = parse_tactical_state(c.start);
    speed->state.super_fast = 1 - speed->state.super_fast;
    TacticalBattle d(speed->state, rules, tactical, speed->pictures, fixes);
    const auto rd = d.play(100);
    if (ra.result != rd.result || ra.rounds != rd.rounds ||
        on->state.combat.rng.seed() != speed->state.combat.rng.seed() ||
        on->state.combat.ships.bytes() != speed->state.combat.ships.bytes()) {
        return "the speed setting changes the battle";
    }
    return {};
}
}  // namespace

TEST_CASE("tactical: played battles of the original are reproduced (needs OPENMOO2_TACTICAL_BATTLES)",
          "[tactical][data]") {
    const std::string dir = env_value("OPENMOO2_TACTICAL_BATTLES");
    if (dir.empty()) {
        SKIP("OPENMOO2_TACTICAL_BATTLES is not set");
    }
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = CombatRules::from_rule_file(*file);
    const auto tactical = TacticalRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    REQUIRE(tactical.has_value());
    int battles = 0;
    int seed_changed_fails = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".case") {
            continue;
        }
        const Case c = read_case(entry.path());
        const std::string err = replay(c, *rules, *tactical, 0);
        INFO(entry.path().filename().string() << err);
        CHECK(err.empty());
        const std::string fixed = fixed_replay(c, *rules, *tactical);
        INFO(fixed);
        CHECK(fixed.empty());
        // negative control: another random start state must not give the same battle
        if (!replay(c, *rules, *tactical, 1).empty()) {
            ++seed_changed_fails;
        }
        ++battles;
    }
    REQUIRE(battles > 0);
    CHECK(seed_changed_fails > 0);
}
