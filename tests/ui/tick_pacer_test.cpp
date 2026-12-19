// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screen clock's pacing: the same ticks at every picture rate, nothing made up for a stall or a new screen (#277).
#include "openmoo2/ui/tick_pacer.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using std::chrono::microseconds;
using std::chrono::milliseconds;

namespace {

constexpr ui::TickPacer::Clock::duration kTick = microseconds{16'667};  // 60 a second
const ui::TickPacer::Clock::time_point kStart{};

// Ticks made in `seconds` of real time at `fps` pictures a second.
int ticks_at(int fps, int seconds, std::int64_t& last_us) {
    ui::TickPacer pacer{kTick};
    int screen = 0;
    int total = 0;
    const int frames = fps * seconds;
    for (int f = 0; f < frames; ++f) {
        last_us = static_cast<std::int64_t>(f) * 1'000'000 / fps;
        total += pacer.due(kStart + microseconds{last_us}, &screen);
    }
    return total;
}

}  // namespace

TEST_CASE("tick pacer: the same ticks of real time at 30, 60, 144 and 240 pictures a second", "[ui]") {
    for (const int fps : {30, 60, 144, 240}) {
        std::int64_t last_us = 0;
        const int ticks = ticks_at(fps, 10, last_us);
        INFO("pictures a second: " << fps);
        CHECK(ticks == last_us / 16'667 + 1);  // every tick that fell due up to the last picture, none twice
        CHECK(ticks >= 598);
    }
}

TEST_CASE("tick pacer: a late picture makes up a few ticks, a stall of a quarter second does not", "[ui]") {
    ui::TickPacer pacer{kTick};
    int screen = 0;
    CHECK(pacer.due(kStart, &screen) == 1);
    CHECK(pacer.due(kStart + kTick * 5 + microseconds{100}, &screen) == 5);  // 83 ms late: all made up
    CHECK(pacer.due(kStart + kTick * 5 + milliseconds{100}, &screen) >= 1);
    ui::TickPacer stalled{kTick};
    CHECK(stalled.due(kStart, &screen) == 1);
    CHECK(stalled.due(kStart + milliseconds{1000}, &screen) == 1);          // one tick, not ten
    CHECK(stalled.due(kStart + milliseconds{1000} + kTick, &screen) == 1);  // and on
    ui::TickPacer slow{kTick};
    CHECK(slow.due(kStart, &screen) == 1);
    CHECK(slow.due(kStart + milliseconds{249}, &screen) == ui::TickPacer::kMaxMadeUp);  // below the stall: capped
}

TEST_CASE("tick pacer: a new top screen starts the clock anew", "[ui]") {
    ui::TickPacer pacer{kTick};
    int first = 0;
    int second = 0;
    CHECK(pacer.due(kStart, &first) == 1);
    CHECK(pacer.due(kStart + milliseconds{100}, &first) == 5);
    // The new screen needed 100 ms to load: it gets one tick, not the five it missed.
    CHECK(pacer.due(kStart + milliseconds{200}, &second) == 1);
    CHECK(pacer.due(kStart + milliseconds{200} + kTick, &second) == 1);
}
