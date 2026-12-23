// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two checks that keep animations on the screen clock (#277): drawing a screen again without a tick never changes
// the picture (nothing moves in a draw()), and the same seconds of real time give the same picture at 30, 60, 144 and
// 240 pictures a second.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tick_pacer.hpp"

namespace openmoo2::speed_test {

using MakeScreen = std::function<std::unique_ptr<ui::Screen>()>;

// What a screen drew: pixels and palette.
struct Picture {
    std::vector<std::uint8_t> pixels;
    formats::Vga6Palette palette{};
    bool operator==(const Picture&) const = default;
};

// Draws the screen once and takes the picture.
inline Picture draw_picture(ui::Screen& screen, ui::Surface& surface) {
    screen.draw(surface);
    const auto px = surface.pixels().pixels();
    return {std::vector<std::uint8_t>(px.begin(), px.end()), surface.palette()};
}

// The picture a screen has just drawn into `surface` stays the same when it is drawn three more times without a tick.
// Called by the comparisons with the original's pictures, so every screen with real pictures is checked in every state
// the cases reach.
inline void expect_draw_is_still(ui::Screen& screen, ui::Surface& surface) {
    const Picture first{std::vector<std::uint8_t>(surface.pixels().pixels().begin(), surface.pixels().pixels().end()),
                        surface.palette()};
    for (int d = 0; d < 3; ++d) {
        INFO("redraw " << d << " without a tick, screen " << screen.name());
        REQUIRE(draw_picture(screen, surface) == first);
    }
}

// The same for a whole stack of screens (boxes over a screen, the fade).
inline void expect_stack_is_still(ui::ScreenStack& stack, ui::Surface& surface) {
    const Picture first{std::vector<std::uint8_t>(surface.pixels().pixels().begin(), surface.pixels().pixels().end()),
                        surface.palette()};
    for (int d = 0; d < 3; ++d) {
        stack.draw(surface);
        const auto px = surface.pixels().pixels();
        INFO("redraw " << d << " of the screen stack without a tick");
        REQUIRE((Picture{std::vector<std::uint8_t>(px.begin(), px.end()), surface.palette()} == first));
    }
}

// After `warm_up` ticks, 40 more draws without a tick give the same picture as the first one.
inline void check_draw_does_not_move(const MakeScreen& make, int warm_up = 40) {
    auto screen = make();
    ui::Surface surface;
    for (int t = 0; t < warm_up; ++t) {
        (void)screen->tick();
    }
    const Picture first = draw_picture(*screen, surface);
    for (int d = 0; d < 40; ++d) {
        INFO("draw " << d << " without a tick, screen " << screen->name());
        REQUIRE(draw_picture(*screen, surface) == first);
    }
}

// `seconds` of real time through the tick pacer at 30, 60, 144 and 240 pictures a second end in the same picture.
inline void check_same_at_every_picture_rate(const MakeScreen& make, int seconds = 2) {
    using std::chrono::microseconds;
    constexpr ui::TickPacer::Clock::duration kTick = microseconds{16'667};
    const ui::TickPacer::Clock::time_point start{};
    std::vector<Picture> ends;
    for (const int fps : {30, 60, 144, 240}) {
        auto screen = make();
        ui::Surface surface;
        ui::TickPacer pacer{kTick};
        int ticks = 0;
        Picture picture;
        for (int f = 0; f <= fps * seconds; ++f) {  // the last picture falls exactly on `seconds`
            const auto now = start + microseconds{static_cast<std::int64_t>(f) * 1'000'000 / fps};
            const int due = pacer.due(now, screen.get());
            for (int t = 0; t < due; ++t) {
                (void)screen->tick();
            }
            ticks += due;
            picture = draw_picture(*screen, surface);
        }
        INFO("pictures a second: " << fps << ", screen " << screen->name());
        CHECK(ticks == seconds * 1'000'000 / 16'667 + 1);  // every tick that fell due up to the last picture
        ends.push_back(std::move(picture));
    }
    for (std::size_t i = 1; i < ends.size(); ++i) {
        INFO("the picture at rate #" << i << " differs from the one at 30 a second");
        CHECK(ends[i] == ends[0]);
    }
}

// Both checks for one screen.
inline void check_screen_speed(const MakeScreen& make) {
    check_draw_does_not_move(make);
    check_same_at_every_picture_rate(make);
}

}  // namespace openmoo2::speed_test
