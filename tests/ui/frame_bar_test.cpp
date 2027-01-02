// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scroll bar built into a frame (#2986): no gap at either end, three whole grooves at every height of the handle,
// and the planets list with it: what is clicked is where it is drawn, at every size of the window. Made-up colours.
#include "openmoo2/ui/frame_bar.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kGround = 200;  // what lies under the bar

// Greys from dark to light, and blues.
formats::Vga6Palette made_up_palette() {
    formats::Vga6Palette out{};
    for (std::uint8_t i = 1; i < 60; ++i) {
        out[i] = {i, i, i};
        out[i + std::size_t{100}] = {static_cast<std::uint8_t>(i / 4), static_cast<std::uint8_t>(i / 2), i};
    }
    return out;
}

// The first row of each groove in column `x`: a light row, the dark one, and a light one.
std::vector<std::int32_t> grooves(const ui::Surface& s, const ui::FrameBarArt& art, std::int32_t x, std::int32_t from,
                                  std::int32_t to) {
    std::vector<std::int32_t> out;
    for (std::int32_t y = from + 1; y + 1 < to; ++y) {
        if (s.pixels().at({x, y}) == art.inks['7'] && s.pixels().at({x, y - 1}) == art.inks['e'] &&
            s.pixels().at({x, y + 1}) == art.inks['m']) {
            out.push_back(y - 1);
        }
    }
    return out;
}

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

// `count` planets in range of the viewer.
sim::PlanetsListView many(std::size_t count) {
    sim::PlanetsListView view;
    view.stars.resize(1);
    for (std::size_t i = 0; i < count; ++i) {
        sim::PlanetsListPlanet p;
        p.planet = static_cast<std::uint16_t>(i);
        p.in_range = true;
        view.planets.push_back(p);
    }
    return view;
}

std::shared_ptr<ui::PlanetsListArt> art_with_bar() {
    auto art = std::make_shared<ui::PlanetsListArt>();
    auto ground = std::make_shared<render::Sprite>();
    ground->size = {640, 480};
    ground->coding = render::Sprite::Coding::raw;
    ground->bytes.assign(std::size_t{640} * 480, kGround);
    art->background = ground;
    art->frame_bar = ui::make_frame_bar(made_up_palette());
    art->up = art->frame_bar->up;
    art->down = art->frame_bar->down;
    art->up_pressed = art->frame_bar->up_pressed;
    art->down_pressed = art->frame_bar->down_pressed;
    return art;
}

}  // namespace

TEST_CASE("bar in a frame: whole from end to end, at every height of the track (#2986)", "[ui][scroll][frame-bar]") {
    const auto art = ui::make_frame_bar(made_up_palette());
    for (const std::int32_t track : {100, 407, 408, 467, 908, 2087}) {
        ui::Surface s;
        s.set_size({40, track + 80});
        s.fill(kGround);
        const ui::FrameBarPlace place{.at = {5, 7}, .track = track};
        ui::draw_frame_bar(s, *art, place, {.top = 3, .height = 30}, false);
        CAPTURE(track);
        CHECK(place.height() == track + 52);
        int missing = 0, beside = 0;
        for (std::int32_t y = 0; y < s.pixels().size().h; ++y) {
            for (std::int32_t x = 0; x < s.width(); ++x) {
                const bool inside = x >= 5 && x < 5 + ui::kFrameBarWidth && y >= 7 && y < 7 + place.height();
                const bool drawn = s.pixels().at({x, y}) != kGround;
                missing += inside && !drawn ? 1 : 0;
                beside += !inside && drawn ? 1 : 0;
            }
        }
        CHECK(missing == 0);
        CHECK(beside == 0);
    }
}

TEST_CASE("bar in a frame: three whole grooves in the middle of every handle (#2986)", "[ui][scroll][frame-bar]") {
    const auto art = ui::make_frame_bar(made_up_palette());
    constexpr std::int32_t kTrack = 200;
    const ui::FrameBarPlace place{.at = {0, 0}, .track = kTrack};
    for (std::int32_t height = 0; height <= kTrack; ++height) {
        for (const std::int32_t top : {0, (kTrack - height) / 2, kTrack - height}) {
            CAPTURE(height, top);
            ui::Surface s;
            s.set_size({ui::kFrameBarWidth, place.height()});
            ui::draw_frame_bar(s, *art, place, {.top = top, .height = height}, false);
            const ui::FrameBarHandle shown = ui::shown_handle({.top = top, .height = height}, kTrack);
            REQUIRE(shown.height == std::max(height, ui::kFrameBarLeastHandle));
            REQUIRE(shown.top >= 0);
            REQUIRE(shown.top + shown.height <= kTrack);
            CHECK((shown.top == 0) == (top == 0));
            CHECK((shown.top + shown.height == kTrack) == (top + height == kTrack));
            if (height >= ui::kFrameBarLeastHandle) {
                CHECK(shown == ui::FrameBarHandle{.top = top, .height = height});
            }
            const std::int32_t from = place.track_top() + shown.top;
            const std::int32_t first = from + shown.height / 2 - 5;
            const std::vector<std::int32_t> wanted{first, first + 4, first + 8};
            CHECK(grooves(s, *art, ui::kFrameBarWidth / 2, from, from + shown.height) == wanted);
        }
    }
}

TEST_CASE("bar in a frame: pressed buttons and a held handle look different and stay whole (#2986)",
          "[ui][scroll][frame-bar]") {
    const auto art = ui::make_frame_bar(made_up_palette());
    for (const auto& picture : {art->up, art->down, art->up_pressed, art->down_pressed}) {
        REQUIRE(picture);
        CHECK(picture->size == render::Size{ui::kFrameBarWidth, ui::kFrameBarButtonHeight});
        CHECK(std::ranges::count(picture->bytes, std::uint8_t{0}) == 0);  // such a dot would be clear
    }
    CHECK(art->up->bytes != art->up_pressed->bytes);
    CHECK(art->down->bytes != art->down_pressed->bytes);
    const ui::FrameBarPlace place{.at = {0, 0}, .track = 120};
    std::array<ui::Surface, 2> s;
    for (const bool held : {false, true}) {
        ui::Surface& to = s.at(held ? 1 : 0);
        to.set_size({ui::kFrameBarWidth, place.height()});
        ui::draw_frame_bar(to, *art, place, {.top = 20, .height = 40}, held);
    }
    for (std::int32_t y = 0; y < place.height(); ++y) {
        const std::int32_t in_handle = y - place.track_top() - 20;
        for (std::int32_t x = 0; x < ui::kFrameBarWidth; ++x) {
            CAPTURE(x, y);
            const int free = s[0].pixels().at({x, y}), lit = s[1].pixels().at({x, y});
            if (x >= 3 && x < 16 && in_handle >= 0 && in_handle < 40) {
                CHECK(lit >= free);  // the greys of the made-up palette go from dark to light
            } else {
                CHECK(lit == free);
            }
        }
    }
}

TEST_CASE("planets list: the bar in the frame is clicked where it is drawn, in every window (#2986)",
          "[ui][planets][wide][tall][frame-bar]") {
    for (const render::Size canvas :
         {render::Size{640, 480}, render::Size{640, 720}, render::Size{854, 480}, render::Size{1138, 480},
          render::Size{1280, 540}, render::Size{1280, 603}, render::Size{1280, 720}, render::Size{960, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        auto made = std::make_unique<ui::PlanetsListScreen>(many(60), art_with_bar());
        const ui::PlanetsListScreen& list = *made;
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        stack.push(std::move(made));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.pixels().size() == canvas);
        const std::int32_t left = 418 + canvas.w - 640, top = 12, bottom = canvas.h - 9;
        // From the heading row to the end of the table, without a gap.
        for (std::int32_t y = top; y < bottom; ++y) {
            CAPTURE(y);
            REQUIRE(s.pixels().at({left + 1, y}) != kGround);
            REQUIRE(s.pixels().at({left + 9, y}) != kGround);
            REQUIRE(s.pixels().at({left + 18, y}) != kGround);
        }
        CHECK(s.pixels().at({left + 9, top - 1}) == kGround);
        CHECK(s.pixels().at({left + 9, bottom}) == kGround);
        // Every corner of both buttons is one.
        std::size_t first = 0;
        for (const std::int32_t x : {left, left + 18}) {
            for (const std::int32_t y : {bottom - 25, bottom - 1}) {
                click(stack, {x, y});
                CHECK(list.state().first == ++first);
                CHECK(list.click_sound({x, y}) == ui::ClickSound::button);
            }
        }
        for (const std::int32_t x : {left, left + 18}) {
            for (const std::int32_t y : {top, top + 24}) {
                click(stack, {x, y});
                CHECK(list.state().first == --first);
                CHECK(list.click_sound({x, y}) == ui::ClickSound::button);
            }
        }
        // A held button shows its pressed picture, a held handle is lighter until it is let go.
        const auto dot = [&](render::Point at) {
            stack.draw(s);
            return int{s.pixels().at(at)};
        };
        const render::Point edge{left + 9, top};
        const int free = dot(edge);
        stack.handle(mouse(ui::InputEvent::Type::mouse_down, {left + 9, top + 5}));
        CHECK(dot(edge) != free);
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {left + 9, top + 5}));
        CHECK(dot(edge) == free);
        const render::Point handle{left + 9, top + 30};  // one of its plain rows while the list is at its top
        const int plain = dot(handle);
        stack.handle(mouse(ui::InputEvent::Type::mouse_down, {left + 9, top + 26}));
        CHECK(list.state().first == 0);
        CHECK(dot(handle) > plain);
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {left + 9, top + 26}));
        CHECK(dot(handle) == plain);
    }
}

TEST_CASE("planets list: the bar in the frame fills the largest window, too (#2986)",
          "[ui][planets][wide][tall][frame-bar]") {
    const auto art = art_with_bar();
    for (const std::size_t planets : {5U, 60U, 1800U}) {
        for (const render::Size canvas :
             {render::Size{5120, 2160}, render::Size{2560, 1080}, render::Size{640, 2160}}) {
            CAPTURE(planets, canvas.w, canvas.h);
            const sim::PlanetsListView view = many(planets);
            const auto layout = ui::PlanetsListLayout::for_canvas(canvas);
            ui::PlanetsListState state = ui::planets_list_initial_state(view);
            ui::planets_list_resize(state, static_cast<std::int32_t>(layout.rows()), layout.track());
            const render::Framebuffer8 ground({layout.width, layout.height}, kGround);
            ui::Surface s;
            s.set_size({layout.width, layout.height});
            ui::draw_planets_list(s, *art, view, state, {.layout = layout, .background = &ground});
            const std::int32_t middle = 418 + layout.extra() + 9;
            int missing = 0;
            for (std::int32_t y = 12; y <= layout.height - 10; ++y) {
                missing += s.pixels().at({middle, y}) == kGround ? 1 : 0;
            }
            CHECK(missing == 0);
            CHECK(grooves(s, *art->frame_bar, middle, 38, 38 + layout.track()).size() == 3);
        }
    }
}
