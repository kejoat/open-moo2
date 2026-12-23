// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
//
// The canvas changes while a screen is open (a window resized, another monitor): afterwards the screen draws and is
// pointed at as one that was opened at that width (#164).
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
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

// `make` gives a new screen. It is opened at 1280 columns, then goes through 854, 1280, 640 and 1280 again.
template <class Make>
void check_width_change(Make make) {
    ui::ScreenStack kept;
    kept.set_canvas_width(1280);
    kept.push(make());
    ui::Surface first;
    kept.draw(first);
    for (const std::int32_t width : {854, 1280, 640, 1280}) {
        CAPTURE(width);
        kept.set_canvas_width(width);
        ui::ScreenStack fresh;
        fresh.set_canvas_width(width);
        fresh.push(make());
        ui::Surface a;
        ui::Surface b;
        kept.draw(a);
        fresh.draw(b);
        REQUIRE(a.pixels().size().w == b.pixels().size().w);
        int pixels = 0;
        for (std::int32_t y = 0; y < a.pixels().size().h; ++y) {
            for (std::int32_t x = 0; x < a.pixels().size().w; ++x) {
                pixels += a.pixels().at({x, y}) != b.pixels().at({x, y}) ? 1 : 0;
            }
        }
        CHECK(pixels == 0);
        int pointed = 0;
        for (std::int32_t y = 4; y < 480; y += 8) {
            for (std::int32_t x = 4; x < a.pixels().size().w; x += 8) {
                pointed += kept.pointer_cursor({x, y}) != fresh.pointer_cursor({x, y}) ? 1 : 0;
                pointed += kept.click_sound({x, y}) != fresh.click_sound({x, y}) ? 1 : 0;
            }
        }
        CHECK(pointed == 0);
    }
}

}  // namespace openmoo2::test
