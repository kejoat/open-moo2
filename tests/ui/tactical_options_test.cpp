// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The options panel of the tactical screen (issue #252 part 3). Hypothesis until captures of the original exist: the
// places and the order of the drawing are read from the original's code; these tests pin the switches' behaviour.
#include "openmoo2/ui/tactical_options.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string_view>
#include <utility>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;

namespace {

// The rule groups of a battle.
struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// The tactical screen with a person playing one side.
std::unique_ptr<ui::TacticalScreen> human_screen(std::shared_ptr<const ui::TacticalPanelArt> panel = nullptr,
                                                 const ComfortFeatures* comforts = nullptr) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->pictures = file->pictures;
    run->panel = std::move(panel);
    run->comforts = comforts;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    sim::CombatState& c = run->state.combat;
    for (int p = 0; p < c.players.count(); ++p) {
        c.players.w8(p, sim::pf::control, p == c.attacker_player ? 0x64 : 1);
    }
    run->state.auto_attacker = 0;
    run->state.auto_defender = 0;
    run->animations = false;
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    auto screen =
        std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    for (int k = 0; k < 5000 && !screen->waiting() && !screen->ended(); ++k) {
        screen->tick();
    }
    REQUIRE(screen->waiting());
    return screen;
}

// A left click, a lamp's row in the options panel and opening that panel.
void click(ui::TacticalScreen& screen, render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    e.button = ui::MouseButton::left;
    screen.handle(e);
}

render::Point lamp_row(ui::TacticalSwitch which) {
    const auto& rows = ui::kLampZoneY[static_cast<std::size_t>(which)];
    return {ui::kLampZoneX1 + 10, (rows[0] + rows[1]) / 2};
}

void open_panel(ui::TacticalScreen& screen) {
    const render::ClipRect& r = ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
    click(screen, {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2});
    for (int k = 0; k < 40; ++k) {
        screen.tick();
    }
}

}  // namespace

TEST_CASE("tactical options: the panel slides 7 pixels a page between the two rows", "[ui][tactical]") {
    ui::TacticalOptionsPanel panel;
    CHECK_FALSE(panel.shown());
    panel.open();
    int pages = 0;
    while (panel.sliding()) {
        panel.step();
        ++pages;
        CHECK(panel.y() >= ui::kOptionsOpenY);
    }
    CHECK(pages == (ui::kOptionsClosedY - ui::kOptionsOpenY + ui::kOptionsStep - 1) / ui::kOptionsStep);
    CHECK(panel.y() == ui::kOptionsOpenY);
    CHECK(panel.is_open());
    panel.close();
    CHECK_FALSE(panel.is_open());
    while (panel.sliding()) {
        panel.step();
    }
    CHECK_FALSE(panel.shown());
}

TEST_CASE("tactical options: only the open panel takes clicks, on five lamps and two buttons", "[ui][tactical]") {
    using What = ui::TacticalOptionsHit::What;
    ui::TacticalOptionsPanel panel;
    CHECK(panel.hit(lamp_row(ui::TacticalSwitch::grid)).what == What::nothing);
    panel.open();
    CHECK(panel.hit(lamp_row(ui::TacticalSwitch::grid)).what == What::nothing);  // still sliding
    while (panel.sliding()) {
        panel.step();
    }
    for (std::size_t k = 0; k < ui::kTacticalSwitchCount; ++k) {
        const auto which = static_cast<ui::TacticalSwitch>(k);
        const ui::TacticalOptionsHit hit = panel.hit(lamp_row(which));
        CHECK(hit.what == What::flip);
        CHECK(hit.which == which);
    }
    CHECK(panel.hit(ui::kOptionsInfoAt).what == What::info);
    CHECK(panel.hit(ui::kOptionsDestructAt).what == What::self_destruct);
    CHECK(panel.hit({0, 0}).what == What::nothing);
}

TEST_CASE("tactical options: the lamps flip the switches the battle and the screen use", "[ui][tactical]") {
    auto screen = human_screen();
    const sim::TacticalState& s = screen->run()->state;
    const int speed = s.super_fast, warning = s.impact_test, shields = s.saved_cc;
    CHECK_FALSE(screen->options().shown());
    open_panel(*screen);
    REQUIRE(screen->options().is_open());

    click(*screen, lamp_row(ui::TacticalSwitch::speed));
    CHECK(s.super_fast == 1 - speed);
    click(*screen, lamp_row(ui::TacticalSwitch::missile_warning));
    CHECK(s.impact_test == 1 - warning);
    click(*screen, lamp_row(ui::TacticalSwitch::shields));
    CHECK(s.saved_cc == 1 - shields);
    click(*screen, lamp_row(ui::TacticalSwitch::speed));
    CHECK(s.super_fast == speed);

    CHECK_FALSE(screen->setup().grid_lines);
    click(*screen, lamp_row(ui::TacticalSwitch::grid));
    CHECK(screen->setup().grid_lines);
    click(*screen, lamp_row(ui::TacticalSwitch::grid));
    CHECK_FALSE(screen->setup().grid_lines);
}

TEST_CASE("tactical options: the speed has a third place in the Remake, two in Classic (#2427)", "[ui][tactical]") {
    using ui::TacticalSwitch;
    auto screen = human_screen();
    const sim::TacticalState& s = screen->run()->state;
    REQUIRE(s.super_fast == 0);
    open_panel(*screen);
    const render::Point lamp = lamp_row(TacticalSwitch::speed);
    // Without the third place (Classic): on, off, and nothing is explained.
    for (const int on : {1, 0}) {
        click(*screen, lamp);
        CHECK(s.super_fast == on);
        CHECK_FALSE(screen->options().switches.half_speed);
        CHECK(screen->tooltip(lamp).empty());
    }
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = s;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    run->three_paces = true;
    run->half_pace = true;  // as the player's settings say
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    ui::TacticalScreen remake(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    for (int k = 0; k < 20000 && !remake.waiting() && !remake.ended(); ++k) {
        remake.tick();
    }
    REQUIRE(remake.waiting());
    CHECK(remake.options().switches.half_speed);
    open_panel(remake);
    const auto stands = [&](int fast, bool half, std::string_view word) {
        CHECK(remake.run()->state.super_fast == fast);
        CHECK(remake.run()->half_pace == half);
        CHECK(remake.options().switches[TacticalSwitch::speed] == (fast == 1));
        CHECK(remake.options().switches.half_speed == half);
        CHECK(remake.tooltip(lamp).starts_with(word));
        CHECK(remake.half_pace_told() == ui::TacticalScreen::HalfPace{.steps = half, .pictures = half});
    };
    stands(0, true, "Half");
    click(remake, lamp);
    stands(1, false, "Fast");
    click(remake, lamp);
    stands(0, false, "Normal");
    click(remake, lamp);
    stands(0, true, "Half");
}

TEST_CASE("tactical options: the lamp of the third place is lit on one side (#2427)", "[ui][tactical]") {
    auto art = std::make_shared<ui::TacticalOptionsArt>();
    for (std::size_t f = 0; f < 2; ++f) {
        auto lamp = std::make_shared<render::Sprite>();
        lamp->size = {10, 6};
        lamp->coding = render::Sprite::Coding::raw;
        lamp->bytes.assign(60, static_cast<std::uint8_t>(20 + f));
        art->lamp[f] = lamp;
    }
    ui::TacticalOptionsPanel panel;
    panel.open();
    while (panel.sliding()) {
        panel.step();
    }
    const std::int32_t y = ui::kOptionsOpenY + ui::kLampFirst + ui::kLampRow + 2;
    const auto lit = [&](std::int32_t x) {
        ui::Surface surface;
        ui::draw_tactical_options(surface, *art, panel);
        return surface.pixels().at({ui::kLampX + x, y}) == 21;
    };
    CHECK_FALSE((lit(1) || lit(8)));
    panel.switches.half_speed = true;
    CHECK((lit(1) && !lit(8)));
    panel.switches.half_speed = false;
    panel.switches[ui::TacticalSwitch::speed] = true;
    CHECK((lit(1) && lit(8)));
}

TEST_CASE("tactical options: the move boxes cover the cells the waiting ship can reach", "[ui][tactical]") {
    auto screen = human_screen();
    CHECK(screen->setup().legal_boxes.empty());
    // The test sets two legal cells itself (the grid of a started battle depends on the ships).
    auto& s = const_cast<sim::TacticalState&>(screen->run()->state);  // NOLINT: test-only access to the state
    s.grid.fill(sim::kGridEmpty);
    s.view_x = 10;
    s.view_y = 5;
    REQUIRE(s.current > 0);
    s.combat.ships.w8(s.current, sim::sf::hull_class, 0);
    const auto cell = [&s](int x, int y) -> std::int16_t& {
        return s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
    };
    cell(12, 7) = sim::kGridLegal;
    cell(14, 9) = sim::kGridLegal;
    open_panel(*screen);
    click(*screen, lamp_row(ui::TacticalSwitch::legal_boxes));
    REQUIRE(screen->setup().legal_boxes.size() == 2);
    const render::ClipRect first = screen->setup().legal_boxes[0];
    CHECK(first.x1 == 2 * ui::kTacticalCell);
    CHECK(first.y1 == 2 * ui::kTacticalCell);
    CHECK(first.x2 - first.x1 + 1 == ui::kTacticalCell);  // hull class 0: one cell
    click(*screen, lamp_row(ui::TacticalSwitch::legal_boxes));
    CHECK(screen->setup().legal_boxes.empty());
}

TEST_CASE("tactical options: the info button closes the panel, the picture swallows clicks under it",
          "[ui][tactical]") {
    auto screen = human_screen();
    open_panel(*screen);
    const sim::TacticalState& s = screen->run()->state;
    const int scan = s.scan;
    // The scan button lies under the picture while the panel is open: no order.
    const render::ClipRect& r = ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::scan)].hit;
    click(*screen, {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2});
    CHECK(s.scan == scan);
    click(*screen, ui::kOptionsInfoAt);
    for (int k = 0; k < 40; ++k) {
        screen->tick();
    }
    CHECK_FALSE(screen->options().shown());
    click(*screen, {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2});
    CHECK(s.scan == 1 - scan);
}

TEST_CASE("tactical options: the grid draws a line every 20 pixels over the map", "[ui][tactical]") {
    ui::Surface surface;
    ui::draw_tactical_grid(surface);
    CHECK(surface.pixels().at({20, 5}) == ui::kGridColour);
    CHECK(surface.pixels().at({600, 5}) == ui::kGridColour);
    CHECK(surface.pixels().at({5, 40}) == ui::kGridColour);
    CHECK(surface.pixels().at({5, 5}) == 0);
    CHECK(surface.pixels().at({21, 21}) == 0);
    CHECK(surface.pixels().at({5, 360}) == 0);  // the panel's rows are left alone
}

TEST_CASE("tactical options: nothing under the enlarged panel is explained (#1920)", "[ui][tactical][help]") {
    // Made-up pictures: a plain panel for the options, so that the enlarged one is painted.
    auto plate = std::make_shared<render::Sprite>();
    plate->size = {180, 110};
    plate->coding = render::Sprite::Coding::raw;
    plate->bytes.assign(180 * 110, 5);
    auto options = std::make_shared<ui::TacticalOptionsArt>();
    options->background = plate;
    auto panel = std::make_shared<ui::TacticalPanelArt>();
    panel->fonts = std::make_shared<render::FontSet>();
    panel->options = options;
    auto screen = human_screen(panel);
    open_panel(*screen);
    ui::Surface surface;
    const auto explained = [&] {
        screen->draw(surface);
        std::vector<render::Point> out;
        for (std::int32_t y = 360; y < 480; y += 4) {
            for (std::int32_t x = 0; x < 640; x += 4) {
                if (screen->help().record_at({x, y})) {
                    out.push_back({x, y});
                }
            }
        }
        return out.size();
    };
    const std::size_t plain = explained();
    AccessSettings large;
    large.large_boxes = true;
    ui::set_access_look(large);
    const std::size_t enlarged = explained();
    ui::set_access_look({});
    CHECK(enlarged < plain);
    CHECK(explained() == plain);
}

TEST_CASE("tactical options: between the tiles nothing goes through the open panel (#2569)",
          "[ui][tactical][wide][help]") {
    ComfortFeatures on;
    on.battle_tiles = true;
    for (const std::int32_t width : {854, 1138, 1280}) {
        CAPTURE(width);
        auto panel = std::make_shared<ui::TacticalPanelArt>();
        panel->fonts = std::make_shared<render::FontSet>();
        auto screen = human_screen(panel, &on);
        const render::Size canvas{width, ui::kScreenSize.h};
        screen->set_canvas(canvas);
        const ui::BattleTilePlan plan = ui::battle_tiles_for(width, on);
        REQUIRE_FALSE(plan.tiles.empty());
        const auto places = ui::TacticalPanelPlaces::for_tiles(canvas, plan);
        const render::ClipRect& button =
            ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
        click(*screen, {places.on_canvas((button.x1 + button.x2) / 2), (button.y1 + button.y2) / 2});
        const render::Rect radar_corner{places.on_canvas(ui::kTacticalRadar.x1), ui::kTacticalRadar.y1, 60, 60};
        const auto view = [&] {
            const ui::TacticalSetup& s = screen->setup();
            return std::pair{s.view_x, s.view_y};
        };
        // While the plate slides over the small map it takes the clicks, too.
        const auto at_first = view();
        int sliding = 0;
        for (int k = 0; k < 40; ++k) {
            const render::Rect now =
                render::intersect(ui::options_plate(ui::options_shift(canvas), screen->options().y()), radar_corner);
            if (screen->options().sliding() && now.w > 4 && now.h > 4) {
                const render::Point at{now.x + now.w - 2, now.y + now.h - 2};
                click(*screen, at);
                CHECK_FALSE(screen->help().record_at(at));
                ++sliding;
            }
            screen->tick();
        }
        REQUIRE(screen->options().is_open());
        CHECK(view() == at_first);
        CHECK((sliding > 0) == (width > 640));
        const render::Rect plate = ui::options_plate(ui::options_shift(canvas));
        ui::TacticalOptionsPanel lamps = screen->options();
        lamps.shift = ui::options_shift(canvas);
        const auto before = view();
        int moved = 0;
        int explained = 0;
        int heard = 0;
        auto& state = const_cast<sim::TacticalState&>(screen->run()->state);  // NOLINT: test-only access
        for (std::int32_t y = plate.y; y < plate.y + plate.h; y += 5) {
            for (std::int32_t x = plate.x; x < plate.x + plate.w; x += 5) {
                if (lamps.hit({x, y}).what != ui::TacticalOptionsHit::What::nothing) {
                    continue;
                }
                // Also where the warning about missiles stands below it.
                state.step_word = 1;
                heard += screen->click_sound({x, y}) == ui::ClickSound::none ? 0 : 1;
                state.step_word = 0;
                heard += screen->click_sound({x, y}) == ui::ClickSound::none ? 0 : 1;
                click(*screen, {x, y});
                screen->tick();
                moved += view() == before ? 0 : 1;
                explained += screen->help().record_at({x, y}) ? 1 : 0;
            }
        }
        CHECK(moved == 0);
        CHECK(explained == 0);
        CHECK(heard == 0);
        CHECK(screen->options().is_open());
        // What the plate leaves of the small map goes on working.
        std::int32_t free = -1;
        for (std::int32_t x = ui::kTacticalRadar.x1; x <= ui::kTacticalRadar.x2; ++x) {
            free = places.on_canvas(x) >= plate.x + plate.w ? places.on_canvas(x) : free;
        }
        if (free >= 0) {
            click(*screen, {free, ui::kTacticalRadar.y1 + 2});
            screen->tick();
            const auto high_view = view();
            click(*screen, {free, ui::kTacticalRadar.y2 - 2});
            screen->tick();
            CHECK(view() != high_view);
        }
    }
}
