// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Battles the original cannot finish: fighters whose carrier a monster has taken over (#871), and ships without a drive
// (#886, docs/re/original-bugs.md L7, L10, Q21). All battles are invented.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStars = 6, kFighters = 0x1C, kBeam = 3;
constexpr int kStation = 0x136 + 40;                    // colony byte: one of its orbital bases
constexpr int kHeavyArmour = 6, kPlainFighterHits = 3;  // the best armour type, the hit points with the first one

// The classic rules from data/rules, loaded once.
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

// Classic without repairs, Classic and the Remake as recommended.
enum class Mode { none, classic, remake };
TacticalOptions options(Mode mode) {
    std::vector<std::string> ids;
    for (const RuleOptionDef& def : rule_option_registry()) {
        if (def.kind == RuleOptionKind::fix && (mode == Mode::remake || (mode == Mode::classic && def.recommended))) {
            ids.emplace_back(def.id);
        }
    }
    return tactical_options_from(ids);
}

// Empire 0 attacks with ships 1 and 3; ship 2 is a monster that has taken over ship 1, whose fighters fly at it.
struct Taken {
    TacticalFile file;
    explicit Taken(int stack_owner, int m = 0) {
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file = *parsed;
        TacticalState& s = file.state;
        CombatState& c = s.combat;
        REQUIRE(c.count == 4);
        const int monster = kLayout8.code(SpecialOwner::monster_2);
        c.attacker_player = 0;
        c.defender_player = monster;
        c.colony_slot = -1;
        RecordTable& S = c.ships;
        for (int i = 1; i < c.count; ++i) {
            for (int k = 0; k < 8; ++k) {
                S.w16(i, sf::weapon(k, sf::w_id), 0);
                S.w8(i, sf::weapon(k, sf::w_count), 0);
            }
            for (int k = 0; k < 5; ++k) {
                S.w8(i, sf::specials + k, 0);
            }
            for (const int field : {sf::removed, sf::departed, sf::retreating, sf::flag_48, sf::cloak_state}) {
                S.w8(i, field, 0);
            }
            for (const int field : {sf::stasis_by, sf::black_hole_by, sf::tractor_target}) {
                S.w8(i, field, 0xFF);
            }
            S.w8(i, sf::hull_class, 3);
            S.w16(i, sf::structure_max, 500);
            S.w16(i, sf::structure_damage, 0);
            S.w16(i, sf::armour, 500);
            S.w8(i, sf::drive, 2);
            S.w8(i, sf::base_speed, 12);
            S.w16(i, sf::drive_max, 20);
            S.w16(i, sf::drive_hp, 20);
            S.w16(i, sf::leader, -1);
            S.w8(i, sf::owner, i == 3 ? 0 : monster);
            S.w8(i, sf::original_owner, i == 2 ? monster : 0);
            S.w8(i, sf::marines, 5);
        }
        for (int k = 0; k < kTacticalStacks; ++k) {
            c.stacks.w16(k, mf::weapon, 0);
        }
        S.w16(3, sf::weapon(0, sf::w_id), kBeam);
        S.w8(3, sf::weapon(0, sf::w_count), 30);
        S.w8(3, sf::weapon(0, sf::w_shots), 30);
        S.w8(3, sf::weapon(0, sf::w_arc), 0xF);
        S.w8(3, sf::weapon(0, sf::w_state), 1);
        S.w16(3, sf::weapon(0, sf::w_mods), 0);
        S.w16(3, sf::weapon(0, sf::w_ammo), 0xFF);
        RecordTable& K = c.stacks;
        K.w16(m, mf::weapon, kFighters);
        K.w16(m, mf::ship, 1);
        K.w16(m, mf::owner, stack_owner);
        K.w16(m, mf::target, 2);
        K.w8(m, mf::target_is_stack, 0);
        K.w16(m, mf::mods, 0);
        K.w16(m, mf::partial, 0);
        K.w16(m, mf::count, 4);
        K.w16(m, mf::x, S.u8(3, sf::grid_x) * 20 + 60);
        K.w16(m, mf::y, S.u8(3, sf::grid_y) * 20 + 10);
        K.w16(m, mf::flight, 240);
        K.w8(m, mf::speed, 12);
        K.w8(m, mf::shots, 1);
        K.w8(m, mf::state, 1);
    }
};

// Star 0: empire 0 with a ship without a drive (record 0) against empire 1 with a ship that has one (record 1).
struct World {
    EconomyState tables;
    BattleFight fight;
    TacticalCampaign campaign;

    World(Mode mode, bool fast, bool drifter_attacks) {
        EconomyState& s = tables;
        s.rng.set_seed(0x2468ACE1U);
        s.num_players = 2;
        for (int i = 0; i < kShipSlotCount; ++i) {
            s.ships.w8(i, 0x64, 5);
            s.ships.w16(i, 0x74, 0xFFFF);
        }
        for (int c = 0; c < kColonySlotCount; ++c) {
            s.colonies.w8(c, 0, 0xFF);
        }
        for (int i = 0; i < 2; ++i) {
            s.ships.w8(i, 0x10, 3);               // hull class
            s.ships.w8(i, 0x13, i);               // drive: none, the first
            s.ships.w8(i, 0x16, i == 0 ? 6 : 1);  // armour: the drifter wins
            s.ships.w8(i, 0x60, i * 10);          // its combat speed
            s.ships.w8(i, 0x63, i);               // owner
            s.ships.w8(i, 0x5D, i);               // first owner
            s.ships.w8(i, 0x64, 0);               // at a star
            s.ships.w16(i, 0x1C, kBeam);
            s.ships.w8(i, 0x1E, i == 0 ? 30 : 1);
            s.ships.w8(i, 0x1F, i == 0 ? 30 : 1);
            s.ships.w8(i, 0x20, 0xF);
            s.players.w8(i, 0x26, i == 0 ? 0x64 : 0);
        }
        s.num_ships = 2;
        s.players.w8(0, pf::fast_ships, fast ? 1 : 0);
        campaign.combat = &rules().combat;
        campaign.tactical = &rules().tactical;
        campaign.design = &rules().design;
        campaign.setup = &rules().tactical_setup;
        campaign.num_stars = kStars;
        campaign.num_players = 2;
        campaign.options = options(mode);
        fight.star = 0;
        fight.colony = -1;
        fight.defender = drifter_attacks ? 1 : 0;
        fight.fa = {drifter_attacks ? 0 : 1};
        fight.fd = {drifter_attacks ? 1 : 0};
    }
    // Ship 0 is a monster's that guards the star, or was one before `owner` took it; empire 1 attacks it.
    void guard(int builder, int owner) {
        tables.ships.w8(0, 0x5D, builder);
        tables.ships.w8(0, 0x63, owner);
        tables.ships.w8(0, 0x1E, 6);
        tables.ships.w8(0, 0x1F, 6);
        tables.ships.w8(1, 0x1E, 12);
        tables.ships.w8(1, 0x1F, 12);
        fight.defender = owner;
        campaign.options = {};
    }
    // A colony of the defender with an orbital base stands at the star, too.
    void colony() {
        tables.colonies.w8(0, 0, fight.defender);
        tables.colonies.w16(0, 2, 0);
        tables.colonies.w8(0, 0xA, 5);
        tables.colonies.w8(0, kStation, 1);
        fight.colony = 0;
    }
};

// The combat record of campaign ship `ship`.
int record_of(const TacticalSetup& t, int ship) {
    const RecordTable& S = t.state.combat.ships;
    int found = -1;
    for (int i = 1; i < t.state.combat.count && found < 0; ++i) {
        if (S.i16(i, 0x1E) == ship) {
            found = i;
        }
    }
    INFO("combat record for campaign ship " << ship);
    REQUIRE(found >= 0);
    return found;
}

// Plays the battle twice, without and with the switch, and compares every step and the tables after it. Returns the
// first difference, empty = none; `steps` counts what was compared.
std::string switch_changes(const World& w, int& steps) {
    std::array<World, 2> worlds{w, w};
    std::vector<TacticalSetup> t;
    for (std::size_t k = 0; k < 2; ++k) {
        worlds[k].campaign.options.fast_without_drive = k == 1;
        t.push_back(tactical_setup(worlds[k].tables, worlds[k].fight, worlds[k].campaign, TacticalCampaignEnv{}));
        REQUIRE(t[k].unsupported.empty());
        t[k].state.auto_attacker = t[k].state.auto_defender = 1;
    }
    const auto same = [&t] {
        const CombatState& a = t[0].state.combat;
        const CombatState& b = t[1].state.combat;
        return a.ships.bytes() == b.ships.bytes() && a.stacks.bytes() == b.stacks.bytes() &&
               a.rng.seed() == b.rng.seed() && t[0].state.turn_list == t[1].state.turn_list;
    };
    if (!same()) {
        return "the places at the start";
    }
    TacticalBattle one(t[0].state, rules().combat, rules().tactical, {}, worlds[0].campaign.options);
    TacticalBattle two(t[1].state, rules().combat, rules().tactical, {}, worlds[1].campaign.options);
    for (steps = 1; steps < 5000; ++steps) {
        const auto step = one.step();
        if (two.step() != step || !same()) {
            return "step " + std::to_string(steps) + " in round " + std::to_string(t[0].state.round);
        }
        if (step == TacticalBattle::Step::round_over && one.round_result() != 0) {
            break;
        }
    }
    if (one.round_result() == 0 || !one.unsupported().empty() || one.round_result() != two.round_result()) {
        return "the battle did not end: " + one.unsupported();
    }
    std::array<int, 2> result{};
    for (std::size_t k = 0; k < 2; ++k) {
        World& to = worlds[k];
        result[k] = tactical_end_of_combat(to.tables, t[k], to.fight, one.round_result(), to.campaign, {});
    }
    const EconomyState& a = worlds[0].tables;
    const EconomyState& b = worlds[1].tables;
    const bool equal = result[0] == result[1] && t[0].fault == t[1].fault && a.ships.bytes() == b.ships.bytes() &&
                       a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes();
    return equal ? "" : "the end";
}

}  // namespace

TEST_CASE("tactical: fighters of a ship that a monster took over do not stop the battle (#871)", "[sim][tactical]") {
    for (const auto& [remake, stack] : {std::pair{false, 0}, {true, 0}, {false, 250}, {true, 250}}) {
        CAPTURE(remake, stack);  // 250: a number past the block of the original's ship records
        Taken t(0, stack);
        TacticalBattle b(t.file.state, rules().combat, rules().tactical, t.file.pictures,
                         options(remake ? Mode::remake : Mode::none));
        const TacticalBattle::Outcome out = b.play(400);
        CHECK(b.unsupported() == "");
        CHECK(out.result != 0);  // it was played to its end
    }
}

TEST_CASE("tactical: fighters keep the armour of the side that launched them (#871)", "[sim][tactical]") {
    const int monster = kLayout8.code(SpecialOwner::monster_2);
    for (const int first : {0, monster}) {
        CAPTURE(first);
        Taken t(first);
        TacticalBattle b(t.file.state, rules().combat, rules().tactical, t.file.pictures, {});
        Combat& c = b.combat();
        c.hooks.best_armour = [](int side) { return side == monster ? 0 : kHeavyArmour; };
        CHECK(c.missile_hits(kFighters, monster, 0) == 0);  // the number the original divides by
        const int unit = first == monster ? 1 : c.missile_hits(kFighters, 0, 0).value_or(0);
        CHECK(unit > (first == monster ? 0 : kPlainFighterHits));
        CHECK(c.stack_hits(0, monster) == unit);
        CHECK(c.missile_hit(0, 2 * unit) == 1);  // a shot destroys one unit; the original counts for ever here
        CHECK(c.stack_hits(0, 0) == c.missile_hits(kFighters, 0, 0));  // a side with armour: as in the original
    }
}

TEST_CASE("tactical: a ship without a drive moves with its race's bonus only in the Remake (#886)", "[sim][tactical]") {
    for (const bool remake : {false, true}) {
        for (const bool fast : {false, true}) {
            CAPTURE(remake, fast);
            World w(remake ? Mode::remake : Mode::none, fast, true);
            w.colony();
            TacticalSetup t = tactical_setup(w.tables, w.fight, w.campaign, TacticalCampaignEnv{});
            REQUIRE(t.unsupported.empty());
            const int i = record_of(t, 0);
            const RecordTable& S = t.state.combat.ships;
            TacticalBattle b(t.state, rules().combat, rules().tactical, {}, w.campaign.options);
            CHECK(b.combat().speed_now(i) == (remake && fast ? 4 : 0));
            CHECK(b.combat().is_base(i) == !remake);
            // the attacker's side of the field, not the place of the orbital base beside the planet
            const int planet = S.u8(0, sf::grid_x);
            CHECK((std::abs(S.u8(i, sf::grid_x) - planet) < 15) == !remake);
        }
    }
}

TEST_CASE("tactical: a battle with a ship without a drive is played to its end in every mode (#886)",
          "[sim][tactical]") {
    for (const Mode mode : {Mode::none, Mode::classic, Mode::remake}) {
        for (const bool attacks : {false, true}) {
            for (const bool at_colony : {false, true}) {
                CAPTURE(static_cast<int>(mode), attacks, at_colony);
                World w(mode, true, attacks);
                if (at_colony) {
                    w.colony();
                }
                std::string why;
                CHECK(campaign_tactical_battle(w.tables, w.fight, w.campaign, TacticalCampaignEnv{}, &why).has_value());
                CHECK(why == "");
            }
        }
    }
}

// A guard has a ship record without a drive, too (the battle gives it one while its own side owns it). The switch is
// for ships of the empires only.
TEST_CASE("tactical: the switch for ships without a drive changes nothing in a battle with a guard (#886)",
          "[sim][tactical]") {
    const int guardian = kLayout8.code(SpecialOwner::guardian);
    const int last = kLayout8.code(SpecialOwner::monster_5);
    for (int side = guardian; side <= last; ++side) {
        for (const bool taken_before : {false, true}) {  // empire 0 took it in an earlier battle
            for (const bool attacks : {false, true}) {
                CAPTURE(side, taken_before, attacks);
                World w(Mode::none, true, attacks);
                w.guard(side, taken_before ? 0 : side);
                if (attacks) {
                    w.fight.defender = 1;
                }
                int steps = 0;
                CHECK(switch_changes(w, steps) == "");
                CHECK(steps > 5);
            }
        }
    }
}

TEST_CASE("tactical: who built a ship without a drive decides, not who has it (#886)", "[sim][tactical]") {
    const int monster = kLayout8.code(SpecialOwner::monster_2);
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        World w(remake ? Mode::remake : Mode::none, true, false);
        TacticalSetup t = tactical_setup(w.tables, w.fight, w.campaign, TacticalCampaignEnv{});
        REQUIRE(t.unsupported.empty());
        const int i = record_of(t, 0);
        RecordTable& S = t.state.combat.ships;
        TacticalBattle b(t.state, rules().combat, rules().tactical, {}, w.campaign.options);
        S.w8(i, sf::owner, monster);  // a monster takes the empire's ship: still a ship, but nobody's bonus moves it
        CHECK(b.combat().is_base(i) == !remake);
        CHECK(b.combat().speed_now(i) == 0);
        S.w8(i, sf::owner, 0);  // the empire has a monster's ship
        S.w8(i, sf::original_owner, monster);
        CHECK(b.combat().is_base(i));
        CHECK(b.combat().speed_now(i) == 0);
    }
}

// The original adds drive points for ever for such a ship of the defender (L10 c). Classic without repairs notes it.
TEST_CASE("tactical end: a ship without a drive does not hang the program (#886)", "[sim][tactical]") {
    for (const Mode mode : {Mode::none, Mode::classic, Mode::remake}) {
        CAPTURE(static_cast<int>(mode));
        World w(mode, true, false);
        TacticalSetup t = tactical_setup(w.tables, w.fight, w.campaign, TacticalCampaignEnv{});
        REQUIRE(t.unsupported.empty());
        CHECK(tactical_end_of_combat(w.tables, t, w.fight, -1, w.campaign, TacticalCampaignEnv{}) == -1);
        CHECK(t.fault.empty() == (mode != Mode::none));
        CHECK(w.tables.ships.u8(0, 0x13) == 0);  // it still has no drive
    }
}

// Nobody shot at the base; the attacker's ship without a drive is there and the defender has won.
TEST_CASE("tactical end: a colony keeps its orbital base although a ship without a drive attacked (#914)",
          "[sim][tactical]") {
    for (const Mode mode : {Mode::none, Mode::classic, Mode::remake}) {
        CAPTURE(static_cast<int>(mode));
        World w(mode, true, true);
        w.colony();
        TacticalSetup t = tactical_setup(w.tables, w.fight, w.campaign, TacticalCampaignEnv{});
        REQUIRE(t.unsupported.empty());
        (void)tactical_end_of_combat(w.tables, t, w.fight, -1, w.campaign, TacticalCampaignEnv{});
        CHECK(w.tables.colonies.u8(0, kStation) == (mode == Mode::remake ? 1 : 0));
    }
}
