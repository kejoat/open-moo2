// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The gameplay rules for battles that the owner decided (docs/design/rule-options.md): distance (#731), ships that hold
// each other in black holes (#756), officers and fighters (#760). Invented battles; each test also shows the battle
// without the rule, which is the original's.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using Access = TacticalTestAccess;

namespace {

constexpr const char* kDistance = "opt.combat.distance_counts_more";
constexpr const char* kAllLost = "opt.combat.black_holes_all_lost";
constexpr const char* kDefenderLost = "opt.combat.black_holes_defender_lost";
constexpr const char* kOfficers = "opt.combat.officers_help_fighters";
constexpr int kNobody = 0xFF, kFighters = 0x1F, kBombers = 0x1D, kShuttles = 0x1C;

const TurnRules& classic() {
    static const TurnRules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto r = TurnRules::from_rule_file(*file);
        REQUIRE(r.has_value());
        return *r;
    }();
    return rules;
}

// Bare ships in open space: records 1 and 3 belong to the attacker, 2 and 4 to the defender. `id` = the rule in use.
struct Space {
    CombatRules rules = classic().combat;
    TacticalFile file;
    std::unique_ptr<TacticalBattle> battle;

    explicit Space(const std::string& id, int ships_there = 4) {
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file = std::move(*parsed);
        CombatState& c = file.state.combat;
        RecordTable all(kCombatShipRecord, ships_there + 1);
        for (int i = 0; i <= ships_there; ++i) {
            for (int k = 0; k < kCombatShipRecord; ++k) {
                all.w8(i, k, c.ships.u8(i == 0 ? 0 : 1, k));
            }
        }
        c.ships = std::move(all);
        c.count = ships_there + 1;
        c.colony_slot = -1;
        file.state.initiative = 0;
        for (int m = 0; m < kTacticalStacks; ++m) {
            c.stacks.w16(m, mf::weapon, 0);
        }
        for (int i = 1; i < c.count; ++i) {
            bare(i);
        }
        const std::vector<std::string> on{id};
        apply_rule_fixes(rules, on);
        battle = std::make_unique<TacticalBattle>(file.state, rules, classic().tactical, EffectPictures{},
                                                  tactical_options_from(on));
    }
    RecordTable& ships() { return file.state.combat.ships; }
    Combat& combat() { return battle->combat(); }

    void bare(int i) {
        RecordTable& S = ships();
        const CombatState& c = file.state.combat;
        const int side = i % 2 != 0 ? c.attacker_player : c.defender_player;
        S.w8(i, sf::owner, side);
        S.w8(i, sf::original_owner, side);
        for (const int field : {sf::removed, sf::departed, sf::retreating, sf::vortex_turns, sf::shield_type,
                                sf::cloak_state, sf::flag_48, sf::flag_49}) {
            S.w8(i, field, 0);
        }
        for (const int field : {sf::stasis_by, sf::black_hole_by, sf::tractor_target}) {
            S.w8(i, field, kNobody);
        }
        for (int k = 0; k < 5; ++k) {
            S.w8(i, sf::specials + k, 0);
            S.w8(i, sf::damaged_specials + k, 0);
        }
        for (int k = 0; k < 8; ++k) {
            S.w16(i, sf::weapon(k, sf::w_id), 0);
        }
        for (int k = 0; k < 4; ++k) {
            S.w16(i, sf::shield_facing + 2 * k, 0);
        }
        S.w16(i, sf::web_damage, 0);
        S.w16(i, sf::leader, -1);
        S.w16(i, sf::structure_max, 30000);
        S.w16(i, sf::structure_damage, 0);
        S.w16(i, sf::armour, 0);
        S.w8(i, sf::drive, 2);
        S.w16(i, sf::drive_max, 100);
        S.w16(i, sf::drive_hp, 100);
        S.w8(i, sf::grid_x, 10 + 12 * i);  // too far apart for a blast
        S.w8(i, sf::grid_y, 30);
    }
    // Ship `by` holds ship `t`, whose hole has closed in for so many of its turns; it is lost at the third.
    void hold(int by, int t, int turns = 2) {
        ships().w8(t, sf::black_hole_by, by);
        ships().w8(t, sf::vortex_turns, turns);
    }
    // The two steps of a round; the ships that are left.
    std::vector<int> round() {
        Access::black_holes(*battle, 0);
        Access::black_holes(*battle, 1);
        return left();
    }
    std::vector<int> left() {
        std::vector<int> out;
        for (int i = 1; i < file.state.combat.count; ++i) {
            if (ships().u8(i, sf::removed) == 0) {
                out.push_back(i);
            }
        }
        return out;
    }
    // An officer with the skill for more damage on ship i; returns the bonus.
    int officer(int i, int skill = 8) {
        CombatState& c = file.state.combat;
        ships().w16(i, sf::leader, 0);
        c.leaders.w8(0, lf::skills_a, 0);
        c.leaders.w8(0, lf::skills_b, skill);
        c.leaders.w8(0, lf::unavailable, 0);
        c.leaders.w16(0, 0x24, 500);
        return combat().leader_skill_b(0);
    }
    // A stack of `units` from ship 1 that has reached ship 2.
    void stack(int weapon, int units) {
        RecordTable& K = file.state.combat.stacks;
        K.w16(0, mf::weapon, weapon);
        K.w16(0, mf::owner, ships().u8(1, sf::owner));
        K.w16(0, mf::ship, 1);
        K.w16(0, mf::target, 2);
        K.w16(0, mf::count, units);
        K.w8(0, mf::target_is_stack, 0);
        K.w8(0, mf::shots, 4);
        K.w8(0, mf::state, 1);
    }
};

using Ships = std::vector<int>;

}  // namespace

// ---- distance (#731) -----------------------------------------------------------------------------------------------
TEST_CASE("distance: the chance to hit without and with the rule", "[tactical][battle-rules]") {
    CombatRules rules = classic().combat;
    CombatState state;
    const Combat original(state, rules);
    for (const int diff : {-200, 0, 60, 300}) {
        CHECK(original.least_throw(diff, -85, 0) == 1);  // nothing is taken away
    }
    CombatRules changed = rules;
    changed.distance = DistanceWeight::strong;
    const Combat far(state, changed);
    const auto chance = [&far](int diff, int penalty) { return 101 - far.least_throw(diff, -penalty, 0); };
    // Close by strong attacks hit surely, as in the original; the farther away, the less the surplus helps.
    CHECK(chance(60, 0) == 100);
    CHECK(chance(60, 30) == 80);
    CHECK(chance(60, 85) == 25);
    CHECK(chance(100, 30) == 100);
    CHECK(chance(100, 85) == 45);
    CHECK(chance(150, 85) == 70);
    CHECK(chance(400, 85) == 100);
    CHECK(chance(0, 30) == 31);
    CHECK(chance(-100, 85) == 5);                 // five of a hundred always hit
    CHECK(far.least_throw(60, -85, 0x400) == 1);  // the weapon that always hits
    // Never above the original's chance: a throw that hits with the rule hits without it, so its damage is the same.
    for (int diff = -150; diff <= 300; ++diff) {
        for (const int to_hit : {25, 0, -10, -30, -55, -85, -170}) {
            const int threshold = std::min(40 - to_hit, 95);
            const BeamAim aim{.diff = diff, .threshold = threshold};
            const int first = far.least_throw(diff, to_hit, 0);
            CAPTURE(diff, to_hit, first);
            CHECK(Combat::beam_roll(aim, first) >= threshold);
            if (to_hit >= 0) {  // no distance to overcome: the same throws hit
                CHECK((first == 1 || Combat::beam_roll(aim, first - 1) < threshold));
            }
        }
    }
}

// The chance in percent, counted over all throws, by advantage over the defence and penalty of the range band.
TEST_CASE("distance: every step of the rule at every distance (#1699)", "[tactical][battle-rules]") {
    constexpr std::array<int, 7> kPenalty{0, 10, 20, 30, 40, 55, 85};
    constexpr std::array<DistanceWeight, 5> kSteps{DistanceWeight::very_weak, DistanceWeight::weak,
                                                   DistanceWeight::as_original, DistanceWeight::strong,
                                                   DistanceWeight::very_strong};
    const auto chance = [](DistanceWeight step, int diff, int penalty) {
        CombatRules rules = classic().combat;
        rules.distance = step;
        CombatState state;
        const Combat c(state, rules);
        const BeamAim aim{
            .diff = diff, .threshold = c.beam_threshold(-penalty), .least_throw = c.least_throw(diff, -penalty, 0)};
        int hits = 0;
        for (int thrown = 1; thrown <= 100; ++thrown) {
            hits += Combat::beam_roll(aim, thrown) >= aim.threshold ? 1 : 0;
        }
        return hits;
    };
    using Line = std::array<int, 7>;
    const std::array<std::pair<int, std::array<Line, 5>>, 4> table{{
        {0,
         {{{61, 58, 55, 51, 48, 43, 43},
           {61, 55, 48, 41, 35, 25, 25},
           {61, 51, 41, 31, 21, 6, 6},
           {61, 51, 41, 31, 21, 6, 5},
           {61, 49, 36, 24, 11, 5, 5}}}},
        {60,
         {{{100, 100, 100, 100, 100, 100, 100},
           {100, 100, 100, 100, 95, 85, 85},
           {100, 100, 100, 91, 81, 66, 66},
           {100, 100, 90, 80, 70, 55, 25},
           {100, 98, 85, 73, 60, 42, 5}}}},
        {100,
         {{{100, 100, 100, 100, 100, 100, 100},
           {100, 100, 100, 100, 100, 100, 100},
           {100, 100, 100, 100, 100, 100, 100},
           {100, 100, 100, 100, 90, 75, 45},
           {100, 100, 100, 93, 80, 62, 24}}}},
        {-100,
         {{{5, 5, 5, 5, 5, 5, 5},
           {5, 5, 5, 5, 5, 5, 5},
           {5, 5, 5, 5, 5, 5, 5},
           {5, 5, 5, 5, 5, 5, 5},
           {5, 5, 5, 5, 5, 5, 5}}}},
    }};
    for (const auto& [diff, lines] : table) {
        for (std::size_t s = 0; s < kSteps.size(); ++s) {
            for (std::size_t p = 0; p < kPenalty.size(); ++p) {
                CAPTURE(diff, s, kPenalty.at(p));
                CHECK(chance(kSteps.at(s), diff, kPenalty.at(p)) == lines.at(s).at(p));
            }
        }
    }
    // A stronger step never hits more often, for every advantage and every distance; near by all are the same.
    for (int diff = -150; diff <= 300; diff += 5) {
        for (const int penalty : {-25, 0, 5, 10, 18, 28, 30, 55, 85, 110, 170}) {
            int before = 101;
            for (const DistanceWeight step : kSteps) {
                const int now = chance(step, diff, penalty);
                CAPTURE(diff, penalty, static_cast<int>(step));
                CHECK(now <= before);
                CHECK(now >= 5);
                if (penalty <= 0) {
                    CHECK(now == chance(DistanceWeight::as_original, diff, penalty));
                }
                before = now;
            }
        }
    }
}

TEST_CASE("distance: shots, the numbers on the screen and the computer's estimate follow the rule",
          "[tactical][battle-rules]") {
    constexpr int kShots = 4000;
    constexpr int kBeam = 3;
    std::array<int, 5> far_chance{};
    const std::array<std::string, 5> steps{"opt.combat.distance_counts_much_less", "opt.combat.distance_counts_less",
                                           "", kDistance, "opt.combat.distance_counts_much_more"};
    for (std::size_t with = 0; with < steps.size(); ++with) {
        for (const int apart : {1, 20, 26}) {
            Space s(steps.at(with), 2);
            RecordTable& S = s.ships();
            S.w8(2, sf::grid_x, S.u8(1, sf::grid_x) + apart);
            S.w16(1, sf::beam_attack, 80);
            S.w16(2, sf::beam_defence, 0);
            const ShotForecast told = s.battle->shot_forecast(1, kBeam, 0, 2, false);
            int hits = 0;
            for (int k = 0; k < kShots; ++k) {
                hits += s.combat().beam_fire(1, 2, kBeam, 0, 0).total > 0 ? 1 : 0;
                S.w16(2, sf::structure_damage, 0);
            }
            CAPTURE(with, apart, told.chance, hits);
            CHECK(hits * 100 >= (told.chance - 3) * kShots);
            CHECK(hits * 100 <= (told.chance + 3) * kShots);
            if (apart == 1) {
                CHECK(told.chance == 100);
            }
            if (apart == 26) {
                far_chance.at(with) = told.chance;
            }
            // 100 times the damage of a shot, summed over all throws: what the computer players reckon with.
            const BeamAim aim = s.combat().beam_aim(1, 2, kBeam, 0, 0);
            int sum = 0;
            for (int thrown = 1; thrown <= 100; ++thrown) {
                const int roll = Combat::beam_roll(aim, thrown);
                sum += roll >= aim.threshold ? Combat::beam_damage(aim, roll) : 0;
            }
            CHECK(TacticalBattle::actual_expected_damage(aim.low, aim.high, aim.threshold, aim.diff, 0,
                                                         aim.least_throw) == sum);
        }
    }
    CHECK(far_chance == std::array<int, 5>{100, 100, 86, 35, 14});
}

TEST_CASE("distance: point defence follows the rule, a volley takes the same random numbers",
          "[tactical][battle-rules]") {
    for (const int mods : {0, 2, 4, 0x80}) {
        CAPTURE(mods);
        std::array<std::uint32_t, 2> seed{};
        std::array<int, 2> least{};
        for (const bool with : {false, true}) {
            Space s(with ? kDistance : "", 2);
            s.ships().w8(2, sf::grid_x, s.ships().u8(1, sf::grid_x) + 20);
            s.ships().w16(1, sf::beam_attack, 100);
            s.ships().w16(2, sf::beam_defence, 200);  // hits are rare: they draw numbers of their own
            s.file.state.combat.rng.set_seed(4711);
            const auto at = static_cast<std::size_t>(with ? 1 : 0);
            least.at(at) = s.combat().beam_aim(1, 2, 3, mods, 0).least_throw;
            (void)s.combat().beam_fire(1, 2, 3, mods, 0);
            seed.at(at) = s.file.state.combat.rng.seed();
        }
        CHECK(least.at(0) == 1);
        CHECK(least.at(1) > 1);
        CHECK(seed.at(0) == seed.at(1));
    }
}

// ---- ships that hold each other in black holes (#756) --------------------------------------------------------------
TEST_CASE("black holes: two ships that hold each other, three ways", "[tactical][battle-rules]") {
    const auto play = [](const std::string& id) {
        Space s(id, 2);
        s.hold(1, 2);
        s.hold(2, 1);
        const Ships left = s.round();
        for (const int i : left) {  // free again
            CHECK(s.ships().u8(i, sf::black_hole_by) == kNobody);
            CHECK(s.ships().u8(i, sf::vortex_turns) == 0);
        }
        return std::pair{left, s.battle->winner()};
    };
    CHECK(play("") == std::pair{Ships{2}, -1});
    CHECK(play(kAllLost) == std::pair{Ships{}, 666});  // nobody has won
    CHECK(play(kDefenderLost) == std::pair{Ships{1}, 1});
}

TEST_CASE("black holes: ships that are due in different rounds are no draw", "[tactical][battle-rules]") {
    for (const std::string id : {"", kAllLost, kDefenderLost}) {
        CAPTURE(id);
        for (const int first : {1, 2}) {  // this one is due now, the other one a round later
            Space s(id, 2);
            s.hold(3 - first, first, 2);
            s.hold(first, 3 - first, 1);
            CHECK(s.round() == Ships{3 - first});
            CHECK(s.round() == Ships{3 - first});  // it is free, whichever way is chosen
        }
        // One ship holds, nobody holds it: always the same.
        Space one(id, 2);
        one.hold(1, 2);
        CHECK(one.round() == Ships{1});
        // A frozen ship's hole stands still.
        Space frozen(id, 2);
        frozen.hold(1, 2);
        frozen.hold(2, 1);
        frozen.ships().w8(2, sf::stasis_by, 1);
        const Ships left = frozen.round();
        CHECK(std::ranges::find(left, 2) != left.end());
    }
}

TEST_CASE("black holes: only two ships that hold each other are concerned", "[tactical][battle-rules]") {
    const auto play = [](const std::string& id, const std::vector<std::pair<int, int>>& holds) {
        Space s(id);
        for (const auto& [by, t] : holds) {
            s.hold(by, t);
        }
        return s.round();
    };
    for (const std::string id : {"", kAllLost, kDefenderLost}) {
        CAPTURE(id);
        CHECK(play(id, {{1, 2}, {2, 3}, {3, 4}, {4, 1}}) == Ships{2, 4});  // a ring: nobody is held by his own victim
        CHECK(play(id, {{1, 2}, {2, 3}, {3, 4}}) == Ships{1, 4});          // a chain
        CHECK(play(id, {{2, 1}, {1, 4}}) == Ships{2, 3, 4});               // 2 holds 1, 1 holds 4
    }
    // Ship 1 holds 2 and 4, and 2 holds 1: a pair and a victim more, which is free only when ship 1 is lost.
    const std::vector<std::pair<int, int>> two{{1, 2}, {1, 4}, {2, 1}};
    CHECK(play("", two) == Ships{2, 3, 4});
    CHECK(play(kAllLost, two) == Ships{3, 4});
    CHECK(play(kDefenderLost, two) == Ships{1, 3});
    // Two pairs at once.
    const std::vector<std::pair<int, int>> pairs{{1, 2}, {2, 1}, {3, 4}, {4, 3}};
    CHECK(play("", pairs) == Ships{2, 4});
    CHECK(play(kAllLost, pairs) == Ships{});
    CHECK(play(kDefenderLost, pairs) == Ships{1, 3});
}

// A ship with special 34 has one more turn between the two steps of a round, and may trap a ship then.
TEST_CASE("black holes: a ship trapped in the extra turn has as long as without the rule", "[tactical][battle-rules]") {
    for (const int victim : {1, 2}) {
        std::vector<int> rounds;
        for (const std::string id : {"", kAllLost, kDefenderLost}) {
            Space s(id, 2);
            Access::black_holes(*s.battle, 0);
            s.hold(3 - victim, victim, 1);  // as Combat::vortex_hit leaves it
            Access::black_holes(*s.battle, 1);
            int n = 1;
            while (s.left().size() == 2 && n < 10) {
                (void)s.round();
                ++n;
            }
            CHECK(s.left() == Ships{3 - victim});
            rounds.push_back(n);
        }
        CAPTURE(victim, rounds);
        CHECK(rounds.at(1) == rounds.at(0));
        CHECK(rounds.at(2) == rounds.at(0));
    }
    // A defender's ship that is held one-sidedly still has its extra turn in its last round.
    for (const std::string id : {"", kAllLost, kDefenderLost}) {
        CAPTURE(id);
        Space s(id, 2);
        s.hold(1, 2);
        Access::black_holes(*s.battle, 0);
        CHECK(s.left() == Ships{1, 2});
        Access::black_holes(*s.battle, 1);
        CHECK(s.left() == Ships{1});
    }
}

TEST_CASE("black holes: two ships of one side that hold each other", "[tactical][battle-rules]") {
    // Ship 1 was taken after it had been trapped; neither of the two is the attacker's now.
    const auto play = [](const std::string& id) {
        Space s(id, 2);
        s.ships().w8(1, sf::owner, s.ships().u8(2, sf::owner));
        s.hold(1, 2);
        s.hold(2, 1);
        return s.round();
    };
    CHECK(play("") == Ships{2});
    CHECK(play(kAllLost) == Ships{});
    CHECK(play(kDefenderLost) == Ships{2});
}

TEST_CASE("black holes: at the invaders' home the original counts the defender first", "[tactical][battle-rules]") {
    for (const std::string id : {"", kDefenderLost, kAllLost}) {
        CAPTURE(id);
        Space s(id, 2);
        constexpr int kInvaders = 8;
        s.file.state.combat.defender_player = kInvaders;
        s.ships().w8(2, sf::owner, kInvaders);
        s.hold(1, 2);
        s.hold(2, 1);
        CHECK(s.round() == (id == kAllLost ? Ships{} : Ships{1}));
    }
}

TEST_CASE("black holes: a whole round, without and with ship initiative", "[tactical][battle-rules]") {
    for (const bool initiative : {false, true}) {
        for (const std::string id : {"", kAllLost, kDefenderLost}) {
            CAPTURE(initiative, id);
            Space s(id, 2);
            TacticalOptions options = tactical_options_from({id});
            options.initiative_vortex_counts = true;
            s.file.state.initiative = initiative ? 1 : 0;
            s.file.state.auto_attacker = s.file.state.auto_defender = 1;
            TacticalBattle battle(s.file.state, s.rules, classic().tactical, {}, options);
            s.hold(1, 2);
            s.hold(2, 1);
            const int result = battle.play_round();
            REQUIRE(battle.unsupported().empty());
            CHECK(s.left() == (id.empty() ? Ships{2} : id == kAllLost ? Ships{} : Ships{1}));
            CHECK(result == (id.empty() ? -1 : id == kAllLost ? 666 : 1));
        }
    }
}

TEST_CASE("black holes: the end of a battle in which both sides lose their last ship", "[tactical][battle-rules]") {
    Space s(kAllLost, 2);
    s.hold(1, 2);
    s.hold(2, 1);
    REQUIRE(s.round().empty());
    TacticalSetup setup;
    setup.state = s.file.state;
    for (const int i : {1, 2}) {
        setup.state.combat.ships.w16(i, 0x1E, i);  // its campaign ship
    }
    setup.attackers = {1};
    setup.defenders = {2};
    BattleFight fight;
    fight.colony = -1;
    fight.attacker = setup.state.combat.attacker_player;
    fight.defender = setup.state.combat.defender_player;
    fight.fa = {1};
    fight.fd = {2};
    TacticalCampaign campaign;
    campaign.combat = &s.rules;
    campaign.tactical = &classic().tactical;
    campaign.design = &classic().design;
    campaign.setup = &classic().tactical_setup;
    campaign.num_stars = 6;
    campaign.num_players = setup.state.combat.players.count();
    std::vector<int> gone;
    int experience = 0;
    TacticalCampaignEnv env;
    env.remove_ship = [&gone](int ship) { gone.push_back(ship); };
    env.experience = [&experience](int, int, int) { ++experience; };
    EconomyState tables;
    CHECK(tactical_end_of_combat(tables, setup, fight, s.battle->winner(), campaign, env) == 0);  // no winner
    CHECK(setup.fault.empty());
    CHECK(gone == Ships{1, 2});
    CHECK(experience == 0);
}

// ---- officers and fighters (#760) ----------------------------------------------------------------------------------
TEST_CASE("officers: the skill for more damage counts for the fighters only with the rule",
          "[tactical][battle-rules]") {
    for (const bool with : {false, true}) {
        CAPTURE(with);
        Space s(with ? kOfficers : "", 2);
        CombatState& c = s.file.state.combat;
        c.fighter_beam_weapon.fill(9);
        c.fighter_bomb_weapon.fill(0x18);
        s.ships().w16(2, sf::beam_defence, -500);  // always a full hit
        const auto strikes = [&s, &c](int weapon, bool bombs) {
            int sum = 0;
            c.rng.set_seed(760);
            for (int k = 0; k < 50; ++k) {
                s.stack(weapon, 4);
                sum += bombs ? s.combat().fighter_bomb(0, 0).first : s.combat().fighter_beam(0, 0, 0).first;
                s.ships().w16(2, sf::structure_damage, 0);
            }
            return std::pair{sum, c.rng.seed()};
        };
        const auto beams = strikes(kFighters, false);
        const auto bombs = strikes(kBombers, true);
        const auto expected = Access::expected_stack(*s.battle, 2, kFighters, 4, s.ships().u8(1, sf::owner));
        const int bonus = s.officer(1);
        REQUIRE(bonus > 20);
        const auto more_beams = strikes(kFighters, false);
        const auto more_bombs = strikes(kBombers, true);
        CHECK((more_beams.first > beams.first) == with);
        CHECK((more_bombs.first > bombs.first) == with);
        CHECK(s.combat().fighter_percent(s.ships().u8(1, sf::owner)) == (with ? 100 + bonus : 100));
        CHECK(s.combat().fighter_percent(s.ships().u8(2, sf::owner)) == 100);
        // The numbers of a weapon with the bonus are rounded as those of a ship's beam.
        const CombatWeapon w = s.rules.weapon(9);
        const auto [least, most] = s.combat().fighter_damage(9, s.ships().u8(1, sf::owner));
        CHECK(least == (with ? ((100 + bonus) * w.dmin + 50) / 100 : w.dmin));
        CHECK(most == (with ? ((100 + bonus) * w.dmax + 50) / 100 : w.dmax));
        // The computer players' estimate knows it, too.
        const int owner = s.ships().u8(1, sf::owner);
        CHECK((Access::expected_stack(*s.battle, 2, kFighters, 4, owner) > expected) == with);
        // Shuttles carry troops: no difference.
        c.set_ordnance(owner, 100);
        CHECK(Access::expected_stack(*s.battle, 2, kShuttles, 4, owner) ==
              Access::expected_stack(*s.battle, 1, kShuttles, 4, s.ships().u8(2, sf::owner)));
        if (!with) {  // byte for byte as without the officer
            CHECK(more_beams == beams);
            CHECK(more_bombs == bombs);
        }
    }
}

TEST_CASE("officers: a computer ship shoots at fighters that only the enemy's officer makes dangerous",
          "[tactical][battle-rules]") {
    static constexpr int kWeapon = 6, kShield = 5;  // at most 10 damage, and a shield that stops 10
    const auto aimed_at = [](const std::string& id, bool officer) {
        Space s(id, 2);
        RecordTable& S = s.ships();
        RecordTable& K = s.file.state.combat.stacks;
        s.file.state.combat.fighter_beam_weapon.fill(kWeapon);
        S.w8(2, sf::shield_type, kShield);
        S.w16(2, sf::shield_hp, 50);
        S.w16(2, sf::beam_attack, 200);
        S.w16(2, sf::weapon(0, sf::w_id), 9);
        S.w16(2, sf::weapon(0, sf::w_mods), 0);
        S.w16(2, sf::weapon(0, sf::w_ammo), 100);
        S.w8(2, sf::weapon(0, sf::w_arc), 15);
        S.w8(2, sf::weapon(0, sf::w_state), 1);
        S.w8(2, sf::weapon(0, sf::w_count), 20);
        S.w8(2, sf::weapon(0, sf::w_shots), 20);
        s.stack(kFighters, 8);
        K.w16(0, mf::x, S.u8(2, sf::grid_x) * 20 - 60);
        K.w16(0, mf::y, S.u8(2, sf::grid_y) * 20);
        if (officer) {
            (void)s.officer(1);
        }
        return Access::stack_aimed_at(*s.battle, 2);
    };
    CHECK(aimed_at("", false) == -1);
    CHECK(aimed_at("", true) == -1);
    CHECK(aimed_at(kOfficers, false) == -1);  // they do no harm
    CHECK(aimed_at(kOfficers, true) == 0);
}

TEST_CASE("officers: once his ship is lost, taken or gone the fighters have no bonus", "[tactical][battle-rules]") {
    for (const int what : {0, 1, 2, 3}) {
        CAPTURE(what);
        Space s(kOfficers);
        const int bonus = s.officer(3);
        const int side = s.ships().u8(1, sf::owner), foe = s.ships().u8(2, sf::owner);
        CHECK(s.combat().fighter_percent(side) == 100 + bonus);
        switch (what) {
            case 0:
                s.ships().w8(3, sf::removed, 5);
                break;
            case 1:
                s.ships().w8(3, sf::departed, 1);
                break;
            case 2:
                s.ships().w8(3, sf::owner, foe);
                break;
            default:
                s.ships().w16(3, sf::leader, -1);
                break;
        }
        CHECK(s.combat().fighter_percent(side) == 100);
        // The aim follows the same ships: whoever helps the one helps the other.
        s.file.state.combat.leaders.w8(0, lf::skills_a, 0x04);
        CHECK(s.combat().fleet_pilot_bonus(side) == 0);
        CHECK((s.combat().fleet_pilot_bonus(foe) > 0) == (s.combat().fighter_percent(foe) > 100));
    }
}
