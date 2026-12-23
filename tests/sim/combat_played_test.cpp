// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test (issue #120): auto-resolve battles that were played in the running original (headless, the
// records, round globals and random state captured before and after the round loop) are replayed by the C++ port,
// which must end with the same result, random state and record bytes. The case files hold data of the owner's game:
// they are made by original/tools/combat_battle_cases.py, stay under local/ and are never committed. The test runs only
// when OPENMOO2_COMBAT_BATTLES names the folder with the *.case files; otherwise it is skipped (CI never has one).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "combat_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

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

// Writes a hex string into the start of a table.
void load_hex(std::vector<std::uint8_t>& bytes, const std::string& hex) {
    REQUIRE(hex.size() / 2 <= bytes.size());
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        bytes[i / 2] = static_cast<std::uint8_t>(hex_digit(hex[i]) * 16 + hex_digit(hex[i + 1]));
    }
}

// Replays one battle; returns "" when it matches the original, else the first difference.
std::string replay(const std::map<std::string, std::string>& kv, const CombatRules& rules, std::uint32_t seed_delta) {
    const auto num = [&kv](const char* key) { return std::stoll(kv.at(key)); };
    CombatState s(12, 1, 8, 1);
    load_hex(s.q.bytes(), kv.at("q1"));
    load_hex(s.players.bytes(), kv.at("players"));
    s.count = static_cast<int>(num("count"));
    s.attacker_count = static_cast<int>(num("acount"));
    s.turn = static_cast<int>(num("turn"));
    s.attacker_player = static_cast<int>(num("att"));
    s.defender_player = static_cast<int>(num("def"));
    s.colony_flags = static_cast<int>(num("cflags"));
    s.colony_slot = static_cast<int>(num("cslot"));
    s.rng.set_seed(static_cast<std::uint32_t>(num("rng0")) + seed_delta);
    Combat c(s, rules);
    const int result = s16(c.q_rounds(rules.weapon(38).dmax));
    std::string err;
    if (result != num("result")) {
        err += " result " + std::to_string(result) + " want " + kv.at("result");
    }
    if (s.rng.seed() != static_cast<std::uint32_t>(num("rng1"))) {
        err += " rng " + std::to_string(s.rng.seed()) + " want " + kv.at("rng1");
    }
    std::vector<std::uint8_t> want(s.q.bytes().size(), 0);
    load_hex(want, kv.at("q2"));
    for (std::size_t i = 0; i < static_cast<std::size_t>(s.count) * kAutoShipRecord; ++i) {
        if (s.q.bytes()[i] != want[i]) {
            err += " record " + std::to_string(i / kAutoShipRecord) + " offset " + std::to_string(i % kAutoShipRecord);
            break;
        }
    }
    if (c.faults() != 0) {
        err += " faults " + std::to_string(c.faults());
    }
    return err;
}
}  // namespace

TEST_CASE("combat: played auto-resolve battles of the original are reproduced (needs OPENMOO2_COMBAT_BATTLES)",
          "[combat][data]") {
    const std::string dir = env_value("OPENMOO2_COMBAT_BATTLES");
    if (dir.empty()) {
        SKIP("OPENMOO2_COMBAT_BATTLES is not set");
    }
    const CombatRules rules = classic_combat_rules();
    int battles = 0;
    int seed_changed_fails = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".case") {
            continue;
        }
        std::ifstream in(entry.path());
        REQUIRE(in.good());
        std::map<std::string, std::string> kv;
        for (std::string line; std::getline(in, line);) {
            const auto eq = line.find('=');
            if (eq != std::string::npos) {
                kv[line.substr(0, eq)] = line.substr(eq + 1);
            }
        }
        const std::string err = replay(kv, rules, 0);
        INFO(entry.path().filename().string() << err);
        CHECK(err.empty());
        // negative control: another random start state must not give the same battle
        if (!replay(kv, rules, 1).empty()) {
            ++seed_changed_fails;
        }
        ++battles;
    }
    REQUIRE(battles > 0);
    CHECK(seed_changed_fails > 0);
}
