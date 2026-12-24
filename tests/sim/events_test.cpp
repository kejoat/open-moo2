// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Random events (issue #129): rule tables and the C++ port against the generated cases of the model.
#include "openmoo2/sim/events.hpp"

#include <filesystem>
#include <string>

#include "event_support.hpp"
#include "events_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;
using openmoo2::sim::test::set_fixed_event_hooks;

namespace {

// The classic rules from data/rules.
EventRules classic_event_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = EventRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Runs the operations of a generated case on the event port.
struct EventAdapter {
    const EventRules& rules;

    // The routines of other subsystems are fixed functions of one case parameter, as in events_unit_cases.py.
    EventWorld make(const Case& c) const {
        EventWorld s;
        s.num_players = static_cast<int>(c.params[0]);
        s.num_colonies = static_cast<int>(c.params[1]);
        s.num_ships = static_cast<int>(c.params[2]);
        s.num_stars = static_cast<int>(c.params[3]);
        s.stardate = c.params[4];
        s.difficulty = static_cast<int>(c.params[5]);
        s.opt_events = static_cast<int>(c.params[6]);
        s.opt_invaders = static_cast<int>(c.params[7]);
        s.mode = static_cast<int>(c.params[8]);
        s.last_event = c.params[9];
        s.delay = static_cast<int>(c.params[10]);
        const int hs = static_cast<int>(c.params[11]);
        set_fixed_event_hooks(s, hs);
        s.rng.set_seed(c.seed);
        load_chunks(s.events, c.tables[0]);
        load_chunks(s.players, c.tables[1]);
        load_chunks(s.colonies, c.tables[2]);
        load_chunks(s.planets, c.tables[3]);
        load_chunks(s.stars, c.tables[4]);
        load_chunks(s.ships, c.tables[5]);
        load_chunks(s.leaders, c.tables[6]);
        return s;
    }
    static std::vector<const RecordTable*> tables(const EventWorld& s) {
        return {&s.events, &s.players, &s.colonies, &s.planets, &s.stars, &s.ships, &s.leaders};
    }
    static std::uint32_t rng(const EventWorld& s) { return s.rng.seed(); }
    static std::vector<std::vector<std::int32_t>> effects(const EventWorld& s) {
        std::vector<std::vector<std::int32_t>> out;
        for (const auto& e : s.effects) {
            std::vector<std::int32_t> v{static_cast<std::int32_t>(e.kind)};
            v.insert(v.end(), e.v.begin(), e.v.end());
            out.push_back(std::move(v));
        }
        return out;
    }
    Outcome run(EventWorld& s, const Op& op) const {
        Events e(s, rules);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int c = static_cast<int>(op.c);
        switch (op.code) {
            case 0:
                e.event_luck_tick();
                break;
            case 1:
                out.result = e.event_luck_roll();
                break;
            case 2:
                out.result = e.player_has_bad_event(a) ? 1 : 0;
                break;
            case 3:
                out.result = e.slot9_running() ? 1 : 0;
                break;
            case 4:
                out.result = e.colony_event(a);
                break;
            case 5:
                out.result = e.star_event(a);
                break;
            case 6:
                e.clear_events_of_colony(a);
                break;
            case 7:
                out.result = e.pick_colony(a, b != 0);
                break;
            case 8:
                out.result = e.pick_colony_habitable(a);
                break;
            case 9:
                out.result = e.pick_colony_not_barren(a);
                break;
            case 10:
                out.result = e.pick_colony_rich(a);
                break;
            case 11:
                out.result = e.pick_colony_poor(a);
                break;
            case 12:
                out.result = e.pick_contact(a);
                break;
            case 13:
                out.result = e.pick_star_owned(a);
                break;
            case 14:
                out.result = e.pick_ship(a);
                break;
            case 15:
                out.result = e.pick_leader(a);
                break;
            case 16:
                out.result = e.pick_star_colonized();
                break;
            case 17:
                out.result = e.ships_in_orbit(a);
                break;
            case 18:
                out.result = e.pirate_strength(a);
                break;
            case 19:
                out.result = e.pick_victim(a);
                break;
            case 20:
                out.result = e.trigger_chance();
                break;
            case 21:
                e.domination_tally();
                break;
            case 22:
                e.monster_event(a, b, c);
                break;
            case 23:
                e.set_message_event(a, b, c != 0, static_cast<int>(op.d));
                break;
            case 24:
                e.reset_slots();
                break;
            case 25:
                e.periodic_reset();
                break;
            case 26:
                if (op.d != 0) {
                    s.rng.set_seed(static_cast<std::uint32_t>(op.d));
                }
                e.determine_event();
                break;
            case 27:
                if (op.d != 0) {
                    s.rng.set_seed(static_cast<std::uint32_t>(op.d));
                }
                e.turn_effects();
                break;
            case 28: {
                const auto req = e.damage_request(a, b);
                out.list.assign(req.begin(), req.end());
                break;
            }
            default:
                FAIL("event operation " << static_cast<int>(op.code) << " is not ported");
        }
        return out;
    }
};

// Runs all generated cases and counts those that differ from the model.
int count_bad(const EventRules& rules, bool report) {
    EventAdapter ad{rules};
    int bad = 0;
    for (const auto& c : events_cases::all()) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("event rules: the classic set loads and the tables have their shape", "[events]") {
    const EventRules r = classic_event_rules();
    CHECK(r.good[0] == 1);
    CHECK(r.good[2] == 0);
    CHECK(r.planet_food[9] == 3);
    CHECK(r.chance_scale[4][1] == 6);
    CHECK(r.trigger_roll == 512);
}

TEST_CASE("event rules: a damaged table is an error that names the entry", "[events]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable events.good 1 3\n 1 0 1\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = EventRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("events.") != std::string::npos);
}

TEST_CASE("events: the port reproduces the model on the generated cases", "[events]") {
    const EventRules rules = classic_event_rules();
    int ops = 0;
    for (const auto& c : events_cases::all()) {
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
    CHECK(count_bad(rules, true) == 0);
}

TEST_CASE("events: a changed rule value is noticed by the cases (negative control)", "[events]") {
    const EventRules good = classic_event_rules();
    REQUIRE(count_bad(good, false) == 0);
    const auto changed = [&](auto edit) {
        EventRules r = good;
        edit(r);
        return count_bad(r, false);
    };
    CHECK(changed([](EventRules& r) { r.good[3] = 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.trigger_roll += 7; }) > 0);
    CHECK(changed([](EventRules& r) { r.chance_scale[4][0] += 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.random_kinds -= 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.end_chance += 10; }) > 0);
    CHECK(changed([](EventRules& r) { r.damage_div += 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.planet_food[8] += 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.event_luck_divisor[3] += 1; }) > 0);
    CHECK(changed([](EventRules& r) { r.cash_base += 20; }) > 0);
    CHECK(changed([](EventRules& r) { r.pirate_min += 30000; }) > 0);
    CHECK(changed([](EventRules& r) { r.rich_gain += 1; }) > 0);
}

TEST_CASE("events: a new monster belongs to the monsters, also with 13 empires", "[events]") {
    const EventRules rules = classic_event_rules();
    constexpr int kFirstMonsterSlot = 19, kNew = 1, kStar = 1;
    for (const EmpireLayout& lay : {kLayout8, kLayout13}) {
        for (int kind = 0; kind < kMonsterKinds; ++kind) {
            INFO(lay.slots << " empires, monster " << kind);
            EventWorld w;
            if (lay.slots > kLayout8.slots) {
                w.players = RecordTable(wide::kPlayer, wide::kSlots);
            }
            w.num_players = lay.slots;
            w.num_stars = 2;
            w.stardate = 35200;
            w.events.w8(kFirstMonsterSlot + kind, 1, kNew);
            w.events.w16(kFirstMonsterSlot + kind, 3, kStar);
            Events(w, rules).turn_effects();
            REQUIRE(w.effects.size() == 1);
            CHECK(w.effects[0].kind == EventEffectKind::spawn_monster);
            CHECK(w.effects[0].v[0] == lay.code(SpecialOwner::monster_1) + kind);
        }
    }
}

TEST_CASE("events: a star mark of no empire in a damaged save does not count as an empire", "[events]") {
    const EventRules rules = classic_event_rules();
    EventWorld w;
    w.players = RecordTable(wide::kPlayer, wide::kSlots);
    w.stars = RecordTable(wide::kStar, 4);
    w.num_players = wide::kSlots;
    w.num_stars = 4;
    w.num_colonies = 1;
    w.stars.w8(0, wide::mask_offset(wide::kStar, 0x38), 0x80);  // bit 15
    w.planets.w16(0, 0, 0);
    Events(w, rules).domination_tally();
    CHECK(w.events.u8(30, 1) != 6);
}
