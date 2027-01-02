// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tidied scroll bar of the colonies list (#2987): one axis, the way of the handle from end to end, the round ends
// over it, and clicks where its parts are drawn. Made-up colours and arrows.
#include "openmoo2/ui/colony_bar.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kGround = 200;
constexpr std::uint8_t kDark = 0xE4, kMiddle = 0xE5, kLight = 0xE6;

// Entry i is the grey i, from 1 to 60; the blues of the handle; what lies under the bar is light.
formats::Vga6Palette made_up_palette() {
    formats::Vga6Palette out{};
    for (std::uint8_t i = 1; i <= 60; ++i) {
        out[i] = {i, i, i};
    }
    out[kGround] = {62, 62, 62};
    out[kDark] = {0, 0, 27};
    out[kMiddle] = {7, 7, 41};
    out[kLight] = {15, 15, 53};
    return out;
}

// An arrow's picture: every dot is its place, the free row above it is 250.
render::Sprite arrow_picture(std::uint8_t first) {
    render::Sprite out{.size = {11, 20}, .coding = render::Sprite::Coding::raw};
    for (std::int32_t y = 0; y < 20; ++y) {
        for (std::int32_t x = 0; x < 11; ++x) {
            out.bytes.push_back(y == 0 ? 250 : static_cast<std::uint8_t>(first + (x + y) % 20));
        }
    }
    return out;
}

std::shared_ptr<const ui::ColonyBarArt> made_up_bar() {
    return ui::make_colony_bar(made_up_palette(), arrow_picture(100), arrow_picture(130));
}

// A canvas full of kGround with the bar.
ui::Surface drawn(const ui::ColoniesListLayout& layout, std::size_t count, std::size_t first) {
    ui::Surface s;
    s.set_size({layout.width, layout.height});
    s.apply({.start = 0, .colours = [] {
                 const auto all = made_up_palette();
                 return std::vector<formats::Vga6>(all.begin(), all.end());
             }()});
    s.fill(kGround);
    ui::draw_colony_bar(s, *made_up_bar(), layout, count, first);
    return s;
}

constexpr std::array<render::Size, 7> kCanvases{
    {{640, 480}, {1280, 540}, {854, 480}, {640, 720}, {1280, 720}, {2560, 1080}, {5120, 2160}}};

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    return e;
}

void click(ui::ScreenStack& stack, render::Point at) {
    for (const auto type :
         {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        stack.handle(mouse(type, at));
    }
}

}  // namespace

TEST_CASE("colony bar: the handle goes from one end of the track to the other (#2987)", "[ui][colonies][scroll]") {
    for (const render::Size canvas : kCanvases) {
        const auto layout = ui::ColoniesListLayout::for_canvas(canvas);
        const ui::ColonyBarPlace place = ui::colony_bar_place(layout);
        const std::size_t rows = layout.rows();
        CHECK(ui::colony_bar_handle(layout, rows - 1, 0).last < ui::colony_bar_handle(layout, rows - 1, 0).first);
        for (std::size_t count = rows; count <= rows + 400; count += count < rows + 40 ? 1 : 23) {
            CAPTURE(canvas.w, canvas.h, count);
            const std::size_t last = count - rows;
            const auto at_top = ui::colony_bar_handle(layout, count, 0);
            const auto at_end = ui::colony_bar_handle(layout, count, last);
            REQUIRE(at_top.first == place.top);
            REQUIRE(at_end.last == place.bottom);
            REQUIRE(at_top.last - at_top.first + 1 >= ui::kColonyBarLeast);
            std::int32_t before = place.top;
            for (std::size_t first = 0; first <= last; ++first) {
                const auto handle = ui::colony_bar_handle(layout, count, first);
                REQUIRE(handle.first >= before);
                REQUIRE(handle.last <= place.bottom);
                REQUIRE(handle.last - handle.first == at_top.last - at_top.first);
                before = handle.first;
            }
        }
    }
}

TEST_CASE("colony bar: metal from end to end, round ends over the track (#2987)", "[ui][colonies][scroll]") {
    for (const render::Size canvas : kCanvases) {
        CAPTURE(canvas.w, canvas.h);
        const auto layout = ui::ColoniesListLayout::for_canvas(canvas);
        const ui::ColonyBarPlace place = ui::colony_bar_place(layout);
        const ui::Surface s = drawn(layout, 1, 0);  // no handle
        const auto dot = [&](std::int32_t x, std::int32_t y) { return int{s.pixels().at({x, y})}; };
        int beside = 0, missing = 0;
        for (std::int32_t y = 0; y < layout.height; ++y) {
            for (std::int32_t x = place.left - 20; x < layout.width; ++x) {
                const bool mine = x >= place.left - 2 && x <= place.left + 10 && y >= 10 && y <= place.bottom + 27;
                beside += !mine && dot(x, y) != kGround ? 1 : 0;
                // The metal between the two outer corners; the arrows are the list's.
                const bool button =
                    x >= place.left && x < place.left + 9 &&
                    ((y >= place.up().y && y < place.up().y + 18) || (y >= place.down().y && y < place.down().y + 18));
                const bool metal = x >= place.left - 1 && y > 10 && y < place.bottom + 27 && mine;
                missing += metal && !button && dot(x, y) == kGround ? 1 : 0;
            }
        }
        CHECK(beside == 0);
        CHECK(missing == 0);
        // Both ends, the same from the left and the right: over black the silver is its own grey.
        constexpr std::array<std::array<int, 5>, 4> kEnds{
            {{30, 28, 24, 20, 19}, {28, 20, 9, 0, 0}, {20, 7, 0, 0, 0}, {11, 0, 0, 0, 0}}};
        for (std::int32_t row = 0; row < 4; ++row) {
            for (std::int32_t x = 0; x < 5; ++x) {
                CAPTURE(row, x);
                const int wanted = kEnds.at(static_cast<std::size_t>(row)).at(static_cast<std::size_t>(x));
                CHECK(dot(place.left + x, place.top - 1 + row) == wanted);
                CHECK(dot(place.left + 8 - x, place.top - 1 + row) == wanted);
                CHECK(dot(place.left + x, place.bottom + 1 - row) == wanted);
                CHECK(dot(place.left + 8 - x, place.bottom + 1 - row) == wanted);
            }
        }
    }
}

TEST_CASE("colony bar: a square handle of eight dots, under the silver at both ends (#2987)",
          "[ui][colonies][scroll]") {
    const auto layout = ui::ColoniesListLayout::for_canvas({1280, 540});
    constexpr std::size_t kCount = 47;
    const ui::ColonyBarPlace place = ui::colony_bar_place(layout);
    for (const std::size_t first : {std::size_t{0}, std::size_t{18}, kCount - layout.rows()}) {
        CAPTURE(first);
        const ui::Surface s = drawn(layout, kCount, first);
        const auto handle = ui::colony_bar_handle(layout, kCount, first);
        CHECK(handle.last - handle.first == 71);
        for (std::int32_t y = place.top; y <= place.bottom; ++y) {
            const bool round = y < place.top + 3 || y > place.bottom - 3;
            for (std::int32_t x = 0; x < 9; ++x) {
                CAPTURE(x, y);
                const int dot = s.pixels().at({place.left + x, y});
                const bool on = x > 0 && y >= handle.first && y <= handle.last;
                const int wanted = !on                           ? 0
                                   : y == handle.last || x == 8  ? kDark
                                   : y == handle.first || x == 1 ? kLight
                                                                 : kMiddle;
                if (!round || (x >= 3 && x <= 5)) {
                    REQUIRE(dot == wanted);
                } else if (!on && wanted == 0) {
                    REQUIRE(dot <= 30);  // silver over black
                }
            }
        }
        if (first == 0) {  // the silver covers the corner of the handle
            const int corner = s.pixels().at({place.left + 8, place.top});
            CHECK(corner >= 28);  // the silver of this dot, with a touch of the dark blue below it
            CHECK(corner <= 29);
        }
    }
}

TEST_CASE("colony bar: both arrows are one picture, moved and mended (#2987)", "[ui][colonies][scroll]") {
    const auto art = made_up_bar();
    REQUIRE(art);
    const auto dot = [](const std::shared_ptr<const render::Sprite>& s, std::int32_t x, std::int32_t y) {
        return int{s->bytes.at(static_cast<std::size_t>(y * s->size.w + x))};
    };
    const render::Sprite up = arrow_picture(100), held = arrow_picture(130);
    for (const auto& s : {art->up, art->down, art->up_pressed, art->down_pressed}) {
        REQUIRE(s->size == ui::kColonyBarButton);
    }
    for (std::int32_t y = 0; y < 18; ++y) {
        for (std::int32_t x = 0; x < 9; ++x) {
            CAPTURE(x, y);
            CHECK(dot(art->up, x, y) == int{up.bytes.at(static_cast<std::size_t>((y + 1) * 11 + std::max(x, 8 - x)))});
            CHECK(dot(art->up_pressed, x, y) == int{held.bytes.at(static_cast<std::size_t>((y + 1) * 11 + x))});
            CHECK(dot(art->down, x, 17 - y) == dot(art->up, x, y));
            CHECK(dot(art->down_pressed, x, 17 - y) == dot(art->up_pressed, x, y));
        }
    }
    render::Sprite small{.size = {8, 20}, .coding = render::Sprite::Coding::raw};
    small.bytes.assign(160, 1);
    CHECK_FALSE(ui::make_colony_bar(made_up_palette(), small, held));
}

TEST_CASE("colonies list: the tidied bar is clicked and dragged where it is drawn, in every window (#2987)",
          "[ui][colonies][wide][tall]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{640, 720},
                                      render::Size{854, 511}, render::Size{1280, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        sim::ColoniesListView view;
        for (std::uint16_t i = 0; i < 60; ++i) {
            sim::ColoniesListRow row;
            row.colony = i;
            row.planet_name = std::string{static_cast<char>('A' + i / 10), static_cast<char>('a' + i % 10)};
            view.rows.push_back(row);
        }
        auto art = std::make_shared<ui::ColoniesListArt>();
        art->bar = made_up_bar();
        art->scroll_up = art->bar->up;
        art->scroll_down = art->bar->down;
        art->up_pressed = art->bar->up_pressed;
        art->down_pressed = art->bar->down_pressed;
        auto made = std::make_unique<ui::ColoniesListScreen>(view, art, nullptr);
        const ui::ColoniesListScreen& list = *made;
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        stack.push(std::move(made));
        ui::Surface s;
        stack.draw(s);
        const ui::ColonyBarPlace place = ui::colony_bar_place(list.layout());
        const std::size_t last = 60 - list.layout().rows();
        const render::Point up = place.up(), down = place.down();
        // The list opens at its end; the bar takes it to its start.
        click(stack, {place.left + 4, place.top});
        REQUIRE(list.state().first == 0);
        // Every corner of both arrows is theirs, the dot beside it is not.
        CHECK(int{s.pixels().at(up)} == int{art->scroll_up->bytes.front()});
        CHECK(int{s.pixels().at({down.x + 8, down.y + 17})} == int{art->scroll_down->bytes.back()});
        click(stack, down);
        click(stack, {down.x + 8, down.y + 17});
        CHECK(list.state().first == 2);
        click(stack, {down.x - 1, down.y});
        click(stack, {down.x, down.y + 18});
        CHECK(list.state().first == 2);
        CHECK(list.click_sound({down.x + 8, down.y + 17}) == ui::ClickSound::button);
        click(stack, up);
        click(stack, {up.x + 8, up.y + 17});
        CHECK(list.state().first == 0);
        CHECK(list.click_sound(up) == ui::ClickSound::button);
        // Pressed, the picture stands in the same place.
        stack.handle(mouse(ui::InputEvent::Type::mouse_down, up));
        stack.draw(s);
        CHECK(int{s.pixels().at(up)} == int{art->up_pressed->bytes.front()});
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {300, 5}));
        // The handle is dragged to both ends of the track, in its first column and in its last one.
        for (const std::int32_t x : {place.left, place.left + 8}) {
            stack.handle(mouse(ui::InputEvent::Type::mouse_down, {x, place.bottom}));
            CHECK(list.state().first == last);
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {x, place.top}));
            CHECK(list.state().first == 0);
            stack.handle(mouse(ui::InputEvent::Type::mouse_up, {x, place.top}));
        }
        // The right button explains what stands there now.
        constexpr std::int16_t kUp = 514, kBar = 521, kDown = 522;
        const auto explains = [&](render::Point at, std::int16_t record) {
            const ui::ScreenHelp help = list.help();
            const auto a = std::ranges::find_if(help.areas, [&](const ui::HelpArea& h) { return h.contains(at); });
            return a != help.areas.end() && a->record == record;
        };
        CHECK(explains(up, kUp));
        CHECK(explains({down.x + 8, down.y + 17}, kDown));
        CHECK(explains({place.left, place.bottom}, kBar));
    }
}
