// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Shared by the diplomacy tests: the classic rules from data/rules, the world of a generated case and the replay of
// every operation against the model's result (tests/sim/diplomacy_*_cases.inc, original/tools/diplomacy_unit_cases.py).
#pragma once
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "diplomacy_cases_types.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/diplomacy.hpp"

namespace openmoo2::sim::test {

// Diplomacy rules together with the research rules they read.
struct DipRules {
    DiplomacyRules dip;
    ResearchRules research;
};

// The classic diplomacy and research rules from data/rules.
inline DipRules classic_diplomacy_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto dip = DiplomacyRules::from_rule_file(*file);
    REQUIRE(dip.has_value());
    const auto research = ResearchRules::from_rule_file(*file);
    REQUIRE(research.has_value());
    return {*dip, *research};
}

// Value of one lower case hex digit.
inline int hex_digit_d(char c) {
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

// Writes a case's sparse hex chunks into one record of a table.
inline void load_chunks(RecordTable& table, int record, const std::vector<dip_cases::Chunk>& chunks) {
    for (const auto& chunk : chunks) {
        const std::string h = chunk.hex;
        for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
            table.w8(record, chunk.off + static_cast<int>(i / 2), hex_digit_d(h[i]) * 16 + hex_digit_d(h[i + 1]));
        }
    }
}

// The answers of the injected galaxy lookups: one list of numbers, layout as in diplomacy_unit_cases.py.
inline DiplomacyHooks make_hooks(const std::vector<std::int64_t>& hk) {
    const auto at = [&hk](std::int64_t i) -> std::int64_t {
        return i >= 0 && i < static_cast<std::int64_t>(hk.size()) ? hk[static_cast<std::size_t>(i)] : 0;
    };
    DiplomacyHooks h;
    h.leader_bonus = [at](int p) { return static_cast<int>(at(p)); };
    h.near_colony = [at](int a, int b) -> std::optional<NearColony> {
        const std::int64_t base = 336 + (a * 8 + b) * 5;
        if (at(base) == 0) {
            return std::nullopt;
        }
        return NearColony{static_cast<int>(at(base + 1)), static_cast<int>(at(base + 2)),
                          static_cast<int>(at(base + 3)), static_cast<int>(at(base + 4))};
    };
    h.seen_systems = [at](int a, int b) { return static_cast<int>(at(8 + a * 8 + b)); };
    h.star_offer = [at](int g, int t, int f) { return static_cast<int>(at((f != 0 ? 208 : 144) + g * 8 + t)); };
    h.star_offer_ok = [at](int s, int t, int g) { return at(272 + (((s + t + g) % 64) + 64) % 64) != 0; };
    h.colony_total = [at](int e) { return static_cast<int>(at(136 + e)); };
    h.star_overlap = [at](int a, int b) { return static_cast<int>(at(72 + a * 8 + b)); };
    return h;
}

// The diplomacy state of one generated case.
inline DiplomacyState make_dip_state(const dip_cases::Case& c) {
    DiplomacyState s;
    s.core.num_players = c.players;
    s.core.options = {c.tactical_off, c.invaders, 0, c.difficulty, c.stardate};
    s.core.rng.set_seed(c.seed);
    s.mode = c.mode;
    s.galaxy_size = c.galaxy_size;
    s.flux_state = c.flux;
    s.hooks = make_hooks(c.hooks);
    for (std::size_t p = 0; p < c.records.size(); ++p) {
        load_chunks(s.core.players, static_cast<int>(p), c.records[p]);
    }
    return s;
}

// What one operation returned, for the comparison with the model.
struct DipOutcome {
    std::vector<std::int64_t> out{};
};

using DipRunner = std::function<void(Diplomacy&, DiplomacyState&, const dip_cases::Op&, DipOutcome&)>;

// Replays every operation of `c` on a fresh copy of its world; returns the number of mismatches (the first few are
// reported with CHECK so the failing case is named).
inline int replay_dip_case(const dip_cases::Case& c, const DipRules& rules, const DipRunner& run, bool report) {
    int bad = 0;
    const DiplomacyState start = make_dip_state(c);
    for (std::size_t k = 0; k < c.ops.size(); ++k) {
        const auto& op = c.ops[k];
        DiplomacyState s = start;
        Diplomacy d(s, rules.dip, rules.research);
        DipOutcome got;
        run(d, s, op, got);
        bool ok = d.failed() == op.error;
        if (ok && !op.error) {
            ok = got.out == op.out && s.core.rng.seed() == op.rng;
            std::vector<dip_cases::Diff> diffs;
            const auto& now = s.core.players.bytes();
            const auto& before = start.core.players.bytes();
            for (std::size_t i = 0; i < now.size(); ++i) {
                if (now[i] != before[i]) {
                    diffs.push_back({static_cast<std::uint8_t>(i / kPlayerRecord),
                                     static_cast<std::uint16_t>(i % kPlayerRecord), now[i]});
                }
            }
            ok = ok && diffs.size() == op.diffs.size();
            for (std::size_t i = 0; ok && i < diffs.size(); ++i) {
                ok = diffs[i].player == op.diffs[i].player && diffs[i].off == op.diffs[i].off &&
                     diffs[i].value == op.diffs[i].value;
            }
            std::vector<std::vector<std::int64_t>> effects;
            for (const auto& e : s.effects) {
                effects.push_back({static_cast<std::int64_t>(e.kind), e.a, e.b});
            }
            ok = ok && effects == op.effects;
        }
        if (!ok) {
            ++bad;
            if (report && bad <= 3) {
                FAIL_CHECK("diplomacy case " << c.name << " operation " << k << " (code " << op.code
                                             << ") differs from the model");
            }
        }
    }
    return bad;
}

}  // namespace openmoo2::sim::test
