// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The controls of the galaxy map without game data (issue #242, docs/re/galaxy-map.md "Zoom", "Keys", "With a box
// open"): the original's zoom, its keys, which star a click picks, and what a box over the map hands down to it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_distance_screen.hpp"
#include "openmoo2/ui/map_zoom.hpp"
#include "openmoo2/ui/map_zoom_screen.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;
using ui::BoxPass;

namespace {

// A galaxy twice the original's screen size at whole zoom.
constexpr ui::MapExtent kGalaxy{.width = 1518, .height = 1200, .whole_scale = 30};

// Input events: press, move, a letter, a function key.
ui::InputEvent press(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = at;
    return e;
}

// Pressed and let go: the buttons act on the release (docs/re/input-fields.md).
void click(ui::ScreenStack& stack, const ui::InputEvent& down) {
    stack.handle(down);
    ui::InputEvent up = down;
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
}

// Input events for the screen under test.
ui::InputEvent move(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = at;
    return e;
}

// Input events for the screen under test.
ui::InputEvent letter(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

ui::InputEvent function_key(std::uint8_t n) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::function;
    e.number = n;
    return e;
}

// Centres of the zoom buttons.
constexpr render::Point kPlus{271, 436};
constexpr render::Point kMinus{271, 466};

// A made-up galaxy view.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = static_cast<std::uint16_t>(kGalaxy.width);
    v.height = static_cast<std::uint16_t>(kGalaxy.height);
    v.stars.push_back({.x = 300, .y = 300, .size = 0});  // screen 121, 121 in the whole view
    v.stars.push_back({.x = 600, .y = 300, .size = 1});  // 221, 121
    v.stars.push_back({.x = 900, .y = 300, .size = 2});  // 321, 121
    v.fleets.push_back({.owner = 0, .star = 0, .members = {4}});
    v.fleets.push_back({.owner = 1, .star = 1, .members = {5}});
    v.fleets.push_back({.owner = 0, .star = 2, .members = {6}});
    return v;
}

// The map screen on it.
std::unique_ptr<ui::GalaxyMapScreen> screen() {
    return std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3),
                                                 nullptr);
}

// A box over the map that records what reaches it.
class Box final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::pop(); }
    void draw(ui::Surface&) override {}
};

}  // namespace

TEST_CASE("map zoom: the scales of the steps", "[ui][galaxy][zoom]") {
    CHECK(ui::zoom_step_scale(0, 30) == 10);
    CHECK(ui::zoom_step_scale(1, 30) == 15);
    CHECK(ui::zoom_step_scale(2, 30) == 20);
    CHECK(ui::zoom_step_scale(3, 30) == 30);
    CHECK(ui::zoom_step_scale(2, 15) == 15);  // never more than the whole galaxy
}

TEST_CASE("map zoom: the frame stays in the window", "[ui][galaxy][zoom]") {
    // Verified against captures (docs/re/galaxy-map.md "Zoom"): scale 30 to 20 is a frame of 337 x 266.
    CHECK(ui::zoom_frame({39, 40}, 30, 20) == render::ClipRect{39, 40, 376, 306});
    CHECK(ui::zoom_frame({300, 300}, 30, 20) == render::ClipRect{189, 154, 526, 420});
    CHECK(ui::zoom_frame({2, 3}, 30, 20) == render::ClipRect{22, 22, 359, 288});
    CHECK(ui::zoom_frame({197, 250}, 30, 20) == render::ClipRect{197, 154, 534, 420});  // 9 pixels too far right
}

TEST_CASE("map zoom: into the frame and back", "[ui][galaxy][zoom]") {
    const ui::MapZoomView whole{};
    const ui::MapZoomView closer = ui::zoomed_into(whole, ui::zoom_frame({300, 300}, 30, 20), 30, 20);
    CHECK(closer.scale == 20);
    CHECK(closer.corner == render::Point{504, 399});
    CHECK(closer.starfield[2] == render::Point{22, 22});
    const ui::MapZoomView back = ui::zoomed_back(closer, 30, 30, 1);
    CHECK(back.scale == 0);
    CHECK(back.corner == render::Point{0, 0});
    CHECK(back.starfield[0] == render::Point{504, 399});  // the old corner, not the way moved
    CHECK(back.starfield[1] == render::Point{1008 % 640, 798 % 480});
    // One of two steps back: the corner moves a quarter of the window's size, inside the galaxy.
    const ui::MapZoomView closest{.scale = 10, .corner = {1000, 60}};
    const ui::MapZoomView middle = ui::zoomed_back(closest, 15, 30, 1);
    CHECK(middle.scale == 15);
    CHECK(middle.corner == render::Point{759, 0});
}

TEST_CASE("map zoom: a right click brings the point to the middle as far as the galaxy reaches", "[ui][galaxy][zoom]") {
    const ui::MapZoomView view{.scale = 20, .corner = {100, 100}};
    CHECK(ui::recentred({}, {100, 100}, kGalaxy) == ui::MapZoomView{});  // the whole galaxy does not move
    CHECK(ui::recentred(view, {527, 421}, kGalaxy).corner.x > 400);
    const ui::MapZoomView corner = ui::recentred(view, {22, 22}, kGalaxy);
    CHECK(corner.corner.x < 60);
    CHECK(corner.corner.y < 60);
    CHECK(corner.starfield[0] != render::Point{0, 0});
}

TEST_CASE("galaxy map: the original's zoom choice", "[ui][galaxy][zoom]") {
    ui::MapZoomView zoom;
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    m.set_zoom(&zoom);
    ui::ScreenStack stack;
    stack.push(std::move(map));
    click(stack, press(kMinus));  // the whole galaxy: nothing to go back to
    CHECK(stack.size() == 1);
    click(stack, press(kPlus));
    REQUIRE(stack.size() == 2);
    CHECK(stack.top()->name() == "map-zoom");
    // Over the map there is only the frame, no pointer; over the panel and the bar the normal one (#956).
    CHECK(stack.pointer_cursor({200, 200}) == ui::kPointerNone);
    CHECK(stack.pointer_cursor({526, 420}) == ui::kPointerNone);
    CHECK(stack.pointer_cursor({527, 200}) == ui::kPointerNormal);
    CHECK(stack.pointer_cursor({200, 421}) == ui::kPointerNormal);
    CHECK(stack.pointer_cursor({580, 300}) == ui::kPointerNormal);
    ui::InputEvent escape;
    escape.key = ui::Key::escape;
    stack.handle(escape);            // does not end the choice
    click(stack, press({60, 446}));  // nor does a button
    CHECK(stack.size() == 2);
    CHECK(m.zoom_step() == 2);
    stack.handle(letter('+'));
    CHECK(m.zoom_step() == 1);
    stack.handle(letter('-'));
    CHECK(stack.size() == 2);
    click(stack, press(kMinus));  // back at the scale shown: the choice ends
    CHECK(stack.size() == 1);
    CHECK(m.viewport().scale == 30);

    stack.handle(letter('+'));
    click(stack, press({100, 100}, ui::MouseButton::right));
    CHECK(stack.size() == 1);
    CHECK(m.viewport().scale == 30);

    click(stack, press(kPlus));
    CHECK(m.zoom_step() == 1);  // the cancelled choice is remembered
    click(stack, press(kMinus));
    click(stack, press(kMinus));
    click(stack, press(kPlus));
    CHECK(m.zoom_step() == 2);
    stack.handle(move({300, 300}));
    click(stack, press({300, 300}));
    CHECK(stack.size() == 1);
    CHECK(stack.pointer_cursor({200, 200}) == ui::kPointerNormal);
    CHECK(m.viewport().scale == 20);
    CHECK(m.viewport().x == 504);
    CHECK(zoom.corner == render::Point{504, 399});
    click(stack, press({22, 22}, ui::MouseButton::right));
    CHECK(m.viewport().x < 504);
    click(stack, press(kMinus));
    CHECK(m.viewport().scale == 30);
    CHECK(m.viewport().x == 0);
}

// Classic can load a game of the Remake, whose galaxies have scales between and beyond the original's (#1547).
TEST_CASE("galaxy map: the original's zoom comes back to the whole galaxy of every size", "[ui][galaxy][zoom]") {
    struct Size {
        std::uint16_t whole;
        std::int16_t cap;
    };
    for (const Size size : {Size{12, 0}, Size{12, 1}, Size{14, 0}, Size{15, 1}, Size{18, 1}, Size{18, 2}, Size{20, 2},
                            Size{30, 3}, Size{36, 3}, Size{42, 3}, Size{65, 3}, Size{95, 3}}) {
        INFO("whole galaxy at " << size.whole << ", step " << size.cap);
        ui::MapZoomView zoom;
        auto map = std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(size.whole, size.cap),
                                                         nullptr);
        ui::GalaxyMapScreen& m = *map;
        m.set_zoom(&zoom);
        ui::ScreenStack stack;
        stack.push(std::move(map));
        // As close as it gets, one step after the other.
        for (int n = 0; n < 4 && m.viewport().scale > 10; ++n) {
            const std::uint16_t before = m.viewport().scale;
            stack.handle(letter('+'));
            REQUIRE(stack.top()->name() == "map-zoom");
            stack.handle(move({100, 100}));
            click(stack, press({100, 100}));
            REQUIRE(stack.size() == 1);
            CHECK(m.viewport().scale < before);
        }
        CHECK(m.viewport().scale == 10);
        for (int n = 0; n < 4; ++n) {
            stack.handle(letter('-'));
        }
        CHECK(m.viewport().scale == size.whole);
        CHECK(zoom.scale == 0);
        CHECK(m.viewport().x == 0);
        CHECK(m.viewport().y == 0);
    }
}

TEST_CASE("map zoom: a galaxy lower than the window stays at its top (#1547)", "[ui][galaxy][zoom]") {
    const ui::MapExtent wide{.width = 2000, .height = 700, .whole_scale = 42};
    const ui::MapZoomView closer{.scale = 20, .corner = {300, 0}};  // the window shows 800 units of the 700
    CHECK(ui::recentred(closer, {200, 300}, wide).corner.y == 0);
    CHECK(ui::centred_at(closer, {900, 600}, wide).corner.y == 0);
}

TEST_CASE("galaxy map: the zoom buttons and keys move the Remake's camera", "[ui][galaxy][zoom]") {
    ui::MapCamera camera;
    auto map = screen();
    map->set_camera(&camera);
    CHECK(map->handle(press(kPlus)).kind == ui::Transition::Kind::stay);
    CHECK(camera.scale == 20);
    map->handle(letter('+'));
    CHECK(camera.scale == 15);
    map->handle(letter('-'));
    CHECK(camera.scale == 20);
}

// The button is held on the map while a key opens another screen, which gets its release.
TEST_CASE("galaxy map: a drag ends when another screen opens", "[ui][galaxy][zoom]") {
    ui::MapCamera camera{.scale = 10, .middle = {700, 600}};
    auto map = screen();
    map->set_camera(&camera);
    ui::ScreenStack stack;
    stack.push(std::move(map));
    stack.handle(press({300, 300}));
    stack.handle(move({290, 300}));
    const ui::MapCamera dragged = camera;
    CHECK(dragged.middle.x != 700);
    stack.push(std::make_unique<Box>());
    stack.handle(letter('x'));
    REQUIRE(stack.size() == 1);
    stack.handle(move({200, 250}));
    CHECK(camera == dragged);
    stack.handle(press({300, 300}));  // and a new one begins
    stack.handle(move({290, 300}));
    CHECK_FALSE(camera == dragged);
}

TEST_CASE("galaxy map: a click picks the first star in reach, larger stars from further away", "[ui][galaxy]") {
    auto map = screen();
    CHECK(map->star_at({121 + 12, 121}) == 0U);
    CHECK(!map->star_at({121 + 13, 121}));
    CHECK(map->star_at({221, 121 + 10}) == 1U);
    CHECK(!map->star_at({221, 121 + 11}));
    CHECK(map->star_at({321 - 8, 121}) == 2U);
    CHECK(!map->star_at({321 - 9, 121}));
    sim::GalaxyView close = galaxy();
    close.stars[1].x = 330;  // ten pixels beside star 0
    map->set_view(close);
    CHECK(map->star_at({131, 121}) == 0U);  // exactly on star 1, but star 0 comes first
}

TEST_CASE("galaxy map: the original's keys are there only in Classic", "[ui][galaxy]") {
    auto map = screen();
    std::string opened;
    const auto opens = [&](std::string name) {
        return [&opened, name] {
            opened = name;
            return ui::Transition::stay();
        };
    };
    map->set_colonies_handler(opens("colonies"));
    map->set_planets_handler(opens("planets"));
    map->set_fleets_handler(opens("fleets"));
    map->set_leaders_handler(opens("leaders"));
    map->set_diplomacy_handler(opens("races"));
    map->set_info_handler(opens("info"));
    map->set_turn_handler(opens("turn"));
    map->handle(letter('c'));
    CHECK(opened.empty());
    std::vector<std::size_t> fleets;
    std::vector<std::size_t> stars;
    map->set_fleet_handler([&](ui::GalaxyMapScreen&, std::size_t icon, render::Point) {
        fleets.push_back(icon);
        return ui::Transition::stay();
    });
    map->set_star_handler([&](std::size_t star, render::Point) {
        stars.push_back(star);
        return ui::Transition::stay();
    });
    map->handle(function_key(1));
    CHECK(fleets.empty());

    map->set_original_keys(
        {.own_star = [](std::size_t star) { return star != 1; }, .relocations = opens("relocations")});
    for (const auto& [key, name] : std::vector<std::pair<char, std::string>>{{'c', "colonies"},
                                                                             {'p', "planets"},
                                                                             {'f', "fleets"},
                                                                             {'l', "leaders"},
                                                                             {'r', "races"},
                                                                             {'i', "info"},
                                                                             {'t', "turn"}}) {
        map->handle(letter(key));
        CHECK(opened == name);
        // A field of the original has its key as a capital letter (0x11c83d): Shift makes no difference, TURN included.
        opened.clear();
        ui::InputEvent capital = letter(key);
        capital.shift = true;
        map->handle(capital);
        CHECK(opened == name);
    }
    map->handle(function_key(4));
    CHECK(opened == "relocations");
    map->handle(function_key(1));
    map->handle(function_key(1));
    map->handle(function_key(1));
    map->handle(function_key(2));
    CHECK(fleets == std::vector<std::size_t>{2, 0, 2, 0});  // down the list; the foreign fleet is left out
    map->handle(function_key(5));
    map->handle(function_key(5));
    map->handle(function_key(6));
    CHECK(stars == std::vector<std::size_t>{2, 0, 2});  // F5 goes down the list too
}

TEST_CASE("galaxy map: F1 and F2 follow the fleets' first ships, not the icons", "[ui][galaxy][keys]") {
    sim::GalaxyView view = galaxy();
    view.fleets[0].members = {9, 12};
    view.fleets[2].members = {3};
    view.fleets.push_back({.owner = 1, .star = 0, .members = {7}});
    ui::GalaxyMapScreen map(view, ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3), nullptr);
    std::vector<std::size_t> fleets;
    map.set_original_keys({});
    map.set_fleet_handler([&](ui::GalaxyMapScreen&, std::size_t icon, render::Point) {
        fleets.push_back(icon);
        return ui::Transition::stay();
    });
    map.handle(function_key(1));
    map.handle(function_key(1));
    map.handle(function_key(2));
    CHECK(fleets == std::vector<std::size_t>{0, 2, 0});
    // Over the panel of another empire's fleet they walk that empire's fleets; the panel is closed first.
    map.set_selected_fleet(1);
    CHECK(map.pass_for(function_key(2)) == BoxPass::close);
    map.set_selected_fleet(std::nullopt);
    map.handle(function_key(2));
    map.handle(function_key(2));
    CHECK(fleets == std::vector<std::size_t>{0, 2, 0, 1, 0});
}

TEST_CASE("galaxy map: F4 with several relocations sends them all to the star clicked next", "[ui][galaxy][keys]") {
    auto map = screen();
    std::vector<std::size_t> targets;
    std::size_t opened = 0;
    std::size_t notices = 0;
    std::size_t relocations = 2;
    const auto set_keys = [&] {
        map->set_original_keys({.relocations =
                                    [&] {
                                        ++notices;
                                        return ui::Transition::stay();
                                    },
                                .relocation_count = [&] { return relocations; },
                                .relocate_all =
                                    [&](std::size_t star) {
                                        targets.push_back(star);
                                        return ui::Transition::stay();
                                    }});
    };
    set_keys();
    map->set_star_handler([&](std::size_t, render::Point) {
        ++opened;
        return ui::Transition::stay();
    });
    const render::Point star{221, 121};
    CHECK(map->pointer_cursor(star) == ui::kPointerNormal);

    map->handle(function_key(4));
    map->handle(function_key(4));  // it stays on
    CHECK(map->pointer_cursor(star) == ui::kPointerTo);
    CHECK(map->pointer_cursor({600, 100}) == ui::kPointerNo);
    map->handle(press(star));
    CHECK(targets == std::vector<std::size_t>{1});
    CHECK(opened == 0);
    CHECK(map->pointer_cursor(star) == ui::kPointerNormal);
    map->handle(press(star));  // once only
    CHECK(opened == 1);

    // Another function key or a right click ends it; only the pointer stays, as in the original.
    map->handle(function_key(4));
    map->handle(function_key(3));
    CHECK(map->pointer_cursor(star) == ui::kPointerTo);
    map->handle(press(star));
    CHECK(targets.size() == 1);
    CHECK(opened == 2);
    map->handle(function_key(4));
    map->handle(press({400, 300}, ui::MouseButton::right));
    map->handle(press(star));
    CHECK(targets.size() == 1);

    relocations = 1;
    map->handle(function_key(4));
    CHECK(notices == 1);
}

TEST_CASE("galaxy map: Alt and a function key are handed on, in Classic only", "[ui][galaxy][keys]") {
    auto map = screen();
    std::vector<int> pressed;
    const auto press_all = [&map] {
        for (std::uint8_t number = 8; number <= 10; ++number) {
            ui::InputEvent e = function_key(number);
            e.alt = true;
            map->handle(e);
        }
        map->handle(function_key(8));
    };
    press_all();  // the Remake's map has no such keys
    CHECK(pressed.empty());
    map->set_original_keys({.with_alt = [&](int number) {
        pressed.push_back(number);
        return ui::Transition::stay();
    }});
    press_all();
    CHECK(pressed == std::vector<int>{8, 9, 10});
}

TEST_CASE("galaxy map: F9 measures between two stars", "[ui][galaxy][keys]") {
    auto map = screen();
    std::vector<std::pair<std::size_t, std::size_t>> measured;
    ui::MapDistanceScreen distance(*map, [&](std::size_t from, std::size_t to) {
        measured.emplace_back(from, to);
        return ui::StarDistance{};
    });
    CHECK(distance.disables_map());
    CHECK(distance.pointer_cursor({121, 121}) == ui::kPointerFrom);
    distance.handle(move({121, 121}));
    CHECK(measured.empty());
    distance.handle(press({121, 121}));
    CHECK(distance.pointer_cursor({121, 121}) == ui::kPointerTo);
    CHECK(distance.pointer_cursor({600, 100}) == ui::kPointerNormal);
    distance.handle(move({321, 121}));
    CHECK(measured == std::vector<std::pair<std::size_t, std::size_t>>{{0, 2}});
    CHECK(distance.handle(function_key(9)).kind == ui::Transition::Kind::pop);
    CHECK(distance.handle(press({321, 121}, ui::MouseButton::right)).kind == ui::Transition::Kind::pop);
    CHECK(distance.handle(letter('x')).kind == ui::Transition::Kind::stay);
}

TEST_CASE("galaxy map: what a box over it hands down", "[ui][galaxy]") {
    auto map = screen();
    CHECK(map->pass_for(press({121, 121})) == BoxPass::close);  // a star
    CHECK(map->pass_for(press({400, 300})) == BoxPass::none);   // empty space
    CHECK(map->pass_for(press({60, 446})) == BoxPass::hide);    // COLONIES
    CHECK(map->pass_for(press({580, 455})) == BoxPass::close);  // TURN
    CHECK(map->ends_turn(press({580, 455})));
    CHECK_FALSE(map->ends_turn(press({580, 380})));
    CHECK_FALSE(map->ends_turn(press({580, 455}, ui::MouseButton::right)));
    CHECK_FALSE(map->ends_turn(letter('t')));                                         // not in Remake
    CHECK(map->pass_for(press({580, 80})) == BoxPass::close);                         // the tax box
    CHECK(map->pass_for(press({580, 155})) == BoxPass::hide);                         // the command summary
    CHECK(map->pass_for(press({580, 80}, ui::MouseButton::right)) == BoxPass::hide);  // its help window
    CHECK(map->pass_for(press({121, 121}, ui::MouseButton::right)) == BoxPass::none);
    CHECK(map->pass_for(press(kPlus)) == BoxPass::aside);
    CHECK(map->pass_for(letter('-')) == BoxPass::aside);
    CHECK(map->pass_for(letter('c')) == BoxPass::none);
    map->set_original_keys({});
    CHECK(map->pass_for(letter('c')) == BoxPass::hide);
    CHECK(map->ends_turn(letter('t')));
    CHECK(map->pass_for(function_key(1)) == BoxPass::close);
    CHECK(map->pass_for(function_key(4)) == BoxPass::keep);
    // Tried in the original with a star box and a fleet panel (2026-12-28, #2065).
    for (const int number : {2, 5, 6}) {
        CHECK(map->pass_for(function_key(static_cast<std::uint8_t>(number))) == BoxPass::close);
    }
    for (const int number : {3, 7, 8, 10}) {
        CHECK(map->pass_for(function_key(static_cast<std::uint8_t>(number))) == BoxPass::keep);
    }
    CHECK(map->pass_for(function_key(9)) == BoxPass::hide);
    ui::InputEvent alt = function_key(1);
    alt.alt = true;
    CHECK(map->pass_for(alt) == BoxPass::keep);
}

// docs/re/galaxy-map.md "With a box open": the map moves, the box stays at its old place.
TEST_CASE("galaxy map: Classic's right click moves the zoomed map under a box", "[ui][galaxy][zoom]") {
    auto map = screen();
    const ui::InputEvent beside = press({400, 300}, ui::MouseButton::right);
    CHECK(map->pass_for(beside) == BoxPass::none);  // the Remake drags with that button
    ui::MapZoomView zoom{.scale = 20, .corner = {504, 399}};
    map->set_zoom(&zoom);
    CHECK(map->pass_for(beside) == BoxPass::aside);
    CHECK(map->pass_for(press({580, 80}, ui::MouseButton::right)) == BoxPass::hide);  // a help window
    CHECK(map->pass_for(press({60, 446}, ui::MouseButton::right)) == BoxPass::none);
}

TEST_CASE("galaxy map: a fleet in a colour that was not on the map asks for its icon", "[ui][galaxy]") {
    auto icon = std::make_shared<render::Sprite>();
    icon->size = {9, 9};
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->fleet_icons[0].fill(icon);
    ui::GalaxyMapScreen map(galaxy(), ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3), art);
    CHECK_FALSE(map.lacks_icons(map.view()));
    sim::GalaxyView more = galaxy();
    more.fleets.push_back({.owner = 2, .picture = 3, .star = 1, .members = {7}});
    CHECK(map.lacks_icons(more));
    auto fresh = std::make_shared<ui::GalaxyMapArt>(*art);
    fresh->fleet_icons[3].fill(icon);
    map.set_art(fresh);
    CHECK_FALSE(map.lacks_icons(more));
}

TEST_CASE("fleet panel: the map under it stays usable", "[ui][galaxy][fleet-panel]") {
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    int colonies = 0;
    m.set_colonies_handler([&] {
        ++colonies;
        return ui::Transition::push(std::make_unique<Box>());
    });
    ui::ScreenStack stack;
    stack.push(std::move(map));
    int closed = 0;
    int reopened = 0;
    std::vector<std::size_t> opened;
    std::vector<std::size_t> ordered;
    const auto hooks = [&] {
        ui::FleetPanelHooks h;
        h.star_at = [&m](render::Point at) { return m.star_at(at); };
        h.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
        h.closed = [&closed] { ++closed; };
        h.open_star = [&opened](std::size_t star) {
            opened.push_back(star);
            return ui::Transition::push(std::make_unique<Box>());
        };
        h.reopen = [&reopened] {
            ++reopened;
            return ui::Transition::pop();
        };
        h.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
        h.order = [&ordered](const std::vector<std::uint16_t>&, std::size_t star, const std::vector<std::uint16_t>&,
                             std::optional<std::size_t>) {
            ordered.push_back(star);
            return std::optional<sim::FleetPanelView>{};
        };
        return h;
    };
    const auto art = std::make_shared<ui::FleetPanelArt>();
    sim::FleetPanelView fleet;
    fleet.ships.resize(1);
    const auto open = [&](bool own, bool takes_orders) {
        fleet.owner = own ? 0 : 1;
        fleet.first_mode = 1;
        fleet.takes_orders = takes_orders;
        stack.push(std::make_unique<ui::FleetPanel>(fleet, art, render::Point{121, 121}, hooks()));
    };
    open(true, true);  // in flight, but in reach of orders
    stack.handle(press({221, 121}));
    CHECK(ordered == std::vector<std::size_t>{1});
    CHECK(opened.empty());
    CHECK(stack.size() == 1);

    open(true, false);  // out of reach: a star opens its box in place of the panel
    stack.handle(press({221, 121}));
    CHECK(ordered.size() == 1);
    CHECK(opened == std::vector<std::size_t>{1});
    REQUIRE(stack.size() == 2);
    CHECK(stack.top()->name() == "box");
    stack.handle(letter('x'));

    open(false, true);  // a foreign fleet never takes orders
    stack.handle(press({121, 121}));
    CHECK(opened == std::vector<std::size_t>{1, 0});
    stack.handle(letter('x'));
    CHECK(stack.size() == 1);

    open(true, true);
    closed = 0;
    click(stack, press({60, 446}));  // COLONIES opens over the panel, which comes back anew afterwards
    CHECK(colonies == 1);
    CHECK(stack.size() == 3);
    CHECK(reopened == 0);
    stack.handle(letter('x'));
    CHECK(reopened == 1);
    CHECK(stack.size() == 1);
    CHECK(closed == 0);
}

TEST_CASE("star box: other stars, buttons and its ship icons", "[ui][galaxy][popup]") {
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    std::vector<std::size_t> stars;
    m.set_star_handler([&](std::size_t star, render::Point) {
        stars.push_back(star);
        return ui::Transition::push(std::make_unique<Box>());
    });
    ui::ScreenStack stack;
    stack.push(std::move(map));
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    ui::PopupIcon icon;
    icon.owner = 3;
    icon.field = {10, 240, 30, 20};
    art->ships.push_back(icon);
    const render::Point origin{180, 150};
    std::vector<int> owners;
    const auto open = [&] {
        auto box = std::make_unique<ui::StarSystemPopup>(art, origin, nullptr);
        box->set_map_hooks({.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); },
                            .open_fleet =
                                [&owners](std::uint8_t owner) {
                                    owners.push_back(owner);
                                    return ui::Transition::push(std::make_unique<Box>());
                                }});
        stack.push(std::move(box));
    };
    open();
    click(stack, press({100, 300}));  // empty space: nothing, as before
    CHECK(stack.size() == 2);
    CHECK(stack.top()->name() == "star-system-popup");
    stack.handle(press({321, 121}));
    CHECK(stars == std::vector<std::size_t>{2});
    REQUIRE(stack.size() == 2);
    CHECK(stack.top()->name() == "box");
    stack.handle(letter('x'));
    open();
    click(stack, press({origin.x + 15, origin.y + 245}));
    CHECK(owners == std::vector<int>{3});
    CHECK(stack.size() == 2);
    CHECK(stack.top()->name() == "box");
}

TEST_CASE("star box: Classic's box is dragged by its title, with the right button down to the title (#986)",
          "[ui][galaxy][popup]") {
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    ui::ScreenStack stack;
    stack.push(std::move(map));
    const render::Point origin{180, 148};
    ui::StarSystemPopup* box = nullptr;
    const auto open = [&](bool movable) {
        auto made = std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(), origin, nullptr);
        made->set_map_hooks(
            {.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); }, .star = 1, .movable = movable});
        box = made.get();
        stack.push(std::move(made));
    };
    const auto let_go = [&stack](render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e = press(at, button);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    };
    // Four drags recorded in the original: where the button went down, where the pointer was, the box's place after.
    open(true);
    stack.handle(press({345, 165}));
    CHECK_FALSE(box->live_box());  // the map below stands still
    CHECK(box->holds_map());
    stack.handle(move({342, 164}));
    stack.handle(move({340, 163}));
    CHECK(box->origin() == render::Point{175, 146});
    let_go({340, 163});
    CHECK(box->live_box());
    CHECK_FALSE(box->holds_map());
    stack.handle(move({300, 300}));  // let go: it stays
    CHECK(box->origin() == render::Point{175, 146});
    stack.handle(press({340, 163}));
    stack.handle(move({30, 30}));  // far up to the left: whole inside the map window
    let_go({30, 30});
    CHECK(box->origin() == render::Point{22, 22});
    stack.handle(press({200, 40}, ui::MouseButton::right));
    stack.handle(move({500, 420}));
    let_go({500, 420}, ui::MouseButton::right);
    CHECK(box->origin() == render::Point{180, 378});  // only the title looks out
    CHECK(box->live_box()->box == render::Rect{180, 378, 347, 44});
    // Its hidden part takes no click: the buttons of the bar below work.
    CHECK(m.pass_for(press({340, 446})) == BoxPass::hide);
    CHECK(box->handle(press({340, 446})).kind != ui::Transition::Kind::stay);
    stack.handle(press({310, 393}));  // the left button brings it back whole
    stack.handle(move({315, 358}));
    let_go({315, 358});
    CHECK(box->origin() == render::Point{180, 148});
    stack.request(ui::Transition::pop());
    // The Remake's box stays where it is.
    open(false);
    stack.handle(press({345, 165}));
    stack.handle(move({300, 100}));
    let_go({300, 100});
    CHECK(box->origin() == origin);
}

// The end of a drag is no click (#986): seen in the original over TURN and COLONIES. Both boxes, both mouse buttons.
TEST_CASE("star box and fleet panel: letting a dragged box go over a button clicks nothing (#986)",
          "[ui][galaxy][popup][fleet-panel]") {
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    int clicks = 0;
    m.set_turn_handler([&clicks]() {
        ++clicks;
        return ui::Transition::stay();
    });
    m.set_colonies_handler([&clicks]() {
        ++clicks;
        return ui::Transition::stay();
    });
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::move(map));
    const auto pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
    const auto let_go = [&stack](render::Point at, ui::MouseButton button) {
        ui::InputEvent e = press(at, button);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    };
    static constexpr render::Point kColonies{60, 446};
    static constexpr render::Point kTurn{573, 458};
    const auto button = GENERATE(ui::MouseButton::left, ui::MouseButton::right);
    const bool star = GENERATE(true, false);
    const render::Point target = GENERATE(kColonies, kTurn);
    const auto fleet_art = std::make_shared<ui::FleetPanelArt>();
    render::Point title{345, 165};
    if (star) {
        auto box = std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(),
                                                         render::Point{180, 148}, nullptr);
        box->set_map_hooks({.pass = pass, .star = 1, .movable = true});
        stack.push(std::move(box));
    } else {
        sim::FleetPanelView fleet;
        fleet.ships.resize(1);
        ui::FleetPanelHooks hooks;
        hooks.pass = pass;
        hooks.movable = true;
        auto panel = std::make_unique<ui::FleetPanel>(fleet, fleet_art, render::Point{121, 121}, hooks);
        title = {panel->place().x + 60, panel->place().y + 14};
        stack.push(std::move(panel));
    }
    CAPTURE(star, target.x, button == ui::MouseButton::left);
    stack.handle(press(title, button));
    REQUIRE(stack.top()->holds_map());
    stack.handle(move(target));
    // The other button of the mouse does nothing while the box is held.
    const auto other = button == ui::MouseButton::left ? ui::MouseButton::right : ui::MouseButton::left;
    stack.handle(press(target, other));
    let_go(target, other);
    CHECK(stack.top()->holds_map());
    CHECK(clicks == 0);
    let_go(target, button);
    CHECK_FALSE(stack.top()->holds_map());
    CHECK(clicks == 0);
    CHECK(stack.size() == 2);  // the box is still open
    // The rule of every other press stays: from an empty place onto a button is a click.
    stack.handle(press({30, 30}));
    stack.handle(move(target));
    let_go(target, ui::MouseButton::left);
    CHECK(clicks == 1);
}

// Pulled down to the edge the box stops while the pointer goes on, here onto its own CLOSE.
TEST_CASE("star box: letting it go over its own CLOSE does not close it (#986)", "[ui][popup]") {
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::move(map));
    auto made = std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(),
                                                      render::Point{180, 148}, nullptr);
    ui::StarSystemPopup* const box = made.get();
    box->set_map_hooks({.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); }, .star = 1, .movable = true});
    stack.push(std::move(made));
    stack.handle(press({345, 165}));
    const render::Rect close{box->origin().x + ui::kPopupCloseButton.x, box->origin().y + ui::kPopupCloseButton.y,
                             ui::kPopupCloseButton.w, ui::kPopupCloseButton.h};
    const render::Point on_close{close.x + close.w / 2, close.y + close.h / 2};
    stack.handle(move(on_close));
    CAPTURE(box->origin().x, box->origin().y, on_close.x, on_close.y);
    ui::InputEvent up = press(on_close);
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
    REQUIRE(stack.size() == 2);
    CHECK_FALSE(box->holds_map());
}

// A zoomed map has fleets beyond its window: under the panel and the buttons there is no icon (#697).
TEST_CASE("galaxy map: a fleet outside the zoomed map window has no icon under the pointer", "[ui][galaxy]") {
    auto icon = std::make_shared<render::Sprite>();
    icon->size = {9, 9};
    auto art = std::make_shared<ui::GalaxyMapArt>();
    for (auto& picture : art->fleet_icons[0]) {
        picture = icon;
    }
    sim::GalaxyView view = galaxy();
    view.stars.clear();
    view.fleets.clear();
    for (std::uint16_t x = 0; x < kGalaxy.width; x += 20) {
        view.stars.push_back({.x = x, .y = 600, .size = 0});
        view.fleets.push_back({.owner = 0, .star = static_cast<std::uint16_t>(view.stars.size() - 1), .members = {4}});
    }
    ui::GalaxyMapScreen map(view, ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3), art);
    ui::MapCamera camera{.scale = 10, .middle = {700, 600}};
    map.set_camera(&camera);
    const render::ClipRect area = map.map_area();
    int inside = 0;
    for (std::int32_t y = 150; y < 300; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool on_map = x >= area.x1 && x <= area.x2;
            const bool found = map.icon_at({x, y}).has_value();
            inside += on_map && found ? 1 : 0;
            if (!on_map && found) {
                CAPTURE(x, y);
                CHECK_FALSE(found);
                x = 640;
                y = 300;
            }
        }
    }
    CHECK(inside > 0);
}

TEST_CASE("star box: Classic's first box names a belt found round the corner of the box before (#1034)",
          "[ui][galaxy][popup]") {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    ui::PopupPlanet planet;
    planet.kind = 3;
    planet.orbit = 0;
    art->planets.push_back(planet);
    ui::PopupPlanet belt;
    belt.kind = 1;
    belt.orbit = 2;
    art->planets.push_back(belt);
    // The place of the running original (1.31, 2026-12-25): a star at (215, 173), its box at (180, 148).
    const render::Point pointer{215, 173}, origin{180, 148};
    const auto found = ui::popup_belt_by_corner(*art, {0, 0}, pointer);
    REQUIRE(found.has_value());
    CHECK(*found == 1);
    CHECK_FALSE(ui::popup_belt_by_corner(*art, origin, pointer).has_value());       // once the box is drawn: none
    CHECK_FALSE(ui::popup_belt_by_corner(*art, {300, 0}, pointer).has_value());     // beside the box before
    CHECK_FALSE(ui::popup_hover_at(*art, origin, pointer, {}).planet.has_value());  // the title of the box

    const auto corner = std::make_shared<render::Point>();
    const auto open = [&](bool classic) {
        auto box = std::make_unique<ui::StarSystemPopup>(art, origin, nullptr);
        if (classic) {
            box->open_like_original(corner, pointer);
        }
        return box;
    };
    CHECK_FALSE(open(false)->hover().planet.has_value());  // the Remake names what the pointer is on
    const auto first = open(true);
    CHECK(first->hover().planet == std::optional<std::size_t>{1});
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {pointer.x + 1, pointer.y};
    first->handle(e);
    CHECK_FALSE(first->hover().planet.has_value());
    // A press on the title at another place says that the pointer has moved, too; without a movement the text stays.
    const auto dragged = open(true);
    dragged->set_map_hooks({.movable = true});
    e.pos = pointer;
    dragged->handle(e);
    CHECK(dragged->hover().planet == std::optional<std::size_t>{1});
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {345, 165};
    dragged->handle(e);
    CHECK_FALSE(dragged->hover().planet.has_value());
    *corner = origin;  // it has been drawn
    CHECK_FALSE(open(true)->hover().planet.has_value());
}

TEST_CASE("map zoom: the dimmed map takes colours a box has left, until another screen was open (#1035)",
          "[ui][galaxy][zoom]") {
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->base_palette.fill({0, 63, 0});
    art->base_palette[0] = {0, 0, 0};
    art->base_palette[1] = {0, 3, 0};
    ui::GalaxyMapScreen map(galaxy(), ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3), art);
    CHECK(map.left_palette() == nullptr);
    const auto ground = [&] {  // the empty space beside the frame
        ui::Surface surface;
        surface.set_palette(art->base_palette);
        ui::draw_zoom_frame(surface, {100, 100, 200, 200}, 0, map.left_palette());
        return surface.pixels().at({50, 50});
    };
    CHECK(ground() == 1);
    map.leave_colours([](formats::Vga6Palette& p) { p[192] = {0, 0, 1}; });
    REQUIRE(map.left_palette() != nullptr);
    CHECK(ground() == 192);
    map.leave_colours([](formats::Vga6Palette& p) { p[193] = {5, 5, 5}; });  // the next box: the others stay
    CHECK(ground() == 192);
    map.shown_again();
    CHECK(map.left_palette() == nullptr);
    CHECK(ground() == 1);
}

// The numbers of the original with the tax box over the map (2026-12-26, #809).
TEST_CASE("map zoom: the view goes to the star of a window at once", "[ui][galaxy-map]") {
    const ui::MapExtent galaxy{.width = 759, .height = 600, .whole_scale = 15};
    ui::MapZoomView view{.scale = 10, .corner = {150, 0}};
    view.starfield.fill({22, 22});
    const ui::MapZoomView at = ui::centred_at(view, {514, 37}, galaxy);
    CHECK(at.scale == 10);
    CHECK(at.corner == render::Point{253, 0});
    CHECK(at.starfield[0] == render::Point{125, 22});
    CHECK(at.starfield[2] == render::Point{434, 22});
    CHECK(ui::centred_at(at, {514, 37}, galaxy) == at);
    CHECK(ui::centred_at(view, {380, 300}, galaxy).corner == render::Point{127, 100});
    CHECK(ui::centred_at({}, {514, 37}, galaxy) == ui::MapZoomView{});  // the whole galaxy does not move
}

TEST_CASE("galaxy map: the picture stands still while it fades out (#1453)", "[ui][galaxy][zoom]") {
    auto map = screen();
    ui::GalaxyMapScreen& shown = *map;
    ui::MapZoomView zoom{.scale = 10, .corner = {100, 100}};
    int treasury = 50;
    map->set_zoom(&zoom);
    map->set_values_source([&treasury] { return std::optional{sim::MapValues{.treasury = treasury}}; });
    ui::ScreenStack stack;
    stack.push(std::move(map));
    ui::Surface surface;
    stack.draw(surface);
    REQUIRE(shown.viewport().x == 100);
    // The view and the numbers belong to somebody else already when the fade begins.
    zoom = {};
    treasury = 9;
    stack.request(ui::Transition::push(std::make_unique<Box>()).fading(true, false));
    REQUIRE(stack.fading());
    stack.draw(surface);
    CHECK(shown.viewport().x == 100);
    CHECK(shown.viewport().scale == 10);
    REQUIRE(shown.view().values.has_value());
    CHECK(shown.view().values->treasury == 50);
    for (int n = 0; n < 60; ++n) {
        stack.tick();
    }
    REQUIRE_FALSE(stack.fading());
    stack.draw(surface);  // still there below what has opened: it goes on
    CHECK(shown.viewport().x == 0);
    CHECK(shown.view().values->treasury == 9);
}

TEST_CASE("a double click on RETURN ends no turn with a box open on the map, in the Remake (#1505)",
          "[ui][galaxy][popup][fleet-panel]") {
    // A list that closes with a click, over a box of the map.
    struct List final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "list"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.fill(1); }
    };
    constexpr render::Point kReturn{580, 455};
    const bool panel = GENERATE(false, true);
    const bool original = GENERATE(false, true);
    INFO("fleet panel " << panel << ", original keys " << original);
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    int turns = 0;
    m.set_turn_handler([&turns] {
        ++turns;
        return ui::Transition::stay();
    });
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(map));
    const auto open = [&] {
        if (panel) {
            sim::FleetPanelView fleet;
            fleet.ships.resize(1);
            ui::FleetPanelHooks h;
            h.star_at = [&m](render::Point at) { return m.star_at(at); };
            h.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
            stack.push(std::make_unique<ui::FleetPanel>(fleet, std::make_shared<ui::FleetPanelArt>(),
                                                        render::Point{121, 121}, std::move(h)));
        } else {
            auto box = std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(),
                                                             render::Point{180, 150}, nullptr);
            box->set_map_hooks({.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); }});
            stack.push(std::move(box));
        }
        stack.push(std::make_unique<List>());
    };
    open();
    click(stack, press(kReturn));
    REQUIRE(stack.size() == 2);
    click(stack, press(kReturn));
    CHECK(turns == (original ? 1 : 0));
    for (int n = 0; n < 40; ++n) {
        stack.tick();
    }
    click(stack, press(kReturn));  // later the click is meant
    CHECK(turns == (original ? 2 : 1));
}

TEST_CASE("lost press: galaxy map (#1507)", "[ui][lost-press]") {
    // Dragged by the left and by the right button: the camera stays where it was let go.
    static ui::MapCamera camera;
    lost_press::check<ui::GalaxyMapScreen>([] {
        camera = {.scale = 10, .middle = {600, 500}};
        auto out = screen();
        out->set_camera(&camera);
        return out;
    });
    for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
        INFO("button " << static_cast<int>(button));
        camera = {.scale = 10, .middle = {600, 500}};
        ui::ScreenStack stack;
        auto map = screen();
        map->set_camera(&camera);
        stack.push(std::move(map));
        stack.handle(press({300, 250}, button));
        stack.handle(move({280, 230}));
        const ui::MapCamera dragged = camera;
        REQUIRE_FALSE((dragged == ui::MapCamera{.scale = 10, .middle = {600, 500}}));
        stack.forget_press();
        stack.handle(move({200, 150}));
        CHECK(camera == dragged);
        ui::InputEvent up = press({200, 150}, button);
        up.type = ui::InputEvent::Type::mouse_up;
        stack.handle(up);
        stack.handle(move({250, 100}));
        CHECK(camera == dragged);
    }
}

namespace {

// The Remake's map with everything that can be pressed; `did` tells what was.
std::unique_ptr<ui::GalaxyMapScreen> remake_map(sim::GalaxyView view, ui::MapCamera& camera,
                                                std::vector<std::string>& did) {
    auto map = std::make_unique<ui::GalaxyMapScreen>(
        std::move(view), ui::MapViewport::whole_galaxy(static_cast<std::uint16_t>(kGalaxy.whole_scale), 3), [] {
            auto art = std::make_shared<ui::GalaxyMapArt>();  // the fleets have icons, nothing else is drawn
            auto icon = std::make_shared<render::Sprite>();
            icon->size = {12, 8};
            icon->coding = render::Sprite::Coding::raw;
            icon->bytes.assign(96, 7);
            for (std::size_t step = 0; step < ui::kSpriteSteps; ++step) {
                art->fleet_icons[0][step] = icon;
                art->fleet_anchors[step] = icon;
            }
            return art;
        }());
    const auto note = [&did](const char* what) {
        return [&did, what] {
            did.emplace_back(what);
            return ui::Transition::stay();
        };
    };
    map->set_camera(&camera);
    map->set_game_handler(note("game"), true);
    map->set_colonies_handler(note("colonies"));
    map->set_planets_handler(note("planets"));
    map->set_fleets_handler(note("fleets"));
    map->set_leaders_handler(note("leaders"));
    map->set_diplomacy_handler(note("races"));
    map->set_info_handler(note("info"));
    map->set_turn_handler(note("turn"));
    map->set_research_handler(note("research"));
    map->set_value_box_handler([&did](ui::ValueBox box) {
        did.push_back("number " + std::to_string(static_cast<int>(box)));
        return ui::Transition::stay();
    });
    map->set_star_handler([&did](std::size_t star, render::Point) {
        did.push_back("star " + std::to_string(star));
        return ui::Transition::stay();
    });
    map->set_fleet_handler([&did](ui::GalaxyMapScreen& on, std::size_t icon, render::Point) {
        did.push_back("fleet " + std::to_string(on.view().fleets.at(icon).members.front()));
        return ui::Transition::stay();
    });
    return map;
}

ui::InputEvent named(ui::Key k, bool shift = false) {
    ui::InputEvent e;
    e.key = k;
    e.shift = shift;
    return e;
}

// Scattered stars, ships at every third one, some at both of its places, and some under way.
sim::GalaxyView scattered(std::uint32_t seed, std::size_t count) {
    sim::GalaxyView v = galaxy();
    v.stars.clear();
    v.fleets.clear();
    const auto next = [&seed](std::uint32_t below) {
        seed = seed * 1103515245U + 12345U;
        return static_cast<std::int16_t>((seed >> 16U) % below);
    };
    while (v.stars.size() < count) {
        sim::StarSight s{};
        s.x = static_cast<decltype(s.x)>(20 + next(1450));
        s.y = static_cast<decltype(s.y)>(20 + next(1130));
        s.size = static_cast<std::uint8_t>(next(3));
        v.stars.push_back(s);
    }
    std::uint16_t ship = 0;
    for (std::uint16_t star = 0; star < count; star = static_cast<std::uint16_t>(star + 3)) {
        for (const auto spot : {sim::FleetSpot::star_primary, sim::FleetSpot::star_second}) {
            if (spot == sim::FleetSpot::star_primary || star % 2 == 0) {
                sim::FleetSight f{};
                f.owner = spot == sim::FleetSpot::star_primary ? std::uint8_t{0} : std::uint8_t{1};
                f.star = star;
                f.spot = spot;
                f.members = {ship++};
                v.fleets.push_back(f);
            }
        }
    }
    for (int n = 0; n < 4; ++n) {
        sim::FleetSight f{};
        f.spot = sim::FleetSpot::in_transit;
        f.x = static_cast<decltype(f.x)>(20 + next(1450));
        f.y = static_cast<decltype(f.y)>(20 + next(1130));
        f.members = {ship++};
        v.fleets.push_back(f);
    }
    return v;
}

}  // namespace

TEST_CASE(
    "map with keys: Tab goes through five areas, the arrows stay in one, Enter ends the turn only on TURN (#1801)",
    "[ui][galaxy][mark]") {
    using ui::Key;
    std::vector<std::string> did;
    ui::MapCamera camera;
    std::optional<std::size_t> last;
    auto made = remake_map(galaxy(), camera, did);
    made->set_light(&last, std::size_t{1});
    ui::GalaxyMapScreen& map = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.wait(1);
    const auto pressed = [&] {
        did.clear();
        walk.press({Key::enter});
        return did.empty() ? std::string{} : did.back();
    };
    walk.press({Key::down});  // only shows the light, on the home star
    CHECK(map.marked_name() == std::int64_t{1});
    CHECK(pressed() == "star 1");
    walk.press({Key::tab});
    CHECK(pressed() == "number 0");
    walk.press({Key::down});
    CHECK(pressed() == "number 1");
    walk.press({Key::up, Key::up});  // round to the last one
    CHECK(pressed() == "research");
    walk.press({Key::left, Key::right});
    CHECK(pressed() == "research");
    walk.press({Key::tab});
    CHECK(pressed() == "colonies");
    walk.press({Key::right, Key::right, Key::right});
    CHECK(pressed() == "leaders");
    const std::uint16_t whole = map.viewport().scale;
    walk.press({Key::up});  // ZOOM, and the light stays
    CHECK(map.viewport().scale < whole);
    CHECK(pressed() == "leaders");
    walk.press({Key::down});
    CHECK(map.viewport().scale == whole);
    walk.press({Key::tab});
    CHECK(pressed() == "turn");
    walk.press({Key::left, Key::right, Key::up, Key::down});
    CHECK(pressed() == "turn");
    walk.press({Key::tab});
    CHECK(pressed() == "game");
    walk.press({Key::tab});
    CHECK(map.marked_name() == std::int64_t{1});  // back where it was
    walk.stack.handle(named(Key::tab, true));
    CHECK(pressed() == "game");
    walk.stack.handle(named(Key::tab, true));
    CHECK(pressed() == "turn");
    walk.stack.handle(named(Key::tab, true));
    CHECK(pressed() == "leaders");  // where it stood in the bar
    walk.press({Key::escape});
    CHECK(did.back() == "game");
}

TEST_CASE(
    "map with keys: every star and fleet can be reached and pressed, whole and enlarged; the map moves along (#1801)",
    "[ui][galaxy][mark]") {
    using ui::Key;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        const bool enlarged = seed % 2 == 0;
        CAPTURE(seed, enlarged);
        std::vector<std::string> did;
        ui::MapCamera camera;
        std::optional<std::size_t> last;
        auto made = remake_map(scattered(seed, 20 + 10 * (seed % 5)), camera, did);
        made->set_light(&last, std::size_t{0});
        ui::GalaxyMapScreen& map = *made;
        ui::ScreenStack stack;
        stack.push(std::move(made));
        for (int n = 0; enlarged && n < 3; ++n) {
            stack.handle(letter('+'));
        }
        stack.tick();
        stack.handle(named(Key::down));
        stack.tick();
        REQUIRE(map.marked_name());
        // Breadth first, by the way the program itself takes.
        std::vector<std::int64_t> open{*map.marked_name()};
        std::set<std::int64_t> seen{open.front()};
        while (!open.empty()) {
            const std::int64_t at = open.back();
            open.pop_back();
            for (const auto step : {ui::MarkStep::left, ui::MarkStep::right, ui::MarkStep::up, ui::MarkStep::down}) {
                if (const auto to = map.walk(at, step, false); to && seen.insert(*to).second) {
                    open.push_back(*to);
                    const auto fields = map.mark_fields();
                    INFO("star " << *to);
                    CHECK(fields.named(*to));  // it is in sight now
                }
            }
        }
        CHECK(seen.size() == map.spots().size());
        // With real keys: Enter opens the star the light stands on.
        for (int n = 0; n < 12; ++n) {
            stack.handle(named(n % 3 == 0 ? Key::down : Key::right));
            for (int t = 0; t < ui::kMarkRestTicks; ++t) {
                stack.tick();
            }
            did.clear();
            stack.handle(named(Key::enter));
            REQUIRE(did.size() == 1);
            const std::int64_t name = *map.marked_name();
            const bool fleet = name >= ui::GalaxyMapScreen::kFleetSpot;
            CHECK(did[0] == (fleet ? "fleet " + std::to_string(name - ui::GalaxyMapScreen::kFleetSpot)
                                   : "star " + std::to_string(name)));
            CHECK((fleet || last == static_cast<std::size_t>(name)));
        }
    }
}

TEST_CASE("map with keys: Shift and an arrow move the enlarged map alone; the next map begins at the last star (#1801)",
          "[ui][galaxy][mark]") {
    using ui::Key;
    std::vector<std::string> did;
    ui::MapCamera camera;
    std::optional<std::size_t> last;
    auto made = remake_map(scattered(3, 50), camera, did);
    made->set_light(&last, std::size_t{0});
    ui::GalaxyMapScreen& map = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.letter('+');
    walk.letter('+');
    walk.wait(1);
    walk.press({Key::down, Key::right});
    const auto name = map.marked_name();
    const auto before = map.viewport();
    walk.stack.handle(named(Key::left, true));
    walk.stack.handle(named(Key::up, true));
    CHECK((map.viewport().x != before.x || map.viewport().y != before.y));
    if (map.mark_fields().named(*name)) {
        CHECK(map.marked_name() == name);
    }
    REQUIRE(last);
    // After a turn there is another map.
    camera = {};
    auto next = remake_map(scattered(3, 50), camera, did);
    next->set_light(&last, std::size_t{0});
    const ui::MarkFields fields = next->mark_fields();
    CHECK(fields.names.at(fields.first) == static_cast<std::int64_t>(*last));
    // Another game: at home.
    last.reset();
    const ui::MarkFields home = next->mark_fields();
    CHECK(home.names.at(home.first) == 0);
}

TEST_CASE("map with keys: Classic's map has none of it (#1801)", "[ui][galaxy][mark][classic]") {
    using ui::Key;
    std::vector<std::string> did;
    ui::MapCamera camera;
    auto made = remake_map(galaxy(), camera, did);
    made->set_camera(nullptr);
    made->set_original_keys({});
    openmoo2::test::KeyWalk walk(std::move(made), true);
    walk.point({300, 60});  // empty space
    for (const Key k : {Key::tab, Key::down, Key::right, Key::up, Key::left, Key::space, Key::home}) {
        walk.press_quickly(k);
        walk.wait(1);
    }
    CHECK_FALSE(walk.stack.marked_place());
    CHECK(did.empty());
}

TEST_CASE("map with keys: whoever comes back from a window begins on the map, not on TURN (#1801)",
          "[ui][galaxy][mark]") {
    using ui::Key;
    std::vector<std::string> did;
    ui::MapCamera camera;
    std::optional<std::size_t> last;
    auto made = remake_map(galaxy(), camera, did);
    made->set_light(&last, std::size_t{1});
    ui::GalaxyMapScreen& map = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    // Another window opens over the map and closes with Escape.
    struct Over final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "over"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::key_down && e.key == Key::escape ? ui::Transition::pop()
                                                                                    : ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}
    };
    const auto over = [&walk] {
        walk.stack.push(std::make_unique<Over>());
        walk.wait(200);
        walk.press({Key::escape});
        walk.wait(200);
        REQUIRE(walk.stack.size() == 1);
    };
    walk.press({Key::tab, Key::tab, Key::tab, Key::tab});  // the first shows the light: the numbers, the bar, TURN
    walk.press({Key::enter});
    REQUIRE(did.back() == "turn");
    did.clear();
    over();
    walk.press({Key::enter});
    CHECK(did == std::vector<std::string>{"star 1"});
    CHECK(map.marked_name() == std::int64_t{1});
    // From the other areas it comes back to where it was.
    walk.press({Key::tab, Key::down});
    did.clear();
    over();
    walk.press({Key::enter});
    CHECK(did == std::vector<std::string>{"number 1"});
}

TEST_CASE("map with keys: with no star in sight the map stays an area of its own (#1801)", "[ui][galaxy][mark]") {
    using ui::Key;
    std::vector<std::string> did;
    ui::MapCamera camera;
    std::optional<std::size_t> last;
    sim::GalaxyView v = galaxy();
    v.fleets.clear();
    v.stars.resize(1);
    v.stars[0].x = 1200;
    v.stars[0].y = 900;
    auto made = remake_map(v, camera, did);
    made->set_light(&last, std::size_t{0});
    ui::GalaxyMapScreen& map = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.press({Key::down});
    REQUIRE(map.marked_name() == std::int64_t{0});
    for (int n = 0; n < 3; ++n) {
        walk.letter('+');
    }
    for (int n = 0; n < 200; ++n) {
        walk.stack.handle(named(Key::left, true));
        walk.stack.handle(named(Key::up, true));
    }
    walk.wait(1);
    REQUIRE_FALSE(map.spots().front().seen);
    REQUIRE(walk.stack.marked_place());
    did.clear();
    walk.press({Key::enter});
    CHECK(did.empty());  // nothing is there to be pressed, least of all the tax
    walk.press({Key::tab, Key::enter});
    CHECK(did == std::vector<std::string>{"number 0"});
    walk.stack.handle(named(Key::tab, true));
    did.clear();
    walk.press({Key::enter});
    CHECK(did.empty());
    // The arrows find the star again.
    walk.press({Key::right});
    CHECK(map.marked_name() == std::int64_t{0});
    CHECK(map.spots().front().seen);
    walk.press({Key::enter});
    CHECK(did == std::vector<std::string>{"star 0"});
}

TEST_CASE("fleet panel: a map panned beside it and let go over a button clicks nothing", "[ui][galaxy][fleet-panel]") {
    ui::MapCamera camera{.scale = 10, .middle = {700, 600}};
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    m.set_camera(&camera);
    int clicks = 0;
    const auto counts = [&clicks] {
        ++clicks;
        return ui::Transition::stay();
    };
    m.set_turn_handler(counts);
    m.set_colonies_handler(counts);
    ui::ScreenStack stack;
    stack.push(std::move(map));
    sim::FleetPanelView fleet;
    fleet.ships.resize(1);
    int closed = 0;
    ui::FleetPanelHooks h;
    h.star_at = [&m](render::Point at) { return m.star_at(at); };
    h.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
    h.navigate = [&m](const ui::InputEvent& e) { return m.navigate(e); };
    h.map_dragged = [&m] { return m.drag_from({}); };
    h.closed = [&closed] { ++closed; };
    auto panel = std::make_unique<ui::FleetPanel>(fleet, std::make_shared<ui::FleetPanelArt>(), render::Point{121, 121},
                                                  std::move(h));
    const ui::FleetPanel& shown = *panel;
    stack.push(std::move(panel));
    std::vector<render::Point> targets{{573, 458}, {60, 446}};  // TURN and COLONIES of the map
    for (std::size_t k = 0; k < shown.layout().buttons.size(); ++k) {
        const render::Rect r = shown.layout().button(k);
        targets.push_back({r.x + r.w / 2, r.y + r.h / 2});
    }
    const render::Rect box = shown.layout().box;
    const render::Point ground{box.x > 200 ? 100 : box.x + box.w + 30, 330};
    REQUIRE_FALSE(box.contains(ground));
    for (const render::Point target : targets) {
        CAPTURE(target.x, target.y, ground.x, ground.y);
        const ui::MapCamera before = camera;
        stack.handle(press(ground));
        stack.handle(move({ground.x + 20, ground.y + 10}));
        stack.handle(move(target));
        ui::InputEvent up = press(target);
        up.type = ui::InputEvent::Type::mouse_up;
        stack.handle(up);
        CHECK_FALSE(camera == before);
        CHECK(clicks == 0);
        CHECK(closed == 0);
        REQUIRE(stack.size() == 2);
        camera = {.scale = 10, .middle = {700, 600}};
    }
}

TEST_CASE("fleet panel: after a panned map a slide from button to button clicks", "[ui][galaxy][fleet-panel]") {
    ui::MapCamera camera{.scale = 10, .middle = {700, 600}};
    auto map = screen();
    ui::GalaxyMapScreen& m = *map;
    m.set_camera(&camera);
    ui::ScreenStack stack;
    stack.push(std::move(map));
    sim::FleetPanelView fleet;
    fleet.ships.resize(1);
    fleet.takes_orders = true;
    int closed = 0;
    ui::FleetPanelHooks h;
    h.star_at = [&m](render::Point at) { return m.star_at(at); };
    h.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
    h.navigate = [&m](const ui::InputEvent& e) { return m.navigate(e); };
    h.map_dragged = [&m] { return m.drag_from({}); };
    h.closed = [&closed] { ++closed; };
    auto panel = std::make_unique<ui::FleetPanel>(fleet, std::make_shared<ui::FleetPanelArt>(), render::Point{121, 121},
                                                  std::move(h));
    const ui::FleetPanel& shown = *panel;
    stack.push(std::move(panel));
    const render::Rect box = shown.layout().box;
    const render::Point ground{box.x > 200 ? 100 : box.x + box.w + 30, 330};
    const auto let_go = [&stack](render::Point at) {
        ui::InputEvent up = press(at);
        up.type = ui::InputEvent::Type::mouse_up;
        stack.handle(up);
    };
    stack.handle(press(ground));
    stack.handle(move({ground.x + 20, ground.y + 10}));
    let_go({ground.x + 20, ground.y + 10});
    std::optional<render::Point> close;
    for (std::size_t k = 0; k < shown.layout().buttons.size(); ++k) {
        if (shown.layout().buttons[k] == ui::PanelButton::close) {
            const render::Rect r = shown.layout().button(k);
            close = render::Point{r.x + r.w / 2, r.y + r.h / 2};
        }
    }
    REQUIRE(close);
    const render::Rect all = shown.layout().all_button();
    stack.handle(press({all.x + all.w / 2, all.y + all.h / 2}));
    stack.handle(move(*close));
    let_go(*close);
    CHECK(closed == 1);
}

// A covered icon tries every one of its points; each of them is compared with its neighbours alone.
TEST_CASE("map with keys: many fleets on top of each other are looked for near themselves only (#1956)",
          "[ui][galaxy][mark]") {
    auto icon = std::make_shared<render::Sprite>();
    icon->size = {24, 20};
    auto small = std::make_shared<render::Sprite>();
    small->size = {9, 9};
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->fleet_icons[0].fill(small);
    art->fleet_icons[0][0] = icon;
    sim::GalaxyView v = scattered(7, 90);
    v.fleets.clear();
    std::uint16_t ship = 0;
    // Seven fleets at each star; those from the third on stand in one place, as the original puts them.
    for (int n = 0; n < 7; ++n) {
        for (std::uint16_t star = 0; star < 90; ++star) {
            sim::FleetSight f{};
            f.star = star;
            f.spot = n == 0   ? sim::FleetSpot::star_primary
                     : n == 1 ? sim::FleetSpot::star_second
                              : sim::FleetSpot::star_third;
            f.members = {ship++};
            v.fleets.push_back(f);
        }
    }
    for (const std::uint16_t scale : {std::uint16_t{30}, std::uint16_t{20}, std::uint16_t{10}}) {
        CAPTURE(scale);
        ui::MapViewport viewport = ui::MapViewport::whole_galaxy(kGalaxy.whole_scale, 3);
        viewport.scale = scale;
        const ui::GalaxyMapScreen map(v, viewport, art);
        // The plain search: each point of an icon from the middle outwards, compared with all icons from the top on.
        std::vector<render::Rect> icons;
        for (std::size_t i = 0; i < v.fleets.size(); ++i) {
            const auto corner = map.icon_position(i);
            REQUIRE(corner);
            icons.push_back({corner->x, corner->y, map.icon_size(i).w, map.icon_size(i).h});
        }
        const auto topmost = [&icons](render::Point p) {
            return static_cast<std::size_t>(std::ranges::find_if(icons,
                                                                 [p](const render::Rect& r) {
                                                                     return p.x >= r.x && p.x <= r.x + r.w &&
                                                                            p.y >= r.y && p.y <= r.y + r.h;
                                                                 }) -
                                            icons.begin());
        };
        std::map<std::int64_t, render::Point> plain;
        for (std::size_t i = 0; i < v.fleets.size(); ++i) {
            const render::Rect& size = icons[i];
            const render::Point middle{size.x + size.w / 2, size.y + size.h / 2};
            std::optional<render::Point> found;
            for (std::int32_t r = 0; r <= std::max(size.w, size.h) / 2 && !found; ++r) {
                for (std::int32_t y = -r; y <= r && !found; ++y) {
                    for (std::int32_t x = -r; x <= r && !found; x += std::abs(y) == r ? 1 : 2 * r) {
                        const render::Point p{middle.x + x, middle.y + y};
                        found = topmost(p) == i ? std::optional{p} : std::nullopt;
                    }
                }
            }
            if (found) {
                plain.emplace(ui::GalaxyMapScreen::kFleetSpot + v.fleets[i].members.front(), *found);
            }
        }
        std::map<std::int64_t, render::Point> spots;
        for (const auto& s : map.spots()) {
            if (s.name >= ui::GalaxyMapScreen::kFleetSpot) {
                spots.emplace(s.name, s.at);
            } else {
                CHECK(topmost(s.at) == icons.size());
            }
        }
        CHECK(spots == plain);
        CHECK(spots.size() + 100 < v.fleets.size());  // many are covered whole
        // Through all 630 icons each of those hundreds asked for millions of comparisons.
        CHECK(map.spot_compares() < 700'000);
    }
}

// Seen in the original (2026-12-28): the box is gone while distances are measured and back afterwards. The map is then
// drawn and moves as if there were none (docs/re/galaxy-map.md "F9, distances").
TEST_CASE("galaxy map: F9 with a star box open measures on a map that goes on (#2065)", "[ui][galaxy][keys][classic]") {
    for (const bool with_box : {false, true}) {
        CAPTURE(with_box);
        auto map = screen();
        ui::GalaxyMapScreen& m = *map;
        m.set_original_keys({.distance = [](std::size_t, std::size_t) { return ui::StarDistance{}; }});
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::move(map));
        if (with_box) {
            auto box = std::make_unique<ui::StarSystemPopup>(std::make_shared<ui::StarSystemPopupArt>(),
                                                             render::Point{180, 150}, nullptr);
            box->set_map_hooks({.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); }, .star = 1});
            stack.push(std::move(box));
        }
        ui::Surface surface;
        stack.draw(surface);
        CHECK_FALSE(m.viewport().measuring);
        stack.handle(function_key(9));
        REQUIRE(stack.top()->name() == "map-distance");
        click(stack, press({321, 121}));  // from the third star
        stack.draw(surface);
        CHECK(m.viewport().measuring);
        CHECK_FALSE(m.viewport().turn_button);
        CHECK(m.viewport().marks.box_star == std::size_t{2});
        const auto before = m.viewport().animation;
        for (int k = 0; k < 60; ++k) {
            stack.tick();
        }
        CHECK(m.viewport().animation != before);
        stack.handle(function_key(9));
        CHECK(stack.top()->name() == (with_box ? "star-system-popup" : "galaxy-map"));
        stack.draw(surface);
        CHECK_FALSE(m.viewport().measuring);
    }
}

// Seen in the original on 2026-12-29 (#2437): stars, targets, F9 and the right click.
TEST_CASE("galaxy map: Classic's clicks count when the button is let go", "[ui][galaxy][classic][clicks]") {
    using ui::MouseButton;
    constexpr render::Point kStar{221, 121}, kGround{400, 300};
    const auto with_map = [](ui::ScreenStack& stack, const std::shared_ptr<std::string>& log) -> ui::GalaxyMapScreen& {
        auto map = screen();
        ui::GalaxyMapScreen& m = *map;
        m.set_star_handler([log](std::size_t star, render::Point) {
            *log += "star" + std::to_string(star) + " ";
            return ui::Transition::stay();
        });
        stack.push(std::move(map));
        return m;
    };
    test::counts_at_release(
        "star",
        [&](ui::ScreenStack& stack) {
            const auto log = std::make_shared<std::string>();
            with_map(stack, log);
            return [log] { return *log; };
        },
        kStar, kGround);
    test::counts_at_release(
        "right click of the zoomed map",
        [&](ui::ScreenStack& stack) {
            const auto zoom = std::make_shared<ui::MapZoomView>(ui::MapZoomView{.scale = 20, .corner = {504, 399}});
            with_map(stack, std::make_shared<std::string>()).set_zoom(zoom.get());
            return [zoom] { return std::to_string(zoom->corner.x) + "," + std::to_string(zoom->corner.y); };
        },
        {100, 100}, {620, 20}, MouseButton::right);
    test::counts_at_release(
        "first star of F9",
        [&](ui::ScreenStack& stack) {
            ui::GalaxyMapScreen& m = with_map(stack, std::make_shared<std::string>());
            auto made =
                std::make_unique<ui::MapDistanceScreen>(m, [](std::size_t, std::size_t) { return ui::StarDistance{}; });
            const ui::MapDistanceScreen& distance = *made;
            stack.push(std::move(made));
            return [&distance] { return std::to_string(distance.pointer_cursor({121, 121})); };
        },
        kStar, kGround);
}

// Seen in the original on 2026-12-30 (#2473), the fields read from its table: a key waits over the map and the buttons
// only, beside a fleet panel as well.
TEST_CASE("galaxy map: Classic's keys do not wait on the frame", "[ui][galaxy][classic][clicks]") {
    struct Place {
        render::Point at;
        bool waits;
    };
    for (const auto& [at, waits] : {Place{{20, 300}, false}, Place{{535, 200}, false}, Place{{22, 22}, true},
                                    Place{{527, 421}, true}, Place{{50, 450}, true}}) {
        CAPTURE(at.x, at.y);
        auto map = screen();
        int opened = 0;
        map->set_original_keys({});
        map->set_colonies_handler([] { return ui::Transition::stay(); });
        map->set_planets_handler([&opened] {
            ++opened;
            return ui::Transition::stay();
        });
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::move(map));
        test::mouse_part(stack, test::MouseType::mouse_down, at);
        test::type_letters(stack, "p");
        CHECK(opened == (waits ? 0 : 1));
        test::mouse_part(stack, test::MouseType::mouse_up, at);
        stack.tick();
        CHECK(opened == 1);
        // The same with a fleet panel open: Escape closes it.
        stack.push(std::make_unique<ui::FleetPanel>(sim::FleetPanelView{}, std::make_shared<ui::FleetPanelArt>(),
                                                    render::Point{121, 121}, ui::FleetPanelHooks{}));
        test::mouse_part(stack, test::MouseType::mouse_down, at);
        ui::InputEvent escape;
        escape.key = ui::Key::escape;
        stack.handle(escape);
        CHECK(stack.size() == (waits ? 2U : 1U));
    }
}

// A press marks the ship at once; let go on a star, the ships still marked go there (seen in the original, #2437).
TEST_CASE("fleet panel: Classic orders at the release, also when the button comes from a ship",
          "[ui][galaxy][fleet-panel][classic][clicks]") {
    const auto art = std::make_shared<ui::FleetPanelArt>();
    const auto open = [&](ui::ScreenStack& stack) {
        const auto log = std::make_shared<std::string>();
        auto map = screen();
        ui::GalaxyMapScreen& m = *map;
        stack.push(std::move(map));
        ui::FleetPanelHooks h;
        h.star_at = [&m](render::Point at) { return m.star_at(at); };
        h.pass = [&m](const ui::InputEvent& e) { return m.pass_for(e); };
        h.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 2}; };
        h.order = [log](const std::vector<std::uint16_t>& ships, std::size_t star, const std::vector<std::uint16_t>&,
                        std::optional<std::size_t>) {
            *log += std::to_string(ships.size()) + " to " + std::to_string(star) + " ";
            return std::optional<sim::FleetPanelView>{};
        };
        sim::FleetPanelView fleet;
        fleet.ships.resize(2);
        fleet.takes_orders = true;
        stack.push(std::make_unique<ui::FleetPanel>(fleet, art, render::Point{121, 121}, h));
        return [log] { return *log; };
    };
    test::counts_at_release("target star", open, {321, 121}, {400, 300});
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        const auto log = open(stack);
        const auto& panel = dynamic_cast<const ui::FleetPanel&>(*stack.top());
        const render::Point cell = panel.layout().cell(0);
        test::mouse_part(stack, test::MouseType::mouse_down, {cell.x + 5, cell.y + 5});
        CHECK_FALSE(panel.state().marked[0]);
        CHECK(panel.state().marked[1]);
        test::mouse_part(stack, test::MouseType::mouse_move, {321, 121});
        test::mouse_part(stack, test::MouseType::mouse_up, {321, 121});
        CHECK(log() == (classic ? "1 to 2 " : ""));
    }
}
