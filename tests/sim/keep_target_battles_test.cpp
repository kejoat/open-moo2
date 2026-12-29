// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden measurement of fix.combat.keep_target (#2299): battles between two equal fleets, of the computer players'
// design routine or full of one weapon as a person would build them; the computer plays both sides. Each battle is
// fought three times from the same beginning: with the switch for nobody, for the first side only and for the second
// side only. No game data.
//   openmoo2_tests "[.keep-target-battles]"     OPENMOO2_KEEP_TARGET_BATTLES="BATTLES [FROM [ROW]]", else "20"
// A row of the output is a stage of technology, a hull and a number of ships: how many battles went another way, and
// how much more often the side with the switch won, lost fewer ships and destroyed more, each with one standard error.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStar = 0, kMostRounds = 200, kNobody = -1, kDesigns = 3, kThemes = 7;

// The rules of a game with these switches.
struct Rules {
    TurnRules turn;
    TacticalOptions battle;
};
Rules rules_with(bool recommended) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto t = TurnRules::from_rule_file(*file);
    REQUIRE(t.has_value());
    Rules r{.turn = *t, .battle = {}};
    if (recommended) {
        const auto on = preset_options(rule_option_registry(), RuleMode::remake, RulePreset::recommended);
        apply_rule_fixes(r.turn, on);
        use_whole_numbers(r.turn);
        r.battle = tactical_options_from(on);
    }
    return r;
}

// Who designs the ships of both sides: the computer players' routine, or a person who fills them with one weapon and
// nothing else. The last one: the computer's ships against a person's full of missiles.
enum class Designer : std::uint8_t { computer, missiles, beams, against_missiles };

// One line of the table: the technologies up to a tier (`each`: all of them, else one of every field, as an empire
// gets them that is not creative), `repeats` levels of each repeatable field, the hull class and the ships of a side.
struct Stage {
    int tier, repeats, hull, ships;
    bool each = false;
    Designer by = Designer::computer;
};
constexpr std::array kStages{Stage{5, 0, 2, 6},
                             Stage{8, 0, 3, 6},
                             Stage{11, 0, 3, 6},
                             Stage{11, 0, 4, 6},
                             Stage{14, 0, 4, 6},
                             Stage{14, 0, 4, 12},
                             Stage{18, 0, 4, 6},
                             Stage{18, 0, 4, 12},
                             Stage{18, 0, 5, 3},
                             Stage{18, 0, 5, 6},
                             Stage{18, 0, 5, 12},
                             Stage{18, 5, 4, 12},
                             Stage{18, 5, 5, 3},
                             Stage{18, 5, 5, 6},
                             Stage{18, 5, 5, 12},
                             Stage{18, 20, 5, 12},
                             Stage{18, 0, 4, 12, true},
                             Stage{18, 0, 5, 6, true},
                             Stage{18, 5, 5, 6, true},
                             Stage{14, 0, 4, 6, true, Designer::missiles},
                             Stage{18, 0, 4, 6, true, Designer::missiles},
                             Stage{18, 0, 5, 6, true, Designer::missiles},
                             Stage{18, 5, 4, 6, true, Designer::missiles},
                             Stage{18, 5, 5, 3, true, Designer::missiles},
                             Stage{18, 5, 5, 6, true, Designer::missiles},
                             Stage{18, 5, 5, 12, true, Designer::missiles},
                             Stage{18, 0, 5, 6, true, Designer::beams},
                             Stage{18, 5, 5, 3, true, Designer::beams},
                             Stage{18, 5, 5, 6, true, Designer::beams},
                             Stage{18, 5, 5, 12, true, Designer::beams},
                             Stage{18, 0, 5, 6, false, Designer::against_missiles},
                             Stage{18, 5, 5, 3, false, Designer::against_missiles},
                             Stage{18, 5, 5, 12, false, Designer::against_missiles},
                             Stage{18, 5, 4, 12, true, Designer::against_missiles},
                             Stage{18, 5, 5, 3, true, Designer::against_missiles},
                             Stage{18, 5, 5, 12, true, Designer::against_missiles}};

// Two equal computer empires at this stage.
DesignState empires(const DesignRules& r, const Stage& stage, Rng dice) {
    constexpr int kControl = 0x28, kFields = 0xC4, kApps = 0x117, kRepeats = 0x21C, kRepeatable = 8, kNormal = 0x4B;
    DesignState s;
    s.num_players = 2;
    s.players = RecordTable(kDesignPlayerRecord, 8);
    s.ships = RecordTable(kDesignShipRecord, 1);
    std::vector<std::vector<int>> fields(kNormal);
    for (std::size_t app = 1; app < r.app_field.size(); ++app) {
        const int field = r.app_field[app];
        if (field >= 0 && field < kNormal && r.field_tier[static_cast<std::size_t>(field)] <= stage.tier) {
            fields[static_cast<std::size_t>(field)].push_back(static_cast<int>(app));
        }
    }
    for (int field = 0; field < kNormal; ++field) {
        const std::vector<int>& apps = fields[static_cast<std::size_t>(field)];
        const int chosen = apps.empty() ? 0 : static_cast<int>(dice.rnd(static_cast<std::uint32_t>(apps.size())));
        for (std::size_t k = 0; k < apps.size(); ++k) {
            for (int p = 0; p < 2; ++p) {
                s.players.w8(p, kFields + field, 3);
                if (stage.each || static_cast<int>(k) + 1 == chosen) {
                    s.players.w8(p, kApps + apps[k], 3);
                }
            }
        }
    }
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, kControl, 1);
        for (int k = 0; k < kRepeatable; ++k) {
            s.players.w8(p, kRepeats + k, stage.repeats);
        }
    }
    return s;
}

// Takes the weapons out of a design and fills three quarters of its hull with one weapon.
void fill(const DesignRules& r, DesignState& known, RecordTable& d, const Stage& stage) {
    constexpr int kWeapons = 0x1C, kSpecials = 0x17, kAllRound = 15, kMissile = 0x11, kFourfold = 0x200, kLoads = 5,
                  kBeam = 0x0B, kLargerHull = 25, kKnown = 3, kApps = 0x117;
    const bool missiles = stage.by != Designer::beams;
    const int weapon = missiles ? kMissile : kBeam, mods = missiles ? kFourfold : 0, loads = missiles ? kLoads : 0;
    std::int64_t space = r.hull.at(static_cast<std::size_t>(stage.hull)).at(1);
    if (known.players.u8(0, kApps + kLargerHull) == kKnown) {
        space += space / 2;
    }
    const std::int64_t each = ShipDesign(r, known).weapon_space(0, weapon, 1, kAllRound, loads, mods);
    REQUIRE(each > 0);
    std::int64_t left = space * 3 / 4 / each;
    REQUIRE(left > 0);
    for (int k = 0; k < 8; ++k) {
        const int here = static_cast<int>(std::min<std::int64_t>(left, 99)), at = kWeapons + 8 * k;
        left -= here;
        d.w16(0, at, here > 0 ? weapon : 0);
        d.w8(0, at + 2, here);
        d.w8(0, at + 3, here);
        d.w8(0, at + 4, kAllRound);
        d.w16(0, at + 5, mods);
        d.w8(0, at + 7, loads);
    }
    for (int k = 0; k < 5; ++k) {
        d.w8(0, kSpecials + k, 0);
    }
}

// The tables of a battle: both sides have the same ships, of a few designs of one empire's taste. Against a person's
// missiles the second side has the same hulls with other weapons.
EconomyState tables(const DesignRules& r, const Stage& stage, std::uint32_t seed) {
    constexpr int kTheme = 0x205, kOwner = 0x63, kWhere = 0x64, kAtStar = 0x65, kCrew = 0x71, kLeader = 0x74;
    DesignState known = empires(r, stage, Rng{seed ^ 0x5A5A});
    known.rng = Rng{seed};
    known.players.w8(0, kTheme, static_cast<int>(seed % kThemes));
    std::array<std::vector<RecordTable>, 2> designs;
    for (int k = 0; k < kDesigns; ++k) {
        RecordTable d(kDesignRecord, 1);
        ShipDesign(r, known).ai_design_ship(0, d, stage.hull, 0, 2, {});
        RecordTable full = d;
        if (stage.by != Designer::computer) {
            fill(r, known, full, stage);
        }
        designs[0].push_back(stage.by == Designer::against_missiles ? d : full);
        designs[1].push_back(full);
    }
    EconomyState s;
    s.num_players = 2;
    s.difficulty = 2;
    for (int p = 0; p < 2; ++p) {
        for (int k = 0; k < kDesignPlayerRecord; ++k) {
            s.players.w8(p, k, known.players.u8(p, k));
        }
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, kWhere, 5);
        s.ships.w16(i, kLeader, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int i = 0; i < 2 * stage.ships; ++i) {
        const int side = i < stage.ships ? 0 : 1;
        const auto design = static_cast<std::size_t>(i % stage.ships % kDesigns);
        for (int k = 0; k < kDesignRecord; ++k) {
            s.ships.w8(i, k, designs.at(static_cast<std::size_t>(side)).at(design).u8(0, k));
        }
        s.ships.w8(i, kOwner, side);
        s.ships.w8(i, kWhere, 0);
        s.ships.w16(i, kAtStar, kStar);
        s.ships.w8(i, kCrew, 2);
    }
    s.num_ships = 2 * stage.ships;
    s.rng = Rng{seed * 7919 + 13};
    return s;
}

// What came out of one battle; the arrays by side.
struct End {
    int result = 0;                                // the side that won, kNobody
    std::array<int, 2> destroyed{};                // of its ships
    std::uint64_t course = 14695981039346656037U;  // a number for everything that was fired
    int volley = 0;                                // the strongest volley of a ship against an enemy at the beginning
};

// Fights the battle of `s` with the switch for side `with` (kNobody: for none).
End fight(const EconomyState& s, const Rules& rules, bool first_attacks, int ships, int with) {
    BattleFight f;
    f.attacker = first_attacks ? 0 : 1;
    f.defender = 1 - f.attacker;
    f.star = kStar;
    for (int i = 0; i < ships; ++i) {
        f.fa.push_back(i + (first_attacks ? 0 : ships));
        f.fd.push_back(i + (first_attacks ? ships : 0));
    }
    CombatRules combat = rules.turn.combat;
    TacticalCampaign tc;
    tc.combat = &combat;
    tc.tactical = &rules.turn.tactical;
    tc.design = &rules.turn.design;
    tc.setup = &rules.turn.tactical_setup;
    tc.num_stars = 1;
    tc.num_players = 2;
    tc.options = rules.battle;
    TacticalSetup setup = tactical_setup(s, f, tc, TacticalCampaignEnv{});
    INFO(setup.unsupported);
    REQUIRE(setup.unsupported.empty());
    TacticalBattle battle(setup.state, combat, rules.turn.tactical, tc.pictures, tc.options);
    End end;
    const RecordTable& S = setup.state.combat.ships;
    const auto count = [&end](int number) {
        end.course = (end.course ^ static_cast<std::uint32_t>(number)) * 1099511628211U;
    };
    for (int a = 1; a < setup.state.combat.count; ++a) {
        const int foe = S.u8(a, sf::owner) == S.u8(1, sf::owner) ? setup.state.combat.count - 1 : 1;
        int volley = 0;
        for (int k = 0; k < 8 && S.u8(a, sf::owner) != S.u8(foe, sf::owner); ++k) {
            volley += battle.expected_slot_damage(a, k, foe, 0, 0);
        }
        end.volley = std::max(end.volley, volley);
    }
    battle.on_event([&](const TacticalEvent& e, const TacticalState&) {
        if (e.kind == TacticalEvent::Kind::volley || e.kind == TacticalEvent::Kind::launch) {
            count(e.ship);
            count(e.target);
        }
    });
    const int won =
        TacticalTestAccess::play(battle, kMostRounds, [&](int owner) { combat.fixes.keep_target = owner == with; });
    INFO(battle.unsupported());
    REQUIRE(battle.unsupported().empty());
    end.result = won == 1 ? f.attacker : won == -1 ? f.defender : kNobody;
    for (int i = 1; i < setup.state.combat.count; ++i) {
        const bool gone = S.u8(i, sf::removed) != 0 && S.u8(i, sf::departed) == 0;
        end.destroyed.at(S.u8(i, sf::owner) == 0 ? 0 : 1) += gone ? 1 : 0;
        count(S.u8(i, sf::removed));
        count(S.i16(i, sf::structure_damage));
    }
    count(static_cast<int>(setup.state.combat.rng.seed()));
    return end;
}

// The mean of a number and its standard error.
struct Mean {
    double sum = 0, squares = 0;
    int n = 0;
    void add(double x) {
        sum += x;
        squares += x * x;
        ++n;
    }
    [[nodiscard]] std::string text() const {
        const double mean = n == 0 ? 0 : sum / n;
        const double spread = n < 2 ? 0 : std::sqrt(std::max(0.0, squares / n - mean * mean) / (n - 1));
        std::ostringstream out;
        out.precision(3);
        out << std::fixed << mean << " +- " << spread;
        return out.str();
    }
};

// What the side with the switch won more than the same side without it, 0 to 1.
double score(const End& end, int side) {
    return end.result == side ? 1.0 : end.result == kNobody ? 0.5 : 0.0;
}

// Plays the battles of one row and prints it.
void measure(const Rules& rules, std::string_view name, const Stage& stage, int from, int battles) {
    int another_way = 0, undecided = 0;
    Mean plain_won, won, lost, beaten, volley;
    // Equal fleets: each side has the switch once. Against a person only the computer's side has it.
    const int sides = stage.by == Designer::against_missiles ? 1 : 2;
    for (int n = from; n < from + battles; n += 2) {
        // The same fleets fight twice, with the sides of attacker and defender swapped: one number for the mean.
        const auto seed =
            static_cast<std::uint32_t>(1000000 * stage.tier + 100000 * stage.hull + 10000 * stage.ships + n / 2);
        const EconomyState s = tables(rules.turn.design, stage, seed);
        double before = 0, more = 0, own = 0, foes = 0;
        for (const bool first_attacks : {true, false}) {
            const End plain = fight(s, rules, first_attacks, stage.ships, kNobody);
            bool other = false;
            for (int side = 0; side < sides; ++side) {
                const End now = fight(s, rules, first_attacks, stage.ships, side);
                const auto at = static_cast<std::size_t>(side);
                const double part = 1.0 / (2 * sides);
                other = other || now.course != plain.course;
                before += score(plain, side) * part;
                more += (score(now, side) - score(plain, side)) * part;
                own += (now.destroyed.at(at) - plain.destroyed.at(at)) * part / stage.ships;
                foes += (now.destroyed.at(1 - at) - plain.destroyed.at(1 - at)) * part / stage.ships;
            }
            another_way += other ? 1 : 0;
            undecided += plain.result == kNobody ? 1 : 0;
            volley.add(plain.volley);
        }
        plain_won.add(before);
        won.add(more);
        lost.add(own);
        beaten.add(foes);
    }
    constexpr std::array<std::string_view, 4> kBy{"computer's", "missiles", "beams", "computer's against missiles"};
    std::cout << name << " | " << kBy.at(static_cast<std::size_t>(stage.by)) << (stage.each ? ", all" : ", one of each")
              << ", tier " << stage.tier << '+' << stage.repeats << ", hull " << stage.hull << ", " << stage.ships
              << " ships | battles " << battles << " from " << from << " | another way " << another_way
              << " | undecided " << undecided << " | won without " << plain_won.text() << " | won more " << won.text()
              << " | own ships lost more " << lost.text() << " | enemy ships destroyed more " << beaten.text()
              << " | strongest volley " << volley.text() << std::endl;
}

}  // namespace

TEST_CASE("keep target: battles of equal fleets with the switch for one side (#2299)", "[.keep-target-battles]") {
    std::istringstream words(content::environment_variable("OPENMOO2_KEEP_TARGET_BATTLES"));
    int battles = 20, from = 0, only = -1;
    words >> battles >> from >> only;
    for (const bool recommended : {true, false}) {
        const Rules rules = rules_with(recommended);
        for (std::size_t row = 0; row < kStages.size(); ++row) {
            if (only < 0 || only == static_cast<int>(row)) {
                measure(rules, recommended ? "recommended" : "original", kStages.at(row), from, battles);
            }
        }
    }
}

TEST_CASE("keep target: a battle told ship by ship goes as the battle itself (#2299)", "[tactical]") {
    // The measurement plays with a loop of its own; without the switch it must be the program's.
    const Rules rules = rules_with(true);
    const Stage stage{5, 0, 2, 4};
    for (std::uint32_t seed = 1; seed <= 3; ++seed) {
        const EconomyState s = tables(rules.turn.design, stage, seed);
        std::array<std::uint32_t, 2> after{};
        for (const bool own_loop : {false, true}) {
            BattleFight f;
            f.attacker = 0;
            f.defender = 1;
            f.star = kStar;
            f.fa = {0, 1, 2, 3};
            f.fd = {4, 5, 6, 7};
            TacticalCampaign tc;
            tc.combat = &rules.turn.combat;
            tc.tactical = &rules.turn.tactical;
            tc.design = &rules.turn.design;
            tc.setup = &rules.turn.tactical_setup;
            tc.num_stars = 1;
            tc.num_players = 2;
            tc.options = rules.battle;
            TacticalSetup setup = tactical_setup(s, f, tc, TacticalCampaignEnv{});
            REQUIRE(setup.unsupported.empty());
            TacticalBattle battle(setup.state, rules.turn.combat, rules.turn.tactical, tc.pictures, tc.options);
            const int result =
                own_loop ? TacticalTestAccess::play(battle, kMostRounds, [](int) {}) : battle.play(kMostRounds).result;
            CHECK(battle.unsupported().empty());
            after.at(own_loop ? 1 : 0) = setup.state.combat.rng.seed() ^ static_cast<std::uint32_t>(result);
        }
        CHECK(after[0] == after[1]);
    }
}
