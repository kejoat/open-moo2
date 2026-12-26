// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Unit tests of the tactical battle (issue #187): the generated cases of the model (tests/sim/tactical_cases.inc,
// original/tools/tactical_unit_cases.py, invented values) for the pure helpers, the computer player's estimates on
// invented battles and whole invented battles played to the end; the rules and options; the state text form.
#include "openmoo2/sim/tactical.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The rule groups of a battle.
struct Rules {
    CombatRules combat;
    TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// One operation of a generated case: name, arguments, expected values.
struct Op {
    std::string name;
    std::vector<std::int64_t> args;
    std::vector<std::string> want;
};

// Parses the operation lines of a case.
std::vector<Op> ops(const char* text) {
    std::vector<Op> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (line.empty()) {
            continue;
        }
        const auto eq = line.find(" = ");
        REQUIRE(eq != std::string::npos);
        Op op;
        std::istringstream l(line.substr(0, eq));
        l >> op.name;
        for (std::int64_t v = 0; l >> v;) {
            op.args.push_back(v);
        }
        std::istringstream r(line.substr(eq + 3));
        for (std::string w; r >> w;) {
            op.want.push_back(w);
        }
        out.push_back(op);
    }
    return out;
}

// Argument `k` as int.
int arg(const Op& op, std::size_t k) {
    REQUIRE(k < op.args.size());
    return static_cast<int>(op.args[k]);
}

// The first `n` bytes of a table as hex.
std::string hex_of(const RecordTable& t, int n) {
    static const char* const kHex = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < n; ++i) {
        for (const std::uint8_t c : t.record(i)) {
            out += kHex[c >> 4U];
            out += kHex[c & 15U];
        }
    }
    return out;
}

}  // namespace

TEST_CASE("tactical: pure helpers match the model", "[tactical]") {
    for (const Op& op : ops(tactical_cases::kPure)) {
        INFO(op.name << " " << (op.args.empty() ? 0 : op.args[0]));
        std::string got;
        if (op.name == "angle") {
            got = std::to_string(TacticalBattle::angle(arg(op, 0), arg(op, 1)));
        } else if (op.name == "facing16") {
            got = std::to_string(TacticalBattle::facing16(arg(op, 0), arg(op, 1), arg(op, 2), arg(op, 3)));
        } else if (op.name == "arc") {
            got = std::to_string(TacticalBattle::arc_of_bearing(arg(op, 0)));
        } else if (op.name == "expected") {
            got = std::to_string(
                TacticalBattle::actual_expected_damage(arg(op, 0), arg(op, 1), arg(op, 2), arg(op, 3), arg(op, 4)));
        } else if (op.name == "interpolate") {
            const auto [x, y] = TacticalBattle::interpolate(arg(op, 0), arg(op, 1), arg(op, 2), arg(op, 3), arg(op, 4),
                                                            arg(op, 5), arg(op, 6));
            got = std::to_string(x) + " " + std::to_string(y);
        } else if (op.name == "turn_direction") {
            got = std::to_string(TacticalBattle::turn_direction(arg(op, 0), arg(op, 1)));
        } else {
            FAIL("unknown op " << op.name);
        }
        std::string want;
        for (const auto& w : op.want) {
            want += (want.empty() ? "" : " ") + w;
        }
        CHECK(got == want);
    }
}

TEST_CASE("tactical: the computer player's estimates and whole battles match the model", "[tactical]") {
    const Rules& rules = classic();
    int played = 0;
    int stack_played = 0;
    for (const auto& battle : tactical_cases::kBattles) {
        auto file = parse_tactical_state(battle.state);
        REQUIRE(file.has_value());
        TacticalState& s = file->state;
        TacticalBattle b(s, rules.combat, rules.tactical, file->pictures, {});
        for (const Op& op : ops(battle.ops)) {
            INFO(op.name << " " << (op.args.empty() ? 0 : op.args[0]) << " " << (op.args.size() > 1 ? op.args[1] : 0));
            std::string got;
            if (op.name == "offsets") {
                got = std::to_string(b.center_offsets(arg(op, 0)).first);
            } else if (op.name == "total_hits") {
                got = std::to_string(b.total_hits(arg(op, 0)));
            } else if (op.name == "move_cost") {
                got = std::to_string(b.move_cost(arg(op, 0), arg(op, 1), arg(op, 2)));
            } else if (op.name == "range") {
                got = std::to_string(b.range_to_ship(arg(op, 0), arg(op, 1)));
            } else if (op.name == "bearing") {
                got = std::to_string(b.bearing(arg(op, 0), arg(op, 1)));
            } else if (op.name == "esd") {
                got = std::to_string(b.expected_slot_damage(arg(op, 0), arg(op, 1), arg(op, 2), 0, arg(op, 3)));
            } else if (op.name == "tv") {
                got = std::to_string(b.target_value(arg(op, 0), arg(op, 1), arg(op, 2)));
            } else if (op.name == "role") {
                got = std::to_string(b.role(arg(op, 0), arg(op, 1)));
            } else if (op.name == "retreat") {
                got = std::to_string(b.retreat_check(arg(op, 0)));
            } else if (op.name == "side_mode") {
                got = std::to_string(b.side_mode(arg(op, 0)));
            } else if (op.name == "grid_sum") {
                b.fill_grid(arg(op, 0));
                std::uint32_t total = 0;
                for (int x = 0; x < kTacticalGridW; ++x) {
                    for (int y = 0; y < kTacticalGridH; ++y) {
                        total += static_cast<std::uint32_t>(x * kTacticalGridH + y + 1) *
                                 static_cast<std::uint32_t>(b.grid(x, y) & 0xFFFF);
                    }
                }
                got = std::to_string(total);
            } else if (op.name == "play" || op.name == "play_stacks") {
                const bool with_stacks = op.name == "play_stacks";
                const auto out = b.play(arg(op, 0));
                CHECK(b.unsupported().empty());
                REQUIRE(op.want.size() == (with_stacks ? 5U : 4U));
                CHECK(std::to_string(out.result) == op.want[0]);
                CHECK(std::to_string(out.rounds) == op.want[1]);
                CHECK(std::to_string(s.combat.rng.seed()) == op.want[2]);
                CHECK(hex_of(s.combat.ships, s.combat.count) == op.want[3]);
                if (with_stacks) {  // the stack records, as a position-weighted byte sum
                    std::uint32_t sum = 0;
                    std::uint32_t pos = 0;
                    for (int k = 0; k < kTacticalStacks; ++k) {
                        for (int j = 0; j < kCombatStackRecord; ++j) {
                            sum += (++pos) * static_cast<std::uint32_t>(s.combat.stacks.u8(k, j));
                        }
                    }
                    CHECK(std::to_string(sum) == op.want[4]);
                    ++stack_played;
                }
                ++played;
                continue;
            } else {
                FAIL("unknown op " << op.name);
            }
            REQUIRE(op.want.size() == 1);
            CHECK(got == op.want[0]);
        }
        CHECK(b.faults() == 0);
        CHECK(b.unsupported().empty());
    }
    CHECK(played > 0);
    CHECK(stack_played > 0);
}

TEST_CASE("tactical: the rule tables load and the options switch the fixes", "[tactical]") {
    const Rules& rules = classic();
    CHECK(rules.tactical.officer_level[1] > 0);
    CHECK(rules.tactical.hull_tactical[6][0] > 0);  // the base structures
    const TacticalOptions none = tactical_options_from({});
    CHECK_FALSE(none.explosion_draws);
    CHECK_FALSE(none.screen_independent_rules);
    const TacticalOptions both =
        tactical_options_from({"fix.combat.explosion_draws", "fix.combat.screen_independent_rules"});
    CHECK(both.explosion_draws);
    CHECK(both.screen_independent_rules);
    for (const char* id : {"fix.combat.explosion_draws", "fix.combat.screen_independent_rules"}) {
        const RuleOptionDef* def = find_rule_option(rule_option_registry(), id);
        REQUIRE(def != nullptr);
        CHECK(def->implemented);
    }
}

TEST_CASE("tactical: with both fixes a battle does not depend on the effects setting", "[tactical]") {
    const Rules& rules = classic();
    const TacticalOptions fixes{true, true};
    int compared = 0;
    for (const auto& battle : tactical_cases::kBattles) {
        if (std::string(battle.ops).rfind("play ", 0) != 0) {
            continue;
        }
        auto on = parse_tactical_state(battle.state);
        auto off = parse_tactical_state(battle.state);
        REQUIRE(on.has_value());
        REQUIRE(off.has_value());
        off->state.effects = 0;
        TacticalBattle a(on->state, rules.combat, rules.tactical, on->pictures, fixes);
        TacticalBattle b(off->state, rules.combat, rules.tactical, EffectPictures{on->pictures}, fixes);
        const auto ra = a.play(40);
        const auto rb = b.play(40);
        CHECK(a.unsupported().empty());
        CHECK(ra.result == rb.result);
        CHECK(ra.rounds == rb.rounds);
        CHECK(on->state.combat.rng.seed() == off->state.combat.rng.seed());
        CHECK(hex_of(on->state.combat.ships, on->state.combat.count) ==
              hex_of(off->state.combat.ships, off->state.combat.count));
        ++compared;
    }
    CHECK(compared > 0);
}

TEST_CASE("tactical: the state text form reads back what it writes", "[tactical]") {
    auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    file->state.grid[5] = 2000;
    file->state.turn_list[0] = 3;
    file->state.combat.rng.set_seed(0x12345678U);
    file->state.combat.stacks.w16(7, mf::weapon, 3);
    const EffectPictures pics = {{{40, 8}, {40, 8}, {60, 10}, {150, 12}, {180, 20}}};
    const std::string text = format_tactical_state(file->state, pics);
    auto again = parse_tactical_state(text);
    REQUIRE(again.has_value());
    CHECK(compare_tactical_states(again->state, file->state).empty());
    CHECK(again->pictures[4].frames == 20);
    CHECK(format_tactical_state(again->state, again->pictures) == text);
    again->state.combat.ships.w8(1, sf::grid_x, 77);
    CHECK(compare_tactical_states(again->state, file->state).find("ships record 1") != std::string::npos);
}

TEST_CASE("tactical: bad state text is refused with the line", "[tactical]") {
    CHECK_FALSE(parse_tactical_state("value count 1\n").has_value());
    const auto unknown = parse_tactical_state("openmoo2-tactical 1\nvalue nothing 1\n");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().find("line 2") != std::string::npos);
    const auto short_record = parse_tactical_state("openmoo2-tactical 1\ntable ships 313 1\nrecord 0 00ff\n");
    REQUIRE_FALSE(short_record.has_value());
    CHECK(short_record.error().find("hex digits") != std::string::npos);
    CHECK_FALSE(parse_tactical_state("openmoo2-tactical 1\nvalue count 9\n").has_value());
    CHECK_FALSE(parse_tactical_state("openmoo2-tactical 1\narray side_mode 1 2\n").has_value());
}

TEST_CASE("tactical: a battle with very many missile stacks goes on, with and without the fix (#686, #871)",
          "[tactical]") {
    const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    // The computer weighs every stack; the original looks up the ones from number 210 on behind its ship records;
    // what it finds there nobody knows, but it does not stop.
    const auto stopped_by = [&file](bool fix) {
        TacticalState s = file->state;
        CombatState& c = s.combat;
        int a = 0;
        int t = 0;
        for (int i = 1; i < c.count; ++i) {
            if (c.ships.u8(i, sf::removed) == 0) {
                (c.ships.u8(i, sf::owner) == c.attacker_player ? a : t) = i;
            }
        }
        REQUIRE(a > 0);
        REQUIRE(t > 0);
        constexpr int kMissile = 0x11;
        for (int k = 0; k < 250; ++k) {
            c.stacks.w16(k, mf::weapon, kMissile);
            c.stacks.w16(k, mf::owner, c.attacker_player);
            c.stacks.w16(k, mf::ship, a);
            c.stacks.w16(k, mf::target, t);
            c.stacks.w16(k, mf::count, 1);
            c.stacks.w16(k, mf::x, 40 + k);
            c.stacks.w16(k, mf::y, 1300);
        }
        CombatRules combat = classic().combat;
        combat.fix_out_of_range_shot = fix;
        TacticalBattle b(s, combat, classic().tactical, file->pictures, {});
        b.play(2);
        return b.unsupported();
    };
    CHECK(stopped_by(false).empty());
    CHECK(stopped_by(true).empty());
}
