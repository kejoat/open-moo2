// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map's fleet panel without game data: the box layout (size by ships and buttons, the quadrant rule), the
// status line states and the trip line colour (docs/re/fleet-panel.md). Pixel comparison with captures of the
// original: fleet_panel_data_test.cpp.
#include "openmoo2/ui/fleet_panel.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A fleet panel with that many ships.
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

// Where a box with this star belongs in a picture of this size, as the program asks for it.
ui::MapBoxPlace place_beside(render::Size canvas, render::Point star, std::optional<ui::MapBoxSide> side) {
    const render::Point shift = side ? ui::map_frame_shift(canvas, star, *side) : ui::map_frame_shift(canvas, star);
    const render::Point inside{star.x - ui::frame_left(canvas.w, shift.x), star.y - ui::frame_top(canvas.h, shift.y)};
    return {.shift = shift, .anchor = inside, .from = inside};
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
    table->strings[148] = "nowhere known";
    table->strings[235] = "%d parsecs";
    art->h_strings = table;
    return art;
}

// Made-up destination stars.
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
    // On the dividing lines: top left.
    CHECK(ui::fleet_panel_layout(view_with(3), {100, 200}).box.x == 22);
    CHECK(ui::fleet_panel_layout(view_with(3), {253, 100}).box.y == 22);
}

TEST_CASE("fleet panel: the strip of our own sits beside the box and takes its clicks", "[ui][fleet-panel][scouts]") {
    int pressed = 0;
    bool shown = false;
    ui::FleetPanelHooks hooks;
    hooks.footer = [&](const ui::FleetPanel&, std::optional<std::size_t>) -> std::optional<ui::PanelFooter> {
        if (!shown) {
            return std::nullopt;
        }
        return ui::PanelFooter{.size = {210, 40}, .open = [&pressed](ui::FleetPanel&) {
                                   ++pressed;
                                   return ui::Transition::stay();
                               }};
    };
    ui::FleetPanel panel(view_with(3), test_art(), {100, 300}, hooks);
    openmoo2::test::walk_held(panel);  // the box goes to the top: room below
    CHECK_FALSE(panel.footer());
    shown = true;
    const auto strip = panel.footer();
    REQUIRE(strip);
    const render::Rect box = panel.layout().box;
    CHECK(strip->second.y == box.y + box.h);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {strip->second.x + 5, strip->second.y + 5};
    (void)panel.handle(click);
    CHECK(pressed == 1);
    CHECK(panel.takes_beside(click.pos));
    CHECK(panel.click_sound(click.pos) == ui::ClickSound::field);
    CHECK_FALSE(panel.takes_beside({strip->second.x + 5, strip->second.y + strip->second.h + 5}));
    // A box at the lower border of the map window has its strip above it.
    ui::FleetPanel low(view_with(3), test_art(), {100, 100}, hooks);
    CHECK(low.footer()->second.y + 40 == low.layout().box.y);
}

// docs/re/fleet-panel.md "Status line": a black hole under the pointer plans nothing.
TEST_CASE("fleet panel: no ship is sent into a black hole", "[ui][fleet-panel]") {
    int planned = 0;
    std::vector<std::size_t> ordered;
    std::size_t under = 1;
    ui::FleetPanelHooks hooks;
    hooks.stars = {{"Aa", true}, {"Bb", true, true}, {"Cc", true}};
    hooks.star_at = [&under](render::Point) { return std::optional{under}; };
    hooks.plan = [&planned](const std::vector<std::uint16_t>&, std::size_t) {
        ++planned;
        return sim::MovePlan{.ok = true, .eta = 2};
    };
    hooks.order = [&ordered](const std::vector<std::uint16_t>&, std::size_t star, const std::vector<std::uint16_t>&,
                             std::optional<std::size_t>) {
        ordered.push_back(star);
        return std::optional<sim::FleetPanelView>{};
    };
    ui::FleetPanel panel(view_with(3), test_art(), {100, 300}, hooks);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {30, 400};  // beside the box
    (void)panel.handle(e);
    CHECK(planned == 0);
    CHECK(ordered.empty());
    under = 2;
    (void)panel.handle(e);
    CHECK(ordered == std::vector<std::size_t>{2});
}

// The battle forecast stands beside the box only while the pointer is on a star, and may lie over that star.
TEST_CASE("fleet panel: a strip about the star under the pointer takes no click of that star", "[ui][fleet-panel]") {
    std::vector<std::size_t> ordered;
    ui::FleetPanelHooks hooks;
    hooks.footer = [](const ui::FleetPanel&, std::optional<std::size_t> star) -> std::optional<ui::PanelFooter> {
        return star ? std::optional{ui::PanelFooter{.size = {210, 40}}} : std::nullopt;
    };
    hooks.star_at = [](render::Point) { return std::optional<std::size_t>{3}; };
    hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
    hooks.order = [&ordered](const std::vector<std::uint16_t>&, std::size_t star, const std::vector<std::uint16_t>&,
                             std::optional<std::size_t>) {
        ordered.push_back(star);
        return std::optional<sim::FleetPanelView>{};
    };
    ui::FleetPanel panel(view_with(3), test_art(), {100, 300}, hooks);
    const render::Rect box = panel.layout().box;
    ui::InputEvent e;
    e.pos = {box.x + box.w / 2, box.y + box.h + 10};
    e.type = ui::InputEvent::Type::mouse_move;
    (void)panel.handle(e);
    REQUIRE(panel.footer());
    CHECK(panel.footer()->second.contains(e.pos));
    (void)panel.handle(e);
    CHECK(panel.footer());  // it does not flicker
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    (void)panel.handle(e);
    CHECK(ordered == std::vector<std::size_t>{3});
}

// #285: the original puts the box on the right side at 527 less the width of the panel shown before (200 before the
// first), then pushes it in when it would pass the border; fix.ui.panel_place keeps the first place.
TEST_CASE("fleet panel: on the right side the place follows the width of the panel before", "[ui][fleet-panel]") {
    const render::Point top_left{100, 100};
    const auto at = [&](std::size_t ships, std::int32_t last) {
        return ui::fleet_panel_layout(view_with(ships), top_left, last).box.x;
    };
    CHECK(at(3, 200) == 327);   // the first panel of a run
    CHECK(at(3, 198) == 329);   // after a small one
    CHECK(at(10, 200) == 310);  // the large box is pushed in
    CHECK(at(10, 198) == 310);
    CHECK(at(10, 217) == 310);
    CHECK(at(3, 217) == 310);                                                  // a small box after a large one
    CHECK(ui::fleet_panel_layout(view_with(3), {400, 100}, 198).box.x == 22);  // the left side takes no width

    auto memory = std::make_shared<std::int32_t>(ui::kPanelFirstWidth);
    ui::FleetPanelHooks hooks;
    hooks.last_width = memory;
    ui::FleetPanel first(view_with(3), test_art(), top_left, hooks);
    CHECK(first.place().x == 327);
    CHECK(*memory == 198);
    ui::FleetPanel second(view_with(3), test_art(), top_left, hooks);
    CHECK(second.place().x == 329);
    ui::FleetPanel large(view_with(10), test_art(), top_left, hooks);
    CHECK(large.place().x == 310);
    CHECK(*memory == 217);
    ui::FleetPanel after_large(view_with(3), test_art(), top_left, hooks);
    CHECK(after_large.place().x == 310);
    // the fixed place: no memory
    ui::FleetPanel fixed(view_with(3), test_art(), top_left, {});
    CHECK(fixed.place().x == 327);
}

TEST_CASE("fleet panel: a settle button of a fleet that is only ordered is Classic's and does nothing",
          "[ui][fleet-panel]") {
    sim::FleetPanelView view = view_with(3);
    view.star = sim::kNoStar;
    view.first_mode = 2;
    view.ordered_outpost = true;
    CHECK(ui::fleet_panel_layout(view, {100, 100}).buttons.size() == 1);  // the Remake has only CLOSE
    view.light_as_original();
    int settled = 0;
    ui::FleetPanelHooks hooks;
    hooks.settle = [&](const ui::FleetPanel&, bool) {
        ++settled;
        return ui::Transition::stay();
    };
    ui::FleetPanel panel(view, test_art(), {100, 100}, hooks);
    openmoo2::test::walk_held(panel);
    REQUIRE(panel.layout().buttons.size() == 2);
    CHECK_FALSE(panel.marked_slots().empty());
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    const render::Rect button = panel.layout().button(1);
    click.pos = {button.x + 20, button.y + 10};
    (void)panel.handle(click);
    CHECK(settled == 0);
    CHECK(panel.marked_slots().empty());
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

// The German text about an arrival ran over the ALL button and the frame.
TEST_CASE("fleet panel: a long status line stays in its field in the Remake", "[ui][fleet-panel]") {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 5;
        face.hspace = 1;
        for (std::size_t code = 33; code < 127; ++code) {
            face.advance[code] = 3;
            face.glyphs[code].push_back({.x = 0, .y = 0, .slot = 1});
        }
        face.advance[32] = 2;
    }
    const std::int32_t room = ui::panel_status_room(false);
    const auto widest = [&](const ui::PanelStatusFit& fit) {
        std::int32_t w = 0;
        for (const std::string& line : fit.lines) {
            w = std::max(w, render::text_width(fonts, {.font = fit.font, .hspace = fit.spacing}, line));
        }
        return w;
    };
    const std::string fits = "3 turns to Aa", late = "Expected arrival at that star: 12 turns";
    for (const bool whole : {false, true}) {
        const auto fit = ui::fit_panel_status(fonts, fits, room, whole);
        CHECK(fit.lines == std::vector<std::string>{fits});
        CHECK(widest(fit) < room);
    }
    // Classic: one line, however wide.
    const auto original = ui::fit_panel_status(fonts, late, room, false);
    CHECK(original.lines == std::vector<std::string>{late});
    CHECK(widest(original) > room);
    const auto remake = ui::fit_panel_status(fonts, late, room, true);
    REQUIRE(remake.lines.size() == 2);
    CHECK(remake.lines[0] + " " + remake.lines[1] == late);
    CHECK(widest(remake) < room);
    const auto endless = ui::fit_panel_status(fonts, std::string(90, 'M'), room, true);
    CHECK(endless.lines.front().ends_with("..."));
    CHECK(widest(endless) < room);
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

namespace {

// A left press, and the middle of a rectangle.
ui::InputEvent left_click(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    return e;
}

render::Point inside(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

TEST_CASE("fleet panel: with the switch for lists off the wheel scrolls no ships and still zooms the map (#1584)",
          "[ui][fleet-panel][comforts]") {
    bool lists = false;
    int zoomed = 0;
    ui::FleetPanelHooks hooks;
    hooks.wheel_lists = &lists;
    hooks.navigate = [&](const ui::InputEvent& e) {
        zoomed += e.type == ui::InputEvent::Type::mouse_wheel ? 1 : 0;
        return true;
    };
    ui::FleetPanel panel(view_with(30), test_art(), {100, 100}, hooks);
    REQUIRE(panel.layout().large);
    const render::Rect box = panel.layout().box;
    const auto wheel = [&](render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_wheel;
        e.wheel = -1;
        e.pos = at;
        panel.handle(e);
    };
    const render::Point ships{panel.layout().cell(0).x + 5, panel.layout().cell(0).y + 5};
    wheel(ships);
    CHECK(panel.state().first_row == 0);
    CHECK(zoomed == 0);
    wheel({box.x > 10 ? 5 : 635, 5});
    CHECK(zoomed == 1);
    lists = true;
    wheel(ships);
    CHECK(panel.state().first_row == 1);
}

TEST_CASE("fleet panel: ALL unmarks and marks in turn", "[ui][fleet-panel]") {
    ui::FleetPanel panel(view_with(3), test_art(), {100, 100}, {});
    const render::Point all = inside(panel.layout().all_button());
    CHECK(panel.marked_slots().size() == 3);  // own ships start marked
    panel.handle(left_click(all));
    CHECK(panel.marked_slots().empty());
    panel.handle(left_click(all));
    CHECK(panel.marked_slots().size() == 3);
    const render::Point cell = panel.layout().cell(1);
    panel.handle(left_click({cell.x + 5, cell.y + 5}));
    CHECK(panel.marked_slots() == std::vector<std::uint16_t>{10, 12});
}

TEST_CASE("fleet panel: the scroll bar of the large box is clicked and dragged (#275)", "[ui][fleet-panel]") {
    ui::FleetPanel panel(view_with(83), test_art(), {256, 95}, {});  // 28 rows
    const render::Rect field = panel.layout().scroll_field();
    const std::int32_t x = field.x + 4;
    panel.handle(left_click({x, field.y + 58}));
    // The bar is 11 high in a track of 102: (102 - 5 - 44) * 10 / 36.
    CHECK(panel.state().first_row == 14);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {x, field.y + 80};
    panel.handle(e);
    CHECK(panel.state().first_row == 20);
    e.pos = panel.layout().cell(0);
    panel.handle(e);
    CHECK(panel.state().first_row == 20);
    e.pos = {x, field.y};
    panel.handle(e);
    CHECK(panel.state().first_row == 0);
    e.type = ui::InputEvent::Type::mouse_up;
    panel.handle(e);
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {x, field.y + 80};
    panel.handle(e);
    CHECK(panel.state().first_row == 0);
    CHECK(panel.marked_slots().size() == 83);
    panel.handle(left_click(inside(panel.layout().scroll_down())));
    CHECK(panel.state().first_row == 1);
}

TEST_CASE("fleet panel: after an order it stays at its place and shows the next fleet unmarked", "[ui][fleet-panel]") {
    ui::FleetPanelHooks hooks;
    hooks.star_at = [](render::Point p) { return p.x < 60 ? std::optional<std::size_t>{2} : std::nullopt; };
    hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
    std::vector<std::uint16_t> sent;
    std::optional<std::size_t> first_stays;
    bool accept = true;
    hooks.order = [&](const std::vector<std::uint16_t>& ships, std::size_t, const std::vector<std::uint16_t>& fleet,
                      std::optional<std::size_t> unmarked) -> std::optional<sim::FleetPanelView> {
        CHECK(fleet.size() == 5);
        sent = ships;
        first_stays = unmarked;
        return accept ? std::optional{view_with(2)} : std::nullopt;
    };
    ui::FleetPanel panel(view_with(5), test_art(), {100, 100}, hooks);
    const render::Point place = panel.place();
    const render::Point cell = panel.layout().cell(1);
    panel.handle(left_click({cell.x + 5, cell.y + 5}));
    CHECK(panel.handle(left_click({30, 40})).kind == ui::Transition::Kind::stay);
    CHECK(sent == std::vector<std::uint16_t>{10, 12, 13, 14});
    CHECK(first_stays == 1U);
    CHECK(panel.view().ships.size() == 2);
    CHECK(panel.marked_slots().empty());
    CHECK(panel.place() == place);  // although the box is shorter now
    CHECK(ui::fleet_panel_layout(panel.view(), {100, 100}).box.y != place.y);
    panel.handle(left_click({30, 40}));  // nothing marked: no order
    CHECK(sent.size() == 4);

    accept = false;
    ui::FleetPanel refused(view_with(5), test_art(), {100, 100}, hooks);
    CHECK(refused.handle(left_click({30, 40})).kind == ui::Transition::Kind::pop);
    CHECK(!first_stays.has_value());  // every ship was marked
}

TEST_CASE("fleet panel: the title names the invaders, and a monster by its ship (#997)", "[ui][fleet-panel]") {
    ui::FleetPanelArt art;
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(103, "");
    table->strings[102] = "%s ships";
    art.h_strings = table;
    art.invaders = "Others";
    sim::FleetPanelView v = view_with(1);
    v.race_name = "Race";
    CHECK(ui::fleet_panel_title(art, v) == "Race ships");
    v.race_name.clear();
    v.head_name = "Beast";
    for (const sim::EmpireLayout& layout : {sim::kLayout8, sim::kLayout13}) {
        v.layout = layout;
        v.owner = static_cast<std::uint8_t>(layout.code(sim::SpecialOwner::invaders));
        CHECK(ui::fleet_panel_title(art, v) == "Others ships");
        v.owner = static_cast<std::uint8_t>(layout.code(sim::SpecialOwner::monster_3));
        CHECK(ui::fleet_panel_title(art, v) == "BEAST");
    }
}

TEST_CASE("fleet panel: Classic's box is dragged by its title and stays whole with both buttons (#986)",
          "[ui][fleet-panel]") {
    const auto event = [](ui::InputEvent::Type type, render::Point at, ui::MouseButton button) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        return e;
    };
    using Type = ui::InputEvent::Type;
    const auto drag = [&](ui::FleetPanel& panel, render::Point from, render::Point to, ui::MouseButton button) {
        panel.handle(event(Type::mouse_down, from, button));
        panel.handle(event(Type::mouse_move, to, button));
        panel.handle(event(Type::mouse_up, to, button));
        return panel.place();
    };
    ui::FleetPanelHooks hooks;
    hooks.movable = true;
    ui::FleetPanel panel(view_with(3), test_art(), {100, 100}, hooks);
    REQUIRE(panel.place() == render::Point{327, 261});
    CHECK(panel.layout().title() == render::Rect{327, 261, 199, 36});
    // Two drags recorded in the original.
    CHECK(drag(panel, {382, 270}, {347, 201}, ui::MouseButton::left) == render::Point{292, 192});
    CHECK(drag(panel, {347, 203}, {312, 415}, ui::MouseButton::right) == render::Point{257, 261});
    CHECK(drag(panel, {300, 270}, {600, 20}, ui::MouseButton::left) == render::Point{329, 22});
    // A press below the title drags nothing, and the marks are as before.
    const render::Point cell = panel.layout().cell(0);
    CHECK(drag(panel, {cell.x + 5, cell.y + 30}, {100, 300}, ui::MouseButton::left) == render::Point{329, 22});
    CHECK(panel.marked_slots().size() == 2);
    // The Remake's panel stays.
    ui::FleetPanel fixed(view_with(3), test_art(), {100, 100}, {});
    CHECK(drag(fixed, {382, 270}, {347, 201}, ui::MouseButton::left) == render::Point{327, 261});
}

TEST_CASE("fleet panel: another empire's warship is named by its hull only", "[ui][fleet-panel]") {
    sim::FleetPanelView v = view_with(2);
    v.ships[0].name = "One";
    v.ships[1].name = "Two";
    v.ships[0].hull = 1;
    v.hull_names = {"h0", "h1"};
    CHECK(v.ship_label(0) == "One");
    v.owner = 3;
    CHECK(v.ship_label(0) == "h1");
    v.ships[1].kind = 2;  // no warship
    CHECK(v.ship_label(1) == "Two");
}

TEST_CASE("fleet panel: a resize changes the corner and keeps the marks and scroll position",
          "[ui][fleet-panel][wide]") {
    test::Ground map;
    ui::FleetPanel panel(view_with(12), test_art(), {100, 100}, {});
    REQUIRE(panel.scroll_list(1) == 1);
    panel.clear_marks();
    panel.follow_map(map, [](auto) { return ui::MapBoxPlace{.shift = {-50, 20}, .anchor = {400, 300}}; });
    panel.set_canvas({960, 600});
    CHECK(panel.frame_x() == 110);
    CHECK(panel.frame_y() == 80);
    CHECK(panel.map_anchor() == render::Point{510, 380});
    CHECK(panel.layout().box == ui::fleet_panel_layout(panel.view(), {400, 300}).box);
    CHECK(panel.state().first_row == 1);
    CHECK(panel.marked_slots().empty());
    panel.show(view_with(12));
    CHECK(panel.place() == render::Point{22, 22});
}

TEST_CASE("fleet panel: after a resize it stays on its side of the fleet while there is room (#2835)",
          "[ui][fleet-panel][wide]") {
    test::Ground map;
    render::Size canvas{640, 480};
    render::Point fleet{240, 300};
    const auto locate = [&](std::optional<ui::MapBoxSide> side) -> std::optional<ui::MapBoxPlace> {
        return place_beside(canvas, fleet, side);
    };
    auto made = std::make_unique<ui::FleetPanel>(view_with(12), test_art(), fleet, ui::FleetPanelHooks{});
    ui::FleetPanel& panel = *made;
    panel.follow_map(map, locate);
    const auto resize = [&](ui::Screen& screen, render::Size to, render::Point star) {
        canvas = to;
        fleet = star;
        screen.set_canvas(to);
    };
    // Right of the fleet, above it goes on to be the top of the map window.
    const auto is_right = [&panel] { return panel.place().x > 239; };
    const auto covers = [&] {
        const render::Rect& box = panel.layout().box;
        return render::Rect{box.x + panel.frame_x(), box.y + panel.frame_y(), box.w, box.h}.contains(fleet);
    };
    REQUIRE(is_right());
    // Where it would open now is the other side.
    REQUIRE(place_beside({960, 480}, {500, 300}, std::nullopt).anchor.x > 253);
    resize(panel, {960, 480}, {500, 300});
    CHECK(is_right());
    CHECK_FALSE(covers());
    // No room on the right: only now it changes ...
    resize(panel, {640, 480}, {500, 300});
    CHECK_FALSE(is_right());
    CHECK_FALSE(covers());
    // ... and then stays there, although it would open on the right.
    REQUIRE(place_beside({960, 480}, {420, 300}, std::nullopt).anchor.x < 253);
    resize(panel, {960, 480}, {420, 300});
    CHECK_FALSE(is_right());
    CHECK_FALSE(covers());

    // A small panel has room beside a fleet where the original's rule would change the side.
    auto small =
        std::make_unique<ui::FleetPanel>(view_with(2), test_art(), render::Point{240, 300}, ui::FleetPanelHooks{});
    REQUIRE(small->place().x > 239);
    small->follow_map(map, locate);
    resize(*small, {960, 480}, {420, 300});
    REQUIRE(small->place().x > 239);
    REQUIRE(place_beside({640, 480}, {260, 300}, std::nullopt).anchor.x >= 253);
    resize(*small, {640, 480}, {260, 300});
    CHECK(small->place().x > 239);
    CHECK(small->place().x + small->frame_x() > 260 + 8);
    // Right of the fleet there is no room any more: the panel does not stay in its corner above it.
    resize(*small, {700, 480}, {400, 300});
    CHECK(small->place().x < 239);

    // The frame that is still growing goes to the same place.
    resize(panel, {640, 480}, {240, 300});
    REQUIRE(is_right());
    const render::Rect first = panel.layout().box;
    ui::GrowingBoxScreen growing(fleet, first, 7, std::move(made));
    growing.set_canvas(canvas);
    REQUIRE(growing.tick().kind == ui::Transition::Kind::stay);
    resize(growing, {960, 480}, {500, 300});
    CHECK(is_right());
    CHECK(growing.frame_x() == panel.frame_x());
    ui::Surface drawn, wanted;
    growing.draw(drawn);
    ui::draw_growing_frame(wanted, {fleet.x - panel.frame_x(), fleet.y - panel.frame_y()}, panel.layout().box, 1, 7);
    CHECK(std::ranges::equal(drawn.pixels().pixels(), wanted.pixels().pixels()));
}

TEST_CASE("fleet panel: showing the same ships again (a rename) keeps the marks and the scroll position (#280)",
          "[ui][fleet-panel]") {
    ui::FleetPanel panel(view_with(12), test_art(), {100, 100}, {});
    REQUIRE(panel.layout().large);
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = -1;
    const render::Point cell = panel.layout().cell(1);
    wheel.pos = {cell.x + 5, cell.y + 5};
    panel.handle(wheel);
    REQUIRE(panel.state().first_row == 1);
    panel.handle(left_click(inside(panel.layout().all_button())));  // unmark every ship
    panel.handle(left_click({cell.x + 5, cell.y + 5}));
    const std::vector<std::uint16_t> marked = panel.marked_slots();
    REQUIRE(marked.size() == 1);
    sim::FleetPanelView renamed = view_with(12);
    renamed.ships[4].name = "new name";
    panel.show(renamed);
    CHECK(panel.state().first_row == 1);
    CHECK(panel.marked_slots() == marked);
    CHECK(panel.view().ships[4].name == "new name");
}

TEST_CASE("lost press: fleet panel, its bar and its title (#1507)", "[ui][lost-press]") {
    for (const bool movable : {false, true}) {
        INFO("movable " << movable);
        ui::FleetPanelHooks hooks;
        hooks.movable = movable;
        const render::Rect title = ui::fleet_panel_layout(view_with(30), {100, 100}).title();
        lost_press::check<ui::FleetPanel>(
            [&] { return std::make_unique<ui::FleetPanel>(view_with(30), test_art(), render::Point{100, 100}, hooks); },
            {.points = {{title.x + 60, title.y + 5}}});
    }
}

TEST_CASE("fleet panel with keys: ships, their goal among the stars, and the orders (#1801)",
          "[ui][fleet-panel][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        const std::vector<render::Point> at{{60, 60}, {90, 200}, {60, 350}, {200, 300}};
        std::vector<std::pair<std::vector<std::uint16_t>, std::size_t>> ordered;
        std::optional<std::size_t> lit;
        ui::FleetPanelHooks hooks;
        hooks.stars = {{"Aa", true}, {"Bb", true}, {"Cc", true}, {"Dd", true}};
        hooks.star_at = [&at](render::Point p) -> std::optional<std::size_t> {
            for (std::size_t i = 0; i < at.size(); ++i) {
                if (std::abs(at[i].x - p.x) < 6 && std::abs(at[i].y - p.y) < 6) {
                    return i;
                }
            }
            return std::nullopt;
        };
        hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
        hooks.order = [&ordered](const std::vector<std::uint16_t>& ships, std::size_t star,
                                 const std::vector<std::uint16_t>&, std::optional<std::size_t> stays) {
            ordered.emplace_back(ships, star);
            return stays ? std::optional{view_with(1)} : std::nullopt;
        };
        hooks.stars_in_sight = [&at] {
            std::vector<std::pair<std::size_t, render::Point>> out;
            for (std::size_t i = 0; i < at.size(); ++i) {
                out.emplace_back(i, at[i]);
            }
            return out;
        };
        hooks.next_star = [&at](std::optional<std::size_t> begin, ui::MarkStep step,
                                const std::function<bool(render::Point)>& free) -> std::optional<std::size_t> {
            const std::size_t from = begin.value();
            CHECK(free(at[from]));
            const std::size_t to = step == ui::MarkStep::down ? from + 1 : from - 1;
            return to < at.size() ? std::optional{to} : std::nullopt;
        };
        hooks.light_star = [&lit](std::optional<std::size_t> star) { lit = star; };
        auto made = std::make_unique<ui::FleetPanel>(view_with(3), test_art(), render::Point{100, 100}, hooks);
        const ui::FleetPanel& panel = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        walk.point({300, 440});
        if (classic) {
            for (const Key k : {Key::tab, Key::down, Key::right, Key::space, Key::home}) {
                walk.press_quickly(k);
                walk.wait(1);
            }
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(panel.marked_slots().size() == 3);
            continue;
        }
        walk.press({Key::down});
        CHECK(panel.marked_name() == std::int64_t{10});
        walk.press({Key::right, Key::enter});  // the second ship stays here
        CHECK(panel.marked_slots() == std::vector<std::uint16_t>{10, 12});
        CHECK_FALSE(lit);
        walk.press({Key::tab});
        CHECK(lit == std::size_t{1});  // the star of the fleet
        walk.press({Key::down});
        CHECK(lit == std::size_t{2});
        walk.press({Key::tab, Key::tab});
        CHECK(lit == std::size_t{2});
        walk.press({Key::enter});
        REQUIRE(ordered.size() == 1);
        CHECK(ordered[0].first == std::vector<std::uint16_t>{10, 12});
        CHECK(ordered[0].second == 2);
        CHECK(walk.stack.size() == 1);
        CHECK(lit == std::size_t{2});  // the star keeps its light after the order
        // A mouse takes the light away, from the map, too.
        walk.wait(1);
        walk.point({301, 441});
        CHECK_FALSE(lit);
    }
}

TEST_CASE("fleet panel with keys: many ships scroll with the mark, all buttons can be reached (#1801)",
          "[ui][fleet-panel][mark]") {
    using ui::Key;
    auto many = view_with(20);
    many.colonize = true;
    auto made = std::make_unique<ui::FleetPanel>(many, test_art(), render::Point{100, 100}, ui::FleetPanelHooks{});
    const ui::FleetPanel& panel = *made;
    CHECK(openmoo2::test::arrows_reach_all(panel.mark_fields().inside(0)));
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.press({Key::down, Key::down, Key::down, Key::down, Key::down});
    CHECK(panel.state().first_row == 2);
    CHECK(panel.marked_name() == std::int64_t{10 + 4 * ui::kPanelColumns});
    walk.press({Key::end});
    CHECK(panel.state().first_row == 4);
    walk.press({Key::tab});  // no stars were given: the only area
    CHECK(walk.stack.marked_place());
}

namespace {

// The panel over stars that lie at `at`, and what it tells the map.
struct GoalPanel {
    std::vector<render::Point> at;
    std::optional<std::size_t> lit{};
    ui::TripLineKind line = ui::TripLineKind::none;
    std::vector<std::size_t> ordered{};
    std::optional<std::size_t> next{};  // where an arrow leads to

    ui::FleetPanelHooks hooks() {
        ui::FleetPanelHooks h;
        h.stars = {{"Aa", true}, {"Bb", true}, {"Cc", true}, {"Dd", true}};
        h.star_at = [this](render::Point p) -> std::optional<std::size_t> {
            for (std::size_t i = 0; i < at.size(); ++i) {
                if (std::abs(at[i].x - p.x) < 6 && std::abs(at[i].y - p.y) < 6) {
                    return i;
                }
            }
            return std::nullopt;
        };
        h.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
        h.order = [this](const std::vector<std::uint16_t>&, std::size_t star, const std::vector<std::uint16_t>&,
                         std::optional<std::size_t>) {
            ordered.push_back(star);
            return std::optional{view_with(3)};
        };
        h.stars_in_sight = [this] {
            std::vector<std::pair<std::size_t, render::Point>> out;
            for (std::size_t i = 0; i < at.size(); ++i) {
                out.emplace_back(i, at[i]);
            }
            return out;
        };
        h.next_star = [this](auto, ui::MarkStep, const std::function<bool(render::Point)>&) { return next; };
        h.light_star = [this](std::optional<std::size_t> star) { lit = star; };
        h.set_line = [this](ui::TripLineKind kind, std::size_t) { line = kind; };
        h.navigate = [](const ui::InputEvent& e) { return e.type == ui::InputEvent::Type::key_down; };
        h.pass = [](const ui::InputEvent& e) {
            return e.key == ui::Key::character ? ui::BoxPass::keep : ui::BoxPass::none;
        };
        return h;
    }
};

}  // namespace

TEST_CASE("fleet panel with keys: what Enter does is always lit, with its line (#1801)", "[ui][fleet-panel][mark]") {
    using ui::Key;
    GoalPanel map{.at = {{60, 60}, {90, 200}, {60, 350}}};
    auto made = std::make_unique<ui::FleetPanel>(view_with(3), test_art(), render::Point{100, 100}, map.hooks());
    ui::FleetPanel& panel = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.press({Key::down, Key::tab});
    REQUIRE(map.lit == std::size_t{1});
    REQUIRE(map.line == ui::TripLineKind::green);
    const auto still = [&](const char* what) {
        INFO(what);
        walk.wait(1);
        CHECK(map.lit == std::size_t{1});
        CHECK(map.line == ui::TripLineKind::green);
    };
    REQUIRE(panel.mark(ui::FleetMark::all));
    still("all ships marked");
    ui::InputEvent e;
    e.key = Key::left;
    e.shift = true;
    walk.stack.handle(e);
    still("the map at its edge");
    walk.letter('+');
    still("the last step of the zoom");
    panel.show(view_with(3));
    still("the same ships anew");
    // Without a wait in between, too.
    REQUIRE(panel.mark(ui::FleetMark::all));
    walk.press({Key::enter});
    CHECK(map.ordered == std::vector<std::size_t>{1});
    CHECK(map.lit == std::size_t{1});
    // Whoever takes the mouse again has no light.
    walk.point({301, 441});
    CHECK_FALSE(map.lit);
}

TEST_CASE("fleet panel with keys: the light never leaves the stars by itself (#1801)", "[ui][fleet-panel][mark]") {
    using ui::Key;
    GoalPanel map{.at = {{60, 60}, {90, 200}, {60, 350}}};
    {
        auto made = std::make_unique<ui::FleetPanel>(view_with(3), test_art(), render::Point{100, 100}, map.hooks());
        const render::Rect box = made->layout().box;
        map.at.push_back({box.x + box.w / 2, box.y + box.h / 2});  // under the box, and the map cannot go on
        map.next = 3;
        openmoo2::test::KeyWalk walk(std::move(made));
        walk.press({Key::down, Key::tab, Key::right});
        CHECK(map.lit == std::size_t{1});
        CHECK(map.ordered.empty());
        walk.press({Key::enter});
        CHECK(map.ordered == std::vector<std::size_t>{1});
    }
    // No star in sight: an area all the same, and Enter unmarks no ship.
    map.at.clear();
    map.next.reset();
    map.ordered.clear();
    auto made = std::make_unique<ui::FleetPanel>(view_with(3), test_art(), render::Point{100, 100}, map.hooks());
    const ui::FleetPanel& panel = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.press({Key::down, Key::tab, Key::enter});
    CHECK(panel.marked_slots().size() == 3);
    CHECK(walk.stack.marked_place());
    CHECK(map.ordered.empty());
    walk.press({Key::tab, Key::enter});
    CHECK(panel.marked_slots().size() == 2);
}

TEST_CASE("fleet panel with keys: ships under way begin at the star nearest to them (#1801)",
          "[ui][fleet-panel][mark]") {
    GoalPanel map{.at = {{60, 60}, {90, 200}, {60, 350}}};
    auto under_way = view_with(3);
    under_way.star = 0xFFFF;
    const ui::FleetPanel panel(under_way, test_art(), render::Point{70, 330}, map.hooks());
    const ui::MarkFields fields = panel.mark_fields();
    REQUIRE(fields.areas.size() == 2);
    CHECK(fields.places.at(fields.areas[1].first).y == 350);
}

// The strip beside the box goes through all ships of the fleet, so nobody asks for it once for each star.
TEST_CASE("fleet panel with keys: the strip is asked for once, however many stars are in sight (#1955)",
          "[ui][fleet-panel][mark]") {
    int asked = 0;
    std::vector<std::pair<std::size_t, render::Point>> stars;
    for (std::size_t i = 0; i < 200; ++i) {
        stars.emplace_back(
            i, render::Point{25 + 25 * static_cast<std::int32_t>(i % 20), 25 + 38 * static_cast<std::int32_t>(i / 20)});
    }
    ui::FleetPanelHooks hooks;
    hooks.stars.assign(stars.size(), {"Aa", true});
    hooks.footer = [&asked](const ui::FleetPanel&, std::optional<std::size_t>) -> std::optional<ui::PanelFooter> {
        ++asked;
        return ui::PanelFooter{.size = {210, 40}, .open = [](ui::FleetPanel&) { return ui::Transition::stay(); }};
    };
    hooks.star_at = [&stars](render::Point p) -> std::optional<std::size_t> {
        const auto it = std::ranges::find(stars, p, &std::pair<std::size_t, render::Point>::second);
        return it == stars.end() ? std::nullopt : std::optional{it->first};
    };
    hooks.stars_in_sight = [&stars] { return stars; };
    int looked = 0;
    hooks.next_star = [&](std::optional<std::size_t> from, ui::MarkStep,
                          const std::function<bool(render::Point)>& free) -> std::optional<std::size_t> {
        std::optional<std::size_t> to;
        for (const auto& [star, at] : stars) {
            ++looked;
            to = free(at) && star != from && !to ? std::optional{star} : to;
        }
        return to;
    };
    ui::FleetPanel panel(view_with(20), test_art(), render::Point{100, 300}, hooks);
    const auto strip = panel.footer();
    REQUIRE(strip);
    asked = 0;
    const ui::MarkFields fields = panel.mark_fields();
    CHECK(asked == 1);
    // What lies under the box or the strip is still no place; everything else is.
    constexpr std::int64_t kStarName = 1'000'000;
    std::size_t under_strip = 0;
    for (const auto& [star, at] : stars) {
        INFO("star " << star << " at " << at.x << ", " << at.y);
        const bool covered = panel.layout().box.contains(at) || strip->second.contains(at);
        under_strip += strip->second.contains(at) ? std::size_t{1} : std::size_t{0};
        CHECK(fields.named(kStarName + static_cast<std::int64_t>(star)).has_value() == !covered);
    }
    CHECK(under_strip > 0);
    // One arrow key: the search for the next star asks once, too.
    panel.set_marked(1, kStarName);
    asked = 0;
    CHECK(panel.walk_mark(ui::MarkStep::right));
    CHECK(looked == 200);
    CHECK(asked <= 4);
}

TEST_CASE("fleet panel: the Remake's line does not tell the name of an unknown star (#2221)", "[ui][fleet-panel]") {
    const auto art = test_art();
    const auto view = view_with(3);
    sim::StarSight sight;
    sight.name = "Bb";
    const auto line = [&](bool remake) {
        const std::vector<ui::PanelStar> stars = {{"Aa", true}, ui::panel_star(sight, remake)};
        return ui::fleet_panel_status(*art, view, stars, false, std::nullopt, std::nullopt).text;
    };
    CHECK(line(true) == "nowhere known");
    CHECK(line(false) == "at Bb");           // Classic, as the original's line
    sight.name_tone = sim::NameTone::owner;  // the map shows the name in the owner's colour
    CHECK(line(true) == "at Bb");
    sight.name_tone = sim::NameTone::hidden;
    sight.explored = true;
    CHECK(line(true) == "at Bb");
}

// By the kind of its field; not looked at (#2437).
TEST_CASE("fleet panel: Classic's bar takes a held button", "[ui][fleet-panel][classic][clicks]") {
    const auto art = test_art();
    const ui::FleetPanelLayout layout = ui::FleetPanel(view_with(83), art, {256, 95}, {}).layout();
    const render::Rect field = layout.scroll_field();
    openmoo2::test::bar_takes_hold(
        "bar",
        [&art](ui::ScreenStack& stack) {
            stack.push(std::make_unique<openmoo2::test::Ground>());
            auto made =
                std::make_unique<ui::FleetPanel>(view_with(83), art, render::Point{256, 95}, ui::FleetPanelHooks{});
            const ui::FleetPanel& s = *made;
            stack.push(std::move(made));
            return [&s] { return std::to_string(s.state().first_row) + "/" + std::to_string(s.marked_slots().size()); };
        },
        {layout.title().x + 40, layout.title().y + 5}, {field.x + 4, field.y + 58});
}
