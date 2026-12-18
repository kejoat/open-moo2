// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map's fleet panel without game data: the box layout (size by ships and buttons, the quadrant rule), the
// status line states and the trip line colour (docs/re/fleet-panel.md). Pixel comparison with captures of the
// original: fleet_panel_data_test.cpp.
#include "openmoo2/ui/fleet_panel.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

sim::FleetPanelView view_with(std::size_t ships) {
    sim::FleetPanelView v;
    v.viewer = 0;
    v.owner = 0;
    v.star = 1;
    v.ships.resize(ships);
    for (std::size_t i = 0; i < ships; ++i) {
        v.ships[i].slot = static_cast<std::uint16_t>(10 + i);
    }
    return v;
}

// Only the numbered texts the status line uses; the wording is invented (the real ones come from the player's data).
std::shared_ptr<ui::FleetPanelArt> test_art() {
    auto art = std::make_shared<ui::FleetPanelArt>();
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(240, "");
    table->strings[103] = "at %s";
    table->strings[105] = "%d turn to %s";
    table->strings[106] = "%d turns to %s";
    table->strings[107] = "eta %d turn";
    table->strings[108] = "eta %d turns";
    table->strings[109] = "hole";
    table->strings[110] = "immobile";
    table->strings[111] = "%d parsec to %s";
    table->strings[112] = "%d parsecs to %s";
    table->strings[113] = "hole range";
    table->strings[115] = "flux";
    table->strings[235] = "%d parsecs";
    art->h_strings = table;
    return art;
}

const std::vector<ui::PanelStar> kStars = {{"Aa", true}, {"Bb", false}, {"Cc", true}};

}  // namespace

TEST_CASE("fleet panel: the box grows with the rows and the buttons and sits at the map's border",
          "[ui][fleet-panel]") {
    const render::Point top_left{100, 100};  // a star in the upper left quadrant: the box goes to the lower right
    const auto one = ui::fleet_panel_layout(view_with(3), top_left);
    CHECK(!one.large);
    CHECK(one.rows == 1);
    CHECK(one.box.w == 198);
    CHECK(one.box.h == 35 + 56 + 37 + 32);
    CHECK(one.box.x == 327);
    CHECK(one.box.y + one.box.h == 421);
    CHECK(ui::fleet_panel_layout(view_with(4), top_left).grid_h == 112);
    CHECK(ui::fleet_panel_layout(view_with(9), top_left).grid_h == 169);
    const auto large = ui::fleet_panel_layout(view_with(10), top_left);
    CHECK(large.large);
    CHECK(large.box.w == 217);
    CHECK(large.box.x == 527 - 217);
    CHECK(large.box.h == 35 + 169 + 37 + 32);
    auto with_colonise = view_with(3);
    with_colonise.colonize = true;
    CHECK(ui::fleet_panel_layout(with_colonise, top_left).box.h == one.box.h + 32);
    CHECK(ui::fleet_panel_layout(with_colonise, top_left).buttons.size() == 2);
    // The other quadrants of the star popup's rule.
    CHECK(ui::fleet_panel_layout(view_with(3), {100, 300}).box.y == 22);
    CHECK(ui::fleet_panel_layout(view_with(3), {400, 100}).box.x == 22);
    CHECK(ui::fleet_panel_layout(view_with(3), {400, 300}).box.x == 22);
}

TEST_CASE("fleet panel: cells are laid out three to a row", "[ui][fleet-panel]") {
    const auto l = ui::fleet_panel_layout(view_with(6), {100, 100});
    CHECK(l.cell(1).x - l.cell(0).x == 58);
    CHECK(l.cell(3).y - l.cell(0).y == 56);
    CHECK(l.cell(3).x == l.cell(0).x);
}

TEST_CASE("fleet panel: the trip line follows the planner's answer", "[ui][fleet-panel]") {
    using K = ui::TripLineKind;
    CHECK(ui::fleet_panel_line(std::nullopt) == K::none);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = true, .eta = 2}) == K::green);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = true, .eta = 0}) == K::none);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = false, .out_of_range = true, .range_gap = 5}) == K::red);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = false, .blocked = true}) == K::red);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = false, .refused = true}) == K::red);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = false, .no_drive = true, .out_of_range = true}) == K::none);
    CHECK(ui::fleet_panel_line(sim::MovePlan{.ok = false}) == K::none);
}

TEST_CASE("fleet panel: the status line", "[ui][fleet-panel]") {
    const auto art = test_art();
    const auto view = view_with(3);
    const auto status = [&](std::optional<std::size_t> star, std::optional<sim::MovePlan> plan, bool marked = true) {
        return ui::fleet_panel_status(*art, view, kStars, marked, star, plan);
    };
    CHECK(status(std::nullopt, std::nullopt).text == "at Bb");
    CHECK(status(std::nullopt, std::nullopt).green);
    CHECK(status(0, sim::MovePlan{.ok = true, .eta = 1}).text == "1 turn to Aa");  // explored: with the name
    CHECK(status(0, sim::MovePlan{.ok = true, .eta = 3}).text == "3 turns to Aa");
    CHECK(status(1, sim::MovePlan{.ok = true, .eta = 2}).text == "eta 2 turns");  // unexplored: the time only
    CHECK(status(1, sim::MovePlan{.ok = true, .eta = 1}).text == "eta 1 turn");
    CHECK(status(0, sim::MovePlan{.ok = true, .eta = 0}).text == "at Aa");
    const auto red = status(1, sim::MovePlan{.ok = false, .out_of_range = true, .range_gap = 5});
    CHECK(red.text == "5 parsecs");
    CHECK(!red.green);
    CHECK(status(0, sim::MovePlan{.ok = false, .out_of_range = true, .range_gap = 5}).text == "5 parsecs to Aa");
    CHECK(status(0, sim::MovePlan{.ok = false, .out_of_range = true, .range_gap = 1}).text == "1 parsec to Aa");
    CHECK(status(1, sim::MovePlan{.ok = false, .out_of_range = true, .range_gap = 0}).text == "hole range");
    CHECK(status(1, sim::MovePlan{.ok = false, .blocked = true, .out_of_range = true}).text == "hole");
    CHECK(status(1, sim::MovePlan{.ok = false, .no_drive = true}).text == "immobile");
    CHECK(status(1, sim::MovePlan{.ok = false, .refused = true}).text == "flux");
    // Nothing marked: no trip is planned, the line names the place.
    CHECK(status(1, sim::MovePlan{.ok = true, .eta = 2}, false).text == "at Bb");
}

TEST_CASE("fleet panel: a fleet in transit names its destination when explored (own and foreign alike)",
          "[ui][fleet-panel]") {
    const auto art = test_art();
    auto view = view_with(1);
    view.star = sim::kNoStar;
    view.first_mode = 1;
    view.transit_eta = 2;
    view.transit_star = 0;
    CHECK(ui::fleet_panel_status(*art, view, kStars, false, std::nullopt, std::nullopt).text == "2 turns to Aa");
    view.transit_eta = 1;
    CHECK(ui::fleet_panel_status(*art, view, kStars, false, std::nullopt, std::nullopt).text == "1 turn to Aa");
    view.transit_star = 1;  // not explored: the time only
    CHECK(ui::fleet_panel_status(*art, view, kStars, false, std::nullopt, std::nullopt).text == "eta 1 turn");
    view.transit_eta = 3;
    view.transit_star = sim::kNoStar;
    CHECK(ui::fleet_panel_status(*art, view, kStars, false, std::nullopt, std::nullopt).text == "eta 3 turns");
}

TEST_CASE("fleet panel over a wide map: stars and map navigation in canvas pixels", "[ui][fleet-panel][wide]") {
    render::Point asked{};
    std::vector<ui::InputEvent> moved;
    ui::FleetPanelHooks hooks;
    hooks.star_at = [&](render::Point at) -> std::optional<std::size_t> {
        asked = at;
        return std::nullopt;
    };
    hooks.navigate = [&](const ui::InputEvent& e) {
        moved.push_back(e);
        return e.type == ui::InputEvent::Type::mouse_wheel;
    };
    ui::FleetPanel panel(view_with(2), test_art(), {100, 100}, hooks);
    panel.set_canvas_width(960);
    panel.set_frame_shift(40);
    REQUIRE(panel.frame_x() == 200);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {30, 40};
    panel.handle(e);
    CHECK(asked == render::Point{230, 40});
    REQUIRE(moved.size() == 1);  // the map may be dragged: it sees every move
    CHECK(moved[0].pos == render::Point{230, 40});
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.wheel = 1;
    panel.handle(e);
    CHECK(moved.size() == 2);
    const render::Rect box = panel.layout().box;
    e.pos = {box.x + 5, box.y + 5};  // over the box: not for the map
    panel.handle(e);
    CHECK(moved.size() == 2);
    e = {};
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {30, 40};  // empty space beside the box: may start a drag
    panel.handle(e);
    CHECK(moved.size() == 3);
}
