// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared by the AI planner tests: the classic rules from data/rules, the world of a generated case, the injected data
// pass tables and the comparison of a stage with the model's result (tests/sim/ai_cases.inc,
// original/tools/ai_unit_cases.py).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "ai_cases.inc"
#include "economy_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai.hpp"

namespace openmoo2::sim::test {

// The black hole radius for the data pass (movement.black_hole_radius); only stars from number 72 on need it.
inline constexpr int kLaneRadius = 45;

inline AiRules classic_ai_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = AiRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// The economy state of one generated case: sparse bytes written over empty tables.
inline EconomyState make_ai_state(const ai_cases::Case& c) {
    EconomyState s;
    init_base(s);
    s.num_players = c.players;
    s.num_colonies = c.colonies;
    s.num_ships = c.ships;
    s.difficulty = c.difficulty;
    for (const auto& w : c.writes) {
        RecordTable& t = table_of(s, w.table);
        if (w.size == 1) {
            t.w8(w.rec, w.off, w.value);
        } else if (w.size == 2) {
            t.w16(w.rec, w.off, w.value);
        } else {
            t.w32(w.rec, w.off, w.value);
        }
    }
    s.rng.set_seed(c.seed);
    return s;
}

// Value of one lower case hex digit.
inline int hex_nibble(char ch) {
    return ch <= '9' ? ch - '0' : ch - 'a' + 10;
}

// Bytes from a hex string.
inline std::vector<std::uint8_t> from_hex(const std::string& h) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(hex_nibble(h[i]) * 16 + hex_nibble(h[i + 1])));
    }
    return out;
}

// The data pass tables of the case's "inject" stage (colony records, then star records).
inline void inject_data(AiData& d, const ai_cases::Case& c) {
    const auto bytes = from_hex(c.inject.hex);
    const std::size_t colony_bytes = static_cast<std::size_t>(c.colonies) * kAiColonyInfo;
    for (std::size_t i = 0; i < colony_bytes && i < bytes.size(); ++i) {
        d.colony[i] = bytes[i];
    }
    for (std::size_t i = 0; colony_bytes + i < bytes.size(); ++i) {
        d.star[i] = bytes[colony_bytes + i];
    }
}

// Number of bytes of any table that differ from `start` + the stage's changed bytes (the first few are reported).
inline int count_table_mismatches(const EconomyState& start, EconomyState& got, const ai_cases::Stage& stage,
                                  const std::string& tag, bool report = true) {
    int bad = 0;
    for (const int id : {0, 1, 2, 4, 6}) {
        EconomyState& s0 = const_cast<EconomyState&>(start);  // NOLINT: read only
        auto want = table_of(s0, id).bytes();
        const RecordTable& have = table_of(got, id);
        const int size = have.record_size();
        for (const auto& d : stage.diffs) {
            if (d.table == id) {
                want[static_cast<std::size_t>(d.rec) * static_cast<std::size_t>(size) + d.off] = d.value;
            }
        }
        for (std::size_t i = 0; i < want.size(); ++i) {
            if (want[i] != have.bytes()[i]) {
                if (report && bad < 6) {
                    FAIL_CHECK(tag << ": table " << id << " rec " << i / static_cast<std::size_t>(size) << " +0x"
                                   << std::hex << i % static_cast<std::size_t>(size) << " got "
                                   << static_cast<int>(have.bytes()[i]) << " model " << static_cast<int>(want[i]));
                }
                ++bad;
            }
        }
    }
    return bad;
}

}  // namespace openmoo2::sim::test
