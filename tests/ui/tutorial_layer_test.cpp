// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of the tutorial (#306): beside the marked place, as far from the frame everywhere (#528), its clicks, nothing
// while it is off. No game data.
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

// The middle of a rectangle; whether two rectangles overlap.
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

bool touches(const render::Rect& a, const render::Rect& b) {
    return !render::intersect(a, b).empty();
}

// Every fleet box the map can open: all sizes, with and without the extra buttons, all four quadrants and widths of
// the box before it, at both ends of the room a wide picture gives the original's columns.
std::vector<render::Rect> fleet_boxes(std::int32_t width) {
    std::vector<render::Rect> out;
    for (const std::size_t ships : {1U, 4U, 7U, 9U, 10U, 30U}) {
        for (const bool all : {false, true}) {
            sim::FleetPanelView view;
            view.ships.resize(ships);
            view.outpost = view.colonize = view.engage = view.transport = view.attack = all;
            for (const render::Point anchor : {render::Point{100, 100}, {400, 100}, {100, 300}, {400, 300}}) {
                for (const std::optional<std::int32_t> last :
                     {std::optional<std::int32_t>{}, std::optional{198}, std::optional{217}}) {
                    const render::Rect box = ui::fleet_panel_layout(view, anchor, last).box;
                    for (const std::int32_t x : {0, (width - 640) / 2}) {
                        out.push_back({box.x + x, box.y, box.w, box.h});
                    }
                }
            }
        }
    }
    return out;
}

// The live rectangles of a screen's tutorial steps at a canvas width.
std::vector<ui::TutorialLive> situations(std::string_view screen, std::int32_t width) {
    std::vector<ui::TutorialLive> out;
    if (screen == "fleet-panel") {
        for (const render::Rect& box : fleet_boxes(width)) {
            out.push_back({.fleet_box = box});
        }
    } else if (screen == "races" || screen == "colonies-list") {
        // With all seven empires listed the race screen has no room left (the next test).
        for (std::size_t rows = 1; rows <= 6; ++rows) {
            out.push_back({.rows = rows});
        }
    } else {
        out.push_back({});
    }
    return out;
}

// The distances of a box to the left and the lower edge of the screen's inside, and to the other two.
struct Gaps {
    std::int32_t left = 0, low = 0, right = 0, high = 0;
};
Gaps gaps_of(const render::Rect& box, const render::Rect& in) {
    return {box.x - in.x, in.y + in.h - box.y - box.h, in.x + in.w - box.x - box.w, box.y - in.y};
}

// Checks that the tutorial box keeps clear of what it points at.
void check_places(const std::optional<render::Rect>& frame, const ui::TutorialKeep& keep, render::Size screen,
                  std::size_t buttons) {
    for (std::size_t turn = 0; turn < 8; ++turn) {
        const auto at = ui::tutorial_layout(frame, keep, screen, buttons, turn);
        REQUIRE(at);
        CHECK(at->box.x >= 0);
        CHECK(at->box.y >= 0);
        CHECK(at->box.x + at->box.w <= screen.w);
        CHECK(at->box.y + at->box.h <= screen.h);
        if (frame) {
            CHECK_FALSE(touches(at->box, *frame));
        }
        for (const render::Rect& r : keep.box) {
            CHECK_FALSE(touches(at->box, r));
        }
        REQUIRE(at->buttons.size() == buttons);
        for (const render::Rect& button : at->buttons) {
            CHECK(render::intersect(button, at->box) == button);
            for (const render::Rect& r : keep.buttons) {
                CHECK_FALSE(touches(button, r));
            }
        }
        if (buttons == 2) {
            CHECK_FALSE(touches(at->buttons[0], at->buttons[1]));
        }
    }
}

}  // namespace

TEST_CASE("tutorial box: on every screen of every step it leaves free what the step needs", "[ui][tutorial]") {
    for (const std::int32_t width : {640, 854, 1066, 1280}) {
        for (const TutorialEntry& entry : tutorial_steps()) {
            for (const TutorialScreen& step : entry.screens) {
                if (step.screen.empty()) {
                    continue;
                }
                INFO("width " << width << ", step " << static_cast<int>(entry.step) << ", " << step.screen);
                const auto frame = ui::tutorial_place_rect(step.place, {width, 480});
                const std::size_t buttons = entry.step == TutorialStep::end ? 1 : 2;
                for (const ui::TutorialLive& live : situations(step.screen, width)) {
                    INFO("rows " << live.rows << ", fleet box "
                                 << (live.fleet_box
                                         ? std::to_string(live.fleet_box->x) + " " + std::to_string(live.fleet_box->y) +
                                               " " + std::to_string(live.fleet_box->h)
                                         : std::string{"none"}));
                    check_places(frame, ui::tutorial_keep_free(step.screen, live, {width, 480}), {width, 480}, buttons);
                }
            }
        }
    }
}

TEST_CASE("tutorial box: in its corner it has the same distance to both edges of the frame on every screen",
          "[ui][tutorial]") {
    for (const render::Size picture :
         {render::Size{640, 480}, {854, 480}, {960, 480}, {1280, 480}, {960, 540}, {1280, 720}}) {
        for (const TutorialEntry& entry : tutorial_steps()) {
            for (const TutorialScreen& step : entry.screens) {
                if (step.screen.empty() || step.screen == "races" || step.screen == "fleet-panel") {
                    continue;  // there the lower left corner is in use; see the next check
                }
                CAPTURE(picture.w, picture.h, step.screen);
                const ui::TutorialLive live{.list = ui::ColoniesListLayout::for_canvas(picture), .rows = 1};
                const ui::TutorialKeep keep = ui::tutorial_keep_free(step.screen, live, picture);
                const auto at = ui::tutorial_layout(ui::tutorial_place_rect(step.place, picture), keep, picture, 2, 0);
                REQUIRE(at);
                const Gaps gaps = gaps_of(at->box, keep.inside);
                CHECK(gaps.left == ui::kTutorialGap);
                CHECK(gaps.low == ui::kTutorialGap);
            }
        }
    }
    // With the lower left corner taken another corner is as far from its two edges.
    const ui::TutorialKeep keep = ui::tutorial_keep_free("races", {.rows = 4}, {960, 480});
    const auto at = ui::tutorial_layout(std::nullopt, keep, {960, 480}, 2, 0);
    REQUIRE(at);
    const Gaps gaps = gaps_of(at->box, keep.inside);
    CHECK(gaps.right == ui::kTutorialGap);
    CHECK(gaps.high == ui::kTutorialGap);
}

TEST_CASE("tutorial box: a guide's box never vanishes, however full the screen is (#532)", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.keep.inside = {0, 0, 640, 480};
    box.keep.box = {{0, 0, 640, 400}};  // a window over nearly all of it
    box.mark = ui::TutorialMark{.kind = ui::TutorialMarkKind::button, .place = {20, 380, 100, 20}};
    layer.show(box, {640, 480});
    CHECK_FALSE(layer.layout());  // the first tour rather goes on without a box
    box.close_fit = true;
    layer.show(box, {640, 480});
    const auto at = layer.layout();
    REQUIRE(at);
    CHECK(layer.crowded());
    CHECK(render::intersect(at->box, box.mark->place).empty());
    CHECK(at->buttons.size() == 2);
    box.keep.box.clear();
    layer.show(box, {640, 480});
    CHECK(layer.layout());
    CHECK_FALSE(layer.crowded());
}

TEST_CASE("tutorial box: on the race relations it stands within one column of plates (#557)", "[ui][tutorial]") {
    for (const render::Size picture : {render::Size{640, 480}, {700, 480}, {854, 480}, {960, 540}, {1280, 720}}) {
        // The plates' outer edges; at 640 columns the pipe between them takes 312 to 327.
        const std::int32_t half = (picture.w - 640) / 2;
        for (std::size_t rows = 1; rows <= 6; ++rows) {
            const ui::TutorialKeep keep = ui::tutorial_keep_free("races", {.rows = rows}, picture);
            for (std::size_t turn = 0; turn < 6; ++turn) {
                CAPTURE(picture.w, picture.h, rows, turn);
                const auto at = ui::tutorial_layout(std::nullopt, keep, picture, 2, turn);
                REQUIRE(at);
                const std::int32_t end = at->box.x + at->box.w;
                const bool left = at->box.x >= 14 + ui::kTutorialGap && end <= 312 + half - ui::kTutorialGap;
                const bool right =
                    at->box.x >= 328 + half + ui::kTutorialGap && end <= picture.w - 14 - ui::kTutorialGap;
                CHECK((left || right));
            }
        }
    }
}

TEST_CASE("tutorial box: in the main menu it stands above the device of the frame where it reaches it",
          "[ui][tutorial]") {
    const auto low = [](std::int32_t width) {
        const render::Rect in = ui::tutorial_inside("main-menu", {width, 480});
        return in.y + in.h;
    };
    CHECK(low(640) == 432);
    CHECK(low(960) == 432);
    CHECK(low(1280) == 438);
}

TEST_CASE("tutorial box: on a tall colony screen it leaves the same parts free", "[ui][tutorial][tall]") {
    for (const render::Size picture : {render::Size{640, 525}, {960, 540}, {960, 600}, {1280, 720}, {1500, 900}}) {
        CAPTURE(picture.w, picture.h);
        const render::Size own{std::min(picture.w, 1280), std::min(picture.h, 720)};
        const render::Point corner{(picture.w - own.w) / 2, (picture.h - own.h) / 2};
        const ui::TutorialKeep keep = ui::tutorial_keep_free("colony", {}, picture);
        REQUIRE(keep.box.size() == 2);
        CHECK(keep.box[0].y == corner.y);
        CHECK(keep.box[1].y + keep.box[1].h == corner.y + own.h);  // LEADERS and RETURN at the bottom
        CHECK(keep.box[1].x + keep.box[1].w == corner.x + own.w);
        for (const TutorialPlace place : {TutorialPlace::colony_item, TutorialPlace::colonists}) {
            const auto frame = ui::tutorial_place_rect(place, picture);
            REQUIRE(frame);
            CHECK(render::intersect(*frame, keep.box[0]) == *frame);  // in the panel
            check_places(frame, keep, picture, 2);
        }
    }
}

TEST_CASE("tutorial box: the race relations stay free on more rows (#505)", "[ui][tutorial][tall]") {
    for (const render::Size size : {render::Size{640, 525}, {960, 540}, {960, 600}, {1280, 600}}) {
        const std::int32_t down = size.h - 480;
        for (std::size_t rows = 1; rows <= 6; ++rows) {
            CAPTURE(size.w, size.h, rows);
            const ui::TutorialKeep keep = ui::tutorial_keep_free("races", {.rows = rows}, size);
            CHECK(keep.box.back().y == ui::kRacesButtons.front().y + down);
            check_places(std::nullopt, keep, size, 2);
        }
    }
}

TEST_CASE("tutorial box: with no room it is left out, only the mark stays", "[ui][tutorial]") {
    const ui::TutorialKeep keep = ui::tutorial_keep_free("races", {.rows = 7}, {640, 480});
    CHECK_FALSE(ui::tutorial_layout(std::nullopt, keep, {640, 480}, 2, 0));
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .keep = keep}, {640, 480});
    CHECK_FALSE(layer.layout());
    CHECK_FALSE(layer.handle(mouse(ui::InputEvent::Type::mouse_down, {100, 300})).taken);
}

TEST_CASE("tutorial box: a button answers on release, the body moves the box, the rest passes", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    ui::TutorialLayer layer;
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {100, 300})).taken);  // nothing shown
    layer.show({.title = "T 1/10", .text = "text", .buttons = {"a", "b"}}, {640, 480});
    const ui::TutorialLayout first = layer.layout().value();
    const render::Point b = middle(first.buttons[1]);
    CHECK(layer.handle(mouse(Type::mouse_down, b)).taken);
    const ui::TutorialLayer::Answer released = layer.handle(mouse(Type::mouse_up, b));
    CHECK(released.taken);
    CHECK(released.button == 1);
    // Pressed on a button, released beside it: no answer.
    CHECK(layer.handle(mouse(Type::mouse_down, b)).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, {600, 20})).button);
    // Outside the box the screens get the click, inside they do not.
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {620, 20})).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, {620, 20})).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_move, middle(first.box))).taken);
    CHECK(layer.handle(mouse(Type::mouse_down, {first.box.x + 4, first.box.y + 4})).taken);
    CHECK(layer.handle(mouse(Type::mouse_up, {first.box.x + 4, first.box.y + 4})).taken);
    CHECK_FALSE(layer.layout().value().box == first.box);
}

TEST_CASE("tutorial box: a button let go over the box still belongs to the screen it was pressed on",
          "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    for (const bool modal : {false, true}) {  // the question may have come while the button was held
        ui::TutorialLayer layer;
        layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}}, {640, 480});
        const render::Point on_box = middle(layer.layout().value().box);
        CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {620, 20})).taken);  // the map is dragged
        layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .modal = modal}, {640, 480});
        CHECK_FALSE(layer.handle(mouse(Type::mouse_move, on_box)).taken);
        CHECK_FALSE(layer.handle(mouse(Type::mouse_up, on_box)).taken);  // else the map would stick to the pointer
    }
}

TEST_CASE("tutorial box: a question takes every click", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .modal = true}, {640, 480});
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_down, {620, 20})).taken);
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_wheel, {620, 20})).taken);
}

TEST_CASE("tutorial box: hidden or without pictures it leaves the picture alone", "[ui][tutorial]") {
    ui::Surface surface;
    surface.pixels().fill_rect({0, 0, 640, 480}, 7);
    const std::vector<std::uint8_t> before(surface.pixels().pixels().begin(), surface.pixels().pixels().end());
    ui::TutorialLayer layer;
    layer.draw(surface);
    layer.show({.title = "T", .text = "text", .buttons = {"a"}}, {640, 480});
    layer.draw(surface);
    layer.hide();
    layer.draw(surface);
    CHECK(std::equal(before.begin(), before.end(), surface.pixels().pixels().begin()));
}

TEST_CASE("tutorial box: every word fits inside its button (needs MOO2_LBX_DIR)", "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    ui::Surface surface;
    surface.set_palette((*art)->palette);
    const ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
    constexpr std::int32_t kBevel = 8;  // at each side of the button
    for (const bool german : {false, true}) {
        std::vector<std::string> words = ui::tutorial_offer_labels(german);
        for (const bool last : {false, true}) {
            const auto more = ui::tutorial_button_labels(german, last);
            words.insert(words.end(), more.begin(), more.end());
        }
        for (const std::string& word : words) {
            const std::int32_t width = painter.width((*art)->button.label, ui::upper_utf8(word));
            INFO(word << ": " << width);
            CHECK(width <= ui::kTutorialButtonWidth - 2 * kBevel);
        }
    }
}
