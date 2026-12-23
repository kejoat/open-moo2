// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
//
// The canvas changes while a screen is open (a window resized, another monitor): afterwards the screen draws and is
// pointed at as one that was opened at that size (#164, #505).
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <initializer_list>
#include <memory>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::test {

// A 640x480 picture in which every column and row differ: a stale widened painting shows as other pixels.
inline std::shared_ptr<const render::Sprite> patterned_painting() {
    auto s = std::make_shared<render::Sprite>();
    s->size = {640, 480};
    s->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            s->bytes.push_back(static_cast<std::uint8_t>(1 + (x * 3 + y * 5) % 250));
        }
    }
    return s;
}

// `make` gives a new screen. It is opened at the last size, then goes through all of them.
template <class Make>
void check_canvas_change(Make make, std::initializer_list<render::Size> sizes) {
    ui::ScreenStack kept;
    kept.set_canvas(*(sizes.end() - 1));
    kept.push(make());
    ui::Surface first;
    kept.draw(first);
    for (const render::Size size : sizes) {
        CAPTURE(size.w, size.h);
        kept.set_canvas(size);
        ui::ScreenStack fresh;
        fresh.set_canvas(size);
        fresh.push(make());
        ui::Surface a;
        ui::Surface b;
        kept.draw(a);
        fresh.draw(b);
        REQUIRE(a.pixels().size() == b.pixels().size());
        int pixels = 0;
        for (std::int32_t y = 0; y < a.pixels().size().h; ++y) {
            for (std::int32_t x = 0; x < a.pixels().size().w; ++x) {
                pixels += a.pixels().at({x, y}) != b.pixels().at({x, y}) ? 1 : 0;
            }
        }
        CHECK(pixels == 0);
        int pointed = 0;
        for (std::int32_t y = 4; y < a.pixels().size().h; y += 8) {
            for (std::int32_t x = 4; x < a.pixels().size().w; x += 8) {
                pointed += kept.pointer_cursor({x, y}) != fresh.pointer_cursor({x, y}) ? 1 : 0;
                pointed += kept.click_sound({x, y}) != fresh.click_sound({x, y}) ? 1 : 0;
            }
        }
        CHECK(pointed == 0);
    }
}

// The widths of a window with the original's rows.
template <class Make>
void check_width_change(Make make) {
    check_canvas_change(make, {{854, 480}, {1280, 480}, {640, 480}, {1280, 480}});
}
// More rows and fewer again. `most`: what the screen fills.
template <class Make>
void check_height_change(Make make, render::Size most) {
    check_canvas_change(make, {{960, 540}, {840, 526}, {640, 480}, {960, 600}, {854, 480}, {960, 540}});
    ui::ScreenStack larger;
    larger.set_canvas({1920, 1080});
    larger.push(make());
    CHECK(larger.picture_size() == most);
}

// How many pixels of a picture made taller are not as they were: its first `top` and its last `bottom` rows, and holes
// (colour 0) that the picture before had not.
inline int tall_faults(const render::Sprite& before, const render::Sprite& tall, std::int32_t top,
                       std::int32_t bottom) {
    render::Framebuffer8 a(before.size, 0);
    render::Framebuffer8 b(tall.size, 0);
    render::draw_sprite(a, before, {0, 0}, nullptr);
    render::draw_sprite(b, tall, {0, 0}, nullptr);
    const std::int32_t down = b.height() - a.height();
    int faults = a.width() == b.width() ? 0 : 1;
    for (std::int32_t x = 0; x < a.width(); ++x) {
        for (std::int32_t y = 0; y < b.height(); ++y) {
            const bool kept = y < top || y >= b.height() - bottom;
            faults += (kept && b.at({x, y}) != a.at({x, y < top ? y : y - down})) || b.at({x, y}) == 0 ? 1 : 0;
        }
    }
    return faults;
}

}  // namespace openmoo2::test
