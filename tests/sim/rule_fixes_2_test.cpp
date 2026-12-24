// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second group of rule fixes (#239): every switch off (= the original) and on, plus the places of
// docs/re/original-bugs.md that no state of a game can reach (they have no switch).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "ai_support.hpp"
#include "combat_support.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/ship_design.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// On the heap: a table set is large and a debug build gives every temporary its own stack slot (issue #232).
std::unique_ptr<TurnRules> with(const std::vector<std::string>& ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto r = std::make_unique<TurnRules>(*rules);
    apply_rule_fixes(*r, ids);
    return r;
}

// The classic rules with one fix switched on or off.
std::unique_ptr<TurnRules> with_if(bool fix, const char* id) {
    return with(fix ? std::vector<std::string>{id} : std::vector<std::string>{});
}

constexpr int kAppState = 0x117;        // player record: state of every technology (1 = can be researched, 3 = known)
constexpr int kResearchPerTurn = 0xAC;  // player record: research points per turn

}  // namespace

TEST_CASE("rule fixes 2: each id sets its own switch", "[sim][rules][fixes]") {
    const auto flags = [](const TurnRules& r) {
        return std::vector<bool>{r.ai.fix_colony_worth_flags,      r.combat.fix_damage_quirks,
                                 r.combat.fix_out_of_range_shot,   r.design.fix_own_prices,
                                 r.design.fix_tech_of_player_zero, r.research.fix_ai_quirks};
    };
    CHECK(flags(*with({})) == std::vector<bool>(6, false));
    const std::vector<std::string> ids{"fix.ai.colony_worth_flags",      "fix.combat.damage_quirks",
                                       "fix.combat.out_of_range_reads",  "fix.design.own_prices",
                                       "fix.design.tech_of_player_zero", "fix.research.ai_quirks"};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::vector<bool> want(6, false);
        want[i] = true;
        INFO(ids[i]);
        CHECK(flags(*with({ids[i]})) == want);
    }
    CHECK_FALSE(galaxy_options_from({}).any());
    CHECK(galaxy_options_from({"fix.galaxy.generator_quirks"}).fix_generator_quirks);
    CHECK(galaxy_options_from({"fix.galaxy.nebula_kind_repeat"}).distinct_nebula_kinds);
    CHECK(galaxy_options_from({"fix.newgame.advanced_start_lists"}).fix_advanced_start_lists);
}

// ---- combat --------------------------------------------------------------------------------------------------------

TEST_CASE("combat slips: a faster missile is harder to hit only with the fix", "[sim][rules][fixes][combat]") {
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.combat.damage_quirks");
        int missile = -1;
        for (int w = 1; w < 40 && missile < 0; ++w) {
            missile = rules->combat.weapon(w).kind == 1 ? w : -1;
        }
        REQUIRE(missile > 0);
        CombatState s(4, 2, 8, 2);
        Combat c(s, rules->combat);
        c.hooks.best_drive = [](int) { return 1; };
        constexpr int kFast = 0x1000;
        REQUIRE(c.missile_speed(missile, kFast, 0) > c.missile_speed(missile, 0, 0));
        const int plain = c.missile_dcv(missile, 0, 0);
        const int fast = c.missile_dcv(missile, 0, kFast);
        CHECK(fast - plain == (fix ? 5 * (c.missile_speed(missile, kFast, 0) - c.missile_speed(missile, 0, 0)) : 0));
    }
}

TEST_CASE("combat slips: structure-breaking weapons do their extra damage once with the fix",
          "[sim][rules][fixes][combat]") {
    std::array<int, 2> damage{};
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.combat.damage_quirks");
        CombatState s(3, 1, 8, 2);
        s.ships.w8(1, sf::owner, 1);
        s.ships.w16(1, sf::structure_max, 1000);
        s.ships.w16(1, sf::armour, 1000);
        Combat c(s, rules->combat);
        (void)c.ship_damage(1, 40, 0, 0, 0x20, 0, 0, 0);
        damage[fix ? 1 : 0] = s.ships.i16(1, sf::structure_damage);
    }
    CHECK(damage[0] - damage[1] == 20);  // half of the 40 a second time
}

TEST_CASE("combat slips: a ship's evasion special does not save a missile with the fix",
          "[sim][rules][fixes][combat]") {
    // Stack 1 flies, ship 1 (an unrelated ship with the stack's number) carries the special.
    std::array<int, 2> hits{};
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.combat.damage_quirks");
        int beam = -1;
        for (int w = 1; w < 40 && beam < 0; ++w) {
            beam = rules->combat.weapon(w).kind == 0 ? w : -1;
        }
        REQUIRE(beam > 0);
        for (std::uint32_t seed = 1; seed <= 300; ++seed) {
            CombatState s(3, 2, 8, 2);
            s.rng.set_seed(seed);
            s.ships.w8(1, sf::specials + sp::miss_chance / 8, 1 << (sp::miss_chance % 8));
            s.ships.w16(2, sf::beam_attack, 500);
            s.stacks.w16(1, mf::weapon, 1);
            s.stacks.w16(1, mf::count, 1);
            Combat c(s, rules->combat);
            c.hooks.range_to_ship = [](int, int) { return 0; };
            c.hooks.range_to_missile = [](int, int) { return 0; };
            c.hooks.missile_defence = [](int, int, int) { return 0; };
            c.hooks.missile_damage = [&, i = fix ? 1U : 0U](int, int dmg, int, int) {
                hits[i] += 1;
                return dmg;
            };
            REQUIRE(c.has_special(1, sp::miss_chance) != 0);
            (void)c.beam_fire(2, 1, beam, 0, 1);
        }
    }
    INFO(hits[0] << " / " << hits[1]);
    CHECK(hits[1] > 285);                     // only the plain misses are left
    CHECK((hits[0] > 180 && hits[0] < 245));  // about 30 percent fewer
}

namespace {

// One attacking side of empire 0 against ships of empire 1 (auto-resolve records, no colony).
void q_ship(CombatState& s, int i, int owner, int hull, int hits) {
    s.q.w8(i, qf::owner, owner);
    s.q.w8(i, qf::hull_class, hull);
    s.q.w16(i, qf::hit_points, hits);
}

// The first weapon of a kind that does damage.
int kind_weapon(const CombatRules& r, int kind) {
    for (int w = 1; w < 40; ++w) {
        if (r.weapon(w).kind == kind && r.weapon(w).dmax > 0) {
            return w;
        }
    }
    return -1;
}

}  // namespace

TEST_CASE("combat slips: in a quick battle the next weapon goes on with the next target", "[sim][rules][fixes]") {
    // A ship with missiles and special weapons against two weak ships: the missiles destroy the first one. The
    // original turns the special weapons on the wreck, with the fix they go on with the second ship.
    std::array<int, 2> second{};
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.combat.damage_quirks");
        const int missile = kind_weapon(rules->combat, 1);
        REQUIRE(missile > 0);
        for (std::uint32_t seed = 1; seed <= 50; ++seed) {
            CombatState s(4, 1, 8, 2);
            s.rng.set_seed(seed);
            q_ship(s, 0, 1, 0, 1);
            s.q.w8(0, qf::state, 2);  // no colony
            q_ship(s, 1, 0, 5, 30000);
            q_ship(s, 2, 1, 0, 1);
            q_ship(s, 3, 1, 0, 30000);
            s.q.w16(1, qf::missile_weapon, missile);
            s.q.w16(1, qf::beam_weapon, kind_weapon(rules->combat, 0));
            s.q.w16(1, qf::beam_attack, 500);
            s.attacker_count = 1;
            s.defender_player = 1;
            s.turn = 2;  // the third round: missiles and beams
            Combat c(s, rules->combat);
            s.turn = 48;
            s.q.w8(1, qf::hull_class, 6);  // hulls above 5 fire missiles in every round
            (void)c.q_rounds(0);
            second[fix ? 1 : 0] += s.q.i16(3, qf::damage);
        }
    }
    INFO(second[0] << " / " << second[1]);
    CHECK(second[1] > second[0]);
}

TEST_CASE("ground battery: its shots are lost in the original when every attacker is worn out",
          "[sim][rules][fixes][combat]") {
    // The one attacker came with more damage (from an earlier battle) than this battle gives it hit points. It lives
    // until something hits it, so the colony has a target, but none with hit points left for the big battery.
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.combat.out_of_range_reads");
        CombatState s(2, 1, 8, 2);
        s.rng.set_seed(7);
        q_ship(s, 0, 1, 0, 1000);
        q_ship(s, 1, 0, 2, 50);
        s.q.w16(1, qf::damage, 60);
        s.attacker_count = 1;
        s.colony_slot = 0;
        s.colony_flags = 4;
        s.turn = 49;  // one round
        Combat c(s, rules->combat);
        c.hooks.remove_building = [](int, int) { return 40; };
        REQUIRE(c.q_target_strongest(0) == -1);
        REQUIRE(c.q_target(0) == 1);
        const int result = c.q_rounds(100);
        CHECK(c.faults() == 0);
        CHECK(s.turn == 50);  // the battle goes on in both cases
        if (fix) {
            CHECK(s.q.i16(1, qf::damage) > 60);
            CHECK(s.q.u8(1, qf::state) == 2);
            CHECK(s.attacker_count == 0);
        } else {
            CHECK(s.q.i16(1, qf::damage) == 60);
            CHECK(s.q.u8(1, qf::state) == 0);
            CHECK(result == -1);
        }
    }
}

// ---- AI ------------------------------------------------------------------------------------------------------------

TEST_CASE("AI colony worth: the traits of the colonists or of the empire that asks", "[sim][rules][fixes][ai]") {
    constexpr int kNoFood = 0x8B1;
    const EconomyRules er = classic_economy_rules();
    // worth of every colony of empire 0 to empire 1 when empire `foodless` eats nothing
    const auto worth = [&](bool fix, int foodless) {
        const auto rules = with_if(fix, "fix.ai.colony_worth_flags");
        std::vector<int> out;
        for (const auto& c : ai_cases::all()) {
            EconomyState s = make_ai_state(c);
            for (int p = 0; p < 8; ++p) {
                for (const int other : {0x8A9, 0x8AA, 0x8AB, 0x8B0}) {  // gravity, water and food picks: none
                    s.players.w8(p, other, 0);
                }
                s.players.w8(p, kNoFood, p == foodless ? 1 : 0);
            }
            Ai ai(s, er, rules->ai);
            ai.economy().all_colony_calculations();
            ai.data_pass(c.stars, kLaneRadius);
            for (int col = 0; col < s.num_colonies; ++col) {
                if (s.colonies.i8(col, 0) == 0 && ai.data().colony_rec(col)[0] == 0) {
                    out.push_back(ai.colony_worth(col, 1));
                }
            }
        }
        return out;
    };
    const std::vector<int> none = worth(false, -1);
    REQUIRE_FALSE(none.empty());
    CHECK(worth(true, -1) == none);  // equal traits: no difference
    CHECK(worth(false, 0) != none);  // the original asks the colonists' empire ...
    CHECK(worth(false, 1) == none);  // ... not the one that rates
    CHECK(worth(true, 0) == none);   // the fix the other way round
    CHECK(worth(true, 1) != none);
}

// The original rates the colonies with the remembered job values and leaves those of the last one behind.
TEST_CASE("AI colony worth: the job memory is read and left behind (#975)", "[sim][rules][fixes][ai]") {
    constexpr int kIndustry = 1, kIndustryPerWorker = 0xDE;
    const EconomyRules er = classic_economy_rules();
    const auto rules = with_if(false, "");
    // A settled colony of empire 0 in one of the made-up galaxies.
    const auto settled = [](const EconomyState& s) {
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) == 0 && s.colonies.u8(c, 6) == 0 && s.colonies.u8(c, 0x0A) > 0) {
                return c;
            }
        }
        return -1;
    };
    const auto& cases = ai_cases::all();
    const auto found = std::ranges::find_if(cases, [&](const auto& k) { return settled(make_ai_state(k)) >= 0; });
    REQUIRE(found != cases.end());
    EconomyState s = make_ai_state(*found);
    s.difficulty = 0;  // the worth is the output alone, without what lies around
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x8A0, 0);  // a trait the rating knows; with any other every worth is 0
    }
    Ai ai(s, er, rules->ai);
    ai.economy().all_colony_calculations();
    ai.data_pass(found->stars, kLaneRadius);
    const int c = settled(s);
    REQUIRE(c >= 0);
    const int race = ai.data().colony_rec(c)[0];
    const int plain = ai.colony_worth(c, 0);
    REQUIRE(plain > 0);
    CHECK(s.job_memory.sets[kIndustry].colony == -1);  // off: nothing is remembered

    s.job_memory = JobMemory{true, {}};
    CHECK(ai.colony_worth(c, 0) == plain);
    const int before = ai.economy().race_base(c, kIndustry, race);
    s.colonies.w8(c, kIndustryPerWorker, s.colonies.u8(c, kIndustryPerWorker) + 5);  // a factory stands
    CHECK(ai.colony_worth(c, 0) == plain);                                           // still the old values, here ...
    CHECK(ai.economy().race_base(c, kIndustry, race) == before);                     // ... and in the calculation
    (void)ai.colony_worth(c, 1);  // another empire asks: its own values, the old ones are gone
    CHECK(s.job_memory.sets[kIndustry].empire == 1);
    CHECK(ai.economy().race_base(c, kIndustry, race) == before + 5);

    // A game of the Remake without the switch: the rating sees the new values and leaves the memory as it is.
    const int now = ai.colony_worth(c, 0);
    CHECK(now > plain);
    s.job_memory = JobMemory{true, {}, false};
    (void)ai.economy().race_base(c, kIndustry, race);
    s.colonies.w8(c, kIndustryPerWorker, s.colonies.u8(c, kIndustryPerWorker) - 5);
    CHECK(ai.colony_worth(c, 0) == plain);
    (void)ai.colony_worth(c, 1);
    CHECK(s.job_memory.sets[kIndustry].empire == 0);
    CHECK(ai.economy().race_base(c, kIndustry, race) == before + 5);  // the calculation itself remembers, as before
    // With the switch (no memory at all) both see the new values.
    s.job_memory = JobMemory{};
    CHECK(ai.colony_worth(c, 0) == plain);
    CHECK(ai.economy().race_base(c, kIndustry, race) == before);
}

TEST_CASE("AI research: catching up compares tiers with the fix", "[sim][rules][fixes]") {
    constexpr int kBeamKind = 0x19;
    const auto base = with({});
    int app = -1;
    for (int a = 1; a < 0x20; ++a) {
        if (base->research.app_kind[static_cast<std::size_t>(a)] == kBeamKind) {
            app = a;
        }
    }
    for (int a = 0x4D; a < kResearchApps && app < 0; ++a) {
        app = base->research.app_kind[static_cast<std::size_t>(a)] == kBeamKind ? a : -1;
    }
    REQUIRE(app > 0);
    const int field = base->research.app_field[static_cast<std::size_t>(app)];
    const int tier = base->research.field_tier[static_cast<std::size_t>(field)];
    const int weight = base->research.tier_factor[static_cast<std::size_t>(tier)];
    REQUIRE(weight > tier + 3);
    const auto value = [&](bool fix, int rival_tier) {
        const auto rules = with_if(fix, "fix.research.ai_quirks");
        ResearchState s;
        s.num_players = 2;
        s.players.w8(0, kAppState + app, 1);
        Research r(s, rules->research);
        std::array<int, 12> g{};
        g[1] = rival_tier;
        return r.tech_value(0, app, g);
    };
    const std::uint32_t plain = value(false, 0);
    REQUIRE(plain > 0);
    CHECK(value(false, tier + 3) == plain);  // the original compares the weight of the tier with a tier
    CHECK(value(false, weight + 3) == 3 * plain);
    CHECK(value(true, 0) == plain);
    CHECK(value(true, tier) == plain);
    CHECK(value(true, tier + 3) == 3 * plain);
}

TEST_CASE("AI research: the time guess uses the AI's own research with the fix", "[sim][rules][fixes]") {
    // Empire 1 chooses; only empire 0's research changes between the two runs.
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.research.ai_quirks");
        int different = 0;
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            std::array<int, 2> pick{};
            for (const int rp : {1, 5000}) {
                ResearchState s;
                s.num_players = 2;
                s.rng.set_seed(seed);
                for (const int f : {0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39}) {
                    s.players.w8(1, 0xC4 + f, 3);
                }
                for (int a = 1; a < kResearchApps; ++a) {
                    const int f = rules->research.app_field[static_cast<std::size_t>(a)];
                    if (f > 0 && f < kFirstRepeatField && s.players.u8(1, 0xC4 + f) != 3) {
                        s.players.w8(1, kAppState + a, 1);
                        s.players.w8(1, 0xC4 + f, 2);
                    }
                }
                s.players.w16(0, kResearchPerTurn, rp);
                s.players.w16(1, kResearchPerTurn, 20);
                Research r(s, rules->research);
                const auto got = r.ai_choose_target_app(1);
                REQUIRE(got.has_value());
                pick[rp == 1 ? 0 : 1] = *got;
            }
            different += pick[0] != pick[1] ? 1 : 0;
        }
        CHECK((different == 0) == fix);
    }
}

TEST_CASE("AI ship design: the technologies of the empire it asks about", "[sim][rules][fixes]") {
    const auto base = with({});
    int app = -1;
    for (int a = 1; a < kResearchApps && app < 0; ++a) {
        const int f = base->design.app_field[static_cast<std::size_t>(a)];
        if (f >= 0 && f < kResearchFields && base->design.field_tier[static_cast<std::size_t>(f)] > 0) {
            app = a;
        }
    }
    REQUIRE(app > 0);
    const int kind = base->design.app_kind[static_cast<std::size_t>(app)];
    for (const bool fix : {false, true}) {
        const auto rules = with_if(fix, "fix.design.tech_of_player_zero");
        DesignState ds;
        ds.players = RecordTable{kDesignPlayerRecord, 8};
        ds.players.w8(2, kAppState + app, 3);  // only empire 2 knows it
        ShipDesign sd(rules->design, ds);
        CHECK(sd.tier_known(0, kind) == 0);
        CHECK((sd.tier_known(2, kind) > 0) == fix);
        ds.players.w8(0, kAppState + app, 3);
        CHECK(sd.tier_known(0, kind) > 0);
        CHECK((sd.tier_known(1, kind) == 0) == fix);
    }
}

// ---- places no state of a game can reach (docs/re/original-bugs.md section 2)
// ------------------------------------------

TEST_CASE("the trip loop always ends: every turn brings a ship nearer", "[sim][rules][fixes][movement]") {
    MovementState st;
    st.num_stars = 1;
    const auto rules = with({});
    Movement mv(st, rules->movement, rules->leaders);
    int longest = 0;
    for (int dx = 0; dx <= 1518; dx += 11) {
        for (int dy = 0; dy <= 1200; dy += 13) {
            for (const int sx : {1, -1}) {
                const int dest_x = 2000;
                const int dest_y = 2000;
                st.stars.w16(0, 0x0F, dest_x);
                st.stars.w16(0, 0x11, dest_y);
                int x = dest_x - sx * dx;
                int y = dest_y - dy;
                int turns = 0;
                while ((x != dest_x || y != dest_y) && turns < 200) {
                    const StepResult s = mv.step_position(8, x, y, 0, 1, false);
                    const int before = std::abs(dest_x - x) + std::abs(dest_y - y);
                    const int after = std::abs(dest_x - s.x) + std::abs(dest_y - s.y);
                    if (after >= before) {
                        FAIL("no progress at " << x << "," << y);
                    }
                    x = s.x;
                    y = s.y;
                    ++turns;
                }
                longest = std::max(longest, turns);
            }
        }
    }
    CHECK(longest < 100);
}

TEST_CASE("the lane test ends for stars at the same place", "[galaxy][fixes]") {
    for (const int r : {0, 10, 60}) {
        CHECK_NOTHROW((void)lane_near_circle(100, 100, r, 100, 100, 100, 100));
        CHECK_NOTHROW((void)lane_near_circle(100, 100, r, 105, 100, 105, 100));
        CHECK_NOTHROW((void)lane_near_circle(0, 0, r, 500, 400, 500, 400));
    }
}
