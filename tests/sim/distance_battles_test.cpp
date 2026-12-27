// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden measurement for the steps of the distance rule (#1699): battles between two fleets that the design routine of
// the computer players makes, both sides played by the computer, the same battles with every step. No game data.
//   openmoo2_tests "[.distance-battles]"        (OPENMOO2_DISTANCE_BATTLES = battles a row, else 100)
// Told for each step: who won, rounds, battles without an end, and how many beams hit at which distance.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStar = 0, kShipsASide = 6, kHull = 2, kMostRounds = 200;

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

// Two computer empires that know every technology up to a tier of research.
DesignState empires(int tier) {
    DesignState s;
    s.num_players = 2;
    s.players = RecordTable(kDesignPlayerRecord, 8);
    s.ships = RecordTable(kDesignShipRecord, 1);
    const DesignRules& r = rules().design;
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x28, 1);
        for (std::size_t app = 1; app < r.app_field.size(); ++app) {
            const int field = r.app_field[app];
            if (field >= 0 && field < 0x4B && r.field_tier[static_cast<std::size_t>(field)] <= tier) {
                s.players.w8(p, 0x117 + static_cast<int>(app), 3);
                s.players.w8(p, 0xC4 + field, 3);
            }
        }
    }
    return s;
}

// Percent of the room of all weapons of a design that its beams take, or its missiles and torpedoes.
int share(const ShipDesign& routine, const RecordTable& d, int player, bool beams) {
    std::int64_t wanted = 0, all = 0;
    for (int k = 0; k < 8; ++k) {
        const int at = 0x1C + 8 * k;
        const int w = d.i16(0, at);
        if (w <= 0 || w >= static_cast<int>(kCombatWeaponCount)) {
            continue;
        }
        const std::int64_t room =
            routine.weapon_space(player, w, d.u8(0, at + 2), d.u8(0, at + 4), d.u8(0, at + 7), d.u16(0, at + 5));
        const int kind = rules().combat.weapon(w).kind;
        all += room;
        wanted += beams == (kind == 0) && (beams || kind == 1 || kind == 2) ? room : 0;
    }
    return all <= 0 ? 0 : static_cast<int>(wanted * 100 / all);
}

// Of forty designs of the computer players' routine the one with the largest share of beams, or of missiles.
RecordTable design_with(DesignState& s, int player, bool beams) {
    RecordTable best(kDesignRecord, 1);
    int most = 0;
    for (int tried = 0; tried < 40; ++tried) {
        RecordTable d(kDesignRecord, 1);
        s.current = player;
        s.asked_kind = tried % 7;
        ShipDesign routine(rules().design, s);
        routine.ai_design_ship(player, d, kHull, 0, 2, {});
        if (const int now = share(routine, d, player, beams); now > most) {
            most = now;
            best = d;
        }
    }
    INFO("share " << most);
    REQUIRE(most >= 50);
    return best;
}

// What happened in the battles of one row.
struct Row {
    int first_won = 0, second_won = 0, nobody = 0, endless = 0;
    std::int64_t rounds = 0;
    std::array<std::int64_t, 9> shots{};    // beams by range band
    std::array<std::int64_t, 9> chances{};  // the sum of their chances to hit, percent
};

// The tables of a battle: `first` is the attacker in every other battle; its crew has this level.
EconomyState tables(const DesignState& known, const std::array<RecordTable, 2>& designs,
                    const std::array<int, 2>& crew) {
    EconomyState s;
    s.num_players = 2;
    s.difficulty = 2;
    for (int p = 0; p < 2; ++p) {
        for (int k = 0; k < kDesignPlayerRecord; ++k) {
            s.players.w8(p, k, known.players.u8(p, k));
        }
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int i = 0; i < 2 * kShipsASide; ++i) {
        const int p = i < kShipsASide ? 0 : 1;
        for (int k = 0; k < kDesignRecord; ++k) {
            s.ships.w8(i, k, designs.at(static_cast<std::size_t>(p)).u8(0, k));
        }
        s.ships.w8(i, 0x63, p);
        s.ships.w8(i, 0x64, 0);
        s.ships.w16(i, 0x65, kStar);
        s.ships.w8(i, 0x71, crew.at(static_cast<std::size_t>(p)));
    }
    s.num_ships = 2 * kShipsASide;
    return s;
}

// One battle under the rules of a step.
void fight(EconomyState& s, bool first_attacks, const CombatRules& combat, Row& row) {
    BattleFight f;
    f.attacker = first_attacks ? 0 : 1;
    f.defender = 1 - f.attacker;
    f.star = kStar;
    for (int i = 0; i < kShipsASide; ++i) {
        f.fa.push_back(i + (first_attacks ? 0 : kShipsASide));
        f.fd.push_back(i + (first_attacks ? kShipsASide : 0));
    }
    f.refuge = {true, true};
    TacticalCampaign tc;
    tc.combat = &combat;
    tc.tactical = &rules().tactical;
    tc.design = &rules().design;
    tc.setup = &rules().tactical_setup;
    tc.num_stars = 1;
    tc.num_players = 2;
    TacticalSetup setup = tactical_setup(s, f, tc, TacticalCampaignEnv{});
    INFO(setup.unsupported);
    REQUIRE(setup.unsupported.empty());
    TacticalBattle battle(setup.state, combat, rules().tactical, tc.pictures, tc.options);
    battle.on_event([&](const TacticalEvent& e, const TacticalState&) {
        if (e.kind != TacticalEvent::Kind::volley || e.at_stack || e.target <= 0) {
            return;
        }
        const auto band =
            static_cast<std::size_t>(std::clamp(battle.combat().hooks.range_to_ship(e.ship, e.target), 0, 8));
        for (const TacticalShot& shot : e.shots) {
            if (shot.weapon <= 0 || shot.weapon >= static_cast<int>(kCombatWeaponCount) ||
                combat.weapon(shot.weapon).kind != 0) {
                continue;
            }
            const BeamAim aim = battle.combat().beam_aim(e.ship, e.target, shot.weapon, shot.mods, 0);
            int hit = 0;
            for (int thrown = 1; thrown <= 100; ++thrown) {
                hit += Combat::beam_roll(aim, thrown) >= aim.threshold ? 1 : 0;
            }
            row.shots.at(band) += shot.count;
            row.chances.at(band) += static_cast<std::int64_t>(shot.count) * hit;
        }
    });
    const TacticalBattle::Outcome out = battle.play(kMostRounds);
    INFO(battle.unsupported());
    REQUIRE(battle.unsupported().empty());
    row.rounds += out.rounds;
    if (out.result == 0) {
        ++row.endless;
    } else if (out.result == 1 || out.result == -1) {
        ++((out.result == 1) == first_attacks ? row.first_won : row.second_won);
    } else {
        ++row.nobody;
    }
}

}  // namespace

TEST_CASE("distance: battles of the computer with every step of the rule (#1699)", "[.distance-battles]") {
    const std::string wanted = content::environment_variable("OPENMOO2_DISTANCE_BATTLES");
    const int battles = wanted.empty() ? 100 : std::stoi(wanted);
    constexpr int kUsual = 1, kBest = 4;
    struct Kind {
        const char* name;
        bool against_beams;
        int crew;
    };
    constexpr std::array<const char*, 5> kSteps{"much_less", "less", "", "more", "much_more"};
    for (const int tier : {5, 11, 18}) {
        for (const Kind& kind : {Kind{"beams, beams", true, kUsual}, Kind{"beams, missiles", false, kUsual},
                                 Kind{"beams with the best crew, beams", true, kBest}}) {
            for (const std::string step : kSteps) {
                const std::vector<std::string> ids =
                    step.empty() ? std::vector<std::string>{}
                                 : std::vector<std::string>{"opt.combat.distance_counts_" + step};
                CombatRules combat = rules().combat;
                apply_rule_fixes(combat, ids);
                Row row;
                for (int n = 0; n < battles; ++n) {
                    DesignState known = empires(tier);
                    known.rng =
                        Rng{static_cast<std::uint32_t>(1000 * tier + n / 2)};  // each pair with the sides swapped
                    const RecordTable first = design_with(known, 0, true);
                    const RecordTable second = design_with(known, 1, kind.against_beams);
                    EconomyState s = tables(known, {first, second}, {kind.crew, kUsual});
                    s.rng = Rng{static_cast<std::uint32_t>(77777 * tier + n)};
                    fight(s, n % 2 == 0, combat, row);
                }
                std::int64_t all = 0, hit = 0;
                std::cout << "tier " << tier << " | " << kind.name << " | " << (step.empty() ? "normal" : step)
                          << " | first won " << row.first_won << ", second " << row.second_won << ", nobody "
                          << row.nobody << ", no end " << row.endless << " | rounds "
                          << static_cast<double>(row.rounds) / battles << " | hit by band";
                for (std::size_t b = 0; b < row.shots.size(); ++b) {
                    all += row.shots[b];
                    hit += row.chances[b];
                    std::cout << ' ' << b << ':' << (row.shots[b] == 0 ? 0 : row.chances[b] / row.shots[b]) << '/'
                              << row.shots[b] / battles;
                }
                std::cout << " | all " << (all == 0 ? 0 : hit / all) << '\n';
                CHECK(row.endless == 0);
            }
        }
    }
}
