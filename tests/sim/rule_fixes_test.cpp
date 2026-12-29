// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The implemented fixes of the rule options (#194, docs/design/rule-options.md "Implemented fixes"): each test proves
// that Classic "None" keeps the original's behaviour and that the fix changes exactly the documented thing.
#include "openmoo2/sim/rule_fixes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_rules.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// On the heap: one table set is about 27 KiB, and a debug build gives every temporary of a test its own stack slot
// (issue #232: this file once needed 980 KiB of the 1 MiB stack).
std::unique_ptr<TurnRules> classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return std::make_unique<TurnRules>(*rules);
}

// The classic rules with the named fixes applied.
std::unique_ptr<TurnRules> with(std::vector<std::string> ids) {
    auto r = classic_rules();
    apply_rule_fixes(*r, ids);
    return r;
}

constexpr int kFieldState = 0xC4;  // player record: research state of every field (2 = current, 3 = done)
constexpr int kAppState = 0x117;   // player record: state of every technology (1 = can be researched)

}  // namespace

TEST_CASE("rule fixes: no option on leaves every switch off, each id sets its own", "[sim][rules][fixes]") {
    const auto none = with({});
    CHECK_FALSE(none->research.fix_chain_self_loop);
    CHECK_FALSE(none->research.fix_ai_pick_nothing_finishable);
    CHECK_FALSE(none->design.fix_miniaturization_loop);
    CHECK_FALSE(none->small.fix_claimed_system_keeps_planets);
    CHECK_FALSE(none->small.fix_repeat_cancel_after_purchase);
    CHECK_FALSE(none->small.fix_economy_step_first);
    CHECK_FALSE(none->small.fix_job_memory);
    CHECK(with({"fix.economy.job_memory"})->small.fix_job_memory);
    CHECK_FALSE(none->small.fix_settlers_together);
    CHECK(with({"fix.fleets.settlers_together"})->small.fix_settlers_together);
    CHECK_FALSE(none->economy.fix_turns_after_lost_colony);
    CHECK(with({"fix.fleets.turns_after_lost_colony"})->economy.fix_turns_after_lost_colony);
    CHECK_FALSE(none->small.fix_base_needs_place);
    CHECK(with({"fix.colony.base_needs_place"})->small.fix_base_needs_place);
    // Two switches: neither brings the other (#1062).
    CHECK_FALSE(none->small.fix_foreign_outpost_safe);
    CHECK(with({"fix.colony.foreign_outpost_safe"})->small.fix_foreign_outpost_safe);
    CHECK_FALSE(with({"fix.colony.foreign_outpost_safe"})->small.fix_base_needs_place);
    CHECK_FALSE(with({"fix.colony.base_needs_place"})->small.fix_foreign_outpost_safe);
    CHECK_FALSE(none->small.fix_settler_job_check);
    CHECK(with({"fix.colony.settler_job_check"})->small.fix_settler_job_check);
    CHECK_FALSE(none->small.fix_refit_taken_back);
    CHECK(with({"fix.colony.refit_taken_back"})->small.fix_refit_taken_back);
    CHECK_FALSE(none->economy.fix_garrison_limit);
    CHECK(with({"fix.colony.garrison_limit"})->economy.fix_garrison_limit);
    CHECK_FALSE(none->economy.fix_lost_refit_officer);
    CHECK(with({"fix.colony.lost_refit_officer"})->economy.fix_lost_refit_officer);
    CHECK_FALSE(none->small.fix_points_after_landing);
    CHECK(with({"fix.ui.points_after_landing"})->small.fix_points_after_landing);
    CHECK_FALSE(none->economy.fix_food_from_production);
    CHECK(with({"fix.economy.food_from_production"})->economy.fix_food_from_production);
    CHECK_FALSE(none->economy.fix_spy_without_room);
    CHECK(with({"fix.colony.spy_without_room"})->economy.fix_spy_without_room);
    CHECK_FALSE(none->economy.repeat_settlement_base);
    CHECK(with({"opt.colony.repeat_settlement_base"})->economy.repeat_settlement_base);
    CHECK_FALSE(none->research.fix_first_turn_points);
    CHECK(with({"fix.research.first_turn_points"})->research.fix_first_turn_points);
    // What a flag does is tested with the flag set by hand; that the id sets it is asked here (#2317).
    CHECK_FALSE(none->combat.fix_ship_numbers);
    CHECK(with({"fix.ui.ship_numbers"})->combat.fix_ship_numbers);
    CHECK_FALSE(none->picks_again.fix_owned_price);
    CHECK(with({"fix.newgame.mutation_choices"})->picks_again.fix_owned_price);
    CHECK_FALSE(sim::tactical_options_from({}).immobile_ship_end);
    CHECK(sim::tactical_options_from({"fix.combat.immobile_ship_end"}).immobile_ship_end);
    CHECK_FALSE(none->research.fix_repeat_cost_shown);
    CHECK(with({"fix.ui.repeat_cost_shown"})->research.fix_repeat_cost_shown);
    CHECK_FALSE(none->research.fix_turns_shown);
    CHECK(with({"fix.ui.research_turns"})->research.fix_turns_shown);
    CHECK_FALSE(none->small.fix_refit_condition);
    CHECK(with({"fix.design.refit_condition"})->small.fix_refit_condition);
    CHECK_FALSE(none->small.fix_refit_value);
    CHECK(with({"fix.design.refit_value"})->small.fix_refit_value);
    CHECK_FALSE(none->endgame.fix_surrender_technologies);
    CHECK(with({"fix.diplomacy.surrender_technologies"})->endgame.fix_surrender_technologies);
    CHECK_FALSE(none->economy.fix_scrap_count);
    CHECK(with({"fix.economy.scrap_count"})->economy.fix_scrap_count);
    CHECK_FALSE(none->small.fix_lone_repeat);
    CHECK(with({"fix.ui.lone_repeat"})->small.fix_lone_repeat);
    CHECK_FALSE(none->small.fix_bought_item_locked);
    CHECK(with({"fix.colony.bought_item_locked"})->small.fix_bought_item_locked);
    CHECK_FALSE(with({"fix.economy.job_memory"})->small.fix_economy_step_first);
    CHECK_FALSE(with({"fix.turn.economy_step_first"})->small.fix_job_memory);
    CHECK(with({"fix.colony.repeat_cancel_after_purchase"})->small.fix_repeat_cancel_after_purchase);
    CHECK_FALSE(with({"fix.colony.repeat_cancel_after_purchase"})->small.fix_economy_step_first);
    CHECK(with({"fix.turn.economy_step_first"})->small.fix_economy_step_first);
    CHECK_FALSE(with({"fix.turn.economy_step_first"})->small.fix_repeat_cancel_after_purchase);

    const auto a = with({"fix.research.chain_self_loop"});
    CHECK(a->research.fix_chain_self_loop);
    CHECK_FALSE(a->research.fix_ai_pick_nothing_finishable);
    CHECK_FALSE(a->design.fix_miniaturization_loop);
    CHECK_FALSE(a->small.fix_claimed_system_keeps_planets);
    CHECK(with({"fix.research.ai_pick_nothing_finishable"})->research.fix_ai_pick_nothing_finishable);
    CHECK(with({"fix.design.miniaturization_loop"})->design.fix_miniaturization_loop);
    CHECK(with({"fix.specials.claimed_system_keeps_planets"})->small.fix_claimed_system_keeps_planets);
    // Ids that act elsewhere or are unknown change nothing here.
    const auto other = with({"fix.popup.colony_ship_count", "opt.galaxy.no_orion", "fix.nope.x"});
    CHECK_FALSE(other->research.fix_chain_self_loop);
    CHECK_FALSE(other->small.fix_claimed_system_keeps_planets);
}

TEST_CASE("rule fixes: a research chain that loops on itself ends instead of failing", "[sim][rules][fixes]") {
    for (const bool fix : {false, true}) {
        TurnRules rules =
            *with(fix ? std::vector<std::string>{"fix.research.chain_self_loop"} : std::vector<std::string>{});
        rules.research.field_next[0x4A] = 0x4A;  // the self-linked field the original's chain walk cannot leave
        ResearchState s;
        s.num_players = 1;
        Research r(s, rules.research);
        const bool ended = r.advance_chain(0, 0x4A, 0);
        // None: the guard reports the endless loop as an error; fix: the walk simply ends there.
        CHECK(ended == fix);
        CHECK(s.players.u8(0, kFieldState + 0x4A) == 2);
    }
}

TEST_CASE("rule fixes: the AI research pick with nothing finishable picks nothing", "[sim][rules][fixes]") {
    // A researchable tech in a field that is neither special nor reachable by the weights: every weight is 0 at
    // every limit, so the original's widening loop never finds a finishable tech.
    const TurnRules base = *classic_rules();
    int app = -1;
    for (int a = 1; a < kResearchApps && app < 0; ++a) {
        const int f = base.research.app_field[static_cast<std::size_t>(a)];
        if (f > 0 && f < kFirstRepeatField && f != 0x16 && f != 0x17 && f != 0x1C && f != 0x1D && f != 0x37 &&
            f != 0x39) {
            app = a;
        }
    }
    REQUIRE(app > 0);
    const int field = base.research.app_field[static_cast<std::size_t>(app)];
    for (const bool fix : {false, true}) {
        const TurnRules rules = *with(fix ? std::vector<std::string>{"fix.research.ai_pick_nothing_finishable"}
                                          : std::vector<std::string>{});
        ResearchState s;
        s.num_players = 1;
        s.players.w8(0, kAppState + app, 1);
        s.players.w8(0, kFieldState + field, 2);
        Research r(s, rules.research);
        const auto pick = r.ai_choose_target_app(0);
        if (fix) {
            REQUIRE(pick.has_value());
            CHECK(*pick == -1);  // the same "nothing to pick" result as when no tech has a weight
            // The empire has no target then and looks again; it is not taken for one that knows everything (#1267).
            constexpr int kTarget = 0x321, kTargetApp = 0x322, kKnowsAll = 0x59D;
            s.players.w8(0, kFieldState, 3);  // "no field" counts as done
            const std::uint32_t seed = s.rng.seed();
            for (int turn = 0; turn < 2; ++turn) {
                REQUIRE(r.ai_select_target(0).has_value());
                CHECK(s.players.u8(0, kTarget) == 0);
                CHECK(s.players.u8(0, kTargetApp) == 0);
                CHECK(s.players.u8(0, kKnowsAll) == 0);
            }
            CHECK(s.rng.seed() == seed);
            for (const int special : {0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39}) {
                s.players.w8(0, kFieldState + special, 3);  // now every field counts
            }
            REQUIRE(r.ai_select_target(0).has_value());
            CHECK(s.players.u8(0, kTarget) == field);
            CHECK(s.players.u8(0, kTargetApp) == app);
        } else {
            CHECK_FALSE(pick.has_value());  // the guard's error (the original hangs here)
        }
    }
}

TEST_CASE("rule fixes: a miniaturization chain that loops counts each field once", "[sim][rules][fixes]") {
    int app = -1;
    {
        const TurnRules base = *classic_rules();
        for (int a = 1; a < kResearchApps && app < 0; ++a) {
            const int f = base.design.app_field[static_cast<std::size_t>(a)];
            if (f > 0 && f < kResearchFields && f < 0x4B) {
                app = a;
            }
        }
    }
    REQUIRE(app > 0);
    for (const bool fix : {false, true}) {
        TurnRules rules =
            *with(fix ? std::vector<std::string>{"fix.design.miniaturization_loop"} : std::vector<std::string>{});
        const int field = rules.design.app_field[static_cast<std::size_t>(app)];
        rules.design.field_next[static_cast<std::size_t>(field)] = field;  // a field that links to itself
        DesignState ds;
        ds.players = RecordTable{kDesignPlayerRecord, 8};
        ds.players.w8(0, kFieldState + field, 3);  // researched, so the chain goes on
        ShipDesign sd(rules.design, ds);
        const std::int64_t n = sd.mini_level(0, app);
        if (fix) {
            CHECK(n == 1);
            CHECK(sd.faults() == 0);
        } else {
            CHECK(n == 1000);  // the guard's limit: the original would count for ever
            CHECK(sd.faults() == 1);
        }
    }
}

TEST_CASE("rule fixes: claiming a system special keeps or wipes the planet specials", "[sim][rules][fixes]") {
    for (const bool fix : {false, true}) {
        const TurnRules rules = *with(fix ? std::vector<std::string>{"fix.specials.claimed_system_keeps_planets"}
                                          : std::vector<std::string>{});
        TurnState t;
        t.rng.set_seed(0x2468ACE1U);
        t.num_players = 2;
        t.num_stars = 2;
        for (int s = 0; s < 2; ++s) {
            t.stars.w16(s, 0x4A, s);  // the star's first orbit holds planet s
            for (int k = 1; k < 5; ++k) {
                t.stars.w16(s, 0x4A + 2 * k, 0xFFFF);
            }
            t.planets.w8(s, 0xF, 5);  // a planet special
        }
        t.stars.w8(0, 0x28, 51);  // star 0: a claimed marker of an earlier turn
        t.stars.w8(1, 0x28, 0);   // star 1: nothing claimed (the control)
        star_discoveries(t, rules.small, StarPresence{});
        CHECK(t.stars.u8(0, 0x28) == 0);               // the marker goes away in both modes
        CHECK(t.planets.u8(0, 0xF) == (fix ? 5 : 0));  // the planet special survives only with the fix
        CHECK(t.planets.u8(1, 0xF) == 5);              // a star without marker is never touched
    }
}

TEST_CASE("rule fixes: without the Orion system the council bonus and the Orion score do not apply",
          "[sim][rules][fixes]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto council_rules = CouncilRules::from_rule_file(*file);
    const auto endgame_rules = EndgameRules::from_rule_file(*file);
    REQUIRE(council_rules.has_value());
    REQUIRE(endgame_rules.has_value());
    REQUIRE(council_rules->orion_bonus != 0);
    REQUIRE(endgame_rules->orion_points != 0);

    // Council: voter 1 looks at candidate 0, who "owns the Orion planet" (the state's owner byte).
    CouncilState state;
    state.num_players = 2;
    state.orion_owner = 0;
    CouncilState without = state;
    without.orion_owner = 0xFF;
    const std::vector<std::string> no_orion{"opt.galaxy.no_orion"};
    CouncilRules off = *council_rules;  // Classic None / the option off
    CouncilRules on = *council_rules;
    TurnRules turn = *classic_rules();
    apply_rule_fixes(turn, no_orion);
    on.no_orion = turn.council.no_orion;
    REQUIRE(on.no_orion);
    REQUIRE_FALSE(off.no_orion);
    const int base = Council(without, off).leaning_score(0, 1, 1);
    CHECK(Council(state, off).leaning_score(0, 1, 1) == base + council_rules->orion_bonus);  // 1.31: the bonus applies
    CHECK(Council(state, on).leaning_score(0, 1, 1) == base);                                // no Orion: no bonus
    CHECK(Council(without, on).leaning_score(0, 1, 1) == base);

    // Score: the Orion flag of the player record gives the points only when there is an Orion system.
    EndgameState es;
    es.num_players = 1;
    es.players.w8(0, 0x1EF, 1);
    EndgameRules score_off = *endgame_rules;
    EndgameRules score_on = *endgame_rules;
    apply_rule_fixes(score_on, no_orion);
    REQUIRE(score_on.no_orion);
    CHECK(Endgame(es, score_off).final_score(0).orion == endgame_rules->orion_points);
    CHECK(Endgame(es, score_on).final_score(0).orion == 0);
    // The other entries and the total do not depend on the switch except through the Orion part.
    const FinalScore a = Endgame(es, score_off).final_score(0);
    const FinalScore b = Endgame(es, score_on).final_score(0);
    CHECK(a.antares == b.antares);
    CHECK(a.total - b.total == endgame_rules->orion_points);
}
