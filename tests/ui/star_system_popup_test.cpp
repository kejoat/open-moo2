// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The star system popup (issue #88, docs/re/star-system-popup.md) with synthetic pictures (popup_fixture.hpp).
#include "openmoo2/ui/star_system_popup.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "popup_fixture.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A palette in which every index has its own colour.
formats::Vga6Palette test_palette() {
    formats::Vga6Palette p{};
    for (std::size_t i = 0; i < p.size(); ++i) {
        p[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>((2 * i) % 64),
                static_cast<std::uint8_t>((3 * i) % 64)};
    }
    return p;
}

// A made-up star system, explored or not.
sim::StarSystemView test_view(bool explored) {
    sim::StarSystemView v;
    v.star = 7;
    v.name = "Name";
    v.star_class = 4;
    v.explored = explored;
    v.stardate_x10 = 35001;
    v.slots[0] = {.present = true,
                  .planet_type = 8,
                  .kind = 3,
                  .size = 2,
                  .colony = 4,
                  .owner = 0,
                  .owner_colour = 2,
                  .own = true,
                  .outpost = false};
    v.slots[2] = {.present = true, .planet_type = 4, .kind = 3, .size = 2};
    v.slots[3] = {.present = true,
                  .planet_type = 2,
                  .kind = 3,
                  .size = 2,
                  .colony = 9,
                  .owner = 1,
                  .owner_colour = 3,
                  .own = false,
                  .outpost = true};
    return v;
}

// Top left corner of the popup in these tests.
constexpr render::Point kOrigin{180, 148};

// Loads the popup's art; the data folders are kept alive for the whole run.
std::shared_ptr<const ui::StarSystemPopupArt> load(const sim::StarSystemView& view, const char* name) {
    static std::vector<std::unique_ptr<content::DataFiles>> keep;
    static std::vector<std::unique_ptr<ui::Assets>> keep_assets;
    keep.push_back(std::make_unique<content::DataFiles>(test::make_popup_data(name)));
    keep_assets.push_back(std::make_unique<ui::Assets>(*keep.back()));
    auto art = ui::load_star_system_popup_art(*keep_assets.back(), view);
    REQUIRE(art.has_value());
    return *art;
}

// The colour index at a position inside the popup.
std::uint8_t at(const ui::Surface& s, std::int32_t x, std::int32_t y) {
    return s.pixels().at({kOrigin.x + x, kOrigin.y + y});
}

}  // namespace

TEST_CASE("arrival report: Enter closes it and never opens the colony, the arrows reach every planet (#2554, #2562)",
          "[ui][popup][mark]") {
    using ui::Key;
    const auto art = load(test_view(true), "popup-arrival-keys");
    int opened = 0;
    std::vector<int> asked;
    const auto report = [&](std::shared_ptr<const ui::FindBoxArt> find = nullptr) {
        auto out = std::make_unique<ui::ArrivalReportScreen>(art, std::move(find), [&](std::uint16_t) {
            ++opened;
            return ui::Transition::stay();
        });
        out->set_planet_facts([&](std::uint8_t orbit) {
            asked.push_back(orbit);
            return ui::Transition::stay();
        });
        return out;
    };
    const render::Rect close{ui::kArrivalReportOrigin.x + ui::kPopupCloseButton.x,
                             ui::kArrivalReportOrigin.y + ui::kPopupCloseButton.y, ui::kPopupCloseButton.w,
                             ui::kPopupCloseButton.h};
    for (const Key k : {Key::enter, Key::space}) {
        openmoo2::test::KeyWalk walk(report());
        walk.press({k});  // the first key after the mouse shows the light, on CLOSE
        CHECK_FALSE(walk.stack.finished());
        CHECK(walk.stack.marked_place() == close);
        walk.press({k});
        CHECK(walk.stack.finished());
        // With a find its picture goes first, and a quick second press does nothing.
        openmoo2::test::KeyWalk with_find(report(std::make_shared<ui::FindBoxArt>()));
        with_find.wait(1);  // the rest begins with the first tick
        with_find.press({k});
        CHECK_FALSE(with_find.stack.top()->mark_fields().places.empty());  // the picture is gone
        with_find.press_quickly(k);
        CHECK_FALSE(with_find.stack.finished());
        with_find.press({k});
        CHECK(with_find.stack.finished());
    }
    CHECK(opened == 0);
    // The planets explain themselves, the own colony opens.
    auto made = report();
    const ui::MarkFields fields = made->mark_fields();
    REQUIRE_FALSE(fields.places.empty());
    CHECK(openmoo2::test::arrows_reach_all(fields));
    openmoo2::test::KeyWalk walk(std::move(made));
    for (const int orbit : {0, 2, 3}) {
        const auto place = fields.named(orbit);
        REQUIRE(place);
        walk.go_to(*place);
        walk.explain();
    }
    CHECK(asked == std::vector<int>{0, 2, 3});
    CHECK_FALSE(walk.stack.finished());
    // The mouse takes the light away: the next Enter only brings it back.
    walk.go_to(*fields.named(0));
    walk.point({5, 5});
    CHECK_FALSE(walk.stack.marked_place());
    walk.press({Key::enter});
    CHECK(opened == 0);
    CHECK_FALSE(walk.stack.finished());
    CHECK(walk.stack.marked_place());
    walk.choose(*fields.named(0));
    CHECK(opened == 1);
    // Classic has no light, and there Escape does nothing.
    auto original = report();
    original->set_original(true);
    CHECK(original->mark_fields().places.empty());
    openmoo2::test::KeyWalk classic(std::move(original), true);
    classic.press({Key::tab, Key::down, Key::escape});
    CHECK_FALSE(classic.stack.marked_place());
    CHECK_FALSE(classic.stack.finished());
}

TEST_CASE("star system popup: the box sits in the quadrant away from the star", "[ui][popup]") {
    CHECK(ui::popup_origin({244, 104}) == render::Point{180, 148});
    CHECK(ui::popup_origin({100, 300}) == render::Point{180, 22});
    CHECK(ui::popup_origin({461, 130}) == render::Point{22, 148});
    CHECK(ui::popup_origin({300, 300}) == render::Point{22, 22});
    CHECK(ui::popup_origin({253, 100}) == render::Point{22, 22});  // the limits themselves fall into the last case
    CHECK(ui::popup_origin({100, 200}) == render::Point{22, 22});
}

TEST_CASE("star system popup: a resize moves the note and its click with the star box", "[ui][popup][wide]") {
    test::Ground map;
    ui::StarSystemPopup box(load(test_view(true), "openmoo2-popup-resize"), kOrigin, {});
    render::Rect drawn{};
    box.set_footer({.rect = {kOrigin.x, kOrigin.y + ui::kPopupSize.h + 1, ui::kPopupSize.w, 18},
                    .draw = [&](ui::Surface&, render::Rect strip) { drawn = strip; },
                    .open = [] { return ui::Transition::stay(); }});
    box.follow_map(map, [](auto) { return ui::MapBoxPlace{.anchor = {400, 300}}; });
    const render::Size fine{1280, 960};  // the map grows, the boxes still have 640 by 480 dots
    box.set_canvas(fine, ui::BoxScale::over(fine, 2), true);
    CHECK(box.origin() == render::Point{22, 22});
    ui::Surface surface;
    box.draw(surface);
    CHECK(drawn == render::Rect{22, 22 + ui::kPopupSize.h + 1, ui::kPopupSize.w, 18});
    CHECK(box.takes_beside({23, drawn.y + 1}));
    CHECK_FALSE(box.takes_beside({kOrigin.x, kOrigin.y + ui::kPopupSize.h + 1}));
}

TEST_CASE("star system popup: after a resize it stays on its side of the star while there is room (#2835)",
          "[ui][popup][wide]") {
    test::Ground map;
    render::Size canvas{640, 480};
    render::Point star{240, 300};
    ui::StarSystemPopup box(load(test_view(true), "openmoo2-popup-side"), ui::popup_origin(star), {});
    box.follow_map(map, [&](std::optional<ui::MapBoxSide> side) -> std::optional<ui::MapBoxPlace> {
        const render::Point shift = side ? ui::map_frame_shift(canvas, star, *side) : ui::map_frame_shift(canvas, star);
        const render::Point at{star.x - ui::frame_left(canvas.w, shift.x), star.y - ui::frame_top(canvas.h, shift.y)};
        return ui::MapBoxPlace{.shift = shift, .anchor = at, .from = at};
    });
    struct Step {
        render::Size canvas;
        render::Point star;
        std::int32_t corner;  // the left edge of the box in its frame: 180 = right of the star, 22 = left of it
        std::int32_t opens;   // where it would open
    };
    REQUIRE(box.origin() == render::Point{180, 22});
    for (const Step& step : {Step{{960, 480}, {480, 300}, 180, 22},  // would jump over its star
                             Step{{640, 480}, {480, 300}, 22, 22},   // no room on the right
                             Step{{960, 480}, {460, 300}, 22, 180},  // and then it stays on the left
                             Step{{960, 480}, {250, 300}, 180, 180}}) {
        CAPTURE(step.canvas.w, step.star.x);
        canvas = step.canvas;
        star = step.star;
        const render::Point usual = ui::map_frame_shift(canvas, star);
        REQUIRE(ui::popup_origin({star.x - ui::frame_left(canvas.w, usual.x), star.y}).x == step.opens);
        box.set_canvas({canvas.w + 1, canvas.h});  // a change of the size, also between two equal ones
        box.set_canvas(canvas);
        CHECK(box.origin() == render::Point{step.corner, 22});
        const std::int32_t in_frame = star.x - box.frame_x();
        CHECK((in_frame < box.origin().x || in_frame >= box.origin().x + ui::kPopupSize.w));
    }
}

TEST_CASE("star system popup: orbit positions equal the values read from the running game", "[ui][popup]") {
    CHECK(ui::orbit_placement(7, 0, 35001) == ui::OrbitPlacement{-45, 6, 17});
    CHECK(ui::orbit_placement(7, 2, 35001) == ui::OrbitPlacement{-82, -25, 13});
    CHECK(ui::orbit_placement(7, 3, 35001) == ui::OrbitPlacement{-118, -9, 15});
    // another date moves the planet; every result stays inside the orbit's ellipse
    const ui::OrbitPlacement later = ui::orbit_placement(7, 0, 35002);
    CHECK(later.dx != -45);
    CHECK(later.frame >= 0);
    CHECK(later.frame < 32);
}

TEST_CASE("star system popup: a planet's field stands beside its picture, a belt counts along its whole orbit (#235)",
          "[ui][popup]") {
    // two recorded turns of the original: the pointer at (300, 300) is on the second planet, a click on (310, 306) hits
    // nothing
    ui::StarSystemPopupArt art;
    const auto add = [&art](std::uint8_t orbit, std::uint8_t kind, render::Point corner, std::int32_t dim) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.kind = kind;
        p.corner = corner;
        p.dim = dim;
        art.planets.push_back(p);
    };
    const render::Point box = ui::kArrivalReportOrigin;
    add(0, 3, {270 - box.x, 215 - box.y}, 22);
    add(2, 3, {281 - box.x, 277 - box.y}, 22);
    add(4, 3, {298 - box.x, 305 - box.y}, 19);
    const auto at = [&art](render::Point pos) {
        return ui::popup_hover_at(art, ui::kArrivalReportOrigin, pos, {}).planet;
    };
    CHECK(at({300, 300}) == 1);
    CHECK_FALSE(at({310, 306}));
    CHECK(at({310, 307}) == 2);
    CHECK(at({319, 326}) == 2);
    CHECK_FALSE(at({320, 326}));
    art.layout = ui::PopupLayout::leaders;
    CHECK(at({310, 304}) == 2);
    CHECK_FALSE(at({310, 324}));

    art.layout = ui::PopupLayout::popup;
    art.planets.clear();
    add(4, 1, {29, 59}, 19);
    CHECK_FALSE(at({300, 300}));
    CHECK_FALSE(at({313, 305}));
    CHECK(at({304, 308}) == 0);
    CHECK(at({318 + 142, 238}) == 0);
    CHECK(at({318, 238 - 75}) == 0);
    CHECK_FALSE(at({318, 238}));
    // The leaders screen: measured in the original (2026-12-24), a belt of the third orbit at the capital's star.
    art.layout = ui::PopupLayout::leaders;
    art.planets.clear();
    add(2, 1, {29, 59}, 19);
    const auto leaders = [&art](render::Point pos, render::Point shift) {
        return ui::popup_hover_at(art, ui::kLeadersSystemOrigin, pos, {}, shift).planet;
    };
    CHECK(leaders({474, 104}, ui::kLeadersBeltShift) == 0);
    CHECK(leaders({378, 152}, ui::kLeadersBeltShift) == 0);
    CHECK(leaders({570, 152}, ui::kLeadersBeltShift) == 0);
    CHECK(leaders({480, 200}, ui::kLeadersBeltShift) == 0);
    CHECK_FALSE(leaders({565, 108}, ui::kLeadersBeltShift));  // on the belt's picture
    CHECK(leaders({562, 107}, {}) == 0);                      // the Remake answers there
    CHECK_FALSE(leaders({480, 200}, {}));
    CHECK_FALSE(ui::popup_orbit_at({0, 0}));
    CHECK_FALSE(ui::popup_orbit_at({20, 0}));
    CHECK(ui::popup_orbit_at({46, 0}) == 0);
    CHECK_FALSE(ui::popup_orbit_at({160, 0}));
}

TEST_CASE("star system popup: layers, ring piercing, palette and shading", "[ui][popup]") {
    const auto art = load(test_view(true), "popup-layers");
    REQUIRE(art->planets.size() == 3);
    // back to front: ascending sprite y (orbit 2, 3, 0)
    CHECK(art->planets[0].orbit == 2);
    CHECK(art->planets[1].orbit == 3);
    CHECK(art->planets[2].orbit == 0);
    CHECK(art->planets[2].corner == render::Point{116, 130});
    ui::Surface s;
    s.fill(3);
    s.set_palette(test_palette());
    ui::draw_star_system_popup(s, *art, kOrigin, 0);
    CHECK(at(s, 0, 0) == 5);       // frame
    CHECK(at(s, 171, 133) == 84);  // sun of class 4: swapped width / height centring
    // markers: own colony marker left of the planet, outpost marker without the 2 pixel shift
    CHECK(at(s, 110, 130) == 42);
    CHECK(at(s, 35, 115) == 53);
    // the planet block (frame 0) is drawn with a colour of the planets' palette (colours 192..255; the 66 collected
    // colours are reduced to 64 by the median cut), the shaded pixel with a colour of the screen palette
    CHECK(at(s, 127, 141) >= 192);
    CHECK(at(s, 126, 140) >= 32);
    // the ring of orbit 0 (row 80 of its picture = box row 139) is cut around the planet block, whole elsewhere; the
    // cut takes the frame before the drawn one, so the block of frame 0 cuts the ring when frame 1 is drawn
    s.fill(3);
    ui::draw_star_system_popup(s, *art, kOrigin, 1);
    CHECK(at(s, 150, 139) == 70);
    // the cut is the planet sprite grown by two pixels along rows and columns (a diamond, not a square)
    CHECK(at(s, 125, 139) != 70);
    CHECK(at(s, 132, 139) != 70);
    CHECK(at(s, 133, 139) == 70);
    CHECK(at(s, 124, 139) == 70);
}

TEST_CASE("star system popup: an asteroid field adds the colours of its stored climate and size (#263)",
          "[ui][popup]") {
    // One planet (entry 94) and a field (climate 9, size 1 = entry 138, whose colour 1 has red 10): 44 colours, none
    // reduced.
    sim::StarSystemView view = test_view(true);
    view.slots = {};
    view.slots[0] = {.present = true, .planet_type = 0, .kind = 3, .size = 2};
    view.slots[2] = {.present = true, .planet_type = 9, .kind = 1, .size = 1};
    ui::Surface s;
    s.fill(3);
    s.set_palette(test_palette());
    ui::draw_star_system_popup(s, *load(view, "popup-asteroids"), kOrigin, 0);
    CHECK(s.palette()[192 + 1] == formats::Vga6{94 % 64, 3, 3});
    CHECK(s.palette()[192 + 22 + 1] == formats::Vga6{138 % 64, 3, 3});
}

TEST_CASE("star system popup: the frame counter picks the rotation frame", "[ui][popup]") {
    const auto art = load(test_view(true), "popup-frames");
    ui::Surface a;
    a.fill(3);
    a.set_palette(test_palette());
    ui::draw_star_system_popup(a, *art, kOrigin, 0);
    ui::Surface b;
    b.fill(3);
    b.set_palette(test_palette());
    ui::draw_star_system_popup(b, *art, kOrigin, 1);
    CHECK(at(a, 133, 142) != at(b, 133, 142));
    ui::Surface c;
    c.fill(3);
    c.set_palette(test_palette());
    ui::draw_star_system_popup(c, *art, kOrigin, 3);  // 3 % 3 frames = frame 0 again
    CHECK(at(c, 133, 142) == at(a, 133, 142));
}

TEST_CASE("star system popup: an unexplored star shows the frame and its title only", "[ui][popup]") {
    const auto art = load(test_view(false), "popup-unexplored");
    CHECK(art->planets.empty());
    CHECK(art->title == "AB");
    CHECK(art->description == "AA AA");
    ui::Surface s;
    s.fill(3);
    s.set_palette(test_palette());
    ui::draw_star_system_popup(s, *art, kOrigin, 0);
    CHECK(at(s, 0, 0) == 5);
    CHECK(at(s, 171, 133) == 3);  // no sun
}

TEST_CASE("star system popup: the title names the star when it is explored", "[ui][popup]") {
    CHECK(load(test_view(true), "popup-title")->title == "AB Name");
}

TEST_CASE("star system popup: a wormhole adds the star special line, with the other end's name once explored",
          "[ui][popup]") {
    CHECK(load(test_view(true), "popup-no-wormhole")->special_line.empty());
    sim::StarSystemView v = test_view(true);
    v.wormhole = true;
    v.wormhole_end_name = "Far";
    CHECK(load(v, "popup-wormhole-unknown")->special_line == "WH");
    v.wormhole_end_explored = true;
    CHECK(load(v, "popup-wormhole-known")->special_line == "WH Far");
}

TEST_CASE("star system popup: a paragraph breaks at spaces", "[ui][popup]") {
    const auto art = load(test_view(false), "popup-wrap");
    render::TextStyle style;
    style.font = 0;
    // font 0 of the fixture: 'A' is 3 wide with 1 spacing
    const auto lines = ui::wrap_paragraph(*art->fonts, style, "AA AA", 9);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "AA");
    CHECK(lines[1] == "AA");
    CHECK(ui::wrap_paragraph(*art->fonts, style, "AA AA", 100).size() == 1);
    CHECK(ui::wrap_paragraph(*art->fonts, style, "AA\nAA", 100).size() == 2);
}

TEST_CASE("star system popup: the planets turn with the clock, not with every drawn picture (#276)", "[ui][popup]") {
    ui::StarSystemPopup popup(load(test_view(true), "popup-clock"), kOrigin, {});
    openmoo2::test::walk_held(popup);
    const auto picture = [&popup] {
        ui::Surface surface;
        surface.fill(3);
        surface.set_palette(test_palette());
        popup.draw(surface);
        return surface.pixels();
    };
    const render::Framebuffer8 first = picture();
    bool same = true;
    for (int n = 0; n < 8; ++n) {
        same = same && std::ranges::equal(picture().pixels(), first.pixels());
    }
    CHECK(same);
    for (int t = 0; t < 4; ++t) {  // the first pass of the original
        static_cast<void>(popup.tick());
    }
    CHECK_FALSE(std::ranges::equal(picture().pixels(), first.pixels()));
}

TEST_CASE("star system popup: a box that opens again goes on with the planets of the last one (#277)", "[ui][popup]") {
    const auto art = load(test_view(true), "popup-running");
    ui::StarSystemPopup first(art, kOrigin, {});
    for (int t = 0; t < 60; ++t) {
        static_cast<void>(first.tick());
    }
    CHECK(art->running->system == 18);
    ui::StarSystemPopup second(art, kOrigin, {});
    CHECK(art->running->system == 18);
    for (int t = 0; t < 60; ++t) {
        static_cast<void>(second.tick());
    }
    CHECK(art->running->system == 36);
}

TEST_CASE("star system popup: own colony opens its screen, CLOSE and Escape close, the rest stays", "[ui][popup]") {
    const auto art = load(test_view(true), "popup-input");
    std::uint16_t opened = 0xFFFF;
    ui::StarSystemPopup popup(art, kOrigin, [&](std::uint16_t colony) {
        opened = colony;
        return ui::Transition::stay();
    });
    CHECK_FALSE(popup.opaque());
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};  // inside the own planet's sprite box
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(opened == 4);
    opened = 0xFFFF;
    click.pos = {kOrigin.x + 50, kOrigin.y + 120};  // the outpost's planet is no own colony
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(opened == 0xFFFF);
    click.pos = {kOrigin.x + 300, kOrigin.y + 100};  // empty space inside the box
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    click.pos = {kOrigin.x + 290, kOrigin.y + 245};  // the CLOSE button acts when the mouse button is released on it
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    ui::InputEvent release = click;
    release.type = ui::InputEvent::Type::mouse_up;
    release.pos = {kOrigin.x + 200, kOrigin.y + 200};
    CHECK(popup.handle(release).kind == ui::Transition::Kind::stay);
    release.pos = click.pos;
    CHECK(popup.handle(release).kind == ui::Transition::Kind::stay);  // not held any more
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(popup.handle(release).kind == ui::Transition::Kind::pop);
    click.pos = {5, 5};  // outside the box: ignored, the box is modal (#117, verified in the original)
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(popup.handle(esc).kind == ui::Transition::Kind::pop);
    ui::Surface s;
    s.fill(3);
    s.set_palette(test_palette());
    popup.draw(s);
    CHECK(s.pixels().at({0, 0}) == 3);  // a popup draws only its own box
}

TEST_CASE("planet windows: in Classic the facts of a planet stay when the pointer leaves it (#1775)",
          "[ui][popup][classic]") {
    const auto art = load(test_view(true), "popup-choice-facts");
    int picked = 0;
    const auto move = [](render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = at;
        return e;
    };
    const render::Point planet{ui::kArrivalReportOrigin.x + 120, ui::kArrivalReportOrigin.y + 135};
    const render::Point empty{ui::kArrivalReportOrigin.x + 300, ui::kArrivalReportOrigin.y + 100};
    const auto choice = [&](bool classic) -> std::unique_ptr<ui::Screen> {
        auto out = std::make_unique<ui::PlanetChoiceScreen>(
            art, ui::kArrivalReportOrigin,
            [&](ui::PlanetChoiceScreen&, std::uint8_t) {
                ++picked;
                return ui::Transition::stay();
            },
            [] { return ui::Transition::pop(); });
        out->set_original(classic);
        return out;
    };
    const auto target = [&](bool classic) -> std::unique_ptr<ui::Screen> {
        auto out = std::make_unique<ui::TargetDialog>(art, [&](const ui::TargetPick&) {
            ++picked;
            return ui::Transition::stay();
        });
        out->set_original(classic);
        return out;
    };
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        for (const auto& screen : {choice(classic), target(classic)}) {
            INFO(screen->name());
            const auto before = lost_press::picture(*screen);
            (void)screen->handle(move(planet));
            const auto on = lost_press::picture(*screen);
            CHECK(on != before);
            (void)screen->handle(move(empty));
            CHECK((lost_press::picture(*screen) == on) == classic);
            // A click there picks nothing, whatever is still described.
            (void)screen->handle(lost_press::mouse(ui::InputEvent::Type::mouse_down, empty, ui::MouseButton::left));
            CHECK(picked == 0);
        }
    }
}

TEST_CASE("planet choice: a find lies over it until a click, which does nothing else (#1753)", "[ui][popup]") {
    int picked = 0;
    ui::PlanetChoiceScreen choice(
        load(test_view(true), "popup-choice-find"), kOrigin,
        [&](ui::PlanetChoiceScreen&, std::uint8_t) {
            ++picked;
            return ui::Transition::stay();
        },
        [] { return ui::Transition::pop(); });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};
    choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked == 0);
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked == 1);
    click.pos = {kOrigin.x + 290, kOrigin.y + 245};  // CLOSE
    choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(choice.handle(click).kind == ui::Transition::Kind::pop);
    // Escape closes the box first and the choice after it. A letter closes the box only in the Remake.
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    ui::InputEvent letter = escape;
    letter.key = ui::Key::character;
    letter.character = 'a';
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        choice.set_original(classic);
        choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
        CHECK(choice.handle(escape).kind == ui::Transition::Kind::stay);
        CHECK(choice.handle(escape).kind == ui::Transition::Kind::pop);
        choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
        CHECK(choice.handle(letter).kind == ui::Transition::Kind::stay);
        CHECK((choice.handle(escape).kind == ui::Transition::Kind::pop) == !classic);
    }
}

TEST_CASE("planet choice: a click picks any body, CLOSE and Escape close, the question decides what follows (#255)",
          "[ui][popup]") {
    const auto art = load(test_view(true), "popup-choice");
    std::vector<int> picked;
    int closed = 0;
    ui::PlanetChoiceScreen choice(
        art, kOrigin,
        [&](ui::PlanetChoiceScreen&, std::uint8_t orbit) {
            picked.push_back(orbit);
            return ui::Transition::stay();
        },
        [&]() {
            ++closed;
            return ui::Transition::pop();
        });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};  // the inhabited planet: the owner of the box says why not
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    click.pos = {kOrigin.x + 50, kOrigin.y + 120};
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    click.pos = {kOrigin.x + 300, kOrigin.y + 100};  // empty space
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked == std::vector<int>{0, 3});
    click.pos = {kOrigin.x + 290, kOrigin.y + 245};  // CLOSE
    CHECK(choice.handle(click).kind == ui::Transition::Kind::pop);
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(choice.handle(esc).kind == ui::Transition::Kind::pop);
    CHECK(closed == 2);
    CHECK(choice.tick().kind == ui::Transition::Kind::stay);
    choice.finish(ui::Transition::pop());
    // Settled already: what is pressed before the box has gone neither gives up nor picks another planet (#1537).
    CHECK(choice.handle(esc).kind == ui::Transition::Kind::stay);
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);  // CLOSE
    click.pos = {kOrigin.x + 50, kOrigin.y + 120};
    CHECK(choice.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked.size() == 2);
    CHECK(closed == 2);
    CHECK(choice.tick().kind == ui::Transition::Kind::pop);
    CHECK(choice.tick().kind == ui::Transition::Kind::stay);  // once
}

namespace {
// A screen below the popup.
struct DummyScreen final : ui::Screen {
    [[nodiscard]] std::string_view name() const noexcept override { return "dummy"; }
    [[nodiscard]] bool opaque() const noexcept override { return true; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::key_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    void draw(ui::Surface&) override {}
};
}  // namespace

TEST_CASE("star system popup: a right click on a planet asks for its facts (#250)", "[ui][popup]") {
    auto art = std::make_shared<ui::StarSystemPopupArt>(*load(test_view(true), "popup-facts"));
    std::vector<int> orbits;
    ui::StarSystemPopup popup(art, kOrigin, {});
    popup.set_planet_facts([&](std::uint8_t orbit) {
        orbits.push_back(orbit);
        return ui::Transition::stay();
    });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::right;
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};
    popup.handle(click);
    click.pos = {kOrigin.x + 300, kOrigin.y + 100};  // empty space
    popup.handle(click);
    click.pos = {kOrigin.x + 290, kOrigin.y + 245};  // CLOSE
    CHECK(popup.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(orbits == std::vector<int>{0});
    for (ui::PopupPlanet& p : art->planets) {
        p.kind = 2;  // a gas giant has no facts
    }
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};
    popup.handle(click);
    CHECK(orbits.size() == 1);
}

TEST_CASE("star system popup: the colony screen replaces the popup, so leaving it shows the map (#106)",
          "[ui][popup]") {
    const auto art = load(test_view(true), "popup-replace");
    ui::ScreenStack stack;
    stack.push(std::make_unique<DummyScreen>());  // the galaxy map
    stack.push(std::make_unique<ui::StarSystemPopup>(art, kOrigin, [](std::uint16_t) {
        return ui::Transition::replace(std::make_unique<DummyScreen>());  // the colony screen
    }));
    REQUIRE(stack.size() == 2);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {kOrigin.x + 120, kOrigin.y + 135};
    stack.handle(click);
    click.type = ui::InputEvent::Type::mouse_up;
    stack.handle(click);
    CHECK(stack.size() == 2);  // map + colony screen, no popup
    CHECK(stack.top()->name() == "dummy");
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    stack.handle(key);  // RETURN / Escape on the colony screen
    CHECK(stack.size() == 1);
}

TEST_CASE("base maximum population: size base x climate percent (verified on screen values 12 / 4 / 4)",
          "[sim][popup]") {
    CHECK(sim::base_max_population(8, 2) == 12);  // medium terran
    CHECK(sim::base_max_population(4, 2) == 4);   // medium tundra
    CHECK(sim::base_max_population(2, 2) == 4);   // medium barren
    CHECK(sim::base_max_population(9, 4) == 25);  // huge gaia
}

TEST_CASE("star system popup: the plural colony ship number is the first four bytes of the previous line (#167)",
          "[ui][popup]") {
    // Verified live against the original with a class line and with a title (docs/re/original-bugs.md).
    CHECK(ui::stack_leftover_count(" 2 Xyzzy") == 0x58203220);  // ' ', '2', ' ', 'X'
    CHECK(ui::stack_leftover_count("12 Xyzzy") == 0x58203231);
    CHECK(ui::stack_leftover_count("Abcd Eeee") == 0x64636241);  // a title: the first four letters
    CHECK(ui::stack_leftover_count("ab") == 0x6261);             // a short text: the missing bytes are 0 (stand-in)
}

TEST_CASE("star system popup: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][popup][speed]") {
    const auto art = load(test_view(true), "popup-speed");
    speed_test::check_screen_speed(
        [art] { return std::make_unique<ui::StarSystemPopup>(art, kOrigin, ui::StarSystemPopup::OpenColony{}); });
}

TEST_CASE("lost press: star box, its CLOSE and its title (#1507)", "[ui][lost-press]") {
    const auto art = load(test_view(true), "popup-lost");
    const std::vector<render::Point> points{
        {kOrigin.x + 100, kOrigin.y + 8},
        {kOrigin.x + ui::kPopupCloseButton.x + 5, kOrigin.y + ui::kPopupCloseButton.y + 5}};
    for (const bool movable : {false, true}) {
        INFO("movable " << movable);
        lost_press::check<ui::StarSystemPopup>(
            [&] {
                auto out = std::make_unique<ui::StarSystemPopup>(art, kOrigin, nullptr);
                out->set_map_hooks({.movable = movable});
                return out;
            },
            {.points = points});
    }
    lost_press::check<ui::ArrivalReportScreen>(
        [&] { return std::make_unique<ui::ArrivalReportScreen>(art, nullptr, nullptr); }, {.points = points});
    // The choice of a planet remembers what the notice over it does.
    lost_press::check<ui::PlanetChoiceScreen>(
        [&] {
            auto out = std::make_unique<ui::PlanetChoiceScreen>(
                art, kOrigin, [](ui::PlanetChoiceScreen&, std::uint8_t) { return ui::Transition::stay(); },
                [] { return ui::Transition::stay(); });
            out->set_find(nullptr, std::make_unique<ui::StarSystemPopup>(art, kOrigin, nullptr));
            return out;
        },
        {.points = points});
}

namespace {
// Two planets whose fields overlap, the second one in front.
std::shared_ptr<ui::StarSystemPopupArt> two_planets(bool behind_own, bool front_own) {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    const auto add = [&art](std::uint8_t orbit, std::uint8_t kind, render::Point corner, bool own) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.kind = kind;
        p.corner = corner;
        p.dim = 24;
        p.own = own;
        p.colony = static_cast<std::uint16_t>(40 + orbit);
        art->planets.push_back(std::move(p));
    };
    add(1, 3, {100, 100}, behind_own);
    add(2, 3, {116, 110}, front_own);
    return art;
}

void press_and_release(ui::ScreenStack& stack, render::Point down, render::Point up) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    for (const auto& [type, at] : {std::pair{ui::InputEvent::Type::mouse_move, down},
                                   {ui::InputEvent::Type::mouse_down, down},
                                   {ui::InputEvent::Type::mouse_move, up},
                                   {ui::InputEvent::Type::mouse_up, up}}) {
        e.type = type;
        e.pos = at;
        stack.handle(e);
    }
}
}  // namespace

// Looked up in the original (2026-12-28): the framed planet is the clicked one.
TEST_CASE("star system popup: a click opens the colony of the framed planet or nothing (#2056)", "[ui][popup]") {
    constexpr render::Point kBoth{kOrigin.x + 122, kOrigin.y + 116};
    std::vector<int> opened;
    const auto click = [&](const std::shared_ptr<const ui::StarSystemPopupArt>& art, render::Point at) {
        ui::StarSystemPopup popup(art, kOrigin, [&](std::uint16_t colony) {
            opened.push_back(colony);
            return ui::Transition::stay();
        });
        ui::InputEvent e;
        e.pos = at;
        e.type = ui::InputEvent::Type::mouse_move;
        popup.handle(e);
        const auto framed = popup.hover().planet;
        e.type = ui::InputEvent::Type::mouse_down;
        popup.handle(e);
        return framed;
    };
    CHECK(click(two_planets(true, true), kBoth) == std::size_t{1});
    CHECK(opened == std::vector<int>{42});
    CHECK(click(two_planets(true, false), kBoth) == std::size_t{1});
    CHECK(opened.size() == 1);  // the planet in front is not the player's
    CHECK(click(two_planets(true, false), {kOrigin.x + 106, kOrigin.y + 106}) == std::size_t{0});
    CHECK(opened == std::vector<int>{42, 41});
    // An outpost on an asteroid belt answers wherever the belt is named, not on a square of its own.
    auto belt = std::make_shared<ui::StarSystemPopupArt>();
    ui::PopupPlanet p;
    p.orbit = 4;
    p.kind = 1;
    p.corner = {100, 100};
    p.dim = 24;
    p.own = true;
    p.colony = 50;
    belt->planets.push_back(std::move(p));
    int along = 0;
    for (std::int32_t x = 30; x < 330; x += 10) {
        for (std::int32_t y = 50; y < 230; y += 10) {
            const std::size_t before = opened.size();
            const bool named = click(belt, {kOrigin.x + x, kOrigin.y + y}).has_value();
            CHECK((opened.size() > before) == named);
            along += named ? 1 : 0;
        }
    }
    CHECK(along > 20);
}

TEST_CASE("planet choice: CLOSE and a planet count when the button is let go on them (#2057)", "[ui][popup]") {
    constexpr render::Point kClose{kOrigin.x + 290, kOrigin.y + 245}, kEmpty{kOrigin.x + 300, kOrigin.y + 60},
        kPlanet{kOrigin.x + 106, kOrigin.y + 106};
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<int> picked;
        int closed = 0;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        auto owned = std::make_unique<ui::PlanetChoiceScreen>(
            two_planets(false, false), kOrigin,
            [&](ui::PlanetChoiceScreen&, std::uint8_t orbit) {
                picked.push_back(orbit);
                return ui::Transition::stay();
            },
            [&] {
                ++closed;
                return ui::Transition::stay();
            });
        ui::PlanetChoiceScreen& choice = *owned;
        stack.push(std::move(owned));
        press_and_release(stack, kClose, kEmpty);
        press_and_release(stack, kPlanet, kEmpty);
        CHECK(closed == 0);
        CHECK(picked.empty());
        press_and_release(stack, kEmpty, kPlanet);
        CHECK(picked == std::vector<int>{1});
        press_and_release(stack, kClose, kClose);
        CHECK(closed == 1);
        // The box of a find takes the whole click.
        choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
        press_and_release(stack, kPlanet, kPlanet);
        CHECK(picked.size() == 1);
        press_and_release(stack, kPlanet, kPlanet);
        CHECK(picked.size() == 2);
    }
}

TEST_CASE("planet choice: a double click that closes what lies over it picks no planet (#2249)", "[ui][popup]") {
    constexpr render::Point kPlanet{kOrigin.x + 106, kOrigin.y + 106};
    for (const bool notice : {false, true}) {
        CAPTURE(notice);
        int picked = 0;
        ui::ScreenStack stack;
        stack.set_original_keys([] { return false; });
        auto owned = std::make_unique<ui::PlanetChoiceScreen>(
            two_planets(false, false), kOrigin,
            [&](ui::PlanetChoiceScreen&, std::uint8_t) {
                ++picked;
                return ui::Transition::stay();
            },
            [] { return ui::Transition::stay(); });
        ui::PlanetChoiceScreen& choice = *owned;
        stack.push(std::move(owned));
        const auto click = [&](int clicks) {
            ui::InputEvent e;
            e.button = ui::MouseButton::left;
            e.pos = kPlanet;
            e.clicks = clicks;
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                e.type = type;
                stack.handle(e);
            }
        };
        const auto cover = [&] {
            if (notice) {
                choice.set_find(nullptr, std::make_unique<ui::LeaderNoticeScreen>(nullptr, sim::LeaderRow{}, "", ""));
            } else {
                choice.set_find(std::make_shared<const ui::FindBoxArt>(), nullptr);
            }
        };
        cover();
        CHECK(choice.mark_fields().places.empty());  // no planet beneath is marked by keys
        click(1);
        click(2);
        click(3);
        CHECK(picked == 0);
        click(1);
        CHECK(picked == 1);
        cover();
        ui::InputEvent enter;
        enter.type = ui::InputEvent::Type::key_down;
        enter.key = ui::Key::enter;
        for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {  // what lies over it has come without a press
            stack.tick();
        }
        stack.handle(enter);
        CHECK(picked == 1);
        CHECK_FALSE(choice.mark_fields().places.empty());  // one Enter has closed what lay over the choice
    }
}

// The box inside the choice knows the mode, too (#2437).
TEST_CASE("planet choice: the notice before it closes with Classic's right button only",
          "[ui][popup][classic][clicks]") {
    const auto art = load(test_view(true), "popup-choice-right");
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        auto made = std::make_unique<ui::PlanetChoiceScreen>(
            art, kOrigin, [](ui::PlanetChoiceScreen&, std::uint8_t) { return ui::Transition::stay(); },
            [] { return ui::Transition::pop(); });
        made->set_original(classic);
        bool closed = false;
        auto notice = std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
        notice->set_on_close([&closed] { closed = true; });
        made->set_find(nullptr, std::move(notice));
        stack.push(std::move(made));
        test::mouse_part(stack, test::MouseType::mouse_down, {300, 200}, ui::MouseButton::right);
        CHECK_FALSE(closed);
        test::mouse_part(stack, test::MouseType::mouse_up, {300, 200}, ui::MouseButton::right);
        CHECK(closed == classic);
        CHECK(stack.size() == 1);
    }
}
