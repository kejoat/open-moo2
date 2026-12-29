// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design orders and the working copy of the design screen (issue #246) on a small hand-made empire: the text
// form, what the boxes offer, the checks of the orders and what they store. The comparison with the original is the
// data-gated tests/ui/ship_design_data_test.cpp.
#include "openmoo2/sim/design_editor.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kHuman = 100;
constexpr int kPlayerKind = 0x28;
constexpr int kTechState = 0x117;
constexpr int kKnown = 3;
constexpr int kDesigns = 0x326;
constexpr int kRecord = 99;
constexpr int kAllRound = 0x10;

// The classic rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// The technology a weapon needs.
int weapon_tech(const DesignRules& rules, int weapon) {
    return rules.weapon[static_cast<std::size_t>(weapon)][0];
}

// The first weapon of a kind (0 beam, 1 missile, ...).
int weapon_of_kind(const DesignRules& rules, int kind) {
    int found = 0;
    for (int w = 1; w < 40 && found == 0; ++w) {
        if (rules.weapon[static_cast<std::size_t>(w)][1] == kind && weapon_tech(rules, w) > 0) {
            found = w;
        }
    }
    INFO("weapon kind " << kind);
    REQUIRE(found > 0);
    return found;
}

// An empire with what the design screen needs: rules, state and a beam weapon.
struct Yard {
    TurnRules rules = classic_rules();
    TurnState state{};
    int beam = 0;
    int missile = 0;

    Yard() {
        state.num_players = 2;
        state.players.w8(0, kPlayerKind, kHuman);
        state.players.w8(1, kPlayerKind, 1);
        beam = weapon_of_kind(rules.design, 0);
        missile = weapon_of_kind(rules.design, 1);
        learn(weapon_tech(rules.design, beam));
        learn(weapon_tech(rules.design, missile));
        learn(rules.design.shield[1][0]);
        learn(rules.design.computer[1][0]);
        learn(rules.design.special[1][0]);
    }
    void learn(int tech) { state.players.w8(0, kTechState + tech, kKnown); }
    [[nodiscard]] DesignState design_state() const {
        DesignState ds;
        ds.num_players = state.num_players;
        ds.stardate = 35000;
        ds.players = state.players;
        ds.ships = state.ships;
        return ds;
    }
    [[nodiscard]] DesignEditor editor(int slot) const { return {rules.design, rules.combat, design_state(), 0, slot}; }
    [[nodiscard]] DesignSpec plain() const {
        DesignSpec s;
        s.name = "Qtest 1";
        s.hull = 2;
        s.picture = 17;
        s.weapons[0] = {.weapon = static_cast<std::uint8_t>(beam), .count = 1, .arc = 1, .mods = 0, .ammo = 0};
        return s;
    }
    CommandResult store(int slot, const DesignSpec& spec, PlayerId player = 0) {
        return apply_command(
            state, rules,
            {.player = player, .order = StoreDesign{.slot = static_cast<std::uint8_t>(slot), .design = spec}});
    }
};

}  // namespace

TEST_CASE("ship design order: the text form keeps every part and names what is wrong", "[sim][ship_design][commands]") {
    DesignSpec spec;
    spec.name = "A b/%:1";
    spec.hull = 3;
    spec.picture = 25;
    spec.shield = 2;
    spec.computer = 1;
    spec.weapons[0] = {.weapon = 4, .count = 12, .arc = 1, .mods = 0x102, .ammo = 0};
    spec.weapons[2] = {.weapon = 14, .count = 3, .arc = kAllRound, .mods = 0, .ammo = 5};
    spec.specials[1] = 7;
    const std::string text = design_to_text(spec);
    CHECK(text == "3:25:2:1/4,12,1,258,0;0,0,0,0,0;14,3,16,0,5/0,7/A%20b%2F%25%3A1");
    const auto back = design_from_text(text);
    REQUIRE(back.has_value());
    CHECK(*back == spec);

    const Command store{.player = 1, .order = StoreDesign{.slot = 4, .design = spec}};
    CHECK(to_text(store) == "design 1 4 " + text);
    const auto parsed = parse_command(to_text(store));
    REQUIRE(parsed.has_value());
    CHECK(*parsed == store);

    CHECK(design_from_text("1:2:3/x").error().find("four parts") != std::string::npos);
    CHECK(design_from_text("1:2:3//n/").error().find("hull:picture:shield:computer") != std::string::npos);
    CHECK(design_from_text("1:2:3:999///n").error().find("0..255") != std::string::npos);
    CHECK(design_from_text("1:2:3:4/1,2,3//n").error().find("weapon,count,arc,mods,ammo") != std::string::npos);
    CHECK(design_from_text("1:2:3:4//1,x/n").error().find("special system") != std::string::npos);
    CHECK(design_from_text("1:2:3:4///%4").error().find("hexadecimal") != std::string::npos);
    CHECK(design_from_text("1:2:3:4/;;;;;;;;//n").error().find("more than 8") != std::string::npos);
}

TEST_CASE("ship design editor: the boxes offer only what the empire knows", "[sim][ship_design]") {
    const Yard e;
    const DesignEditor d = e.editor(1);
    std::vector<int> weapons;
    for (const DesignWeaponOption& o : d.weapon_options(0, {})) {
        weapons.push_back(o.weapon);
        const int tech = weapon_tech(e.rules.design, o.weapon);
        CHECK((o.weapon == 0 || e.state.players.u8(0, kTechState + tech) == kKnown));
    }
    CHECK(weapons.front() == 0);
    CHECK(std::ranges::find(weapons, e.beam) != weapons.end());
    CHECK(std::ranges::find(weapons, e.missile) != weapons.end());
    const auto only_missiles =
        d.weapon_options(0, {.beams = false, .missiles = true, .bombs = false, .specials = false});
    CHECK(std::ranges::none_of(only_missiles, [&](const DesignWeaponOption& o) { return o.weapon == e.beam; }));
    CHECK(std::ranges::any_of(only_missiles, [&](const DesignWeaponOption& o) { return o.weapon == e.missile; }));
    CHECK(d.shield_options().size() == 2);  // none and the known one
    CHECK(d.computer_options().size() == 2);
    const auto specials = d.special_options(0);
    CHECK(std::ranges::any_of(specials, [](const DesignSpecialOption& o) { return o.special == 1; }));
    CHECK(d.weapon_known());
    CHECK(d.special_known());
}

TEST_CASE("ship design editor: a full stack takes no further weapon, whatever room is left", "[sim][ship_design]") {
    constexpr int kSmallBomb = 21;
    Yard e;
    e.learn(weapon_tech(e.rules.design, kSmallBomb));
    DesignEditor d = e.editor(1);
    REQUIRE(d.set_hull(kDesignLargestHull));
    d.store_weapon(0, d.weapon_choice(0, kSmallBomb));
    REQUIRE(d.view().weapons.at(0).count == 1);
    int more = 0;
    for (int k = 0; k < 2 * kDesignWeaponCountMax; ++k) {  // not "while it says yes": a wrong yes would never end
        more += d.add_weapon(0) ? 1 : 0;
    }
    CHECK(more == kDesignWeaponCountMax - 1);
    CHECK(d.view().weapons.at(0).count == kDesignWeaponCountMax);
    CHECK(d.view().space_used < d.view().hull_space);
    REQUIRE(d.remove_weapon(0));
    CHECK(d.add_weapon(0));
}

TEST_CASE("ship design editor: counts, boxes and CLEAR change space and cost, the hull sets the limit",
          "[sim][ship_design]") {
    const Yard e;
    DesignEditor d = e.editor(1);
    REQUIRE(d.set_hull(2));
    d.store_weapon(0, d.weapon_choice(0, e.beam));
    const ShipDesignView one = d.view();
    REQUIRE(one.weapons.size() == 1);
    CHECK(one.weapons[0].count == 1);
    REQUIRE(d.add_weapon(0));
    CHECK(d.view().weapons[0].count == 2);
    CHECK(d.view().space_used > one.space_used);
    int count = 2;
    while (d.add_weapon(0)) {
        ++count;
    }
    CHECK(d.view().weapons[0].count == count);
    CHECK(d.view().space_used <= d.view().hull_space);
    CHECK(d.view().can_build);
    REQUIRE(d.remove_weapon(0));
    CHECK(d.view().weapons[0].count == count - 1);
    CHECK(d.pick_special(0, 1) == DesignPick::done);
    CHECK(d.special_at(0) == 1);
    CHECK(d.pick_special(1, 1) == DesignPick::taken);
    CHECK(d.special_at(1) == 0);
    d.clear();
    CHECK(d.view().weapons.empty());
    CHECK(d.view().specials.empty());
    CHECK(d.view().hull == 2);
    // The screen's design is one the order takes.
    d.store_weapon(0, d.weapon_choice(0, e.beam));
    d.set_name("Qdone");
    CHECK_FALSE(check_design(e.rules.design, e.design_state(), 0, 1, d.spec()).has_value());
}

TEST_CASE("ship design editor: a name of the player's own stays when the picture changes", "[sim][ship_design]") {
    const Yard e;
    DesignEditor d = e.editor(1);
    REQUIRE(d.set_hull(1));
    d.set_name("Qmine");
    CHECK(d.name_changed());
    const int picture = d.view().picture;
    d.step_picture(1);
    CHECK(d.view().picture == picture + 1);
    CHECK(d.name() == "Qmine");
    d.step_picture(-1);
    d.step_picture(-1);
    CHECK(d.view().picture == picture + 7);  // round through the eight pictures of the hull class
    d.set_name("   ");                       // an empty name is the stored one again
    CHECK(d.name() == d.stored_name());
    REQUIRE(d.set_hull(kDesignLargestHull));
    CHECK(d.view().picture == kDesignLargestPicture);
    d.step_picture(1);
    CHECK(d.view().picture == kDesignLargestPicture);
}

TEST_CASE("ship design order: BUILD stores the design in its slot only, every rule has its refusal",
          "[sim][ship_design][commands]") {
    Yard e;
    const RecordTable before = e.state.players;
    const CommandResult r = e.store(2, e.plain());
    INFO(r.message);
    REQUIRE(r.ok());
    const int at = kDesigns + 2 * kRecord;
    CHECK(e.state.players.u8(0, at) == 'Q');
    CHECK(e.state.players.u8(0, at + 0x10) == 2);
    CHECK(e.state.players.u8(0, at + 0x1C) == e.beam);
    CHECK(e.state.players.u8(0, at + 0x1E) == 1);
    CHECK(e.state.players.u8(0, at + 0x5C) == 17);
    CHECK(e.state.players.u16(0, at + 0x5E) > 0);
    for (int k = 0; k < 6 * kRecord; ++k) {
        if (k < 2 * kRecord || k >= 3 * kRecord) {
            CHECK(e.state.players.u8(0, kDesigns + k) == before.u8(0, kDesigns + k));
        }
    }
    CHECK(e.state.players.u32(0, 0x32) == before.u32(0, 0x32));  // a design costs nothing

    const auto refused = [&](const DesignSpec& spec, std::string_view why, int slot = 2, PlayerId player = 0) {
        const RecordTable was = e.state.players;
        const CommandResult no = e.store(slot, spec, player);
        INFO(no.message << " / expected: " << why);
        CHECK_FALSE(no.ok());
        CHECK(no.message.find(why) != std::string::npos);
        CHECK(e.state.players.bytes() == was.bytes());
    };
    refused(e.plain(), "does not exist", 5);
    refused(e.plain(), "not in the game", 2, 3);
    DesignSpec s = e.plain();
    s.name = "";
    refused(s, "name");
    s = e.plain();
    s.name = "Sixteen letters!";
    refused(s, "name");
    s = e.plain();
    s.hull = 6;
    refused(s, "hull class 6");
    s = e.plain();
    s.picture = 9;
    refused(s, "picture 9");
    s = e.plain();
    s.shield = 3;
    refused(s, "shield type 3 is not known");
    s = e.plain();
    s.computer = 4;
    refused(s, "computer type 4 is not known");
    s = e.plain();
    s.weapons[0].count = 0;
    refused(s, "weapon slot 1");
    s = e.plain();
    s.weapons[0].arc = 3;
    refused(s, "arc 3");
    s = e.plain();
    s.weapons[0].count = kDesignWeaponCountMax;
    refused(s, "space");
    s = e.plain();
    s.weapons[0].mods = 6;
    refused(s, "modifications");
    s = e.plain();
    for (int w = 1; w < 39; ++w) {
        if (e.state.players.u8(0, kTechState + weapon_tech(e.rules.design, w)) != kKnown) {
            s.weapons[0].weapon = static_cast<std::uint8_t>(w);
            break;
        }
    }
    refused(s, "is not known");
    s = e.plain();
    s.weapons[1] = {.weapon = static_cast<std::uint8_t>(e.missile), .count = 1, .arc = kAllRound, .mods = 0, .ammo = 7};
    refused(s, "ammunition 7");
    s = e.plain();
    s.specials[0] = 1;
    s.specials[3] = 1;
    refused(s, "twice");
    // The game designs the ships itself when Tactical Combat is off.
    e.state.options.tactical_combat_off = 1;
    refused(e.plain(), "Tactical Combat is off");
}

TEST_CASE("ship design order: a slot keeps parts the empire does not know any more", "[sim][ship_design][commands]") {
    Yard e;
    REQUIRE(e.store(0, e.plain()).ok());
    e.state.players.w8(0, kTechState + weapon_tech(e.rules.design, e.beam), 0);
    DesignSpec s = e.plain();
    s.weapons[0].count = 2;
    CHECK(e.store(0, s).ok());        // the same weapon, only more of it
    CHECK_FALSE(e.store(1, s).ok());  // a new weapon for this slot
}

// The weapon box changes arc and rack and leaves on what it does not show: BUILD was lit then and did nothing (#1324).
TEST_CASE("ship design order: a modification that is not offered stays on its weapon with another arc or rack",
          "[sim][ship_design][commands]") {
    constexpr int kSlotWeapon = 0x326 + 0x1C;
    Yard e;
    DesignSpec s = e.plain();
    s.weapons[1] = {.weapon = static_cast<std::uint8_t>(e.missile), .count = 1, .arc = kAllRound, .mods = 0, .ammo = 5};
    REQUIRE(e.store(0, s).ok());
    const DesignEditor fresh = e.editor(0);
    const auto hidden = [&](int weapon, int first, int end) {  // a modification of the kind that is out of reach
        for (int bit = first; bit < end; ++bit) {
            if ((fresh.allowed_mods(weapon) >> bit & 1) == 0) {
                return 1 << bit;
            }
        }
        return 0;
    };
    const int beam_mod = hidden(e.beam, 3, 9);
    const int missile_mod = hidden(e.missile, 9, 14);
    REQUIRE(beam_mod != 0);
    REQUIRE(missile_mod != 0);
    e.state.players.w16(0, kSlotWeapon + 5, beam_mod);
    e.state.players.w16(0, kSlotWeapon + 8 + 5, missile_mod);
    DesignEditor d = e.editor(0);
    REQUIRE(d.set_hull(3, false));  // room enough
    DesignWeaponChoice arc = d.weapon_choice(0, e.beam);
    CHECK(arc.mods == beam_mod);
    arc.arc = 2;
    d.store_weapon(0, arc);
    DesignWeaponChoice rack = d.weapon_choice(1, e.missile);
    rack.rack = 0;
    d.store_weapon(1, rack);
    REQUIRE(d.view().can_build);
    const DesignSpec changed = d.spec();
    CHECK(changed.weapons[0].arc == 2);
    CHECK(changed.weapons[0].mods == beam_mod);
    CHECK(changed.weapons[1].ammo == 2);
    const CommandResult other = e.store(1, changed);  // for a slot without that weapon it is refused as before
    CHECK(other.refusal == CommandRefusal::bad_design);
    CHECK(other.message.find("cannot have the modifications") != std::string::npos);
    DesignSpec more = changed;
    more.weapons[0].mods =
        static_cast<std::uint16_t>(beam_mod | (missile_mod == beam_mod << 1 ? 1 << 14 : beam_mod << 1));
    CHECK(e.store(0, more).refusal == CommandRefusal::bad_design);  // and so is a further one
    const CommandResult r = e.store(0, changed);
    INFO(r.message);
    CHECK(r.ok());
}

// A mod may list a pair of systems that rule each other out on one side only; BUILD refuses such a ship from both
// sides, so the box has to as well. The shipped table names every pair on both sides, so nothing changes without a mod.
TEST_CASE("ship design editor: a pair of systems listed on one side only is ruled out in both orders (#2314)",
          "[sim][ship_design]") {
    Yard e;
    auto& special = e.rules.design.special;
    // The last row is no system a design can have; it names system 3 instead of itself.
    for (std::size_t a = 1; a + 1 < special.size(); ++a) {
        for (std::size_t c = 13; c < 19; ++c) {
            const auto b = static_cast<std::size_t>(std::max(0, static_cast<int>(special[a][c])));
            if (b > 0 && b < special.size()) {
                INFO("system " << a << " lists " << b);
                CHECK(std::find(special[b].begin() + 13, special[b].begin() + 19, static_cast<int>(a)) !=
                      special[b].begin() + 19);
            }
        }
    }
    for (std::size_t c = 13; c < 19; ++c) {
        special[1][c] = 0;
        special[2][c] = 0;
    }
    special[1][13] = 2;
    e.learn(special[2][0]);
    for (const auto& [first, second] : {std::pair{1, 2}, std::pair{2, 1}}) {
        INFO("system " << first << " first");
        DesignEditor d = e.editor(1);
        REQUIRE(d.set_hull(kDesignLargestHull));
        REQUIRE(d.pick_special(0, first) == DesignPick::done);
        const auto options = d.special_options(1);
        const auto option = std::ranges::find(options, second, &DesignSpecialOption::special);
        REQUIRE(option != options.end());
        CHECK(option->excluded_by == first);
        CHECK(d.pick_special(1, second) == DesignPick::excluded);
        CHECK(d.special_at(1) == 0);
    }
}

// The default name comes from the player's ship name list and may end in a blank; the original drops it at BUILD.
TEST_CASE("ship design order: a default name with a blank at its end is built without it (#2315)",
          "[sim][ship_design][commands]") {
    Yard e;
    const std::vector<std::string> names(std::size_t{48} * 14, "Qtail ");
    DesignState ds = e.design_state();
    ds.ship_names = &names;
    DesignEditor d(e.rules.design, e.rules.combat, ds, 0, 1);
    REQUIRE(d.set_hull(2));
    REQUIRE(d.name() == "Qtail ");
    d.store_weapon(0, d.weapon_choice(0, e.beam));
    const CommandResult r = e.store(1, d.spec());
    INFO(r.message);
    REQUIRE(r.ok());
    const int at = kDesigns + kRecord;
    CHECK(e.state.players.u8(0, at + 4) == 'l');
    CHECK(e.state.players.u8(0, at + 5) == 0);
    DesignSpec blank = d.spec();
    blank.name = "   ";
    CHECK_FALSE(e.store(1, blank).ok());
}
