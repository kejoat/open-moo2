// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared by the economy tests: the classic rules from data/rules, the base state of the generated cases and the
// comparison of a result with the model's changed bytes (tests/sim/economy_cases.inc,
// original/tools/economy_unit_cases.py).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>

#include "economy_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim::test {

// The classic economy rules from data/rules.
inline EconomyRules classic_economy_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// The table of the state with the case files' table id.
inline RecordTable& table_of(EconomyState& s, int id) {
    switch (id) {
        case 0:
            return s.colonies;
        case 1:
            return s.planets;
        case 2:
            return s.stars;
        case 3:
            return s.leaders;
        case 4:
            return s.players;
        case 5:
            return s.events;
        default:
            return s.ships;
    }
}

// The base state of every generated case: free colonies, no star leaders, no employed leaders, free ships.
inline void init_base(EconomyState& s) {
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int st = 0; st < kStarSlotCount; ++st) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x42 + k, 0xFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, 0x63, 0xFF);
        s.ships.w8(sh, 0x64, 5);
    }
}

// The economy state of one generated case: sparse bytes written over empty tables.
inline EconomyState make_state(const economy_cases::Case& c) {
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
    return s;
}

// Checks the colony and player tables of `got` against `start` + the model's changed bytes of `stage`.
inline void expect_tables(const EconomyState& start, const EconomyState& got, const economy_cases::Stage& stage,
                          const std::string& tag) {
    for (const int id : {0, 4}) {
        auto want = (id == 0 ? start.colonies : start.players).bytes();
        const RecordTable& have = id == 0 ? got.colonies : got.players;
        const int size = have.record_size();
        for (const auto& d : stage.diffs) {
            if (d.table == id) {
                want[static_cast<std::size_t>(d.rec) * static_cast<std::size_t>(size) + d.off] = d.value;
            }
        }
        int shown = 0;
        for (std::size_t i = 0; i < want.size() && shown < 8; ++i) {
            if (want[i] != have.bytes()[i]) {
                ++shown;
                FAIL_CHECK(tag << ": " << (id == 0 ? "colony " : "player ") << i / static_cast<std::size_t>(size)
                               << " +0x" << std::hex << i % static_cast<std::size_t>(size) << " got "
                               << static_cast<int>(have.bytes()[i]) << " model " << static_cast<int>(want[i]));
            }
        }
    }
}

}  // namespace openmoo2::sim::test
