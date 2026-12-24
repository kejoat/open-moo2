// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of the battle's panel on a wide canvas (#468) and the cloaked ships the Remake hides (#470).
#include "openmoo2/ui/battle_windows.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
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
#include "openmoo2/ui/settings_rows.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using ui::BattleWindow;
using ui::BattleWindowPlaces;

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

    explicit Played(std::int32_t width, bool with_switches = true) {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &classic().combat;
        run->rules = &classic().tactical;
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
        screen =
            std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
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

std::vector<BattleWindow> shown(std::int32_t width, const ComfortFeatures& on) {
    std::vector<BattleWindow> out;
    for (const auto& p : BattleWindowPlaces::for_width(width, on).windows) {
        out.push_back(p.what);
    }
    return out;
}

}  // namespace

TEST_CASE("battle windows: which ones fit, the most important first", "[ui][tactical][wide]") {
    using W = BattleWindow;
    const ComfortFeatures all;
    CHECK(shown(640, all).empty());
    CHECK(shown(704, all).empty());
    CHECK(shown(854, all) == std::vector{W::numbers, W::target_systems});
    CHECK(shown(960, all) == std::vector{W::numbers, W::target_systems});
    CHECK(shown(1066, all) == std::vector{W::numbers, W::target_systems, W::target_crew});
    CHECK(shown(1280, all) == std::vector{W::numbers, W::specials, W::target_systems, W::target_weapons});
    ComfortFeatures some = all;
    some.battle_target_weapons = false;
    some.battle_target_crew = false;
    CHECK(shown(1280, some) == std::vector{W::numbers, W::specials, W::target_systems, W::target_portrait});
    some = all;
    some.battle_numbers = false;
    CHECK(shown(1280, some).front() == W::specials);
    CHECK(shown(960, some).front() == W::specials);
    some.battle_specials = false;
    some.battle_crew = false;
    CHECK(shown(960, some).front() == W::ships_to_move);
}

// #891: a window the player switches on is seen, whatever else is on.
TEST_CASE("battle windows: the one switched on last gets room first", "[ui][tactical][wide]") {
    using W = BattleWindow;
    for (const std::int32_t width : {854, 960, 1066, 1280}) {
        for (std::size_t k = 0; k < kBattleWindows.size(); ++k) {
            const auto what = static_cast<W>(k);
            const bool too_narrow = width == 854 && (what == W::specials || what == W::target_weapons);
            ComfortSettings s;
            const std::string key = "battle_" + std::string{kBattleWindows[k].word};
            const auto row = std::ranges::find(ui::settings_rows(), key, &ui::SettingRow::key);
            REQUIRE(row != ui::settings_rows().end());
            row->set(s, 0);
            CHECK(std::ranges::count(shown(width, s.comforts), what) == 0);
            row->set(s, 1);
            INFO(key << " at " << width);
            CHECK(std::ranges::count(shown(width, s.comforts), what) == (too_narrow ? 0 : 1));
            CHECK(ui::battle_window_note(key, width, s.comforts).has_value() == too_narrow);
            // Every other window that is on is seen, or the settings say that it is not.
            for (std::size_t other = 0; other < kBattleWindows.size(); ++other) {
                const bool seen = std::ranges::count(shown(width, s.comforts), static_cast<W>(other)) == 1;
                const auto note =
                    ui::battle_window_note("battle_" + std::string{kBattleWindows[other].word}, width, s.comforts);
                CHECK(note.has_value() != seen);
            }
            // "Defaults" brings the program's own order back.
            REQUIRE(row->reset.has_value());
            (*row->reset)(s);
            CHECK(s == ComfortSettings{});
        }
    }
    ComfortFeatures f;
    switch_battle_window(f, 2, true);  // it is on already: nothing moves
    CHECK(f.battle_window_order == kBattleWindowOrder);
    f.battle_crew = false;
    switch_battle_window(f, 2, true);
    CHECK(f.battle_window_order == BattleWindowOrder{2, 0, 1, 3, 4, 5, 6});
    CHECK(shown(854, f) == std::vector{W::crew, W::target_systems});
    CHECK(shown(1280, f) == std::vector{W::numbers, W::crew, W::target_systems, W::target_weapons});
    CHECK_FALSE(ui::battle_window_note("quick_save", 640, f).has_value());
    ComfortSettings stored;
    stored.comforts = f;
    CHECK(effective_comfort_settings(stored, true).comforts == ComfortFeatures::none());
}

TEST_CASE("battle windows: every set of switches keeps clear of the panel's parts and of each other",
          "[ui][tactical][wide]") {
    constexpr std::array kSwitches{&ComfortFeatures::battle_numbers,        &ComfortFeatures::battle_specials,
                                   &ComfortFeatures::battle_crew,           &ComfortFeatures::battle_ships_to_move,
                                   &ComfortFeatures::battle_target_systems, &ComfortFeatures::battle_target_weapons,
                                   &ComfortFeatures::battle_target_crew};
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        const auto panel = ui::TacticalPanelPlaces::for_width(width);
        for (unsigned set = 0; set < 1U << kSwitches.size(); ++set) {
            ComfortFeatures on;
            for (std::size_t k = 0; k < kSwitches.size(); ++k) {
                on.*kSwitches[k] = ((set >> k) & 1U) != 0;
            }
            // Another order for every set: the windows never stand in each other's way, whoever comes first.
            const std::size_t first = (set + static_cast<unsigned>(width) / 2) % kBattleWindowCount;
            std::ranges::rotate(on.battle_window_order,
                                on.battle_window_order.begin() + static_cast<std::ptrdiff_t>(first));
            const auto places = BattleWindowPlaces::for_width(width, on);
            bool good = true;
            std::vector<int> taken(static_cast<std::size_t>(width), 0);
            for (const auto& p : places.windows) {
                for (std::int32_t x = p.from; x < p.to; ++x) {
                    const auto under = panel.on_panel({x, 400});
                    // Only plain metal, and the right edge of the weapon list that the numbers go on from.
                    const bool edge = under && p.what == BattleWindow::numbers && under->x >= 263;
                    const bool plain = !under || (under->x >= 268 && under->x < 271);
                    good = good && ++taken[static_cast<std::size_t>(x)] == 1 && (plain || (edge && under->x < 271));
                }
            }
            if (!good) {
                FAIL("width " << width << " switches " << set);
            }
        }
    }
    SUCCEED();
}

TEST_CASE("battle windows: Classic has none and finds cloaked ships as the original", "[ui][tactical][classic]") {
    CHECK(shown(1280, ComfortFeatures::none()).empty());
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
    const sim::TacticalBattle battle(s, classic().combat, classic().tactical);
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
    using ui::battle_waiting_lines;
    using ui::battle_waiting_scrolled;
    CHECK(battle_waiting_lines(8, 0) == 8);
    CHECK(battle_waiting_lines(9, 0) == 7);  // and a line that says how many more
    CHECK(battle_waiting_lines(9, 1) == 8);
    CHECK(battle_waiting_scrolled(20, 0, 5) == 5);
    CHECK(battle_waiting_scrolled(20, 5, 50) == 12);
    CHECK(battle_waiting_scrolled(20, 5, -9) == 0);
    CHECK(battle_waiting_scrolled(3, 7, 0) == 0);

    Played p(1280);
    p.on.battle_numbers = false;
    p.on.battle_specials = false;
    p.on.battle_crew = false;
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
    CHECK(ui::battle_ships_to_move(s, viewer) == std::vector<int>{mate});  // never one of the other side
    // A click on its line gives it the turn.
    const auto places = BattleWindowPlaces::for_width(1280, p.on);
    const auto* list = places.find(BattleWindow::ships_to_move);
    REQUIRE(list != nullptr);
    p.send(ui::InputEvent::Type::mouse_wheel, {list->from + 20, 400}, -1);  // nothing to scroll
    p.send(ui::InputEvent::Type::mouse_down, {list->from + 20, 395});       // the empty second line
    CHECK(s.current != mate);
    p.send(ui::InputEvent::Type::mouse_down, {list->from + 20, 384});
    CHECK(s.current == mate);
}

TEST_CASE("battle windows: clicks beside the weapons and the list without tabs", "[ui][tactical][wide]") {
    Played p(1280);
    const auto places = BattleWindowPlaces::for_width(1280, p.on);
    const auto* numbers = places.find(BattleWindow::numbers);
    REQUIRE(numbers != nullptr);
    auto& S = p.state->combat.ships;
    int slot = 0;
    while (slot < 8 && S.i16(p.state->current, sf::weapon(slot, sf::w_id)) == 0) {
        ++slot;
    }
    REQUIRE(slot < 8);
    const int before = S.i8(p.state->current, sf::weapon(slot, sf::w_state));
    p.send(ui::InputEvent::Type::mouse_down, {numbers->to - 20, 384 + 11 * slot});
    CHECK(S.i8(p.state->current, sf::weapon(slot, sf::w_state)) != before);
    // The special systems have their own window: the tab changes nothing until the window is off.
    p.send(ui::InputEvent::Type::mouse_down, {220, 367});
    CHECK_FALSE(p.screen->listed_specials());
    p.on.battle_specials = false;
    p.send(ui::InputEvent::Type::mouse_down, {220, 367});
    CHECK(p.screen->listed_specials());
    // Help: the added windows have the texts of the lists.
    p.on.battle_specials = true;
    const auto* specials = places.find(BattleWindow::specials);
    REQUIRE(specials != nullptr);
    CHECK(p.screen->help().record_at({specials->from + 30, 365}).has_value());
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
    const sim::TacticalBattle battle(*p.state, classic().combat, classic().tactical);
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
}
