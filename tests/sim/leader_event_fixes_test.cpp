// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of the reported faults of leaders and events (#811 to #830): without the switch the original's behaviour,
// with it the documented change. The original's side is compared in whole turns by the group turn-steps-leaders-events.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "event_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules with these switches on, on the heap (issue #232).
std::unique_ptr<TurnRules> with(const std::vector<std::string>& ids) {
    static const std::unique_ptr<const TurnRules> classic = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        return std::make_unique<const TurnRules>(*rules);
    }();
    auto r = std::make_unique<TurnRules>(*classic);
    apply_rule_fixes(*r, ids);
    return r;
}

constexpr int kEmployer = 0x3A, kStatus = 0x39, kTravel = 0x37, kPlace = 0x35, kKind = 0x23, kExperience = 0x24;
constexpr int kSkills = 0x26, kPilot = 0x2B;  // the common skills; the byte with the pilot's two bits
constexpr std::uint32_t kSpyHunter = 1, kBetterSpyHunter = 2, kMindReader = 0x10000, kBetterMindReader = 0x20000;

// Leader `lid` serves `empire` with these common skills at experience `xp`; all others are free.
void leader(RecordTable& t, int lid, int empire, std::uint32_t skills, int xp = 0) {
    for (int k = 0; k < t.count(); ++k) {
        if (t.i8(k, kEmployer) == 0 && k != lid && t.u32(k, kSkills) == 0) {
            t.w8(k, kEmployer, 0xFF);
        }
    }
    t.w8(lid, kEmployer, empire);
    t.w8(lid, kStatus, 1);
    t.w8(lid, kTravel, 0);
    t.w32(lid, kSkills, skills);
    t.w16(lid, kExperience, xp);
}

}  // namespace

TEST_CASE("leader and event fixes: every switch reaches a rule", "[sim][rules][fixes]") {
    using Flag = std::function<bool(const TurnRules&)>;
    const std::map<std::string, Flag> flags{
        {"fix.leaders.spy_hunter", [](const TurnRules& r) { return r.espionage.fix_spy_hunter; }},
        {"fix.leaders.mind_reader_level", [](const TurnRules& r) { return r.espionage.fix_mind_reader_level; }},
        {"fix.leaders.mind_reader_guard", [](const TurnRules& r) { return r.leaders.fix_mind_reader_guard; }},
        {"fix.leaders.navigator_text", [](const TurnRules& r) { return r.leaders.fix_navigator_text; }},
        {"fix.leaders.navigator_at_once", [](const TurnRules& r) { return r.leaders.fix_navigator_at_once; }},
        {"fix.leaders.discovery_first", [](const TurnRules& r) { return r.leaders.fix_discovery_first; }},
        {"fix.leaders.gone_stays_gone",
         [](const TurnRules& r) {
             return r.leaders.fix_gone_stays_gone && r.economy.fix_gone_stays_gone && r.endgame.fix_gone_stays_gone;
         }},
        {"fix.leaders.no_offers_to_fallen",
         [](const TurnRules& r) { return r.leaders.fix_no_offers_to_fallen && r.endgame.fix_no_offers_to_fallen; }},
        {"fix.leaders.only_serving",
         [](const TurnRules& r) { return r.leaders.fix_only_serving && r.economy.fix_only_serving; }},
        {"fix.leaders.traveller_survives",
         [](const TurnRules& r) { return r.leaders.fix_traveller_survives && r.events.fix_traveller_survives; }},
        {"fix.leaders.captured_on_the_way", [](const TurnRules& r) { return r.combat.fix_captured_on_the_way; }},
        {"fix.diplomacy.outdated_requests", [](const TurnRules& r) { return r.diplomacy.fix_outdated_requests; }},
        {"fix.diplomacy.exchange_is_yes", [](const TurnRules& r) { return r.diplomacy.fix_exchange_is_yes; }},
        {"fix.ui.artifact_technologies", [](const TurnRules& r) { return r.small.fix_artifact_technologies; }},
        {"fix.diplomacy.person_after_computer", [](const TurnRules& r) { return r.diplomacy.fix_person_anywhere; }},
        {"fix.diplomacy.promised_war", [](const TurnRules& r) { return r.diplomacy.fix_promised_war; }},
        {"fix.diplomacy.right_names", [](const TurnRules& r) { return r.diplomacy.fix_right_names; }},
        {"fix.diplomacy.only_own_goods", [](const TurnRules& r) { return r.diplomacy.fix_only_own_goods; }},
        {"fix.diplomacy.growth_after_350", [](const TurnRules& r) { return r.diplomacy.fix_growth_after_350; }},
        {"fix.diplomacy.council_memory", [](const TurnRules& r) { return r.council.fix_memory_counts_for; }},
        {"fix.diplomacy.counter_overflow", [](const TurnRules& r) { return r.diplomacy.fix_counter_overflow; }},
        {"fix.diplomacy.relation_overflow", [](const TurnRules& r) { return r.diplomacy.fix_relation_overflow; }},
        {"fix.diplomacy.spy_truce_pair", [](const TurnRules& r) { return r.diplomacy.fix_spy_truce_pair; }},
        {"fix.diplomacy.joint_war_price", [](const TurnRules& r) { return r.diplomacy.fix_joint_war_price; }},
        {"fix.diplomacy.treaty_end_penalty", [](const TurnRules& r) { return r.diplomacy.fix_treaty_end_penalty; }},
        {"opt.council.as_early_as_usual", [](const TurnRules& r) { return r.council.as_early_as_usual; }},
        {"opt.combat.computer_destroys_planets", [](const TurnRules& r) { return r.combat.computer_destroys_planets; }},
        {"fix.fleets.captured_not_relocated", [](const TurnRules& r) { return r.small.fix_captured_not_relocated; }},
        {"fix.colony.conquered_purchase", [](const TurnRules& r) { return r.economy.fix_conquered_purchase; }},
        {"fix.ui.settlers_lost", [](const TurnRules& r) { return r.small.fix_settlers_lost; }},
        {"opt.turn.beaten_at_once", [](const TurnRules& r) { return r.small.beaten_at_once; }},
        {"fix.turn.economy_step_first",
         [](const TurnRules& r) { return r.small.fix_economy_step_first && r.events.research_comes_first; }},
        {"fix.diplomacy.demand_dear_tech", [](const TurnRules& r) { return r.diplomacy.fix_demand_dear_tech; }},
        {"fix.diplomacy.exchange_demanded_tech",
         [](const TurnRules& r) { return r.diplomacy.fix_exchange_demanded_tech; }},
        {"fix.diplomacy.human_exchange_list", [](const TurnRules& r) { return r.diplomacy.fix_human_exchange_list; }},
        {"fix.combat.bombing_loads", [](const TurnRules& r) { return r.combat.fix_bombing_loads; }},
        {"fix.ui.guardian_technologies", [](const TurnRules& r) { return r.small.fix_guardian_technologies; }},
        {"fix.combat.minefield_winner", [](const TurnRules& r) { return r.combat.fix_minefield_winner; }},
        {"fix.ai.fighter_space", [](const TurnRules& r) { return r.design.fix_fighter_space; }},
        {"fix.ai.better_shield", [](const TurnRules& r) { return r.ai.fix_better_shield; }},
        {"fix.ai.design_rival", [](const TurnRules& r) { return r.design.fix_design_rival; }},
        {"fix.ai.heavy_mount", [](const TurnRules& r) { return r.design.fix_heavy_mount; }},
        {"fix.ai.settlers_when_behind", [](const TurnRules& r) { return r.ai.fix_settlers_when_behind; }},
        {"fix.ai.ships_on_order", [](const TurnRules& r) { return r.ai.fix_ships_on_order; }},
        {"fix.ai.shortage_as_wealth", [](const TurnRules& r) { return r.ai.fix_shortage_as_wealth; }},
        {"fix.ai.spy_groups", [](const TurnRules& r) { return r.ai.fix_spy_groups && r.espionage.fix_spy_groups; }},
        {"fix.ai.spy_targets", [](const TurnRules& r) { return r.espionage.fix_spy_targets; }},
        {"fix.ai.strong_ships", [](const TurnRules& r) { return r.ai.fix_strong_ships; }},
        {"fix.ai.plan_owner", [](const TurnRules& r) { return r.ai.fix_plan_owner && r.diplomacy.fix_plan_owner; }},
        {"fix.ai.revenge_plan", [](const TurnRules& r) { return r.diplomacy.fix_revenge_plan; }},
        {"fix.ai.secret_attacks",
         [](const TurnRules& r) { return r.diplomacy.fix_secret_attacks && r.ai.fix_secret_attacks; }},
        {"fix.design.largest_class_simple", [](const TurnRules& r) { return r.design.fix_largest_class_simple; }},
        {"fix.events.diplomatic_events", [](const TurnRules& r) { return r.events.fix_diplomatic_events; }},
        {"fix.events.pirate_loot", [](const TurnRules& r) { return r.events.fix_pirate_loot; }},
        {"fix.events.large_empires",
         [](const TurnRules& r) { return r.events.fix_large_empires && r.small.invaders.fix_large_empires; }},
        {"fix.invaders.counts_less", [](const TurnRules& r) { return r.small.invaders.fix_counts_less; }},
        {"fix.invaders.waves_go_on", [](const TurnRules& r) { return r.small.invaders.fix_waves_go_on; }},
        {"fix.combat.guardian_must_fall", [](const TurnRules& r) { return r.combat.fix_guardian_must_fall; }},
        {"fix.events.supernova_no_research", [](const TurnRules& r) { return r.events.fix_supernova_no_research; }},
        {"fix.events.finished_stays_finished", [](const TurnRules& r) { return r.events.fix_finished_events; }},
        {"fix.events.new_owner", [](const TurnRules& r) { return r.events.fix_new_owner; }},
        {"fix.events.flux_test", [](const TurnRules& r) { return r.events.fix_flux_test; }},
        {"fix.events.monster_news",
         [](const TurnRules& r) { return r.events.fix_monster_news && r.combat.fix_monster_news; }},
        {"fix.events.no_research_field", [](const TurnRules& r) { return r.events.fix_no_research_field; }},
        {"opt.diplomacy.small_technologies_less",
         [](const TurnRules& r) { return r.diplomacy.small_technologies_less; }},
        {"opt.events.come_again", [](const TurnRules& r) { return r.events.come_again; }},
        {"fix.turn.order_of_people", [](const TurnRules& r) { return r.events.fix_order_of_people; }},
        {"fix.events.monster_leaves_once", [](const TurnRules& r) { return r.movement.fix_monster_leaves_once; }},
        {"fix.events.waste_for_all", [](const TurnRules& r) { return r.combat.fix_waste_for_all; }}};
    const auto none = with({});
    for (const auto& [id, flag] : flags) {
        INFO(id);
        CHECK_FALSE(flag(*none));
        const auto one = with({id});
        for (const auto& [other, value] : flags) {
            CHECK(value(*one) == (other == id));
        }
    }
    // The news of the hydra's end (#998) is asked for by the news; the technologies of a surrender are older (#775).
    // The zoom of the map (#1233) is asked for by the program before the turn.
    const std::vector<std::string_view> elsewhere{"fix.events.arrival_without_zoom", "fix.events.monster_end_told",
                                                  "fix.diplomacy.surrender_technologies"};
    for (const RuleOptionDef& d : rule_option_registry()) {  // none of these areas is forgotten here
        const bool ours =
            d.id.starts_with("fix.leaders.") || d.id.starts_with("fix.events.") || d.id.starts_with("fix.diplomacy.");
        INFO(d.id);
        CHECK((!ours || std::ranges::find(elsewhere, d.id) != elsewhere.end() || flags.contains(std::string{d.id})));
    }
}

TEST_CASE("leader fixes: the plain spy hunter finds spies, the mind reader counts his full level (#811, #813)",
          "[sim][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.leaders.spy_hunter", "fix.leaders.mind_reader_level"});
    const auto make = [](std::uint32_t skills, int xp) {
        auto s = std::make_unique<EspionageState>();
        s->dip.core.num_players = 2;
        s->dip.core.rng.set_seed(0x1234567U);
        leader(s->leaders, 5, 0, skills, xp);
        return s;
    };
    // 400 turns against 20 spies of empire 1 in the empire of the leader.
    const auto caught = [&](const TurnRules& r, std::uint32_t skills) {
        auto s = make(skills, 0);
        Espionage e(*s, r.espionage, r.diplomacy, r.research, r.economy);
        int n = 0;
        for (int turn = 0; turn < 400; ++turn) {
            e.set_spies(1, 0, 20);
            e.leader_pass();
            n += static_cast<int>(20 - e.spies(1, 0));
        }
        return n;
    };
    CHECK(caught(*off, kSpyHunter) == 0);
    const int plain = caught(*on, kSpyHunter);
    CHECK(plain > 0);
    CHECK(plain < 24);  // 2 % of 400 are 8
    CHECK(caught(*off, kBetterSpyHunter) == caught(*on, kBetterSpyHunter));
    const auto defence = [&](const TurnRules& r, std::uint32_t skills, int xp) {
        auto s = make(skills, xp);
        Espionage e(*s, r.espionage, r.diplomacy, r.research, r.economy);
        Espionage::I attack = 0;
        Espionage::I def = 0;
        REQUIRE(e.skills_of(0, attack, def));
        auto bare = make(0, xp);
        Espionage without(*bare, r.espionage, r.diplomacy, r.research, r.economy);
        Espionage::I none = 0;
        REQUIRE(without.skills_of(0, attack, none));
        return def - none;
    };
    CHECK(defence(*off, kMindReader, 0) == 0);
    CHECK(defence(*on, kMindReader, 0) == 2);
    CHECK(defence(*off, kBetterMindReader, 200) == 6);  // level 2, counted from 0
    CHECK(defence(*on, kBetterMindReader, 200) == 9);
}

namespace {

constexpr int kStar = 2, kPlanet = 5, kColony = 0;

// Empire 1 owns colony 0 on planet 5 at star 2 (three pops); a cruiser of empire 0, which reads minds, is in orbit.
std::unique_ptr<EconomyState> siege(bool human) {
    auto out = std::make_unique<EconomyState>();
    EconomyState& s = *out;
    s.rng.set_seed(0x2468ACE1U);
    s.num_players = 2;
    s.difficulty = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x65, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int st = 0; st < 6; ++st) {
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
        for (int e = 0; e < 8; ++e) {
            s.stars.w8(st, 0x42 + e, 0xFF);
        }
    }
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x28, p == 1 && human ? 100 : 0);
        s.players.w16(p, 0x29, 0xFFFF);
    }
    s.stars.w16(kStar, 0x4A, kPlanet);
    s.planets.w16(kPlanet, 0, kColony);
    s.planets.w8(kPlanet, 2, kStar);
    s.planets.w8(kPlanet, 5, 2);
    s.planets.w8(kPlanet, 8, 8);  // a mild climate
    s.planets.w8(kPlanet, 0xB, 2);
    s.colonies.w8(kColony, 0, 1);
    s.colonies.w16(kColony, 2, kPlanet);
    s.colonies.w8(kColony, 0xA, 12);
    for (int k = 0; k < 12; ++k) {
        s.colonies.w32(kColony, 0xC + 4 * k, 1U | (1U << 4));
    }
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(kColony, 0x115 + 2 * k, 0xFFFF);
    }
    s.players.w16(1, 0x29, kPlanet);
    s.players.w8(0, 0x8B8, 1);
    s.num_colonies = 1;
    s.ships.w8(0, 0x63, 0);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, kStar);
    s.ships.w8(0, 0x10, 2);
    s.ships.w16(0, 0x74, 0xFFFF);
    s.num_ships = 1;
    return out;
}
ColonyAttackRules attack_rules(const TurnRules& r) {
    return ColonyAttackRules{&r.economy, &r.combat, &r.design, &r.ai, &r.leaders};
}

}  // namespace

TEST_CASE("leader fixes: mind readers keep a colony from being taken over, spy hunters do not (#812)", "[sim][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.leaders.mind_reader_guard"});
    const auto possible = [](const TurnRules& r, std::uint32_t skills) {
        auto s = siege(false);
        leader(s->leaders, 5, 1, skills);
        s->leaders.w8(5, kKind, 1);
        s->leaders.w16(5, kPlace, kStar);
        const CampaignCombatEnv combat;
        ColonyAttack attack(*s, attack_rules(r), ColonyAttackEnv{}, combat, 6, 1);
        return attack.mind_control_possible(0, kColony);
    };
    CHECK(possible(*off, 0));
    CHECK_FALSE(possible(*off, kSpyHunter));
    CHECK(possible(*off, kMindReader));
    CHECK(possible(*off, kBetterMindReader));
    CHECK(possible(*on, 0));
    CHECK(possible(*on, kSpyHunter));
    CHECK_FALSE(possible(*on, kMindReader));
    CHECK_FALSE(possible(*on, kBetterMindReader));
}

TEST_CASE("event fixes: a monster of the first kind lays every planet waste (#826)", "[sim][fixes]") {
    constexpr int kClimate = 8;
    const auto climate_after = [](const TurnRules& r, bool human) {
        auto s = siege(human);
        const int monster = kLayout8.code(SpecialOwner::monster_1);
        s->ships.w8(0, 0x63, monster);
        s->ships.w8(0, 0x13, 2);
        s->ships.w16(0, 0x1C, 0x2D);  // its weapon
        s->ships.w8(0, 0x1E, 2);
        s->ships.w8(0, 0x1F, 2);
        s->ships.w8(0, 0x20, 0xF);
        ColonyAttackEnv hits;
        hits.tactical_bombardment = [](const std::vector<int>&, int, BombRecord& rec) { rec[3] = 3; };
        const CampaignCombatEnv combat;
        BattlePresence presence;
        presence.player.resize(6);
        presence.nonplayer.resize(6);
        presence.needs.resize(6);
        ColonyAttack attack(*s, attack_rules(r), hits, combat, 6, 0);
        attack.run({0}, 1, kColony, presence, kStar);
        INFO("pops left " << s->colonies.i16(kColony, 0xA));
        CHECK(s->colonies.u8(kColony, 0) == 1);  // the colony lives on
        return static_cast<int>(s->planets.u8(kPlanet, kClimate));
    };
    const auto off = with({});
    const auto on = with({"fix.events.waste_for_all"});
    CHECK(climate_after(*off, true) == 0);
    CHECK(climate_after(*off, false) == 8);
    CHECK(climate_after(*on, true) == 0);
    CHECK(climate_after(*on, false) == 0);
}

TEST_CASE("leader fixes: a fleet under way flies with the pilot it has (#815)", "[sim][fixes]") {
    constexpr int kSpeed = 0x6C, kFree = 0x6B, kLeft = 0x6D, kOfficer = 0x74, kEmpireSpeed = 0x5A0;
    // Two ships of empire 0 fly from star 0 to star 1, 600 units away; the pilot sits on the second one.
    const auto make = [](bool pilot) {
        auto out = std::make_unique<MovementState>();
        MovementState& s = *out;
        s.num_ships = 2;
        s.num_stars = 2;
        s.num_players = 1;
        s.stars.w16(1, 0xF, 600);
        for (int st = 0; st < 2; ++st) {  // no wormholes; the empire has a colony at both ends
            s.stars.w8(st, 0x29, 0xFF);
            s.stars.set_mask(st, 0x38, 1);
        }
        for (int i = 0; i < 2; ++i) {
            s.ships.w8(i, 0x64, 0);
            s.ships.w16(i, kOfficer, 0xFFFF);
        }
        s.players.w8(0, kEmpireSpeed, 2);
        s.players.w8(0, 0x324, 100);
        leader(s.leaders, 5, 0, 0, 0);
        s.leaders.w8(5, kPilot, 2);  // the better skill: +1 at the first level, +2 from the fourth on
        s.leaders.w16(5, kPlace, 1);
        if (pilot) {
            s.ships.w16(1, kOfficer, 5);
        }
        return out;
    };
    const auto fly = [](MovementState& s, const TurnRules& r) {
        Movement m(s, r.movement, r.leaders);
        std::array<std::uint8_t, kTripSize> trip{};
        const auto planned = m.plan_trip({0, 1}, 1);
        REQUIRE(planned.has_value());
        trip = *planned;
        m.set_destination({0, 1}, 1, trip);
    };
    const auto off = with({});
    const auto on = with({"fix.leaders.navigator_at_once"});
    for (const TurnRules* r : {off.get(), on.get()}) {
        const bool fixed = r == on.get();
        INFO("fixed " << fixed);
        auto s = make(true);
        fly(*s, *r);
        Movement m(*s, r->movement, r->leaders);
        CHECK(s->ships.u8(0, kSpeed) == 3);
        m.movement_pass();
        CHECK(s->ships.u8(0, kSpeed) == 3);  // nothing has changed
        const int left = s->ships.u8(0, kLeft);
        s->leaders.w16(5, kExperience, 400);  // the fourth level
        m.movement_pass();
        CHECK(s->ships.u8(0, kSpeed) == (fixed ? 4 : 3));
        CHECK((s->ships.u8(0, kLeft) < left - 1) == fixed);
        s->ships.w16(1, kOfficer, 0xFFFF);  // he leaves
        m.movement_pass();
        for (const int ship : {0, 1}) {
            CHECK(s->ships.u8(ship, kSpeed) == (fixed ? 2 : 3));
            CHECK((s->ships.u8(ship, kFree) == 0) == fixed);
        }
        // A fleet that got its order before the switch was on (a game taken over) keeps its speed, until the pilot
        // goes.
        auto old = make(true);
        old->leaders.w16(5, kExperience, 400);
        fly(*old, *off);
        CHECK(old->ships.u8(0, kSpeed) == 4);
        CHECK(old->ships.u8(0, kFree) == 1);
        Movement later(*old, r->movement, r->leaders);
        later.movement_pass();
        CHECK(old->ships.u8(0, kSpeed) == 4);
        old->ships.w16(1, kOfficer, 0xFFFF);
        later.movement_pass();
        CHECK(old->ships.u8(0, kSpeed) == (fixed ? 2 : 4));
        // One joins on the way.
        auto t = make(false);
        fly(*t, *r);
        Movement n(*t, r->movement, r->leaders);
        t->ships.w16(1, kOfficer, 5);
        n.movement_pass();
        CHECK(t->ships.u8(0, kSpeed) == (fixed ? 3 : 2));
        CHECK(t->ships.u16(0, 0x67) == t->ships.u16(1, 0x67));
    }
}

TEST_CASE("leader fixes: who travels to a ship that is taken goes home (#816)", "[sim][tactical][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.leaders.captured_on_the_way"});
    const auto sent_home = [](const TurnRules& r, bool taken, int travel) {
        const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        TacticalSetup setup;
        setup.state = file->state;
        CombatState& c = setup.state.combat;
        for (int i = 1; i < c.count; ++i) {
            c.ships.w8(i, sf::removed, i < 3 ? 0 : 5);
            c.ships.w8(i, sf::departed, 0);
            c.ships.w8(i, sf::retreating, 0);
            c.ships.w16(i, sf::leader, -1);
            c.ships.w16(i, 0x1E, i < 3 ? i : -1);
            c.ships.w8(i, sf::drive, 1);
            c.ships.w16(i, sf::speed, 5);
        }
        // Ship 1 belonged to the defender; at the end the attacker has it.
        c.ships.w8(1, sf::owner, taken ? c.attacker_player : c.defender_player);
        c.ships.w8(1, sf::original_owner, c.defender_player);
        c.ship_tab.w8(1, 0x63, c.defender_player);
        c.ship_tab.w16(1, 0x74, 7);
        c.leaders.w8(7, kEmployer, c.defender_player);
        c.leaders.w8(7, kTravel, travel);
        c.colony_slot = -1;
        BattleFight fight;
        fight.star = 0;
        fight.colony = -1;
        fight.fa = {2};
        fight.fd = {1};
        setup.attackers = fight.fa;
        setup.defenders = fight.fd;
        TacticalCampaign campaign;
        campaign.combat = &r.combat;
        campaign.tactical = &r.tactical;
        campaign.design = &r.design;
        campaign.setup = &r.tactical_setup;
        campaign.num_players = c.players.count();
        TacticalCampaignEnv env;
        std::vector<int> home;
        env.officer_pool = [&home](int lid) { home.push_back(lid); };
        EconomyState tables;
        (void)tactical_end_of_combat(tables, setup, fight, taken ? 1 : -1, campaign, env);
        return home;
    };
    CHECK(sent_home(*off, true, 3).empty());
    CHECK(sent_home(*on, true, 3) == std::vector<int>{7});
    CHECK(sent_home(*on, false, 3).empty());  // the ship stays ours
}

namespace {

constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipOfficer = 0x74, kNobody = 0xFF;

// Leader 7 had ship 3, then an enemy got the ship; this is what became of him.
template <class State>
void left_a_ship(State& s, int status, int employer, int post, int travel) {
    s.ships.w8(3, kShipOwner, 2);
    s.ships.w16(3, kShipOfficer, 7);
    s.leaders.w8(7, kKind, 0);
    s.leaders.w8(7, kStatus, status);
    s.leaders.w8(7, kEmployer, employer);
    s.leaders.w16(7, kPlace, post);
    s.leaders.w8(7, kTravel, travel);
}

}  // namespace

TEST_CASE("leader fixes: who has left does not come back into service with a lost ship (#1386)", "[sim][fixes]") {
    for (const bool fixed : {false, true}) {
        const auto r = fixed ? with({"fix.leaders.gone_stays_gone"}) : with({});
        CAPTURE(fixed);
        const auto movement = std::make_unique<MovementState>();
        MovementState& m = *movement;
        Movement ships(m, r->movement, r->leaders);
        // His old ship is lost while he is free, dead, offered to an empire, or serves and is on the way.
        left_a_ship(m, 0xFF, kNobody, -1, 0);
        ships.leader_release(7);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 0xFF : 0));
        CHECK(m.leaders.u8(7, kEmployer) == kNobody);
        CHECK(m.ships.i16(3, kShipOfficer) == (fixed ? -1 : 7));
        left_a_ship(m, 0xFE, kNobody, -1, 0);
        ships.leader_release(7);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 0xFE : 0));
        left_a_ship(m, 4, 1, -1, 12);
        ships.leader_release(7);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 4 : 0));  // in the original he now serves without his price
        CHECK(m.leaders.u8(7, kTravel) == (fixed ? 12 : 0));
        left_a_ship(m, 1, 1, 3, 2);
        ships.leader_release(7);
        CHECK(m.leaders.u8(7, kStatus) == 0);
        CHECK(m.leaders.u8(7, kEmployer) == 1);
        CHECK(m.ships.i16(3, kShipOfficer) == -1);
        // A death takes nobody from the free ones.
        left_a_ship(m, 0xFF, kNobody, -1, 0);
        ships.leader_dismiss(7);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 0xFF : 0xFE));
        // The first recorded game: free, with the rest of an old journey to ship 3; leader 9 is on the way to it.
        left_a_ship(m, 0xFF, kNobody, 3, 3);
        m.ships.w16(3, kShipOfficer, 9);
        m.leaders.w8(9, kStatus, 1);
        m.leaders.w8(9, kEmployer, 2);
        m.leaders.w16(9, kPlace, 3);
        m.leaders.w8(9, kTravel, 2);
        ships.remove_ship(3);
        CHECK(m.ships.u8(3, kShipMode) == 5);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 0xFF : 0));
        CHECK(m.leaders.u8(9, kStatus) == (fixed ? 0 : 1));
        // In service without an employer, from before the repair.
        left_a_ship(m, 0, kNobody, -1, 0);
        ships.leader_release(7);
        CHECK(m.leaders.u8(7, kStatus) == (fixed ? 0xFF : 0));

        // The cause: he goes while an enemy has his ship, and the ship keeps his name.
        const auto leaders = std::make_unique<LeaderState>();
        LeaderState& l = *leaders;
        left_a_ship(l, 1, 1, 3, 0);
        Leaders(l, r->leaders).release(7);
        CHECK(l.leaders.u8(7, kStatus) == 0xFF);
        CHECK(l.ships.i16(3, kShipOfficer) == (fixed ? -1 : 7));
        // An officer of the new owner takes his place.
        left_a_ship(l, 0xFF, kNobody, -1, 0);
        l.leaders.w8(8, kEmployer, 2);
        l.leaders.w16(8, kPlace, -1);
        Leaders(l, r->leaders).assign_ship(8, 3, 0);
        CHECK(l.ships.i16(3, kShipOfficer) == 8);
        CHECK(l.leaders.u8(7, kStatus) == (fixed ? 0xFF : 0));
    }
}

namespace {

// Three empires with a colony each at a star of its own; events are possible, nothing runs.
std::unique_ptr<EventWorld> galaxy(std::uint32_t seed, int turn) {
    auto out = std::make_unique<EventWorld>();
    EventWorld& w = *out;
    w.num_players = 3;
    w.num_colonies = 3;
    w.num_stars = 3;
    w.stardate = 35000 + turn;
    w.last_event = 35000;
    w.delay = 100;
    w.difficulty = 2;
    w.rng.set_seed(seed);
    for (int st = 0; st < 3; ++st) {
        for (int k = 0; k < 5; ++k) {
            w.stars.w16(st, 0x4A + 2 * k, k == 0 ? st : 0xFFFF);
        }
        w.stars.w8(st, 0x14, st);
        w.stars.set_mask(st, 0x38, 1 << st);
        w.planets.w16(st, 0, st);
        w.planets.w8(st, 2, st);
        w.planets.w8(st, 8, 5);
        w.colonies.w8(st, 0, st);
        w.colonies.w16(st, 2, st);
        w.colonies.w8(st, 0xA, 10);
        w.players.w16(st, 0x5E8, 10 + 20 * st);
        w.players.w32(st, 0x32, 100000);
        for (int o = 0; o < 3; ++o) {
            w.players.w8(st, 0x584 + o, 1);
        }
    }
    Events(w, with({})->events).reset_slots();
    w.last_event = 35000;
    w.delay = 100;
    return out;
}
constexpr int kState = 1, kTimer = 2, kTarget = 3, kValue = 5, kRest = 7;

}  // namespace

TEST_CASE("events: a changed climate never takes a planet's food below nothing (#2258)", "[sim][mods]") {
    constexpr int kChange = 1, kType = 8, kFood = 0x0B;  // the event that changes a planet's climate
    for (const int new_food : {-3, 5}) {
        CAPTURE(new_food);
        const auto rules = with({});
        rules->events.planet_food[static_cast<std::size_t>(rules->events.flux_planet_type)] = new_food;
        rules->events.planet_food[5] = 2;
        auto w = galaxy(7919U, 300);
        w->planets.w8(0, kFood, 0);
        w->events.w8(kChange, 0, 0);
        w->events.w8(kChange, kState, ev_running);
        w->events.w16(kChange, kTarget, 0);
        Events(*w, rules->events).turn_effects();
        REQUIRE(w->planets.u8(0, kType) == rules->events.flux_planet_type);
        CHECK(w->planets.u8(0, kFood) == (new_food < 0 ? 0 : new_food - 2));
    }
}

TEST_CASE("event fixes: what is over stays over (#823, #827)", "[sim][fixes]") {
    // A plague whose last points are done this turn, in 400 turns with other random numbers.
    const auto ended = [](const TurnRules& r, int kind) {
        int n = 0;
        for (std::uint32_t seed = 1; seed <= 400; ++seed) {
            auto w = galaxy(seed * 7919U, 300);
            w->events.w8(kind, 0, 0);
            w->events.w8(kind, kState, ev_running);
            w->events.w8(kind, kTimer, 10);
            w->events.w16(kind, kTarget, 0);
            w->events.w16(kind, kValue, 0);
            w->events.w16(kind, kRest, 50);
            Events(*w, r.events).turn_effects();
            n += w->events.u8(kind, kState) == ev_done_news ? 1 : 0;
        }
        return n;
    };
    const auto off = with({});
    const auto on = with({"fix.events.finished_stays_finished"});
    for (const int kind : {2, 16}) {
        INFO("kind " << kind);
        const int before = ended(*off, kind);
        CHECK(before < 395);
        CHECK(before > 360);
        CHECK(ended(*on, kind) == 400);
    }
}

TEST_CASE("event fixes: an event of a colony goes to whoever has conquered it (#2125)", "[sim][fixes]") {
    // The event began with empire 0; its colony belongs to `owner` now. The empire in the slot after a turn, and after
    // the step that draws a new event.
    const auto subject = [](const TurnRules& r, int kind, int state, int owner, bool draw) {
        auto w = galaxy(4711, 300);
        w->colonies.w8(0, 0, owner);
        w->events.w8(kind, 0, 0);
        w->events.w8(kind, kState, state);
        w->events.w8(kind, kTimer, 5);
        w->events.w16(kind, kTarget, 0);
        w->events.w16(kind, kValue, 5000);
        w->events.w16(kind, kRest, 5000);
        Events e(*w, r.events);
        if (draw) {
            e.determine_event();
        } else {
            e.turn_effects();
        }
        return static_cast<int>(w->events.u8(kind, 0));
    };
    const auto off = with({});
    const auto on = with({"fix.events.new_owner"});
    for (const int kind : {2, 16, 17}) {
        for (const int state : {ev_running, ev_run_news}) {
            for (const bool draw : {false, true}) {
                INFO("kind " << kind << " state " << state << " draw " << draw);
                CHECK(subject(*off, kind, state, 1, draw) == 0);
                CHECK(subject(*on, kind, state, 1, draw) == 1);
                CHECK(subject(*on, kind, state, 0, draw) == 0);
                CHECK(subject(*on, kind, state, 0xFF, draw) == 0);  // a colony that is gone has no owner
            }
        }
        CHECK(subject(*on, kind, ev_done, 1, false) == 0);  // it is over
    }
    CHECK(subject(*on, 6, ev_running, 1, false) == 0);  // an event of an empire stays with it
}

TEST_CASE("event fixes: comets, monsters, relations, stars without research (#819, #822, #824)", "[sim][fixes]") {
    struct Seen {
        std::map<int, int> kinds{};
        int free_star = 0;           // exploding stars that ask for no work
        std::map<int, int> other{};  // the second empire of the diplomatic events
    };
    const auto create = [](const TurnRules& r, int turn, bool flux) {
        Seen out;
        for (std::uint32_t seed = 1; seed <= 3000; ++seed) {
            auto w = galaxy(seed * 104729U, turn);
            if (flux) {
                w->events.w8(9, kState, ev_running);
            }
            Events(*w, r.events).determine_event();
            for (int k = 0; k < 28; ++k) {
                if (k != 9 && w->events.u8(k, kState) != ev_free) {
                    ++out.kinds[k];
                }
            }
            out.free_star += w->events.u8(24, kState) == ev_new && w->events.i16(24, kValue) < 1 ? 1 : 0;
            if (w->events.u8(4, kState) == ev_new) {
                ++out.other[w->events.i16(4, kTarget)];
            }
        }
        return out;
    };
    const auto off = with({});
    const auto on = with({"fix.events.flux_test", "fix.events.supernova_no_research", "fix.events.diplomatic_events"});
    const auto monsters = [](Seen& s) { return s.kinds[19] + s.kinds[20] + s.kinds[21] + s.kinds[22] + s.kinds[23]; };
    Seen calm = create(*off, 400, false);
    Seen storm = create(*off, 60, true);
    CHECK(calm.kinds[2] == 0);
    CHECK(monsters(storm) > 0);
    CHECK(calm.free_star > 0);
    CHECK(calm.other.size() == 1);  // always empire 0
    CHECK(calm.other.contains(0));
    Seen calm_now = create(*on, 400, false);
    Seen storm_now = create(*on, 400, true);
    Seen early_now = create(*on, 60, false);
    CHECK(calm_now.kinds[2] > 0);
    CHECK(monsters(calm_now) > 0);
    CHECK(storm_now.kinds[2] == 0);
    CHECK(monsters(storm_now) == 0);
    CHECK(monsters(early_now) == 0);
    CHECK(calm_now.kinds[24] > 0);
    CHECK(calm_now.free_star == 0);
    CHECK(calm_now.other.size() == 2);  // the third one is the largest empire, which every such event hits here
    // One change each: the feelings that count are the second empire's, or the first one's when the second is a human.
    for (const TurnRules* rules : {off.get(), on.get()}) {
        for (const bool human : {false, true}) {
            auto w = galaxy(1, 300);
            w->players.w8(1, 0x28, human ? 100 : 0);
            w->events.w8(4, 0, 2);
            w->events.w8(4, kState, ev_new);
            w->events.w16(4, kTarget, 1);
            Events(*w, rules->events).turn_effects();
            const std::vector<std::int32_t> as_original{-100, 2, 1, 0}, turned{-100, 1, 2, 0};
            REQUIRE(std::ranges::count(w->effects, EventEffectKind::relation, &EventEffect::kind) == 1);
            const auto change = std::ranges::find(w->effects, EventEffectKind::relation, &EventEffect::kind);
            CHECK(change->v == (human && rules == on.get() ? turned : as_original));
        }
    }
}

TEST_CASE("event fixes: no event about research for an empire without a field (#1285)", "[sim][fixes]") {
    constexpr int kPoints = 0x1EB, kField = 0x321, kChosen = 7;
    // How often the two kinds come in 4000 turns of empires that have points, with or without a field.
    const auto hit = [](const TurnRules& r, bool chosen) {
        std::map<int, int> out;
        for (std::uint32_t seed = 1; seed <= 4000; ++seed) {
            auto w = galaxy(seed * 104729U, 300);
            for (int p = 0; p < 3; ++p) {
                w->players.w32(p, kPoints, 500);
                w->players.w8(p, kField, chosen ? kChosen : 0);
            }
            Events(*w, r.events).determine_event();
            for (const int kind : {3, 18}) {
                out[kind] += w->events.u8(kind, kState) == ev_new ? 1 : 0;
            }
        }
        return out;
    };
    const auto off = with({});
    const auto on = with({"fix.events.no_research_field"});
    auto before = hit(*off, false);
    auto after = hit(*on, false);
    for (const int kind : {3, 18}) {
        INFO("kind " << kind);
        CHECK(before[kind] > 0);
        CHECK(after[kind] == 0);
    }
    CHECK(hit(*on, true) == hit(*off, true));  // nobody with a field notices the switch
    CHECK(hit(*on, true)[3] > 0);
}

TEST_CASE("event fixes: no lucky event completes a field that was finished just before (#2003)", "[sim][fixes]") {
    constexpr int kPending = 0x30, kPoints = 0x1EB, kField = 0x321, kOrdinary = 7, kRepeatable = 0x4B;
    // How often the two events about research come in 4000 turns.
    const auto hit = [](const TurnRules& r, int field, bool finished) {
        std::map<int, int> out;
        for (std::uint32_t seed = 1; seed <= 4000; ++seed) {
            auto w = galaxy(seed * 104729U, 300);
            for (int p = 0; p < 3; ++p) {
                w->players.w32(p, kPoints, 500);
                w->players.w8(p, kField, field);
                w->players.w8(p, kPending, finished ? 1 : 0);
            }
            Events(*w, r.events).determine_event();
            for (const int kind : {3, 18}) {
                out[kind] += w->events.u8(kind, kState) == ev_new ? 1 : 0;
            }
        }
        return out;
    };
    const auto original = with({});
    const auto first = with({"fix.turn.economy_step_first"});
    for (const int field : {kOrdinary, kRepeatable}) {
        CAPTURE(field);
        CHECK(hit(*original, field, true)[18] > 0);  // there the mark is one turn old and means nothing
        auto after = hit(*first, field, true);
        CHECK(after[18] == 0);
        CHECK(after[3] > 0);  // points can be stolen as before
        CHECK(hit(*first, field, false) == hit(*original, field, false));
    }
}

namespace {

// What happened to each kind of event in a game that only draws events and lets them run.
struct Seen {
    std::map<int, std::vector<int>> began{};  // kind -> turns in which it was drawn
    std::map<int, std::vector<int>> ended{};  // kind -> turns whose news say that it is over
};
Seen play_events(const TurnRules& r, std::uint32_t seed, int turns) {
    Seen out;
    const auto world = galaxy(seed, 0);
    EventWorld& w = *world;
    sim::test::set_fixed_event_hooks(w, 1);  // an earthquake that breaks nothing would free its slot at once
    for (int t = 1; t <= turns; ++t) {
        w.stardate = 35000 + t;
        Events(w, r.events).determine_event();
        for (int k = 0; k < 29; ++k) {
            if (w.events.u8(k, kState) == ev_new) {  // the step below makes another state of it
                out.began[k].push_back(t);
            }
        }
        Events(w, r.events).turn_effects();
        for (int k = 0; k < 29; ++k) {
            if (w.events.u8(k, kState) == ev_done_news) {
                out.ended[k].push_back(t);
            }
        }
        w.effects.clear();
    }
    return out;
}

// Turns until the kind's slot is free, -1 = not within 100 turns.
int turns_until_free(EventWorld& w, const TurnRules& r, int kind) {
    for (int t = 1; t <= 100; ++t) {
        Events(w, r.events).turn_effects();
        if (w.events.u8(kind, kState) == ev_free) {
            return t;
        }
    }
    return -1;
}

}  // namespace

TEST_CASE("events come again: a kind comes back 20 turns after its end, never earlier (#1284)", "[sim][fixes]") {
    const auto off = with({});
    const auto on = with({"opt.events.come_again"});
    int again = 0;
    int shortest = 1000;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        for (const auto& [kind, turns] : play_events(*off, seed * 104729U, 600).began) {
            INFO("without the switch: kind " << kind << ", seed " << seed);
            CHECK(turns.size() == 1);
        }
        const Seen seen = play_events(*on, seed * 104729U, 600);
        for (const auto& [kind, turns] : seen.began) {
            for (std::size_t i = 1; i < turns.size(); ++i) {
                INFO("kind " << kind << ", seed " << seed << ", again in turn " << turns[i]);
                // Monsters go without a word here: nobody fights them, and no ship carries them.
                int over = 0;
                if (seen.ended.contains(kind)) {
                    for (const int end : seen.ended.at(kind)) {
                        over = end < turns[i] ? end : over;
                    }
                }
                over = std::max(over, turns[i - 1]);
                CHECK(turns[i] - over >= kComeAgainAfter);
                shortest = std::min(shortest, turns[i] - over);
                ++again;
            }
        }
    }
    CHECK(again > 100);
    CHECK(shortest <= kComeAgainAfter + 3);
}

TEST_CASE("event fixes: the name of a bombing told before the update leaves the slot (#1767)", "[sim][fixes]") {
    const auto on = with({"fix.events.monster_news"});
    const auto world = galaxy(5, 300);
    EventWorld& w = *world;
    // As the old program left it: running, or just told, with the bombed empire in the subject.
    for (const int state : {ev_running, ev_run_news}) {
        CAPTURE(state);
        w.events.w8(19, 0, 1);
        w.events.w8(19, kState, state);
        w.events.w8(19, kTimer, 0);
        w.events.w16(19, kValue, -1);
        w.events.w16(19, kRest, 0);
        Events(w, on->events).turn_effects();
        CHECK_FALSE(Events(w, on->events).player_has_bad_event(1));
    }
}

TEST_CASE("events come again: a monster paid to go is still about (#1769)", "[sim][fixes]") {
    const auto on = with({"opt.events.come_again"});
    const auto world = galaxy(1, 300);
    EventWorld& w = *world;
    w.num_ships = 1;
    w.ships.w8(0, 0x63, kLayout8.code(SpecialOwner::monster_1));
    w.ships.w8(0, 0x64, 2);  // ordered to another star
    w.ships.w8(0, 0x14, 1);  // wanders
    w.events.w8(19, kState, ev_running);
    Events(w, on->events).turn_effects();
    CHECK(w.events.u8(19, kState) == ev_running);
}

TEST_CASE("events come again: which slots are freed, and when (#1284)", "[sim][fixes]") {
    const auto on = with({"opt.events.come_again"});
    const auto off = with({});
    const auto world = galaxy(1, 300);
    EventWorld& w = *world;
    SECTION("the news of the end in turn T: free after the events of turn T + 19, so it can be drawn in T + 20") {
        w.events.w8(6, kState, ev_done_news);
        CHECK(turns_until_free(w, *on, 6) == kComeAgainAfter - 1);
        CHECK(w.events.u8(6, 0) == 0xFF);
        CHECK(w.events.i16(6, kTarget) == -1);
    }
    SECTION("a game from before the switch: whatever its closed slots hold, they start to wait") {
        for (const int timer : {0, 5, 0x14, 22, 0xFF}) {
            CAPTURE(timer);
            w.events.w8(16, kState, ev_done);
            w.events.w8(16, kTimer, timer);
            CHECK(turns_until_free(w, *on, 16) == kComeAgainAfter);
            w.events.w8(16, kState, ev_done);
            CHECK(turns_until_free(w, *off, 16) == -1);
        }
    }
    SECTION("after a plague of any length: 20 turns, whether research ends it or its colony is lost") {
        const auto rules = with({"opt.events.come_again", "fix.events.finished_stays_finished"});
        // A plague at a colony without research, whose timer stands at `timer`.
        const auto plague = [&w](int timer) {
            w.events.w8(16, 0, 0);
            w.events.w8(16, kState, ev_running);
            w.events.w8(16, kTimer, timer);
            w.events.w16(16, kTarget, 0);
            w.events.w16(16, kValue, 50);
            w.events.w16(16, kRest, 50);
        };
        const auto cured = [&w, &rules] {
            w.events.w16(16, kValue, 0);
            Events(w, rules->events).turn_effects();
            CHECK(w.events.u8(16, kState) == ev_done_news);
            CHECK(turns_until_free(w, *rules, 16) == kComeAgainAfter - 1);
        };
        for (int length = 90; length <= 270; ++length) {
            CAPTURE(length);
            for (const bool lost : {false, true}) {
                plague(0xFF);  // as a new one has it
                for (int t = 0; t < length; ++t) {
                    Events(w, rules->events).turn_effects();
                }
                if (lost) {
                    Events(w, rules->events).clear_events_of_colony(0);
                    CHECK(w.events.u8(16, kState) == ev_done);
                    CHECK(turns_until_free(w, *rules, 16) == kComeAgainAfter);
                } else {
                    cured();
                }
            }
        }
        for (int timer = 95; timer <= 135; ++timer) {  // the switch comes on in the turn that ends it
            CAPTURE(timer);
            plague(timer);
            cured();
        }
    }
    SECTION("switched off while a kind waits it stays closed, switched on again it goes on") {
        w.events.w8(6, kState, ev_done);
        for (int t = 0; t < 5; ++t) {
            Events(w, on->events).turn_effects();
        }
        CHECK(turns_until_free(w, *off, 6) == -1);
        CHECK(turns_until_free(w, *on, 6) == kComeAgainAfter - 5);
    }
    SECTION("an event that still runs keeps its kind, and the slots that are no random events stay") {
        w.events.w8(14, 0, 0);
        w.events.w8(14, kState, ev_running);  // pirates whom nobody fights
        w.events.w16(14, kTarget, 1);         // the empty ship records of this world name star 0
        w.events.w16(14, kValue, 50);
        w.events.w16(14, kRest, 50);
        for (const int k : {27, 29, 30, 31, 32}) {
            w.events.w8(k, kState, ev_done);
            w.events.w16(k, kValue, 2);
        }
        CHECK(turns_until_free(w, *on, 14) == -1);
        for (const int k : {27, 29, 30, 31, 32}) {
            CAPTURE(k);
            CHECK(w.events.u8(k, kState) == ev_done);
            CHECK(w.events.i16(k, kValue) == 2);
        }
    }
    SECTION("a kind of monster waits until none of it wanders about any more") {
        constexpr int kSlot = 21, kShipOwnerByte = 0x63, kShipModeByte = 0x64, kWanders = 0x14, kNoShip = 5;
        w.num_ships = 2;
        const int owner = layout_of(w.players).code(SpecialOwner::monster_1) + kSlot - 19;
        for (int s = 0; s < 2; ++s) {  // the first one flies, the second one guards a planet
            w.ships.w8(s, kShipOwnerByte, owner);
            w.ships.w8(s, kShipModeByte, s == 0 ? 1 : 0);
            w.ships.w8(s, kWanders, s == 0 ? 1 : 0);
        }
        w.events.w8(kSlot, kState, ev_done);
        CHECK(turns_until_free(w, *on, kSlot) == -1);
        w.ships.w8(0, kShipModeByte, kNoShip);
        CHECK(turns_until_free(w, *on, kSlot) == kComeAgainAfter);
        // Gone without a word: the slot still says that it runs.
        w.events.w8(kSlot, kState, ev_running);
        w.events.w8(kSlot, kTimer, 0xFF);
        CHECK(turns_until_free(w, *on, kSlot) == kComeAgainAfter);
        w.events.w8(kSlot, kState, ev_running);
        w.events.w8(kSlot, kTimer, 0xFF);
        CHECK(turns_until_free(w, *off, kSlot) == -1);
    }
}

TEST_CASE("event fixes: with several people a star's event does not ask whose map it is (#1460)", "[sim][fixes]") {
    constexpr int kControl = 0x28, kEliminated = 0x24, kContact = 0x584, kMark = 0x14, kUnseen = 0xFF;
    // The star found for empire 2 on the map of `who`. People play empires 0 and 1; only empire 1 may have met it.
    const auto found = [](const TurnRules& r, int who, bool several, bool met, bool gone = false) {
        auto w = galaxy(1, 300);
        w->several_people = several;
        w->players.w8(0, kControl, 100);
        w->players.w8(1, kControl, 100);
        w->players.w8(1, kEliminated, gone ? 1 : 0);
        w->players.w8(0, kContact + 2, 0);
        w->players.w8(1, kContact + 2, met ? 1 : 0);
        w->stars.w8(2, kMark, w->players.u8(who, kContact + 2) != 0 ? 2 : kUnseen);
        return Events(*w, r.events).pick_star_owned(2);
    };
    const auto off = with({});
    const auto on = with({"fix.turn.order_of_people"});
    CHECK(found(*off, 0, true, true) == -1);  // the original: it depends on whose map it is
    CHECK(found(*off, 1, true, true) == 2);
    CHECK(found(*on, 0, true, true) == 2);  // it is enough that one of them knows the empire
    CHECK(found(*on, 1, true, true) == 2);
    CHECK(found(*on, 0, true, false) == -1);       // nobody knows it: no event, as in the original
    CHECK(found(*on, 1, true, true, true) == -1);  // who is out of the game does not count
    CHECK(found(*on, 0, false, true) == -1);       // one person: nothing changes
    CHECK(found(*on, 1, false, true) == 2);

    // Whoever sees everything knows every empire, met or not.
    constexpr int kSeesAll = 0xE75, kSeesAll2 = 0x8BA;
    for (const int sees : {kSeesAll, kSeesAll2}) {
        INFO(sees);
        auto w = galaxy(1, 300);
        w->several_people = true;
        w->players.w8(0, kControl, 100);
        w->players.w8(0, kContact + 2, 0);
        w->players.w8(0, sees, 1);
        w->stars.w8(2, kMark, kUnseen);
        CHECK(Events(*w, on->events).pick_star_owned(2) == 2);
    }

    // Thirteen empires: a person in empire 10, a star of empire 12.
    for (const bool met : {false, true}) {
        INFO(met);
        auto w = galaxy(1, 300);
        w->several_people = true;
        w->players = RecordTable(wide::kPlayer, wide::kSlots);
        w->num_players = wide::kSlots;
        w->players.w8(10, kControl, 100);
        w->players.w8_of(10, kContact, 12, met ? 1 : 0);
        w->colonies.w8(2, 0, 12);
        w->stars.w8(2, kMark, kUnseen);
        CHECK(Events(*w, on->events).pick_star_owned(12) == (met ? 2 : -1));
    }
}

TEST_CASE("event fixes: an insult never makes friends, a marriage no enemies, and each counts once (#819)",
          "[sim][fixes]") {
    // The relation between empires 0 and 1 after the event as the turn carries it out, with every state of the switch
    // for big changes; empire 0 is a human or a computer player, and stands first or second in the event.
    const auto after = [](const TurnRules& r, int kind, bool human, bool human_first, int before) {
        auto w = galaxy(1, 300);
        w->players.w8(0, dip::kCtl, human ? 100 : 0);
        w->events.w8(kind, 0, human_first ? 0 : 1);
        w->events.w8(kind, kState, ev_new);
        w->events.w16(kind, kTarget, human_first ? 1 : 0);
        Events(*w, r.events).turn_effects();
        auto s = std::make_unique<DiplomacyState>();
        s->core.num_players = 2;
        s->core.players.w8(0, dip::kCtl, human ? 100 : 0);
        for (const auto& [a, b] : {std::pair{0, 1}, std::pair{1, 0}}) {
            s->core.players.w8(a, dip::kPers, a == 0 && human ? 100 : 2);
            s->core.players.w8(a, dip::kContact + b, 1);
            s->core.players.w8(a, dip::kAtt + b, before);
        }
        Diplomacy d(*s, r.diplomacy, r.research);
        for (const EventEffect& e : w->effects) {
            if (e.kind == EventEffectKind::relation) {
                d.relation_event(e.v[0], e.v[1], e.v[2], e.v[3], 0, 0, r.events.fix_diplomatic_events);
            }
        }
        CHECK(s->core.players.i8(0, dip::kAtt + 1) == s->core.players.i8(1, dip::kAtt));
        return static_cast<int>(s->core.players.i8(1, dip::kAtt));
    };
    const auto alone = with({"fix.events.diplomatic_events"});
    const auto both = with({"fix.events.diplomatic_events", "fix.diplomacy.relation_overflow"});
    constexpr int kInsult = 4, kMarriage = 5;
    for (const TurnRules* r : {alone.get(), both.get()}) {
        for (const bool human : {false, true}) {
            for (const bool human_first : {false, true}) {
                INFO("human " << human << ", first " << human_first);
                for (int before = -100; before <= 65; ++before) {
                    CHECK(after(*r, kInsult, human, human_first, before) <= before);
                    CHECK(after(*r, kMarriage, human, human_first, before) >= before);
                }
                CHECK(after(*r, kInsult, human, human_first, 50) == -100);
                CHECK(after(*r, kMarriage, human, human_first, -50) == 10);  // once, not twice
            }
        }
    }
    CHECK(after(*with({}), kInsult, true, false, 50) == 50);  // the original: nothing happens to a human's relation
}

TEST_CASE("event fixes: pirates never bring money (#821)", "[sim][fixes]") {
    // The money left and the loot the news name, for raids on this treasury.
    const auto raid = [](const TurnRules& r, std::uint32_t money) {
        std::vector<std::pair<std::int64_t, int>> out;
        for (std::uint32_t seed = 1; seed <= 6000; ++seed) {
            auto w = galaxy(seed * 15485863U, 300);
            for (int p = 0; p < 3; ++p) {
                w->players.w32(p, 0x32, money);
            }
            Events e(*w, r.events);
            e.determine_event();
            if (w->events.u8(15, kState) != ev_new) {
                continue;
            }
            const int victim = w->events.u8(15, 0);
            const auto told = story_args(15, ev_done_news, victim, 0, 0, w->events.i16(15, kValue),
                                         w->events.i16(15, kRest), w->planets);
            e.turn_effects();
            out.emplace_back(static_cast<std::int32_t>(w->players.u32(victim, 0x32)), told.n1.value_or(0));
        }
        REQUIRE(out.size() > 5);
        return out;
    };
    const auto off = with({});
    const auto on = with({"fix.events.pirate_loot"});
    const auto rich = raid(*off, 100000);
    CHECK(std::ranges::any_of(rich, [](const auto& r) { return r.first > 100000; }));
    for (const std::uint32_t money : {20000U, 100000U, 1000000U}) {
        for (const auto& [left, loot] : raid(*on, money)) {
            CHECK(left + loot == money);
            CHECK(loot >= static_cast<int>(money / 100 * 30));
            CHECK(loot <= static_cast<int>(money / 100 * 51));
        }
    }
    CHECK(raid(*on, 20000) == raid(*off, 20000));
}

TEST_CASE("event fixes: every deed of a monster is told once (#825)", "[sim][fixes]") {
    // Turn ends as the game does them: the deeds of the battles (step 25), the event step (28), the deeds of the supply
    // step (29), then the news. What is told: kind of story and empire.
    const auto on = with({"fix.events.monster_news"});
    const auto off = with({});
    using Told = std::vector<std::pair<int, int>>;
    using Deeds = std::vector<std::array<int, 3>>;
    const auto play = [](const TurnRules& r, int type, const Deeds& battles, const Deeds& supply,
                         bool every_end = true) {
        auto w = galaxy(5, 300);
        const int k = 19 + type - kLayout8.code(SpecialOwner::monster_1);
        w->events.w8(k, kState, ev_running);
        w->events.w8(k, kTimer, 0xFF);
        Told out;
        const auto write = [&](const Deeds& deeds) {
            for (const auto& d : deeds) {
                monster_event(w->events, kLayout8, type, d[0], d[1], r.events.fix_monster_news ? d[2] : kNoMonsterFix);
            }
        };
        for (int turn = 0; turn < 4; ++turn) {
            if (turn == 0) {
                write(battles);
            }
            Events(*w, r.events).turn_effects();
            if (turn == 0) {
                write(supply);
            }
            for (const NewsItem& n : collect_news(w->events, w->planets, w->rng, false, every_end)) {
                out.emplace_back(n.variant, n.args.subject);
            }
        }
        CHECK(w->events.u8(k, kState) == ev_done);
        return out;
    };
    constexpr int kAttack = 3, kBeaten = 1, kGone = 2;
    const std::array<int, 3> bombs{1, -1, 1}, beaten{-1, 2, -1}, gone{-1, -1, -1};  // empire 1 owns planet 1
    for (int type = 10; type <= 14; ++type) {
        INFO("owner " << type);
        CHECK(play(*on, type, {bombs, gone}, {}) == Told{{kAttack, 1}, {kGone, -1}});
        CHECK(play(*on, type, {bombs}, {gone}) ==
              Told{{kAttack, 1}, {kGone, -1}});  // it leaves between step 28 and the news
        CHECK(play(*on, type, {bombs}, {gone, gone}) == Told{{kAttack, 1}, {kGone, -1}});
        CHECK(play(*on, type, {beaten}, {}) == Told{{kBeaten, 2}});
        CHECK(play(*on, type, {gone}, {}) == Told{{kGone, -1}});
        CHECK(play(*on, type, {}, {gone}) == Told{{kGone, -1}});
    }
    // The end of the last kind has no story in the original; only fix.events.monster_end_told tells it (#998).
    CHECK(play(*on, 14, {bombs}, {gone}, false) == Told{{kAttack, 1}});
    CHECK(play(*on, 14, {beaten}, {}, false).empty());
    CHECK(play(*on, 13, {bombs}, {gone}, false) == Told{{kAttack, 1}, {kGone, -1}});
    CHECK(play(*off, 11, {bombs, gone}, {}).size() == 1);  // only that it is gone
    CHECK(play(*off, 10, {beaten}, {}).empty());

    // The name is for the story only: the bombed empire can still get a bad event (#1767).
    auto w = galaxy(5, 300);
    w->events.w8(19, kState, ev_running);
    w->events.w8(19, kTimer, 0xFF);
    monster_event(w->events, kLayout8, 10, bombs[0], bombs[1], bombs[2]);
    CHECK_FALSE(Events(*w, on->events).player_has_bad_event(1));
    Events(*w, on->events).turn_effects();
    CHECK_FALSE(Events(*w, on->events).player_has_bad_event(1));
    const auto news = collect_news(w->events, w->planets, w->rng, false, true);
    REQUIRE(news.size() == 1);
    CHECK(news.front().args.subject == 1);
    CHECK_FALSE(Events(*w, on->events).player_has_bad_event(1));
}

TEST_CASE("diplomacy fixes: a big change of a relation stops at the limit (#820)", "[sim][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.diplomacy.relation_overflow"});
    // The opinion of empire 1 about the human after a change, starting at `before`.
    const auto after = [](const TurnRules& r, int before, int change) {
        auto s = std::make_unique<DiplomacyState>();
        s->core.num_players = 2;
        s->core.players.w8(0, dip::kCtl, 100);
        s->core.players.w8(1, dip::kPers, 2);
        s->core.players.w8(0, dip::kContact + 1, 1);
        s->core.players.w8(1, dip::kContact, 1);
        s->core.players.w8(1, dip::kAtt, before);
        s->core.players.w8(0, dip::kAtt + 1, before);
        Diplomacy d(*s, r.diplomacy, r.research);
        d.relation_event(change, 0, 1, 11, 0, 0);
        CHECK(s->core.players.i8(0, dip::kAtt + 1) == s->core.players.i8(1, dip::kAtt));
        return static_cast<int>(s->core.players.i8(1, dip::kAtt));
    };
    CHECK(after(*off, 30, -60) == -90);
    CHECK(after(*off, 30, -135) == 16);  // -240 in one byte
    CHECK(after(*on, 30, -60) == -90);
    CHECK(after(*on, 30, -135) == -100);
    for (int before = -100; before <= 65; before += 5) {
        int last = 101;
        for (int change = -5; change >= -400; change -= 5) {
            const int now = after(*on, before, change);
            CHECK(now <= last);  // more harm never makes friends
            last = now;
        }
    }
}

// Two empires with a treaty; `before` = both reputations and the value the attitude drifts to.
namespace {
struct TreatyPair {
    // What 0 thinks of 1, what 1 thinks of 0, and the value the attitude drifts to, on both sides.
    using View = std::array<int, 4>;
    std::unique_ptr<DiplomacyState> s = std::make_unique<DiplomacyState>();
    TreatyPair(int treaty, int before, const std::array<bool, 2>& people, int character = 2) {
        s->core.num_players = 2;
        for (int p = 0; p < 2; ++p) {
            s->core.players.w8(p, dip::kCtl, people.at(static_cast<std::size_t>(p)) ? 100 : 1);
            s->core.players.w8(p, dip::kPers, character);
            s->core.players.w8_of(p, dip::kContact, 1 - p, 1);
            s->core.players.w8_of(p, dip::kTreaty, 1 - p, treaty);
            s->core.players.w8_of(p, dip::kAttTarget, 1 - p, before);
            s->core.players.w8_of(p, dip::kRep, 1 - p, before);
        }
    }
    [[nodiscard]] View now() const {
        const RecordTable& p = s->core.players;
        return {p.i8_of(0, dip::kRep, 1), p.i8_of(1, dip::kRep, 0), p.i8_of(0, dip::kAttTarget, 1),
                p.i8_of(1, dip::kAttTarget, 0)};
    }
};
using By = Diplomacy::EndedBy;
constexpr std::array<bool, 2> kPersonFirst{true, false}, kPersonSecond{false, true}, kComputers{false, false};
}  // namespace

TEST_CASE("diplomacy fixes: whoever breaks an alliance is disliked for it (#1568)", "[sim][fixes]") {
    using View = TreatyPair::View;
    const auto off = with({});
    const auto on = with({"fix.diplomacy.treaty_end_penalty"});
    const auto ended = [](const TurnRules& r, int treaty, int before, const std::array<bool, 2>& people,
                          By by = By::first, int character = 2) {
        TreatyPair pair(treaty, before, people, character);
        Diplomacy(*pair.s, r.diplomacy, r.research).break_treaty(0, 1, by);
        CHECK(pair.s->core.players.u8_of(0, dip::kTreaty, 1) == 0);
        return pair.now();
    };
    // The original: the breaker likes the other one 40 better, three times that for one character, the attitude of both
    // rises, and beyond 127 the byte turns over. It never asks who really ended the treaty.
    for (const By by : {By::first, By::second}) {
        CHECK(ended(*off, 2, 10, kPersonFirst, by) == View{50, 10, 50, 50});
        CHECK(ended(*off, 2, 0, kComputers, by, 4) == View{120, 0, 120, 120});
        CHECK(ended(*off, 2, 90, kComputers, by) == View{-126, 90, -100, -100});
        CHECK(ended(*off, 1, 0, kPersonFirst, by) == View{20, 0, 0, 0});
        CHECK(ended(*off, 3, 0, kPersonFirst, by) == View{40, 0, 0, 0});
    }
    // The repair, a person breaks: the computer empire he has left dislikes him for it, its record and its mood.
    CHECK(ended(*on, 2, 10, kPersonFirst) == View{10, -30, -30, -30});
    CHECK(ended(*on, 2, 0, kPersonFirst, By::first, 4) == View{0, -100, -100, -100});
    CHECK(ended(*on, 2, -90, kPersonFirst) == View{-90, -100, -100, -100});
    CHECK(ended(*on, 1, 0, kPersonFirst) == View{0, -20, 0, 0});
    CHECK(ended(*on, 3, 0, kPersonFirst) == View{0, -40, 0, 0});
    // A computer empire breaks: it holds nothing against the person it has left, and the mood it has stays.
    CHECK(ended(*on, 2, 10, kPersonSecond) == View{10, -30, 10, 10});
    // The same when the original names the person first, because of something he did.
    CHECK(ended(*on, 2, 10, kPersonFirst, By::second) == View{-30, 10, 10, 10});
    CHECK(ended(*on, 1, 0, kPersonFirst, By::second) == View{-20, 0, 0, 0});
    // Two computer empires: only the one that was left thinks less of the other one.
    CHECK(ended(*on, 2, 10, kComputers) == View{10, -30, 10, 10});
    // However often treaties end and wars begin, the repaired values stay at their limit and never turn over.
    TreatyPair pair(2, 0, kPersonFirst);
    Diplomacy d(*pair.s, on->diplomacy, on->research);
    View last = pair.now();
    for (int k = 0; k < 60; ++k) {
        for (int p = 0; p < 2; ++p) {
            pair.s->core.players.w8_of(p, dip::kTreaty, 1 - p, 2);
            pair.s->core.players.w8_of(p, dip::kTrade, 1 - p, 1);
            pair.s->core.players.w8_of(p, dip::kResearch, 1 - p, 1);
        }
        d.declare_war(0, 1);
        const View now = pair.now();
        for (std::size_t v = 0; v < now.size(); ++v) {
            CHECK(now.at(v) <= last.at(v));
            CHECK(now.at(v) >= -100);
        }
        last = now;
    }
    CHECK(last == View{0, -100, -100, -100});  // only the one who was left holds it against him (#1759)
}

TEST_CASE("diplomacy fixes: whoever ends trade, research, tribute or a pact is disliked by all who hear of it (#1759)",
          "[sim][fixes]") {
    const auto off = with({});
    const auto on = with({"fix.diplomacy.treaty_end_penalty"});
    constexpr int kEmpires = 4, kNeighbour = 2, kStranger = 3;  // the last one knows neither of the two
    enum class What : std::uint8_t { trade, research, tribute, tribute_of_other, pact, war };
    // Empire 0 is named as the one who ends it, as in the original; 0 pays the tribute, or the other one does.
    const auto ended = [&](const TurnRules& r, What what, const std::array<bool, 2>& people, By by, int character = 2) {
        auto s = std::make_unique<DiplomacyState>();
        s->core.num_players = kEmpires;
        s->core.rng.set_seed(1759);
        RecordTable& p = s->core.players;
        for (int a = 0; a < kEmpires; ++a) {
            p.w8(a, dip::kCtl, a < 2 && people.at(static_cast<std::size_t>(a)) ? 100 : 1);
            p.w8(a, dip::kPers, a == kNeighbour ? 2 : character);
            for (int b = 0; b < kEmpires; ++b) {
                p.w8_of(a, dip::kContact, b, a != kStranger && b != kStranger ? 1 : 0);
            }
        }
        for (const auto& [a, b] : {std::pair{0, 1}, std::pair{1, 0}}) {
            p.w8_of(a, dip::kTrade, b, what == What::trade || what == What::war ? 1 : 0);
            p.w8_of(a, dip::kResearch, b, what == What::research || what == What::war ? 1 : 0);
            p.w8_of(a, dip::kTreaty, b, what == What::pact || what == What::war ? 1 : 0);
        }
        p.w16_of(0, dip::kTribute, 1, what == What::tribute || what == What::war ? 1 : 0);
        p.w16_of(1, dip::kTribute, 0, what == What::tribute_of_other ? 1 : 0);
        Diplomacy d(*s, r.diplomacy, r.research);
        switch (what) {
            case What::trade:
                d.end_trade(0, 1, by);
                break;
            case What::research:
                d.end_research(0, 1, by);
                break;
            case What::tribute:
            case What::tribute_of_other:
                d.end_tribute(0, 1, by);
                break;
            case What::pact:
                d.break_treaty(0, 1, by);
                break;
            case What::war:
                d.declare_war(0, 1, by);
                break;
        }
        return s;
    };
    const auto rep = [](const DiplomacyState& s, int a, int b) { return int{s.core.players.i8_of(a, dip::kRep, b)}; };
    const auto opinion = [](const DiplomacyState& s, int a, int b) {
        return int{s.core.players.i8_of(a, dip::kV7EE, b)};
    };
    for (const auto& people : {kPersonFirst, kPersonSecond, kComputers, std::array<bool, 2>{true, true}}) {
        for (const What what :
             {What::trade, What::research, What::tribute, What::tribute_of_other, What::pact, What::war}) {
            for (const By by : {By::first, By::second}) {
                CAPTURE(people, static_cast<int>(what), static_cast<int>(by));
                const int breaker = by == By::first ? 0 : 1, left = 1 - breaker;
                const auto old = ended(*off, what, people, By::first), any = ended(*off, what, people, by);
                CHECK(any->core.players.bytes() == old->core.players.bytes());  // 1.31 never asks who it was
                CHECK(any->core.rng.seed() == old->core.rng.seed());
                const auto now = ended(*on, what, people, by);
                CHECK(now->core.rng.seed() == old->core.rng.seed());  // not one draw more or less
                const bool deal = what == What::trade || what == What::research;
                const int partner = what == What::war ? 5 + 5 + 10 + 20 : what == What::pact ? 20 : (deal ? 5 : 10);
                const int others = what == What::war ? 15 : what == What::pact ? 0 : 5;
                CHECK(rep(*now, left, breaker) == -partner);
                CHECK(rep(*now, breaker, left) == 0);
                CHECK(rep(*now, kNeighbour, breaker) == -others);
                const bool pact = what == What::pact || what == What::war;
                for (const int judge : {left, kNeighbour}) {
                    CHECK(opinion(*now, judge, breaker) == (pact ? -10 : 0));
                }
                CHECK(opinion(*now, breaker, left) == 0);
                CHECK(opinion(*now, kNeighbour, left) == 0);
                for (int other = 0; other < kEmpires;
                     ++other) {  // who was left loses nothing, a stranger hears nothing
                    CHECK(rep(*now, other, left) == 0);
                    CHECK(rep(*now, breaker, other) == 0);
                    CHECK(rep(*now, kStranger, other) == 0);
                }
                // The grudge of one character, the reason named in a refusal and the counter of refusals: the empire
                // named second remembers them only when the first one really ended it. The original always does.
                for (const int memory : {dip::kV727, dip::kV6DF, dip::kRefusals}) {
                    CAPTURE(memory);
                    CHECK(int{now->core.players.u8_of(1, memory, 0)} ==
                          (by == By::first ? int{old->core.players.u8_of(1, memory, 0)} : 0));
                    CHECK(now->core.players.u8_of(0, memory, 1) == 0);
                }
                CHECK((old->core.players.u8_of(1, dip::kV727, 0) == 1) == pact);
                CHECK((old->core.players.u8_of(1, dip::kV6DF, 0) != 0) == (pact || deal));
                // In the original the one named first holds it against all the others.
                CHECK(rep(*old, 1, 0) == 0);
                CHECK(rep(*old, kNeighbour, 0) == 0);
                if (deal) {
                    CHECK(rep(*old, 0, 1) == -5);
                    CHECK(rep(*old, 0, kStranger) == -5);
                }
                // The mood of both falls only when a person leaves a computer empire.
                if (!pact) {
                    const int mood = now->core.players.i8_of(0, dip::kAtt, 1);
                    // The original draws nothing for the tribute of the other one, so it changes no mood.
                    const bool person_leaves = what != What::tribute_of_other &&
                                               people.at(static_cast<std::size_t>(breaker)) &&
                                               !people.at(static_cast<std::size_t>(left));
                    CHECK((mood < 0) == person_leaves);
                    CHECK(mood == (person_leaves ? old->core.players.i8_of(0, dip::kAtt, 1) : 0));
                    CHECK(now->core.players.i8_of(1, dip::kAtt, 0) == mood);
                }
            }
        }
    }
    // One character minds more, and it is the character of the one who was left that counts.
    const auto minds = [&](What what) { return rep(*ended(*on, what, kPersonFirst, By::first, 4), 1, 0); };
    CHECK(minds(What::trade) == -15);
    CHECK(minds(What::tribute) == -20);
    CHECK(minds(What::pact) == -60);
}

// The ways a person meets it: he ends an agreement in the audience, or a computer empire does after a refused demand.
TEST_CASE("diplomacy fixes: the audience and a refused ultimatum tell who ended the agreements (#1759)",
          "[sim][fixes][commands]") {
    const auto on = with({"fix.diplomacy.treaty_end_penalty"});
    for (const bool person_ends : {true, false}) {
        CAPTURE(person_ends);
        auto t = std::make_unique<TurnState>();
        t->rng.set_seed(1759);
        t->num_players = 3;
        for (int c = 0; c < kColonySlotCount; ++c) {
            t->colonies.w8(c, 0, 0xFF);
        }
        for (int a = 0; a < 3; ++a) {
            t->players.w8(a, dip::kCtl, a == 0 ? 100 : 1);
            t->players.w8(a, dip::kPers, 5);
            for (int b = 0; b < 3; ++b) {
                t->players.w8_of(a, dip::kContact, b, 1);
            }
        }
        for (const auto& [a, b] : {std::pair{0, 1}, std::pair{1, 0}}) {
            t->players.w8_of(a, dip::kTrade, b, 1);
        }
        t->players.w8_of(1, 0x657, 0, person_ends ? 0 : 0x1C);  // the demand he refuses
        const Command order = person_ends ? Command{.player = 0, .order = BreakTreaty{.other = 1, .which = 7}}
                                          : Command{.player = 0, .order = AnswerEmpire{.empire = 1, .accept = false}};
        REQUIRE(apply_command(*t, *on, order).ok());
        CHECK(t->players.u8_of(0, dip::kTrade, 1) == 0);
        CHECK(int{t->players.i8_of(1, dip::kRep, 0)} == (person_ends ? -5 : 0));
        CHECK(int{t->players.i8_of(2, dip::kRep, 0)} == (person_ends ? -5 : 0));
        CHECK(int{t->players.i8_of(2, dip::kRep, 1)} == (person_ends ? 0 : -5));
    }
}

TEST_CASE("diplomacy fixes: an empire bears no grudge for an alliance it has ended itself (#1759)",
          "[sim][fixes][commands]") {
    constexpr int kTouchy = 4;  // the character that never forgets a broken treaty
    int wars = 0;
    for (const bool repaired : {false, true}) {
        const auto rules = repaired ? with({"fix.diplomacy.treaty_end_penalty"}) : with({});
        int angry = 0;
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            auto t = std::make_unique<TurnState>();
            t->rng.set_seed(seed * 2654435761U);
            t->num_players = 3;
            for (int c = 0; c < kColonySlotCount; ++c) {
                t->colonies.w8(c, 0, 0xFF);
            }
            for (int a = 0; a < 3; ++a) {
                t->players.w8(a, dip::kCtl, a == 0 ? 100 : 1);
                t->players.w8(a, dip::kPers, kTouchy);
                t->players.w16(a, dip::kPop, 100);
                for (int b = 0; b < 3; ++b) {
                    t->players.w8_of(a, dip::kContact, b, 1);
                }
            }
            for (const auto& [a, b, kind] : {std::tuple{0, 1, 2}, std::tuple{1, 2, 4}}) {
                t->players.w8_of(a, dip::kTreaty, b, kind);
                t->players.w8_of(b, dip::kTreaty, a, kind);
            }
            t->players.w8_of(1, 0x787, 0, 2);
            t->players.w8_of(1, 0x657, 0, 0x56);  // the ally asks for help; he does not give it
            REQUIRE(apply_command(*t, *rules, {.player = 0, .order = AnswerEmpire{.empire = 1, .accept = false}}).ok());
            REQUIRE(t->players.u8_of(0, dip::kTreaty, 1) == 0);
            CHECK((t->players.u8_of(1, dip::kV727, 0) == 1) != repaired);
            CHECK((t->players.u8_of(1, dip::kV6DF, 0) != 0) != repaired);
            for (int part = 0; part < 4; ++part) {  // the first anger is over
                t->players.w16_of(0, dip::kRel0 + dip::kRelStep * part, 1, 0);
                t->players.w16_of(1, dip::kRel0 + dip::kRelStep * part, 0, 0);
            }
            REQUIRE(apply_command(*t, *rules, {.player = 0, .order = Demand{.other = 1, .kind = 3}}).ok());
            angry += t->players.u8_of(0, dip::kTreaty, 1) >= 4 ? 1 : 0;
        }
        if (!repaired) {
            CHECK(angry == 60);  // 1.31: every demand means war, for the rest of the game
            wars = angry;
        } else {
            CHECK(angry < wars / 2);
        }
    }
}

TEST_CASE("diplomacy fixes: a statement still names the treaty the empire has ended, then it is forgotten (#1759)",
          "[sim][fixes][reports]") {
    for (const bool repaired : {false, true}) {
        const auto rules = repaired ? with({"fix.diplomacy.treaty_end_penalty"}) : with({});
        for (const int named : {7, 8, 1}) {  // trade, research, a pact
            int told = 0;
            for (std::uint32_t seed = 1; seed <= 40; ++seed) {
                CAPTURE(repaired, named, seed);
                TreatyPair pair(named == 1 ? 1 : 0, 0, kPersonFirst);
                RecordTable& p = pair.s->core.players;
                pair.s->core.rng.set_seed(seed * 2654435761U);
                for (const auto& [a, b] : {std::pair{0, 1}, std::pair{1, 0}}) {
                    p.w8_of(a, dip::kTrade, b, named == 7 ? 1 : 0);
                    p.w8_of(a, dip::kResearch, b, named >= 7 ? 1 : 0);
                }
                p.w8_of(1, dip::kRefusals, 0, 2);
                p.w8_of(1, dip::kEvKind, 0, 1);  // a small bad deed
                p.w16_of(1, dip::kEvAmt, 0, -1);
                Diplomacy d(*pair.s, rules->diplomacy, rules->research);
                d.react_to_event(1, 0);
                if (!Diplomacy::names_ended_treaty(p.u8_of(1, dip::kEvPool, 0))) {
                    continue;  // it asks for something instead
                }
                ++told;
                CHECK(int{p.u8_of(1, dip::kV6DF, 0)} == named);
                d.turn_begin();  // nobody has heard it
                CHECK((p.u8_of(1, dip::kV6DF, 0) == 0) == repaired);
            }
            CHECK(told > 5);
        }
        // Heard in the window of the turn.
        auto t = std::make_unique<TurnState>();
        t->num_players = 2;
        t->players.w8(0, dip::kCtl, 100);
        t->players.w8(1, dip::kCtl, 1);
        t->players.w8_of(1, dip::kV6DF, 0, 7);
        t->players.w8_of(1, 0x657, 0, 0x30);
        REQUIRE(apply_command(*t, *rules,
                              {.player = 0, .order = ReadReport{.kind = ReadReport::Kind::message, .number = 1}})
                    .ok());
        CHECK((t->players.u8_of(1, dip::kV6DF, 0) == 0) == repaired);
    }
}

// What a person feels of it: the peace a computer empire grants, over all draws, after a war that ended a treaty.
TEST_CASE(
    "diplomacy fixes: after a broken pact peace is harder for the breaker, not for the one who was attacked (#1568)",
    "[sim][fixes]") {
    const auto granted = [](const TurnRules& r, bool person_breaks) {
        int yes = 0;
        for (std::uint32_t seed = 1; seed <= 400; ++seed) {
            TreatyPair pair(1, 0, kPersonFirst);
            pair.s->core.rng.set_seed(seed * 2654435761U);
            Diplomacy d(*pair.s, r.diplomacy, r.research);
            person_breaks ? d.declare_war(0, 1) : d.declare_war(1, 0);
            RecordTable& p = pair.s->core.players;
            for (int o = 0; o < 4; ++o) {  // the first anger is over
                p.w16_of(1, dip::kRel0 + dip::kRelStep * o, 0, 0);
            }
            p.w8_of(1, dip::kAtt, 0, 0);
            p.w8_of(1, dip::kV717, 0, 100);  // a long war
            yes += d.audience_answer(1, 0, 3).cls == 3 ? 1 : 0;
        }
        return yes;
    };
    const auto off = with({});
    const auto on = with({"fix.diplomacy.treaty_end_penalty"});
    CAPTURE(granted(*off, true), granted(*off, false), granted(*on, true), granted(*on, false));
    CHECK(granted(*on, true) < granted(*off, true));  // he broke it, and it counts against him now
    CHECK(granted(*on, true) < granted(*on, false));  // the one who was attacked has it easier than the breaker
}

TEST_CASE("diplomacy fixes: two humans see what a computer empire has no use for (#869)", "[sim][fixes]") {
    constexpr int kTechs = 0x117, kKnown = 3, kCanLearn = 1;
    const auto off = with({});
    const auto on = with({"fix.diplomacy.human_exchange_list"});
    const auto list = [](const TurnRules& r, int control) {
        auto s = std::make_unique<DiplomacyState>();
        s->core.num_players = 2;
        for (int p = 0; p < 2; ++p) {
            s->core.players.w8(p, dip::kCtl, control);
            s->core.players.w8(p, dip::kPers, control);
        }
        for (int k = 1; k < 204; ++k) {  // empire 0 knows everything, empire 1 every second thing
            s->core.players.w8(0, kTechs + k, kKnown);
            s->core.players.w8(1, kTechs + k, k % 2 == 0 ? kKnown : kCanLearn);
        }
        Diplomacy d(*s, r.diplomacy, r.research);
        return d.tech_offer_list(1, 0, 0, 0x7FFFFFFF, true);
    };
    constexpr int kHuman = 100, kComputer = 2;
    const auto before = list(*off, kHuman);
    const auto now = list(*on, kHuman);
    REQUIRE(now.size() > before.size());
    CHECK(std::equal(before.begin(), before.end(), now.begin()));  // the old part keeps its order
    CHECK(std::all_of(now.begin() + static_cast<std::ptrdiff_t>(before.size()), now.end(),
                      [](const auto& e) { return e.second == 0 && e.first % 2 == 1; }));
    CHECK(list(*on, kComputer) == list(*off, kComputer));
}

TEST_CASE("computer player fixes: every race pick counts for the characters (#829)", "[sim][fixes]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto classic = NewGameRules::from_rule_file(*file);
    REQUIRE(classic.has_value());
    NewGameRules fixed = *classic;
    const std::vector<std::string> ids{"fix.ai.character_picks"};
    apply_rule_fixes(fixed, ids);
    REQUIRE(fixed.fix_character_picks);
    // How many of 500 characters differ from those without the pick; the number of draws stays.
    const auto changed = [](const NewGameRules& r, std::size_t pick, int value) {
        int n = 0;
        for (std::uint32_t seed = 1; seed <= 500; ++seed) {
            std::array<std::vector<PlayerSetup>, 2> players{std::vector<PlayerSetup>(2), std::vector<PlayerSetup>(2)};
            players[1][1].picks[pick] = static_cast<std::int8_t>(value);
            std::array<Rng, 2> rng{Rng(seed * 104729U), Rng(seed * 104729U)};
            for (std::size_t k = 0; k < 2; ++k) {
                ai_init(rng.at(k), r, 2, players.at(k));
            }
            const PlayerSetup& a = players[0][1];  // the first one is taken for the human
            const PlayerSetup& b = players[1][1];
            n += a.objective != b.objective || a.class_mix != b.class_mix || a.theme != b.theme ? 1 : 0;
            CHECK(rng[0].seed() == rng[1].seed());
        }
        return n;
    };
    struct Pick {
        std::size_t pick;
        int value;
        bool counted;  // by the original
    };
    for (const Pick& p : {Pick{2, 2, true}, Pick{2, 4, false}, Pick{6, 25, false}, Pick{6, 50, false},
                          Pick{7, 20, false}, Pick{7, 50, true}, Pick{8, 10, true}}) {
        INFO("pick " << p.pick << " = " << p.value);
        CHECK((changed(*classic, p.pick, p.value) > 0) == p.counted);
        CHECK(changed(fixed, p.pick, p.value) > 0);
    }
}

TEST_CASE("build screen: with simple battles the design of the largest class is made afresh (#1031)", "[commands]") {
    constexpr int kSlot = 0x515, kTechs = 0x117, kHull = 0x10, kSupportKind = 0x11;
    const auto off = with({});
    const auto on = with({"fix.design.largest_class_simple"});
    const auto game = [](int tactical_off) {
        auto s = std::make_unique<TurnState>();
        s->num_players = 1;
        s->options.tactical_combat_off = tactical_off;
        s->hull_names = {"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
        s->rng.set_seed(0x2468ACE1U);
        s->players.w8(0, dip::kCtl, 100);
        for (int k = 1; k < 204; ++k) {
            s->players.w8(0, kTechs + k, 3);
        }
        s->players.w8(0, kSlot + kSupportKind, 1);  // an order for a colony ship left its design there
        return s;
    };
    constexpr std::uint16_t kShownBefore = 6;
    const Command opens{.player = 0, .order = OpenBuildScreen{.seed_colony = kShownBefore}};
    CHECK(to_text(opens) == "build-screen 0 6");
    const auto back = parse_command("build-screen 0 6");
    REQUIRE(back);
    CHECK(*back == opens);
    CHECK(parse_command("build-screen 0"));  // as games recorded before #1972 have it
    CHECK_FALSE(parse_command("build-screen 0 6 1"));
    auto s = game(1);
    REQUIRE(apply_command(*s, *off, opens).ok());
    CHECK(s->players.u8(0, kSlot) == 'Q');
    CHECK(s->players.u8(0, kSlot + 1) == 'f');
    CHECK(s->players.u8(0, kSlot + kHull) == 5);
    CHECK(s->players.u8(0, kSlot + kSupportKind) == 0);
    CHECK(s->rng.seed() == game(1)->rng.seed());  // the game's own numbers stay as they were (#1972)
    // The same as the planner's design of the computer players (0x56460), its numbers begun with the colony's.
    auto e = std::make_unique<EconomyState>();
    e->num_players = 1;
    e->players = game(1)->players;
    e->rng.set_seed(kShownBefore);
    Ai ai(*e, off->economy, off->ai);
    AiDesignEnv tables;
    tables.design = &off->design;
    tables.crew = &off->crew;
    tables.hull_names = s->hull_names;
    tables.no_design_global = s->no_design_global;
    tables.current_player = s->current_player;
    tables.stardate = static_cast<int>(s->stardate);
    ai.set_design_env(&tables);
    ai.store_top_class_design(0);
    CHECK(e->players.bytes() == s->players.bytes());
    // With tactical battles, or with the repair, nothing is made and nothing is drawn.
    for (const auto& [rules, tactical_off] : {std::pair{off.get(), 0}, std::pair{on.get(), 1}}) {
        auto t = game(tactical_off);
        const auto before = t->players.bytes();
        CHECK(apply_command(*t, *rules, opens).refusal == CommandRefusal::unsupported);
        CHECK(t->players.bytes() == before);
        CHECK(t->rng.seed() == game(tactical_off)->rng.seed());
    }
}

TEST_CASE("design fixes: fighters take the space they need (#1032)", "[sim][fixes]") {
    constexpr int kTechs = 0x117, kNotKnown = 0;
    const auto off = with({});
    const auto on = with({"fix.ai.fighter_space"});
    // The space a stack of fighters is charged with, and what it really needs, for a budget of 200.
    const auto charged = [](const TurnRules& r, int best) {
        DesignState s;
        s.num_players = 1;
        s.players = RecordTable(kPlayerRecord, 1);
        for (int k = 1; k < 204; ++k) {
            s.players.w8(0, kTechs + k, 3);
        }
        if (best != 0x1D) {  // without the technology of the best kind
            s.players.w8(0, kTechs + static_cast<int>(r.design.weapon[0x1D][0]), kNotKnown);
        }
        const ShipDesign d(r.design, s);
        RecordTable design(kDesignRecord, 1);
        int slot = 0;
        const std::int64_t space = d.add_fighters(0, design, slot, 200);
        const int weapon = design.u16(0, 0x1C);
        const int count = design.u8(0, 0x1E);
        CHECK(weapon == best);
        CHECK(count > 0);
        return std::pair{space, count * d.weapon_space(0, weapon, 1, 0x10, 1, 0)};
    };
    for (const int best : {0x1D, 0x1E}) {
        INFO("weapon " << best);
        const auto before = charged(*off, best);
        const auto now = charged(*on, best);
        CHECK(before.first < before.second);
        CHECK(now.first == now.second);
        CHECK(now.second == before.second);  // as many fighters as before; less room for the rest
    }
}

// Whole designs of the computer players' routine: Classic makes those of the original, also in its "Recommended", and
// the Remake's never carry more than fits.
TEST_CASE("design fixes: only the Remake's new games design with the real space of fighters (#1032)", "[sim][fixes]") {
    constexpr int kTechs = 0x117, kTheme = 0x206, kHullSpace = 0xE9;
    constexpr std::string_view kId = "fix.ai.fighter_space";
    const auto registry = rule_option_registry();
    const auto preset = [&](RuleMode mode, RulePreset p) { return preset_options(registry, mode, p); };
    const auto holds = [&](const std::vector<std::string>& ids) { return std::ranges::find(ids, kId) != ids.end(); };
    CHECK(holds(preset(RuleMode::remake, RulePreset::recommended)));
    CHECK_FALSE(holds(preset(RuleMode::classic, RulePreset::recommended)));
    CHECK_FALSE(holds(preset(RuleMode::classic, RulePreset::none)));
    CHECK(holds(preset(RuleMode::classic, RulePreset::all)));

    // `running`: the Remake of a game begun before the switch.
    const auto original = with({});
    const auto classic = with(preset(RuleMode::classic, RulePreset::recommended));
    const auto remake = with(preset(RuleMode::remake, RulePreset::recommended));
    auto remake_before = preset(RuleMode::remake, RulePreset::recommended);
    std::erase(remake_before, kId);
    const auto running = with(remake_before);
    struct Made {
        RecordTable design{kDesignRecord, 1};
        std::uint32_t seed = 0;
        bool too_full = false;
        bool larger_fighters = false;
    };
    // An empire that knows everything up to a tier of research: the larger fighters are new and not small yet.
    const auto make = [&](const TurnRules& r, int tier, int kind, int hull, std::uint32_t seed) {
        DesignState s;
        s.num_players = 1;
        s.players = RecordTable(kPlayerRecord, 1);
        for (int k = 1; k < 204; ++k) {
            const int field = r.design.app_field[static_cast<std::size_t>(k)];
            if (field >= 0 && r.design.field_tier[static_cast<std::size_t>(field)] <= tier) {
                s.players.w8(0, kTechs + k, 3);
            }
        }
        s.players.w8(0, kTheme, static_cast<int>(seed % 7));
        s.tactical_off = 0;
        s.asked_kind = kind;
        s.rng = Rng{seed};
        ShipDesign d(r.design, s);
        Made m;
        d.ai_design_ship(0, m.design, hull, 0, 2, {});
        const RecordTable t = d.design_template(0, m.design);
        m.seed = s.rng.seed();
        m.too_full = ShipDesign::total_space_used(t) > static_cast<std::int64_t>(t.u32(0, kHullSpace));
        for (int k = 0; k < 8; ++k) {
            const int weapon = m.design.u16(0, 0x1C + 8 * k);
            m.larger_fighters = m.larger_fighters || weapon == 0x1D || weapon == 0x1E;
        }
        return m;
    };
    int full = 0, changed = 0;
    // Tier 10 has the smaller of the two kinds, tier 14 the largest.
    for (const auto& [tier, kind] : {std::pair{10, 0}, {10, 1}, {10, 3}, {10, 4}, {14, 1}, {14, 2}, {14, 4}}) {
        for (int hull = 1; hull < 4; ++hull) {
            for (std::uint32_t seed = 1; seed <= 20; ++seed) {
                CAPTURE(tier, kind, hull, seed);
                const Made was = make(*original, tier, kind, hull, seed);
                const Made old = make(*classic, tier, kind, hull, seed);
                CHECK(old.design.bytes() == was.design.bytes());
                CHECK(old.seed == was.seed);
                const Made before = make(*running, tier, kind, hull, seed);
                const Made now = make(*remake, tier, kind, hull, seed);
                CHECK(now.seed == before.seed);
                CHECK_FALSE(now.too_full);
                full += before.too_full ? 1 : 0;
                const bool same = now.design.bytes() == before.design.bytes();
                changed += same ? 0 : 1;
                CHECK((same || now.larger_fighters));  // no other design changes
            }
        }
    }
    CHECK(full > 0);
    CHECK(changed > 0);
}

TEST_CASE("design fixes: the largest class follows the simple rule in simple battles (#834)", "[sim][fixes]") {
    const std::vector<std::string> names{"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
    constexpr int kSlots = 0x326, kRecord = 99, kCost = 0x5E, kTechs = 0x117;
    const auto off = with({});
    const auto on = with({"fix.design.largest_class_simple"});
    // Slot 5 after the order for the largest class, with a support design in it before.
    const auto slot = [&](const TurnRules& r, int tactical_off) {
        auto s = std::make_unique<EconomyState>();
        s->num_players = 1;
        for (int k = 1; k < 204; ++k) {
            s->players.w8(0, kTechs + k, 3);
        }
        Ai ai(*s, r.economy, r.ai);
        AiDesignEnv tables;
        tables.design = &r.design;
        tables.crew = &r.crew;
        tables.hull_names = names;
        tables.tactical_off = tactical_off;
        ai.set_design_env(&tables);
        ai.load_support_design(0, 1);
        ai.load_largest_design(0);
        ai.set_design_env(nullptr);
        std::vector<std::uint8_t> out;
        for (int k = 0; k < kRecord; ++k) {
            out.push_back(static_cast<std::uint8_t>(s->players.u8(0, kSlots + 5 * kRecord + k)));
        }
        return out;
    };
    DesignState plain;
    plain.players = RecordTable(kPlayerRecord, 1);
    plain.num_players = 1;
    plain.stardate = AiDesignEnv{}.stardate;
    for (int k = 1; k < 204; ++k) {
        plain.players.w8(0, kTechs + k, 3);
    }
    ShipDesign(on->design, plain).auto_strategic_design(0, 5, names);
    std::vector<std::uint8_t> simple;
    for (int k = 0; k < kRecord; ++k) {
        simple.push_back(static_cast<std::uint8_t>(plain.players.u8(0, kSlots + 5 * kRecord + k)));
    }
    CHECK(simple.at(0x10) == 5);
    CHECK((simple.at(kCost) | simple.at(kCost + 1) << 8) > 0);
    CHECK(slot(*on, 1) == simple);
    CHECK(slot(*off, 1) != simple);
    CHECK(slot(*on, 0) == slot(*off, 0));  // tactical battles: no change
}

TEST_CASE("event fixes: no diplomatic event names two people (#1836)", "[sim][fixes]") {
    constexpr int kControl = 0x28, kHuman = 100;
    const auto on = with({"fix.events.diplomatic_events"});
    int told = 0;
    for (std::uint32_t seed = 1; seed <= 3000; ++seed) {
        auto w = galaxy(seed * 104729U, 400);
        w->players.w8(0, kControl, kHuman);
        w->players.w8(1, kControl, kHuman);
        Events(*w, on->events).determine_event();
        for (const int k : {4, 5}) {
            if (w->events.u8(k, kState) == ev_new) {
                ++told;
                const int subject = w->events.u8(k, 0), other = w->events.i16(k, kTarget);
                CHECK_FALSE((w->players.u8(subject, kControl) == kHuman && w->players.u8(other, kControl) == kHuman));
            }
        }
    }
    CHECK(told > 0);
}

TEST_CASE("event fixes: the lucky research event keeps what is told to stay (#1837)", "[sim][fixes]") {
    constexpr int kResearch = 18, kPoints = 0x1EB, kResearchTarget = 0x321;
    const auto rules = with({});
    for (const bool asked : {false, true}) {
        CAPTURE(asked);
        auto w = galaxy(1837, 400);
        w->events.w8(kResearch, 0, 0);
        w->events.w8(kResearch, kState, ev_new);
        w->players.w32(0, kPoints, 100);
        w->players.w8(0, kResearchTarget, 7);
        if (asked) {
            w->hooks.kept_research = [](int, int, std::int32_t points) { return points - 80; };
        }
        Events(*w, rules->events).turn_effects();
        CHECK(w->players.u32(0, kPoints) == (asked ? 20U : 0U));
    }
}

// What the events page of the website says (#2329).
TEST_CASE("rules pages: an exploding star comes from turn 200 and takes no notice of the gift of luck",
          "[sim][events]") {
    constexpr int kIncident = 4, kExploding = 0x18, kLuck = 0x8B9;
    const auto rules = with({});
    const auto drawn = [&rules](int turn, int kind) {
        int n = 0;
        for (std::uint32_t seed = 1; seed <= 3000; ++seed) {
            auto w = galaxy(seed * 7919U, turn);
            for (int p = 0; p < 3; ++p) {
                w->players.w8(p, kLuck, 1);
            }
            sim::test::set_fixed_event_hooks(*w, 1);
            Events(*w, rules->events).determine_event();
            n += w->events.u8(kind, kState) != 0 ? 1 : 0;
        }
        return n;
    };
    CHECK(drawn(199, kExploding) == 0);
    CHECK(drawn(200, kExploding) > 0);  // although every empire is lucky
    CHECK(drawn(200, kIncident) == 0);
}
