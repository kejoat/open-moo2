// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the tiles of a battle's panel tell and what a click on them does (#468, #1015), and the cloaked ships the
// Remake hides (#470).
#include "openmoo2/ui/battle_windows.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using ui::BattleTilePlace;

namespace {

struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        return Rules{*sim::CombatRules::from_rule_file(*file), *sim::TacticalRules::from_rule_file(*file)};
    }();
    return rules;
}

// A battle the attacker plays by hand.
struct Played {
    ComfortFeatures on{};
    std::unique_ptr<ui::TacticalScreen> screen{};
    sim::TacticalState* state = nullptr;

    explicit Played(std::int32_t width, bool with_switches = true, const std::vector<std::string>& rules = {},
                    std::shared_ptr<const ui::TacticalArt> map = std::make_shared<ui::TacticalArt>()) {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &classic().combat;
        run->rules = &classic().tactical;
        run->options = sim::tactical_options_from(rules);
        run->moves = std::make_shared<sim::TacticalMoves>();
        run->animations = false;
        run->comforts = with_switches ? &on : nullptr;
        auto panel = std::make_shared<ui::TacticalPanelArt>();
        panel->fonts = std::make_shared<render::FontSet>();
        run->panel = panel;
        sim::CombatState& c = run->state.combat;
        constexpr int kHuman = 0x64;
        for (int p = 0; p < c.players.count(); ++p) {
            c.players.w8(p, sim::pf::control, p == c.attacker_player ? kHuman : 1);
        }
        run->state.auto_attacker = 0;
        run->state.auto_defender = 0;
        state = &run->state;
        auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        screen = std::make_unique<ui::TacticalScreen>(std::move(setup), std::move(map), std::move(run));
        screen->set_canvas_width(width);
        for (int k = 0; k < 5000 && !screen->waiting() && !screen->ended(); ++k) {
            screen->tick();
        }
        REQUIRE(screen->waiting());
    }
    Played(const Played&) = delete;  // the run refers to `on`
    Played& operator=(const Played&) = delete;

    // A ship of the other side.
    [[nodiscard]] int foe() const {
        const auto& S = state->combat.ships;
        for (int i = 1; i < state->combat.count; ++i) {
            if (S.u8(i, sf::owner) != S.u8(state->current, sf::owner) && S.u8(i, sf::removed) == 0) {
                return i;
            }
        }
        return 0;
    }
    void send(ui::InputEvent::Type type, render::Point at, std::int32_t wheel = 0) const {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        e.wheel = wheel;
        screen->handle(e);
    }
};

}  // namespace

TEST_CASE("battle windows: Classic has none and finds cloaked ships as the original", "[ui][tactical][classic]") {
    CHECK_FALSE(ComfortFeatures::none().battle_hide_cloaked);
    const ComfortSettings stored;  // all on
    CHECK(stored.comforts.battle_numbers);
    CHECK_FALSE(effective_comfort_settings(stored, true).comforts.battle_numbers);
    CHECK_FALSE(effective_comfort_settings(stored, true).comforts.battle_hide_cloaked);

    for (const bool remake : {false, true}) {
        Played p(640);
        p.on.battle_hide_cloaked = remake;
        const int foe = p.foe();
        REQUIRE(foe > 0);
        auto& S = p.state->combat.ships;
        const auto cell = [&](int x, int y) -> std::int16_t& {
            return p.state->grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
        };
        // The enemy comes to the second cell of the view.
        const int x = p.state->view_x + 2, y = p.state->view_y + 2;
        S.w8(foe, sf::hull_class, 0);
        S.w8(foe, sf::grid_x, x);
        S.w8(foe, sf::grid_y, y);
        cell(x, y) = static_cast<std::int16_t>(foe);
        constexpr render::Point kAt{38, 38};
        constexpr int kFire = 12, kNothing = 2;
        S.w8(foe, sf::cloak_state, 0);
        CHECK(p.screen->pointer_cursor(kAt) == kFire);
        S.w8(foe, sf::cloak_state, 1);  // half cloaked: seen
        CHECK(p.screen->pointer_cursor(kAt) == kFire);
        S.w8(foe, sf::cloak_state, 4);
        CHECK(p.screen->pointer_cursor(kAt) == (remake ? kNothing : kFire));
        CHECK(ui::battle_ship_cloaked(*p.state, foe, p.screen->setup().viewer));
        CHECK_FALSE(ui::battle_ship_cloaked(*p.state, foe, S.u8(foe, sf::owner)));
    }
}

// In its own turn, too: no name, picture, speed or list, only that it is hidden (#1154).
TEST_CASE("battle windows: the panel tells nothing of a hidden ship that has its turn", "[ui][tactical]") {
    Played p(1280);
    sim::TacticalState& s = *p.state;
    auto& S = s.combat.ships;
    const int viewer = p.screen->setup().viewer;
    const int foe = p.foe();
    REQUIRE(foe > 0);
    S.w16(foe, sf::weapon(0, sf::w_id), 3);
    const auto told = [&] { return ui::tactical_panel(s, nullptr, classic().combat, nullptr, {}, foe, false, {}); };
    for (const int state : {0, 1}) {  // seen, half cloaked
        S.w8(foe, sf::cloak_state, state);
        ui::TacticalPanel panel = told();
        CHECK_FALSE(ui::hide_battle_turn(panel, s, foe, viewer, Language::english));
        CHECK(panel.left.ship == foe);
        CHECK_FALSE(panel.lines.empty());
        CHECK_FALSE(panel.systems.empty());
        CHECK(panel.instead.empty());
    }
    S.w8(foe, sf::cloak_state, 4);
    ui::TacticalPanel own = told();
    CHECK_FALSE(ui::hide_battle_turn(own, s, foe, S.u8(foe, sf::owner), Language::english));  // to its owner it is
    ui::TacticalPanel panel = told();
    CHECK(ui::hide_battle_turn(panel, s, foe, viewer, Language::german));
    CHECK(panel.left == ui::TacticalPanelShip{});
    CHECK(panel.lines.empty());
    CHECK(panel.systems.empty());
    CHECK(panel.instead == "Getarnt");
}

// The ship pointed at last stays in the target's tiles while the pointer is on the panel, but not when it hides.
TEST_CASE("battle windows: a ship that hides is not given away by the panel", "[ui][tactical][wide]") {
    for (const bool hide : {true, false}) {
        Played p(1280);
        p.on.battle_hide_cloaked = hide;
        const int foe = p.foe();
        REQUIRE(foe > 0);
        auto& S = p.state->combat.ships;
        const int x = p.screen->setup().view_x + 2, y = p.screen->setup().view_y + 2;
        S.w8(foe, sf::hull_class, 0);
        S.w8(foe, sf::grid_x, x);
        S.w8(foe, sf::grid_y, y);
        S.w8(foe, sf::cloak_state, 0);
        p.state->grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)] =
            static_cast<std::int16_t>(foe);
        p.send(ui::InputEvent::Type::mouse_move, {38, 38});
        CHECK(p.screen->target().ship == foe);
        p.send(ui::InputEvent::Type::mouse_move, {300, 420});
        CHECK(p.screen->target().ship == foe);
        S.w8(foe, sf::cloak_state, 4);
        CHECK(p.screen->target().ship == (hide ? -1 : foe));
    }
}

// #1124: the marines of a ship are read in the target's tiles while it is chosen for a boarding.
TEST_CASE("battle windows: BOARD and SCAN leave the target in its tiles", "[ui][tactical][wide]") {
    for (const std::int32_t width : {1280, 640}) {
        Played p(width);
        const int foe = p.foe();
        REQUIRE(foe > 0);
        auto& S = p.state->combat.ships;
        const int x = p.screen->setup().view_x + 2, y = p.screen->setup().view_y + 2;
        S.w8(foe, sf::hull_class, 0);
        S.w8(foe, sf::grid_x, x);
        S.w8(foe, sf::grid_y, y);
        S.w8(foe, sf::cloak_state, 0);
        for (int* mode : {&p.state->boarding, &p.state->scan}) {
            S.w8(foe, sf::cloak_state, 0);
            p.state->grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)] =
                static_cast<std::int16_t>(foe);
            *mode = 1;
            p.send(ui::InputEvent::Type::mouse_move, {38, 38});
            const bool tiles = width > 640;  // the original's panel shows nothing then
            CHECK(p.screen->target().ship == (tiles ? foe : -1));
            CHECK(p.screen->target().look_only == tiles);
            p.send(ui::InputEvent::Type::mouse_move, {300, 420});  // on the way to a tab of its tiles
            CHECK(p.screen->target().ship == (tiles ? foe : -1));
            // A ship that hides is told of neither under the pointer nor from before.
            S.w8(foe, sf::cloak_state, 4);
            CHECK(p.screen->target().ship == -1);
            p.send(ui::InputEvent::Type::mouse_move, {38, 38});
            CHECK(p.screen->target().ship == -1);
            CHECK_FALSE(p.screen->target().look_only);
            *mode = 0;
        }
    }
}

TEST_CASE("battle windows: numbers of the weapon lines", "[ui][tactical][wide]") {
    CHECK(ui::battle_range_text(12, 12) == "12");
    CHECK(ui::battle_range_text(900, 25999) == "900-25999");
    CHECK(ui::battle_range_text(900, 25999, true) == "900-25k");
    const Played p(1280);
    sim::TacticalState& s = *p.state;
    auto& S = s.combat.ships;
    const int cur = s.current, foe = p.foe();
    REQUIRE(foe > 0);
    const auto put = [&](int k, int weapon, int count, int arc, int ammo) {
        S.w16(cur, sf::weapon(k, sf::w_id), weapon);
        S.w8(cur, sf::weapon(k, sf::w_count), count);
        S.w8(cur, sf::weapon(k, sf::w_arc), arc);
        S.w16(cur, sf::weapon(k, sf::w_mods), 0);
        S.w16(cur, sf::weapon(k, sf::w_ammo), ammo);
        S.w8(cur, sf::weapon(k, sf::w_state), 1);
        S.w8(cur, sf::weapon(k, sf::w_shots), count);
        S.w8(cur, sf::weapon(k, sf::w_fired), 0);
    };
    for (int k = 0; k < 8; ++k) {
        put(k, 0, 0, 0, 0);
    }
    s.combat.ordnance.fill(100);
    put(0, 3, 4, 15, -1);   // a beam all round
    put(2, 3, 4, 0, -1);    // the same without an arc
    put(3, 17, 5, 15, 10);  // missiles
    put(4, 17, 5, 15, 0);   // without ammunition
    S.w8(foe, sf::grid_x, S.u8(cur, sf::grid_x) + 1);
    S.w8(foe, sf::grid_y, S.u8(cur, sf::grid_y));
    const sim::TacticalBattle battle(s, classic().combat, classic().tactical, {}, {});
    const auto n = ui::battle_numbers(s, battle, classic().combat, cur, {.ship = foe});
    REQUIRE(n.size() == 4);
    CHECK(n[0].row == 0);
    CHECK(n[0].chance.back() == '%');
    CHECK(n[1].row == 2);
    CHECK(n[1].chance == "-");
    CHECK(n[1].each == n[0].each);
    CHECK(n[2].chance == "-");
    const int dmax = classic().combat.weapon(17).dmax;
    CHECK(n[2].each == std::to_string(dmax));
    CHECK(n[2].volley == std::to_string(5 * dmax));
    CHECK(n[3].volley == "-");
    for (const auto& line : ui::battle_numbers(s, battle, classic().combat, cur, {})) {
        CHECK(line.chance == "-");  // nothing under the pointer
    }
    CHECK(ui::battle_numbers(s, battle, classic().combat, cur, {.ship = cur}).front().chance == "-");
}

TEST_CASE("battle windows: the ships that still have their turn", "[ui][tactical][wide]") {
    using ui::battle_list_entry;
    using ui::battle_list_scrolled;
    CHECK(battle_list_entry(8, 0, 0) == 0U);
    CHECK(battle_list_entry(8, 0, 7) == 7U);
    CHECK(battle_list_entry(3, 0, 3) == std::nullopt);
    CHECK(battle_list_entry(9, 0, 6) == 6U);
    CHECK(battle_list_entry(9, 0, 7) == std::nullopt);  // a line that says how many more
    CHECK(battle_list_entry(9, 1, 0) == std::nullopt);  // and one for those above (#1125)
    CHECK(battle_list_entry(9, 1, 1) == 2U);
    CHECK(battle_list_entry(9, 1, 7) == 8U);
    CHECK(battle_list_scrolled(20, 0, 5) == 5);
    CHECK(battle_list_scrolled(20, 5, 50) == 12);
    CHECK(battle_list_scrolled(20, 5, -9) == 0);
    CHECK(battle_list_scrolled(3, 7, 0) == 0);
    // Every entry is seen at some place of the wheel, and the list of another ship begins at the top.
    for (std::size_t entries = 1; entries <= 20; ++entries) {
        std::vector<bool> seen(entries, false);
        for (std::size_t first = 0; first <= battle_list_scrolled(entries, entries, 0); ++first) {
            for (std::size_t row = 0; row < ui::kBattleWindowRows; ++row) {
                if (const auto entry = battle_list_entry(entries, first, row)) {
                    seen.at(*entry) = true;
                }
            }
        }
        CHECK(std::ranges::count(seen, false) == 0);
    }
    ui::BattleListScroll scroll;
    scroll.turn(4, 20, 3);
    CHECK(scroll.at(4) == 3);
    CHECK(scroll.at(5) == 0);
    scroll.turn(5, 20, 1);
    CHECK(scroll.at(5) == 1);

    Played p(1280);
    sim::TacticalState& s = *p.state;
    auto& S = s.combat.ships;
    const int viewer = S.u8(s.current, sf::owner);
    const int foe = p.foe();
    REQUIRE(foe > 0);
    int mate = -1;
    for (int i = 1; i < s.combat.count; ++i) {
        mate = i != s.current && i != foe ? i : mate;
    }
    REQUIRE(mate > 0);
    S.w8(mate, sf::owner, viewer);
    S.w8(mate, sf::removed, 0);
    S.w8(mate, sf::departed, 0);
    s.turn_list.fill(-10);
    s.turn_list[0] = static_cast<std::int16_t>(s.current);
    s.turn_list[1] = -1;
    s.turn_list[2] = static_cast<std::int16_t>(foe);
    s.turn_list[3] = static_cast<std::int16_t>(mate);
    s.turn_ptr = 0;
    s.initiative = 0;
    S.w8(mate, sf::stasis_by, foe);  // frozen before its turn has come: the turn order passes it over (#1154)
    CHECK(ui::battle_ships_to_move(s, viewer).empty());
    S.w8(mate, sf::stasis_by, 0xFF);
    CHECK(ui::battle_ships_to_move(s, viewer) == std::vector<int>{mate});  // never one of the other side
    // A click on its line gives it the turn.
    const auto plan = ui::battle_tiles_for(1280, p.on);
    const auto* list = plan.find(true, BattleContent::initiative);
    REQUIRE(list != nullptr);
    const auto tabs = ui::battle_tabs(*list, list->tabs.front(), Language::english);
    REQUIRE(tabs.back().what == BattleContent::initiative);
    p.send(ui::InputEvent::Type::mouse_down, {tabs.back().from + 3, 367});
    p.send(ui::InputEvent::Type::mouse_wheel, {list->from + 20, 400}, -1);  // nothing to scroll
    p.send(ui::InputEvent::Type::mouse_down, {list->from + 20, 395});       // the empty second line
    CHECK(s.current != mate);
    // With ship initiative the order is fixed: a notice says so, and no order is given (#1154).
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {list->from + 20, 384};
    s.initiative = 1;
    const ui::Transition told = p.screen->handle(click);
    REQUIRE(told.next);
    CHECK(told.next->name() == "notice-box");
    CHECK(s.current != mate);
    click.pos.y = 395;  // the empty second line says nothing
    CHECK_FALSE(p.screen->handle(click).next);
    s.initiative = 0;
    p.send(ui::InputEvent::Type::mouse_down, {list->from + 20, 384});
    CHECK(s.current == mate);
}

// #1126: the wheel over SPECIALS, seen by the help of its lines: every device has the one of its technology.
TEST_CASE("battle windows: a long list of special systems is scrolled", "[ui][tactical][wide]") {
    ui::BattleOpenTabs tabs;
    const auto plan = ui::plan_battle_tiles(1720, {}, true);
    const BattleTilePlace* tile = plan.find(true, BattleContent::specials);
    REQUIRE(tile != nullptr);
    REQUIRE(tile->tabs.front() == BattleContent::specials);
    std::vector<std::int16_t> technologies;
    for (std::int16_t k = 0; k < 18; ++k) {
        technologies.push_back(static_cast<std::int16_t>(700 + k));
    }
    const auto record = [&](std::size_t first, int row) {
        ui::ScreenHelp help;
        ui::add_battle_tiles_help(help, plan, tabs, {}, technologies, 0, first);
        return help.record_at({tile->from + 20, ui::kTacticalRowY + ui::kTacticalRowH * row + 2});
    };
    const auto of_list = record(0, 7);  // "+11 more": the help of the list
    CHECK(record(0, 0) == 700U);
    CHECK(record(0, 6) == 706U);
    CHECK(record(4, 0) == of_list);  // "+5 above"
    CHECK(record(4, 1) == 705U);
    CHECK(record(4, 7) == of_list);
    CHECK(record(99, 7) == 717U);  // the end

    // In the battle: the wheel over the tile, and the next ship's list begins at the top.
    Played p(1720);
    auto& S = p.state->combat.ships;
    for (int k = 0; k < 5; ++k) {
        S.w8(p.state->current, sf::specials + k, k < 4 ? 0x0F : 0);
    }
    const ui::ScreenHelp before = p.screen->help();
    p.send(ui::InputEvent::Type::mouse_wheel, {tile->from + 20, 400}, -3);
    ui::Surface surface;
    surface.set_width(1720);
    p.screen->draw(surface);
    const auto areas = [](const ui::ScreenHelp& help) { return help.areas.size(); };
    CHECK(areas(p.screen->help()) + 1 == areas(before));  // one line more tells how many are not seen
    p.send(ui::InputEvent::Type::mouse_wheel, {tile->from + 20, 400}, 50);
    CHECK(areas(p.screen->help()) == areas(before));
}

// Every hit on a planet loses the same points, from wherever it comes: one number, no points that are left (#1154).
TEST_CASE("battle windows: a planet's shield is the number the rules take off a hit", "[ui][tactical][wide]") {
    Played p(1280);
    sim::TacticalState& s = *p.state;
    sim::CombatState& c = s.combat;
    auto& S = c.ships;
    constexpr int kShieldBuilding = 0x17, kGroundBeams = 0x136 + 0x1B;
    c.colony_tab = sim::RecordTable(0x169, 1);
    c.colony_slot = 0;
    const auto shields = [&] {
        const auto rows = ui::battle_system_rows(s, nullptr, classic().combat, nullptr, 0, Language::english);
        REQUIRE_FALSE(rows.empty());
        CHECK(rows.front().label == "Shields");
        return rows.front().value;
    };
    S.w8(0, sf::shield_type, kShieldBuilding);
    S.w16(0, sf::shield_max, 20);
    S.w16(0, sf::shield_facing, 25);  // over the defences: the owner's ship shield as well
    for (int k = 1; k < 4; ++k) {
        S.w16(0, sf::shield_facing + 2 * k, 20);
    }
    c.colony_tab.w8(0, kGroundBeams, 1);
    CHECK(shields() == "25");
    c.colony_tab.w8(0, kGroundBeams, 0);
    CHECK(shields() == "20");
    // The shield building falls: the original takes it off the first two words only.
    S.w8(0, sf::shield_type, 0);
    S.w16(0, sf::shield_facing, 5);
    S.w16(0, sf::shield_facing + 2, 0);
    CHECK(shields() == "None");
    c.colony_tab.w8(0, kGroundBeams, 1);
    CHECK(shields() == "5");
    // No shield building at all, but defences under the owner's ship shield.
    S.w16(0, sf::shield_max, 0);
    CHECK(shields() == "5");
}

TEST_CASE("battle windows: clicks on the tabs, the weapons and the picture of the own ship", "[ui][tactical][wide]") {
    Played p(1280);
    const auto plan = ui::battle_tiles_for(1280, p.on);
    const BattleTilePlace* weapons = plan.find(true, BattleContent::weapons);
    REQUIRE(weapons != nullptr);
    REQUIRE(weapons->numbers);
    auto& S = p.state->combat.ships;
    int slot = 0;
    while (slot < 8 && S.i16(p.state->current, sf::weapon(slot, sf::w_id)) == 0) {
        ++slot;
    }
    REQUIRE(slot < 8);
    // Every click on a weapon takes the next of its three states.
    int before = 0;
    const auto switched = [&](render::Point at) {
        before = S.i8(p.state->current, sf::weapon(slot, sf::w_state));
        p.send(ui::InputEvent::Type::mouse_down, at);
        return S.i8(p.state->current, sf::weapon(slot, sf::w_state)) != before;
    };
    const render::Point line{weapons->to - 20, 384 + 11 * slot};
    CHECK(switched(line));                          // on its numbers
    CHECK(switched({weapons->from + 30, line.y}));  // on its name
    // With another tab open the same place switches nothing, and the tab brings the weapons back.
    const auto tab = [&](BattleContent open, BattleContent what) {
        const auto tabs = ui::battle_tabs(*weapons, open, Language::english);
        const auto at = std::ranges::find(tabs, what, &ui::BattleTab::what);
        REQUIRE(at != tabs.end());
        return switched({at->from + 3, 367});
    };
    CHECK_FALSE(tab(BattleContent::weapons, BattleContent::initiative));
    CHECK_FALSE(switched({line.x, 384 + 11 * 7}));
    CHECK_FALSE(tab(BattleContent::initiative, BattleContent::weapons));
    CHECK(switched(line));
    CHECK_FALSE(p.screen->listed_specials());
    // The picture of the own ship brings it to the middle, as in the original.
    p.send(ui::InputEvent::Type::mouse_down, {plan.tiles.front().from + 40, 420});
    CHECK(p.screen->waiting());
    // Help: the tiles have the texts of the original's parts, buttons and small map theirs.
    const ui::ScreenHelp help = p.screen->help();
    CHECK(help.record_at({weapons->from + 30, 365}).has_value());
    CHECK(help.record_at({plan.map + 40, 420}).has_value());
    CHECK(help.record_at({plan.buttons + 20, 370}).has_value());
    CHECK_FALSE(help.record_at({plan.buttons - 4, 420}).has_value());
    // With the tiles switched off the panel has the original's tabs again.
    p.on.battle_tiles = false;
    p.send(ui::InputEvent::Type::mouse_down, {220, 367});
    CHECK(p.screen->listed_specials());
}

// #1019, #1020: what is cut is the name, never the number behind it.
TEST_CASE("battle windows: a line that is too long keeps its number (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts.has_value());
    render::TextStyle style;
    style.font = 1;
    style.hspace = 1;
    const auto cut = [&](std::string_view text, std::int32_t room) {
        const std::string out = ui::shortened_line(**fonts, style, text, room);
        CHECK(render::text_width(**fonts, style, out) <= std::max(room, render::text_width(**fonts, style, "...")));
        return out;
    };
    CHECK(cut("Long name of a thing x1200", 400) == "Long name of a thing x1200");
    CHECK(cut("Long name of a thing x1200", 100).ends_with("... x1200"));
    CHECK(cut("Long name of a thing (360) x12", 100).ends_with("... (360) x12"));
    CHECK(cut("Long name of a thing (360)", 90).ends_with("... (360)"));
    CHECK(cut("Long name of a thing 5/12", 90).ends_with("... 5/12"));  // fighters aboard (#1152)
    CHECK(cut("WWWWWWWWWWWWWWW", 80).ends_with("W..."));
}

TEST_CASE("battle windows: the picture tells the speed only of what can move", "[ui][tactical][wide]") {
    const Played p(1280);
    auto& S = p.state->combat.ships;
    const int ship = p.state->current;
    ui::TacticalTexts texts;
    texts.messages = {{ui::tm::max_speed, "most"}, {ui::tm::remaining_speed, "left"}};
    const auto shown = [&](int left, int most) {
        S.w16(ship, sf::moves_left, left);
        S.w16(ship, sf::speed, most);
        return ui::battle_speed_text(
            ui::tactical_panel(*p.state, nullptr, classic().combat, nullptr, texts, p.state->current, false, {}),
            texts);
    };
    CHECK(shown(7, 12) == "7/12");
    CHECK(shown(0, 12) == "0/12");
    CHECK(shown(0, 0).empty());  // the original's red word stands there
    p.state->current = 0;
    CHECK(shown(7, 12).empty());  // a planet
}

TEST_CASE("battle windows: 640 columns are drawn the same with and without the switches", "[ui][tactical]") {
    const Played with(640), without(640, false);
    ui::Surface a, b;
    with.screen->draw(a);
    without.screen->draw(b);
    CHECK(std::ranges::equal(a.pixels().pixels(), b.pixels().pixels()));
}

// Every label with its largest value has room in the narrowest window that shows it, in both languages.
TEST_CASE("battle windows: the texts have room in English and German (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts.has_value());
    render::TextStyle style;
    style.font = 1;
    style.hspace = 1;
    const Played p(1280);
    auto& S = p.state->combat.ships;
    const int foe = p.foe();
    REQUIRE(foe > 0);
    for (const int ship : {0, foe}) {
        S.w16(ship, sf::beam_attack, -250);
        S.w16(ship, sf::beam_defence, -250);
        S.w16(ship, sf::missile_defence, 250);
        S.w16(ship, sf::structure_max, 20000);
        S.w16(ship, sf::armour, 20000);
        S.w16(ship, sf::shield_max, 1000);
        S.w8(ship, sf::marines, 200);
    }
    const sim::TacticalBattle battle(*p.state, classic().combat, classic().tactical, {}, {});
    for (const Language language : {Language::english, Language::german}) {
        for (const int ship : {0, foe}) {
            auto rows = ui::battle_system_rows(*p.state, &battle, classic().combat, nullptr, ship, language);
            std::ranges::copy(ui::battle_crew_rows(*p.state, ship, language), std::back_inserter(rows));
            for (const auto& r : rows) {
                INFO(r.brief_label << " " << r.brief_value);
                const auto width = [&](const std::string& t) {
                    return render::text_width(**fonts, style, render::utf8_to_font_text(t));
                };
                CHECK(width(r.brief_label) + width(r.brief_value) <= 101 - 18);
                CHECK(width(r.label) + width(r.value) <= 146 - 18);
            }
        }
    }
    // The original's weapon list cuts nothing: the fighters aboard have room behind the names in the data (#1152).
    const auto panel = ui::load_tactical_panel_art(assets);
    REQUIRE(panel.has_value());
    constexpr std::int32_t kNameFrom = 0x83;
    constexpr std::size_t kFirstFighter = 0x1C, kLastFighter = 0x1F;
    for (std::size_t weapon = kFirstFighter; weapon <= kLastFighter; ++weapon) {
        const std::string line = (*panel)->texts.name(ui::kDesignNameWeaponPlural + weapon) + " 100/120";
        CAPTURE(weapon, render::text_width(**fonts, style, line));
        CHECK(kNameFrom + render::text_width(**fonts, style, line) <= ui::kTacticalList.x2);
    }
}

// Fighters on their way home to a hidden ship of the enemy do not tell its name (#1635).
TEST_CASE("battle windows: fighters that fly home do not name a hidden carrier", "[ui][tactical]") {
    Played p(1280);
    sim::TacticalState& s = *p.state;
    auto& S = s.combat.ships;
    auto& K = s.combat.stacks;
    const int viewer = p.screen->setup().viewer;
    const int foe = p.foe();
    REQUIRE(foe > 0);
    constexpr int kGroup = 5;
    S.w8(foe, 0, 'Q');
    S.w8(foe, 1, 0);
    K.w16(kGroup, sim::mf::weapon, 30);
    K.w16(kGroup, sim::mf::count, 2);
    K.w16(kGroup, sim::mf::owner, S.u8(foe, sf::owner));
    K.w16(kGroup, sim::mf::ship, foe);
    K.w16(kGroup, sim::mf::target, foe);
    const auto title = [&](int looks, Language language, int shown) {
        ui::TacticalPanel panel =
            ui::tactical_panel(s, nullptr, classic().combat, nullptr, {}, shown, false, {.stack = kGroup});
        const bool hidden = ui::hide_battle_turn(panel, s, shown, looks, language);
        CHECK(hidden == (shown == foe && ui::battle_ship_cloaked(s, foe, looks)));
        return panel.stack.title;
    };
    const auto tells = [](const std::string& t) { return t.find('Q') != std::string::npos; };
    S.w8(foe, sf::cloak_state, 0);
    CHECK(tells(title(viewer, Language::english, s.current)));
    S.w8(foe, sf::cloak_state, 4);
    CHECK(title(viewer, Language::english, s.current) == "Cloaked");
    CHECK(title(viewer, Language::german, s.current) == "Getarnt");
    CHECK(title(viewer, Language::german, foe) == "Getarnt");                 // in its own turn, too
    CHECK(tells(title(S.u8(foe, sf::owner), Language::english, s.current)));  // its owner knows
    // On the way to another group of the same number there is nothing to hide.
    K.w8(kGroup, sim::mf::target_is_stack, 1);
    CHECK(title(viewer, Language::english, s.current) != "Cloaked");
}

// SCAN and BOARD are for ships, also below missiles (#1628).
TEST_CASE("battle windows: with SCAN or BOARD lit a click means the ship below the missiles", "[ui][tactical]") {
    using Kind = sim::TacticalOrder::Kind;
    for (const std::string& id : {std::string{}, std::string{"fix.combat.modes_hold_fire"}}) {
        for (const Kind mode : {Kind::scan_mode, Kind::board_mode, Kind::look}) {
            CAPTURE(id, mode);
            const bool lit = mode != Kind::look;
            Played p(640, true, {id});
            sim::TacticalState& s = *p.state;
            auto& S = s.combat.ships;
            auto& K = s.combat.stacks;
            const int foe = p.foe();
            REQUIRE(foe > 0);
            (void)p.screen->order({mode, 20, 20});
            REQUIRE(s.scan + s.boarding == (lit ? 1 : 0));
            const int x = s.view_x + 2, y = s.view_y + 2;
            S.w8(foe, sf::hull_class, 0);
            S.w8(foe, sf::cloak_state, 0);
            S.w8(foe, sf::grid_x, x);
            S.w8(foe, sf::grid_y, y);
            K.w16(3, sim::mf::weapon, 14);
            K.w16(3, sim::mf::count, 2);
            K.w16(3, sim::mf::owner, S.u8(foe, sf::owner));
            K.w16(3, sim::mf::ship, foe);
            K.w16(3, sim::mf::target, s.current);
            K.w16(3, sim::mf::x, x * 20 + 10);
            K.w16(3, sim::mf::y, y * 20 + 10);
            s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)] =
                static_cast<std::int16_t>(foe);
            constexpr render::Point kAt{38, 38};
            constexpr int kScanShip = 13, kBoardShip = 3, kFire = 12;
            const bool ship = !id.empty() && lit;
            const int cursor = p.screen->pointer_cursor(kAt);
            CHECK((cursor == (mode == Kind::scan_mode ? kScanShip : kBoardShip)) == ship);
            CHECK((cursor == kFire) == !lit);
            p.send(ui::InputEvent::Type::mouse_down, kAt);
            const bool fired = std::ranges::any_of(p.screen->run()->moves->list, [](const sim::TacticalMove& m) {
                return m.kind == sim::TacticalMove::Kind::order && m.order.kind == Kind::fire_stack;
            });
            CHECK(fired == !ship);
        }
    }
}

// The original's panel has a black line along its top and black corners outside of its frame, painted in its picture.
TEST_CASE("battle panel: in the Remake the battlefield goes on behind its outer edge, Classic keeps it black (#2616)",
          "[ui][tactical][wide][classic]") {
    constexpr std::uint8_t kSky = 77, kMetal = 50;
    constexpr std::array<std::int32_t, 6> kCorner{9, 5, 3,
                                                  2, 2, 1};  // black columns of the first rows, as the original's
    const auto raw = [](render::Size size, const std::function<std::uint8_t(render::Point)>& colour) {
        auto s = std::make_shared<render::Sprite>();
        s->size = size;
        s->coding = render::Sprite::Coding::raw;
        for (std::int32_t y = 0; y < size.h; ++y) {
            for (std::int32_t x = 0; x < size.w; ++x) {
                s->bytes.push_back(colour({x, y}));
            }
        }
        return s;
    };
    auto art = std::make_shared<ui::TacticalArt>();
    art->layers[0] = raw({640, 480}, [](render::Point) { return kSky; });
    art->panel = raw({640, 129}, [&](render::Point p) {
        const std::int32_t side = std::min(p.x, 639 - p.x);
        const bool notch = p.y == 0 && p.x >= 300 && p.x < 340;  // there the frame reaches up to the battlefield
        const std::int32_t black = kCorner.at(static_cast<std::size_t>(std::min(p.y, 5)));
        return side < black || (p.y == 0 && !notch) ? std::uint8_t{1} : kMetal;
    });
    for (const bool tiles : {false, true}) {
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1138, 480},
                                          render::Size{1280, 540}, render::Size{1138, 495}}) {
            CAPTURE(tiles, canvas.w, canvas.h);
            Played p(canvas.w, true, {}, art);
            p.on.battle_tiles = tiles;
            p.screen->set_canvas(canvas);
            const auto drawn = [&](bool remake) {
                p.screen->set_remake_input(remake);
                ui::Surface s;
                s.set_size(canvas);
                p.screen->draw(s);
                return s;
            };
            const ui::Surface classic = drawn(false);
            const std::int32_t top = ui::tactical_map_height(canvas.h);
            const std::int32_t last = canvas.w - 1;
            const auto at = [](const ui::Surface& s, std::int32_t x, std::int32_t y) { return s.pixels().at({x, y}); };
            CHECK(at(classic, 100, top) <= 1);
            CHECK(p.screen->pointer_cursor({100, top}) == ui::kPointerNormal);
            const ui::Surface remake = drawn(true);
            // Nothing else is another one: only what was black at the outer edge, and there the battlefield is.
            int other = 0;
            int filled = 0;
            for (std::int32_t y = 0; y < canvas.h; ++y) {
                for (std::int32_t x = 0; x < canvas.w; ++x) {
                    if (at(remake, x, y) != at(classic, x, y)) {
                        const bool edge = y >= top && y < top + ui::kPanelEdgeRows && at(classic, x, y) <= 1;
                        other += edge ? 0 : 1;
                        filled += edge && at(remake, x, y) == kSky ? 1 : 0;
                    }
                }
            }
            CHECK(other == 0);
            // The whole line but the notch, and both corners.
            CHECK(filled > canvas.w - 100);
            for (std::int32_t k = 0; k < ui::kPanelEdgeRows; ++k) {
                CAPTURE(k);
                const std::int32_t black = kCorner.at(static_cast<std::size_t>(k));
                for (const std::int32_t x : {0, black - 1, last, last - black + 1}) {
                    CHECK(at(remake, x, top + k) == kSky);
                }
                if (k > 0) {
                    CHECK(at(remake, black, top + k) == kMetal);
                    CHECK(at(remake, last - black, top + k) == kMetal);
                }
            }
            // The pointer over it is the one over the battlefield, on the frame it is the plain one.
            CHECK(p.screen->pointer_cursor({0, top + 4}) == p.screen->pointer_cursor({0, top - 1}));
            CHECK(p.screen->pointer_cursor({0, top + 4}) != ui::kPointerNormal);
            CHECK(p.screen->pointer_cursor({20, top + 4}) == ui::kPointerNormal);
        }
    }
}
