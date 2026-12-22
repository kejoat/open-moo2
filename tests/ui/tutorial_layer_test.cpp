// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of the tutorial (#306): beside the framed place, its clicks, nothing while it is off. No game data.
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

using namespace openmoo2;

namespace {

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

constexpr std::array<TutorialPlace, 8> kFixed{
    TutorialPlace::new_game,    TutorialPlace::research,     TutorialPlace::colonies_entry, TutorialPlace::turn_button,
    TutorialPlace::races_entry, TutorialPlace::colony_names, TutorialPlace::colony_item,    TutorialPlace::colonists};

}  // namespace

TEST_CASE("tutorial box: it never covers the framed place, at 640 columns and wider", "[ui][tutorial]") {
    for (const std::int32_t width : {640, 854, 1280}) {
        const render::Size screen{width, 480};
        for (const TutorialPlace place : kFixed) {
            const auto frame = ui::tutorial_place_rect(place, width);
            REQUIRE(frame);
            CHECK(frame->x >= 0);
            CHECK(frame->x + frame->w <= width);
            for (std::size_t turn = 0; turn < 8; ++turn) {
                const ui::TutorialLayout at = ui::tutorial_layout(frame, screen, 2, turn);
                CHECK(render::intersect(at.box, *frame).empty());
                CHECK(at.box.x >= 0);
                CHECK(at.box.y >= 0);
                CHECK(at.box.x + at.box.w <= width);
                CHECK(at.box.y + at.box.h <= screen.h);
                REQUIRE(at.buttons.size() == 2);
                for (const render::Rect& button : at.buttons) {
                    CHECK(render::intersect(button, at.box) == button);
                }
                CHECK(render::intersect(at.buttons[0], at.buttons[1]).empty());
            }
        }
    }
}

TEST_CASE("tutorial box: a button answers on release, the body moves the box, the rest passes", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    ui::TutorialLayer layer;
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {100, 300})).taken);  // nothing shown
    layer.show({.title = "T 1/10", .text = "text", .buttons = {"a", "b"}}, {640, 480});
    const ui::TutorialLayout first = layer.layout();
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
    CHECK_FALSE(layer.layout().box == first.box);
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
