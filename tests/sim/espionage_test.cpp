// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Espionage (issue #128): rule tables and the C++ port against the generated cases of the model espionage.py.
#include "openmoo2/sim/espionage.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "diplomacy_espionage_cases.inc"
#include "diplomacy_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// The rule groups espionage reads.
struct EspRules {
    DipRules base;
    EconomyRules economy;
    EspionageRules esp;
};

// The classic rules from data/rules.
EspRules classic_esp_rules() {
    EspRules r{classic_diplomacy_rules(), {}, {}};
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto economy = EconomyRules::from_rule_file(*file);
    REQUIRE(economy.has_value());
    r.economy = *economy;
    const auto esp = EspionageRules::from_rule_file(*file);
    REQUIRE(esp.has_value());
    r.esp = *esp;
    return r;
}

// The espionage state of one generated case.
EspionageState make_esp_state(const dip_cases::Case& c) {
    EspionageState s;
    s.dip = make_dip_state(c);
    if (c.tables.size() >= 2) {
        for (const auto& chunk : c.tables[0]) {
            const std::string h = chunk.hex;
            for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
                const int pos = chunk.off + static_cast<int>(i / 2);
                s.leaders.w8(pos / kLeaderRecord, pos % kLeaderRecord, hex_digit_d(h[i]) * 16 + hex_digit_d(h[i + 1]));
            }
        }
    }
    const int ncol = c.params.empty() ? 0 : static_cast<int>(c.params[0]);
    s.colony_count = ncol;
    s.colonies = RecordTable(kColonyRecord, ncol);
    if (c.tables.size() >= 2) {
        for (const auto& chunk : c.tables[1]) {
            const std::string h = chunk.hex;
            for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
                const int pos = chunk.off + static_cast<int>(i / 2);
                s.colonies.w8(pos / kColonyRecord, pos % kColonyRecord, hex_digit_d(h[i]) * 16 + hex_digit_d(h[i + 1]));
            }
        }
    }
    for (std::size_t i = 0; i < 16 && 1 + i < c.params.size(); ++i) {
        s.skills[i] = c.params[1 + i];
    }
    for (std::size_t i = 0; i < 8 && 17 + i < c.params.size(); ++i) {
        s.star_stat[i] = c.params[17 + i];
    }
    std::vector<bool> dark(kLeaderCount, false);
    for (std::size_t i = 25; i < c.params.size(); ++i) {
        dark[static_cast<std::size_t>(c.params[i])] = true;
    }
    s.blackout = [dark](int lid) { return lid >= 0 && lid < kLeaderCount && dark[static_cast<std::size_t>(lid)]; };
    return s;
}

// Runs one operation of a generated case.
void run_esp_op(Espionage& e, const dip_cases::Op& op, std::vector<std::int64_t>& out, bool& rejected) {
    const auto& a = op.args;
    const auto arg = [&a](std::size_t i) { return static_cast<int>(a.at(i)); };
    switch (op.code) {
        case 0:
            out = {e.spies(arg(0), arg(1))};
            break;
        case 1:
            out = {e.mode(arg(0), arg(1))};
            break;
        case 2:
            e.set_spies(arg(0), arg(1), a.at(2));
            break;
        case 3:
            e.set_mode(arg(0), arg(1), a.at(2));
            break;
        case 4:
            out = {e.add_spy(arg(0), arg(1))};
            break;
        case 5:
            e.return_spies(arg(0), arg(1));
            break;
        case 6:
            e.release_lost_contacts();
            break;
        case 7:
            out = {Espionage::spy_power(a.at(0))};
            break;
        case 8:
            out = {e.tech_bonus(arg(0))};
            break;
        case 9:
            out = {e.leader_level(arg(0))};
            break;
        case 10: {
            std::int64_t att = 0;
            std::int64_t def = 0;
            rejected = !e.skills_of(arg(0), att, def);
            out = {att, def};
            break;
        }
        case 11:
            out = {e.weighted_pick(a)};
            break;
        case 12: {
            std::vector<std::int64_t> items = a;
            e.shuffle(items);
            out = items;
            break;
        }
        case 13: {
            const auto r = e.pick_framed(arg(0), arg(1), a.at(2), arg(3));
            out = {r.first ? 1 : 0, r.second};
            break;
        }
        case 14:
            e.steal_tech(arg(0), arg(1), arg(2));
            break;
        case 15:
            e.sabotage(arg(0), arg(1), arg(2));
            break;
        case 16:
            e.counter_intel(arg(0));
            break;
        case 17:
            e.leader_spy_event(arg(0));
            break;
        case 18:
            e.leader_pass();
            break;
        case 19:
            e.ai_spies(arg(0));
            break;
        case 20:
            rejected = !e.turn();
            break;
        default:
            FAIL("espionage operation " << op.code << " is not ported yet");
    }
}

// Replays one case and counts the differences from the model.
int replay_esp_case(const dip_cases::Case& c, const EspRules& rules, bool report) {
    int bad = 0;
    const EspionageState start = make_esp_state(c);
    for (std::size_t k = 0; k < c.ops.size(); ++k) {
        const auto& op = c.ops[k];
        EspionageState s = start;
        Espionage e(s, rules.esp, rules.base.dip, rules.base.research, rules.economy);
        std::vector<std::int64_t> out;
        bool rejected = false;
        run_esp_op(e, op, out, rejected);
        bool ok = !rejected && e.failed() == op.error;
        if (ok && !op.error) {
            out.insert(out.end(), s.skills.begin(), s.skills.begin() + 2 * kLayout8.slots);
            ok = out == op.out && s.dip.core.rng.seed() == op.rng;
            std::vector<dip_cases::Diff> diffs;
            const auto& now = s.dip.core.players.bytes();
            const auto& before = start.dip.core.players.bytes();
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
            for (const auto& fx : s.effects) {
                std::vector<std::int64_t> row{static_cast<std::int64_t>(fx.kind)};
                row.insert(row.end(), fx.v.begin(), fx.v.end());
                effects.push_back(row);
            }
            ok = ok && effects == op.effects;
        }
        if (!ok) {
            ++bad;
            if (report && bad <= 3) {
                FAIL_CHECK("espionage case " << c.name << " operation " << k << " (code " << op.code
                                             << ") differs from the model");
            }
        }
    }
    return bad;
}

// Runs all generated cases and counts those that differ from the model.
int count_bad(const EspRules& rules) {
    int bad = 0;
    for (const auto& c : dip_cases::espionage_cases()) {
        bad += replay_esp_case(c, rules, false);
    }
    return bad;
}

}  // namespace

TEST_CASE("espionage rules: the classic set loads and the tables have their shape", "[espionage]") {
    const EspRules r = classic_esp_rules();
    CHECK(r.esp.bonus_tech[0] == 43);
    CHECK(r.esp.bonus_value[4] == 5);
    CHECK(r.esp.gov_defence[3] == 15);
    CHECK(r.economy.building_cost[1] > 0);
}

TEST_CASE("espionage rules: a damaged table is an error that names the entry", "[espionage]") {
    auto parsed =
        RuleFile::parse("openmoo2-rules 1\nruleset t\ntable espionage.tech_bonus 2 2\n 1 2\n 3 4\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = EspionageRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("espionage.tech_bonus") != std::string::npos);
    CHECK(rules.error().find("5 x 2") != std::string::npos);
}

TEST_CASE("espionage: the port reproduces the model on the generated cases", "[espionage]") {
    const EspRules rules = classic_esp_rules();
    int ops = 0;
    for (const auto& c : dip_cases::espionage_cases()) {
        CHECK(replay_esp_case(c, rules, true) == 0);
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
}

TEST_CASE("espionage: a changed rule value is noticed by the cases (negative control)", "[espionage]") {
    const EspRules good = classic_esp_rules();
    REQUIRE(count_bad(good) == 0);
    EspRules a = good;
    for (auto& v : a.esp.gov_defence) {
        v += 7;
    }
    CHECK(count_bad(a) > 0);
    EspRules b = good;
    for (auto& v : b.esp.bonus_value) {
        v += 3;
    }
    CHECK(count_bad(b) > 0);
    EspRules c = good;
    for (auto& v : c.economy.building_cost) {
        v += 25;
    }
    CHECK(count_bad(c) > 0);
    EspRules d = good;
    for (std::size_t i = 0; i < d.base.research.field_cost.size(); ++i) {
        d.base.research.field_cost[i] = d.base.research.field_cost[i] / 3 + static_cast<std::int32_t>(i % 7) * 40 + 11;
    }
    CHECK(count_bad(d) > 0);
}
