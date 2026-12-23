// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared by the research tests: the classic rules from data/rules, the world of a generated case and the replay of one
// operation against the model's result (tests/sim/research_cases.inc, original/tools/research_unit_cases.py).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/research.hpp"
#include "research_cases.inc"

namespace openmoo2::sim::test {

// The classic research rules from data/rules.
inline ResearchRules classic_research_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = ResearchRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Value of one lower case hex digit.
inline int hex_digit(char c) {
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

// The research state of one generated case.
inline ResearchState make_research_state(const research_cases::Case& c) {
    ResearchState s;
    s.num_players = static_cast<int>(c.records.size());
    s.options = {c.tactical_off, c.invaders, c.civ, c.difficulty, c.stardate};
    s.rng.set_seed(c.seed);
    for (std::size_t p = 0; p < c.records.size(); ++p) {
        for (const auto& chunk : c.records[p]) {
            const std::string h = chunk.hex;
            for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
                s.players.w8(static_cast<int>(p), chunk.off + static_cast<int>(i / 2),
                             hex_digit(h[i]) * 16 + hex_digit(h[i + 1]));
            }
        }
    }
    return s;
}

// What one operation returned.
struct Outcome {
    bool error = false;
    std::int64_t result = 0;
    std::vector<std::int32_t> list{};
};

Outcome run_research_op(Research& r, ResearchState& s, const research_cases::Op& op);

// Replays every operation of `c` on a fresh copy of its world; returns the number of mismatches (the first few are
// reported with CHECK so the failing case is named).
inline int replay_case(const research_cases::Case& c, const ResearchRules& rules, bool report) {
    int bad = 0;
    const ResearchState start = make_research_state(c);
    for (const auto& op : c.ops) {
        ResearchState s = start;
        Research r(s, rules);
        const Outcome got = run_research_op(r, s, op);
        const std::string tag = std::string(c.name) + " op " + std::to_string(op.code) + " (" + std::to_string(op.x) +
                                ", " + std::to_string(op.y) + ")";
        bool ok = got.error == op.error;
        if (ok && !op.error) {
            const std::vector<std::int32_t> want_list(op.list.begin(), op.list.end());
            ok = got.result == op.result && got.list == want_list && s.rng.seed() == op.rng;
            std::vector<std::uint8_t> want = start.players.bytes();
            const auto size = static_cast<std::size_t>(start.players.record_size());
            for (const auto& d : op.diffs) {
                want[static_cast<std::size_t>(d.player) * size + d.off] = d.value;
            }
            ok = ok && want == s.players.bytes();
            std::vector<ResearchEffect> eff;
            for (const auto& e : op.effects) {
                eff.push_back({static_cast<ResearchEffectKind>(e.kind), e.player, e.value});
            }
            ok = ok && eff == s.effects;
            if (!ok && report) {
                INFO(tag << ": result " << got.result << " want " << op.result << ", rng " << s.rng.seed() << " want "
                         << op.rng);
                CHECK(got.result == op.result);
                CHECK(got.list == want_list);
                CHECK(s.rng.seed() == op.rng);
                CHECK(want == s.players.bytes());
                CHECK(eff == s.effects);
            }
        } else if (!ok && report) {
            FAIL_CHECK(tag << ": error flag " << got.error << " want " << op.error);
        }
        bad += ok ? 0 : 1;
    }
    return bad;
}

}  // namespace openmoo2::sim::test
