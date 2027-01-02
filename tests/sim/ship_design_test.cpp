// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Ship design (issue #148): rule tables and the C++ port against the generated cases of the model
// (original/tools/ship_design_unit_cases.py, which runs ship_design.py and ship_design_ai.py).
#include "openmoo2/sim/ship_design.hpp"

#include <filesystem>
#include <string>

#include "openmoo2/content/rule_set.hpp"
#include "ship_design_cases.inc"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;

namespace {

// The classic rules from data/rules.
content::GameRules classic_rules() {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return *rules;
}

// The invented stand-ins for the hull names of the player's data (the case writer uses the same ones).
const std::vector<std::string>& hull_names() {
    static const std::vector<std::string> names{"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
    return names;
}

// The tables one design case works on.
struct Sim {
    DesignState st;
    RecordTable tmpl;
    RecordTable design;
    RecordTable queue;  // refit queue of one empire
    RecordTable stars;
    RecordTable enroute;  // 10 bytes per star: human arrivals
};

// Runs the operations of a case on the C++ port.
struct DesignAdapter {
    const DesignRules& rules;

    Sim make(const Case& c) const {
        Sim s;
        s.st.num_ships = static_cast<int>(c.params[0]);
        s.st.current = static_cast<int>(c.params[1]);
        s.st.speed_flag = static_cast<int>(c.params[2]);
        s.st.stardate = static_cast<int>(c.params[3]);
        s.st.tactical_off = static_cast<int>(c.params[4]);
        s.st.rng.set_seed(c.seed);
        s.st.players = RecordTable(kDesignPlayerRecord, 4);
        s.st.ships = RecordTable(kDesignShipRecord, 18);
        s.tmpl = RecordTable(kDesignTemplate, 1);
        s.design = RecordTable(kDesignRecord, 1);
        load_chunks(s.st.players, c.tables[0]);
        load_chunks(s.st.ships, c.tables[1]);
        load_chunks(s.tmpl, c.tables[2]);
        s.queue = RecordTable(0xBBA, 1);
        s.stars = RecordTable(0x71, 6);
        s.enroute = RecordTable(60, 1);
        load_chunks(s.design, c.tables[3]);
        load_chunks(s.queue, c.tables[4]);
        load_chunks(s.stars, c.tables[5]);
        load_chunks(s.enroute, c.tables[6]);
        return s;
    }
    static std::vector<const RecordTable*> tables(const Sim& s) {
        return {&s.st.players, &s.st.ships, &s.tmpl, &s.design, &s.queue, &s.stars, &s.enroute};
    }
    static std::uint32_t rng(const Sim& s) { return s.st.rng.seed(); }
    static std::vector<std::vector<std::int32_t>> effects(const Sim&) { return {}; }

    Outcome run(Sim& s, const Op& op) const {
        ShipDesign sd(rules, s.st);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int c = static_cast<int>(op.c);
        const int d = static_cast<int>(op.d);
        const auto& names = hull_names();
        const auto list = [&out](std::initializer_list<std::int64_t> v) {
            for (const auto x : v) {
                out.list.push_back(static_cast<std::int32_t>(x));
            }
        };
        switch (op.code) {
            case 0:
                out.result = sd.mini_level(a, b);
                break;
            case 1:
                out.result = sd.tech_level(a, b);
                break;
            case 2:
                out.result = sd.mini_category(a);
                break;
            case 3:
                out.result = ShipDesign::cost_given_m(a, b);
                break;
            case 4:
                out.result = ShipDesign::space_given_m(a, b, c);
                break;
            case 5:
                out.result = sd.weapon_cost(a, b, c & 0xFF, c >> 8, d);
                break;
            case 6:
                out.result = sd.weapon_space(a & 0xFF, a >> 8, b, c & 0xFF, c >> 8, d);
                break;
            case 7:
                out.result = sd.best_fuel(a);
                break;
            case 8:
                out.result = sd.hull_space(a);
                break;
            case 9:
                out.result = sd.govt_discount(a, b);
                break;
            case 10:
                sd.template_costs(a, s.tmpl);
                break;
            case 11:
                sd.template_space(a, s.tmpl);
                break;
            case 12:
                out.result = sd.total_cost(s.tmpl);
                break;
            case 13:
                out.result = ShipDesign::total_space_used(s.tmpl);
                break;
            case 14:
                out.result = sd.base_speed(s.tmpl);
                break;
            case 15:
                sd.update_calculated(a, s.tmpl);
                list({s.st.weapons_flag, s.st.specials_flag, static_cast<std::int32_t>(s.st.space_left),
                      static_cast<std::int32_t>(s.st.cost_shown)});
                break;
            case 16:
                s.tmpl = sd.design_template(a, s.design);
                break;
            case 17:
                out.result = sd.cost_of_design(a, s.design, &s.tmpl);
                break;
            case 18:
                out.result = sd.ftl_speed(a, b);
                break;
            case 19:
                out.result = sd.design_speed(s.tmpl);
                break;
            case 20:
                s.tmpl = sd.initial_template(a, b);
                break;
            case 21:
                sd.update_player_design(a, b, s.tmpl);
                break;
            case 22:
                switch (a) {
                    case 0:
                        out.result = sd.look_missile(b);
                        break;
                    case 1:
                        out.result = sd.look_beam(b);
                        break;
                    case 2:
                        out.result = sd.look_bomb(b);
                        break;
                    case 3:
                        out.result = sd.look_shield(b);
                        break;
                    case 4:
                        out.result = sd.look_drive(b);
                        break;
                    case 5:
                        out.result = sd.look_computer(b);
                        break;
                    case 6:
                        out.result = sd.look_armour(b);
                        break;
                    default:
                        out.result = sd.look_hull_special(b, c);
                        break;
                }
                break;
            case 23:
                out.result = sd.best_special(a, b, c != 0);
                break;
            case 24:
                out.result = sd.best_shield_special(a);
                break;
            case 25:
                out.result = sd.strat_count(a, b, c);
                break;
            case 26:
                sd.strategic_weapons(s.design, a, b);
                break;
            case 27:
                out.result = sd.strategic_design_cost(a, b);
                break;
            case 28:
                sd.auto_strategic_design(a, b, names);
                break;
            case 29:
                sd.update_strategic_designs(a, names);
                break;
            case 30:
                sd.update_strategic_ship(a);
                break;
            case 31:
                out.result = sd.design_structure(s.design, a);
                break;
            case 32:
                out.result = sd.hull_structure(a, b, c);
                break;
            case 33:
                out.result = sd.ship_armour_hits(a);
                break;
            case 34:
                sd.refresh_player_designs(a);
                break;
            case 35:
                sd.refresh_ships_in_production(a);
                break;
            case 36:
                sd.update_player_ship_designs(a, names, false, 2, 0);
                break;
            case 37:
                sd.refresh_ai_designs(a, names, b, c);
                break;
            case 38:
                out.result = sd.ai_design_class(a, b);
                break;
            case 39:
                out.result = sd.special_legal(s.design, a) ? 1 : 0;
                break;
            case 40:
                out.result = sd.tier_known(a, b);
                break;
            case 41:
                out.result = sd.rival(1);
                break;
            case 42:
                out.result = sd.shield_space(a, b, c);
                break;
            case 43: {
                int ctr = b;
                std::vector<std::pair<int, int>> entries;
                if (d == 12) {
                    for (int i = 0; i < kDesignAiDevices; ++i) {
                        entries.emplace_back(rules.ai_devices[static_cast<std::size_t>(i)][0],
                                             rules.ai_devices[static_cast<std::size_t>(i)][1]);
                    }
                } else {
                    entries = sd.wish_list(d);
                }
                out.result = sd.add_wishes(a, s.design, ctr, entries, c);
                list({ctr});
                break;
            }
            case 44: {
                int ctr = b;
                out.result = sd.add_theme_specials(a, s.design, ctr, c);
                list({ctr});
                break;
            }
            case 45: {
                int ctr = b;
                out.result = sd.add_fighters(a, s.design, ctr, c);
                list({ctr});
                break;
            }
            case 46:
                out.result = sd.bomb_choice(a);
                break;
            case 47: {
                int ctr = b;
                out.result = sd.add_bombs(a, s.design, ctr, c);
                list({ctr});
                break;
            }
            case 48: {
                int ammo = d & 0xFF;
                const auto [wid, m] = sd.missile_choice(a, b, c, ammo, d >> 8);
                list({wid, m, ammo});
                break;
            }
            case 49: {
                int ctr = b;
                out.result = sd.add_missiles(a, s.design, ctr, c, d & 0xFF, d >> 8);
                list({ctr});
                break;
            }
            case 50:
                out.result = sd.beam_favourite(a);
                break;
            case 51: {
                const BeamChoice bc = sd.beam_choice(a, b, c);
                for (const int v : bc.id) {
                    list({v});
                }
                for (const int v : bc.mods) {
                    list({v});
                }
                for (const int v : bc.arc) {
                    list({v});
                }
                break;
            }
            case 52: {
                int ctr = b;
                out.result = sd.add_beams(a, s.design, ctr, c, d & 0xFF, d >> 8);
                list({ctr});
                break;
            }
            case 53:
                sd.ai_design_ship(a, s.design, b, c, d, names);
                break;
            case 54:
                out.result = sd.mod_bit_allowed(a, b) ? 1 : 0;
                break;
            case 55:
                out.result = sd.refit_price(a, b, c);
                break;
            case 56: {
                int ctr = a;
                out.result = ShipDesign::fill_stack(s.design, ctr, b, c, DesignHeader{0x21, 0x10, 5, 3});
                list({ctr});
                break;
            }
            case 57:
                out.result = sd.preview_arc_space(a, b, c, d);
                break;
            case 58: {
                std::array<int, 15> flags{};
                for (int i = 0; i < 15; ++i) {
                    flags[static_cast<std::size_t>(i)] = (c >> i) & 1;
                }
                out.result = sd.preview_mod_space(a, b, flags, d & 0xFF, d >> 8);
                break;
            }
            case 59:
                out.result = ShipDesign::build_button_exists(s.tmpl) ? 1 : 0;
                break;
            case 60:
                out.result = sd.count_increment_fits(s.tmpl, a) ? 1 : 0;
                break;
            case 61:
                out.result = sd.ai_ship_upgrade_cheat(a, s.queue, s.stars, s.enroute, b, c, d, 0, names);
                break;
            default:
                FAIL("ship design operation " << static_cast<int>(op.code) << " is not ported");
        }
        if (sd.faults() != 0) {
            out.error = true;  // a read left the tables: never in a valid case
        }
        return out;
    }
};

// Runs all cases and counts those that differ from the model.
int count_bad(const content::GameRules& rules, bool report) {
    DesignAdapter ad{rules.design};
    int bad = 0;
    for (const auto& c : ship_design_cases::all()) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("ship design rules: the classic set loads and the tables have their shape", "[ship_design]") {
    const auto rules = classic_rules();
    const DesignRules& r = rules.design;
    CHECK(r.hull[0][0] == 20);
    CHECK(r.hull[8][8] == 500);
    CHECK(r.weapon[1][0] == 104);
    CHECK(r.drive[6][25] == 7);
    CHECK(r.fuel[5][1] == 255);
    CHECK(r.ai_weights[0][9] == 85);
    CHECK(r.unmapped_next == 3584);
    CHECK(r.field_next.size() == static_cast<std::size_t>(kResearchFields));
}

TEST_CASE("ship design rules: a damaged table is an error that names the entry", "[ship_design]") {
    auto parsed =
        RuleFile::parse("openmoo2-rules 1\nruleset t\ntable design.hull 1 9\n 1 2 3 4 5 6 7 8 9\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = DesignRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("design.hull") != std::string::npos);
}

TEST_CASE("ship design: arithmetic helpers keep the original's rounding", "[ship_design]") {
    CHECK(ShipDesign::cost_given_m(100, 1) == 75);
    CHECK(ShipDesign::cost_given_m(1, 3) == 1);  // a positive cost never rounds to nothing
    CHECK(ShipDesign::cost_given_m(100, 9) == 25);
    CHECK(ShipDesign::space_given_m(100, 1, 0) == 80);
    CHECK(ShipDesign::space_given_m(100, 7, 1) == 40);
    CHECK(ShipDesign::space_given_m(100, 3, 2) == 100);
    const DesignRules rules = classic_rules().design;
    CHECK(rules.cost_for_rack(10) == 30);
    CHECK(rules.space_for_rack(3) == 0);
    CHECK(rules.shots_for_rack(3) == 3);
}

TEST_CASE("weapon mods: the design prices arcs and racks from their own rows", "[ship_design][weapon-mods]") {
    DesignRules rules = classic_rules().design;
    DesignState state;
    state.players = RecordTable(kDesignPlayerRecord, 2);
    const ShipDesign design(rules, state);
    const auto beam_cost = design.weapon_cost(1, 1, 4, 0, 0);
    const auto beam_space = design.weapon_space(0, 1, 1, 4, 0, 0);
    const auto missile_cost = design.weapon_cost(14, 1, 0x10, 5, 0);
    const auto missile_space = design.weapon_space_no_mini(14, 0x10, 5, 0);
    rules.arc_cost[0] = 100;
    rules.rack_space[1] = 60;
    CHECK(design.weapon_cost(1, 1, 4, 0, 0) > beam_cost);
    CHECK(design.weapon_space(0, 1, 1, 4, 0, 0) == beam_space);
    CHECK(design.weapon_space_no_mini(14, 0x10, 5, 0) == missile_space + 40);
    CHECK(design.weapon_cost(14, 1, 0x10, 5, 0) == missile_cost);
    rules.arc_space[0] = 100;
    rules.rack_cost[1] = 60;
    CHECK(design.weapon_space(0, 1, 1, 4, 0, 0) > beam_space);
    CHECK(design.weapon_cost(14, 1, 0x10, 5, 0) > missile_cost);
}

TEST_CASE("review 2948 again: missile racks do not change bomb or interceptor durability", "[ship_design]") {
    DesignRules rules = classic_rules().design;
    DesignState state;
    const ShipDesign design(rules, state);
    const auto bomb = design.weapon_space_no_mini(21, 0x10, 10, 0);
    const auto interceptor = design.weapon_space_no_mini(0x21, 0x10, 20, 0);
    const auto missile = design.weapon_space_no_mini(14, 0x10, 10, 0);
    rules.rack_space[2] += 20;
    rules.rack_space[4] += 30;
    CHECK(design.weapon_space_no_mini(21, 0x10, 10, 0) == bomb);
    CHECK(design.weapon_space_no_mini(0x21, 0x10, 20, 0) == interceptor);
    CHECK(design.weapon_space_no_mini(14, 0x10, 10, 0) == missile + 20);
}

TEST_CASE("ship design: the port reproduces the model on the generated cases", "[ship_design]") {
    const auto rules = classic_rules();
    int ops = 0;
    for (const auto& c : ship_design_cases::all()) {
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
    CHECK(count_bad(rules, true) == 0);
}

TEST_CASE("ship design: a changed rule value is noticed by the cases (negative control)", "[ship_design]") {
    const auto good = classic_rules();
    REQUIRE(count_bad(good, false) == 0);
    const auto changed = [&](auto edit) {
        content::GameRules r = good;
        edit(r.design);
        return count_bad(r, false);
    };
    CHECK(changed([](DesignRules& r) { r.hull[2][0] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.weapon[5][3] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.weapon[3][2] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.special[5][8] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.shield[2][2] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.computer[3][3] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.drive[2][25] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.drive[3][15] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.armour[2][1] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.weapon_mod[3][1] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.fuel[1][1] += 50; }) > 0);
    CHECK(changed([](DesignRules& r) { r.ai_weights[20][7] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) {
              for (auto& f : r.weapon_flags) {
                  f[2] ^= 0x20;
              }
          }) > 0);
    CHECK(changed([](DesignRules& r) {
              for (auto& m : r.ai_hull_min) {
                  m += 4;
              }
          }) > 0);
    CHECK(changed([](DesignRules& r) { r.ai_refit_chance[2] += 400; }) > 0);
    CHECK(changed([](DesignRules& r) { r.ai_devices[2][0] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) { r.ai_wish[3][1] += 1; }) > 0);
    CHECK(changed([](DesignRules& r) {
              for (auto& t : r.field_tier) {
                  ++t;
              }
          }) > 0);
    CHECK(changed([](DesignRules& r) {
              for (auto& k : r.app_kind) {
                  k = (k + 1) % 42;
              }
          }) > 0);
}
