// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When the next picture goes to the monitor (#2408): always at the same distance, and a slower pace is chosen once.
#include "openmoo2/platform/even_pace.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>

using namespace std::chrono_literals;
using openmoo2::platform::EvenPace;

namespace {

// Shows `count` pictures, one every `gap`.
void show(EvenPace& pace, EvenPace::Clock::time_point& now, int count, EvenPace::Clock::duration gap) {
    for (int i = 0; i < count; ++i) {
        now += gap;
        pace.shown(now);
    }
}

}  // namespace

TEST_CASE("the last picture is shown again before the monitor waits for one", "[platform][pace]") {
    EvenPace pace;
    pace.set(165, true);
    EvenPace::Clock::time_point now{1h};
    pace.shown(now);
    CHECK(pace.due() > now + 3ms);
    CHECK(pace.due() < now + 5ms);
    CHECK(pace.not_before() <= now);  // a picture that is ready goes at once: the monitor makes it wait
    show(pace, now, 1000, pace.turn());
    CHECK(pace.turns() == 1);
    CHECK_FALSE(pace.by_clock());
}

TEST_CASE("the last picture has room to be drawn again before the turn, on a slow monitor too", "[platform][pace]") {
    for (const double refresh : {48.0, 60.0, 82.5, 100.0, 165.0}) {
        CAPTURE(refresh);
        EvenPace pace;
        pace.set(refresh, true);
        EvenPace::Clock::time_point now{1h};
        pace.shown(now);
        CHECK(now + pace.turn() - pace.due() == 3ms);  // measured: up to 3 ms with a window of 5120x2160
    }
}

TEST_CASE("the time in which the system gives the pace says nothing about the graphics card", "[platform][pace]") {
    EvenPace pace;
    pace.set(144, true);
    EvenPace::Clock::time_point now{1h};
    pace.shown(now);
    for (int i = 0; i < 1000; ++i) {
        show(pace, now, 1, 15ms);
        pace.judge_anew();
    }
    show(pace, now, 1000, pace.turn());
    CHECK(pace.turns() == 1);
}

TEST_CASE("a graphics card that cannot keep up gets an even slower pace, once", "[platform][pace]") {
    EvenPace pace;
    pace.set(165, true);
    EvenPace::Clock::time_point now{1h};
    // A few late pictures change nothing: a change of the pace is what is seen.
    for (int i = 0; i < 20; ++i) {
        show(pace, now, 90, 6060us);
        show(pace, now, 10, 13ms);
    }
    CHECK(pace.turns() == 1);
    show(pace, now, 2 * EvenPace::kWatched, 10ms);
    CHECK(pace.turns() == 2);
    CHECK(pace.not_before() > now + pace.turn());
    CHECK(pace.not_before() < now + (2 * pace.turn()));
    // It stays, however light the pictures become.
    show(pace, now, 5000, 2 * pace.turn());
    CHECK(pace.turns() == 2);
    // Another window begins anew.
    pace.begin_anew();
    CHECK(pace.turns() == 1);

    // Never below the rate at which a monitor begins to repeat pictures: 165 / 4 is too slow, and 60 / 2 as well.
    show(pace, now, 20 * EvenPace::kWatched, 40ms);
    CHECK(pace.turns() == 3);
    pace.set(60, true);
    show(pace, now, 20 * EvenPace::kWatched, 40ms);
    CHECK(pace.turns() == 1);
}

TEST_CASE("without a monitor that makes it wait the clock keeps the pace", "[platform][pace]") {
    EvenPace pace;
    pace.set(100, false);
    CHECK(pace.by_clock());
    EvenPace::Clock::time_point now{1h};
    pace.shown(now);
    const auto first = now;
    // Pictures that come a little late do not move the row.
    for (int i = 1; i < 50; ++i) {
        CHECK(pace.not_before() == first + (i * 10ms));
        CHECK(pace.due() == pace.not_before());
        now = pace.not_before() + ((i % 3) * 1ms);
        pace.shown(now);
    }
    // After a stall a new row begins.
    now += 3s;
    pace.shown(now);
    CHECK(pace.not_before() == now + 10ms);

    // The monitor should make it wait and does not (a hidden window): the clock takes over.
    pace.set(100, true);
    CHECK_FALSE(pace.by_clock());
    show(pace, now, EvenPace::kUnheld, 100us);
    CHECK(pace.by_clock());
    CHECK(pace.turns() == 1);
    // In front again the monitor is asked once more; a few early pictures at a start are nothing.
    pace.look_again();
    CHECK_FALSE(pace.by_clock());
    show(pace, now, EvenPace::kUnheld / 2, 100us);
    show(pace, now, 1000, 10ms);
    CHECK_FALSE(pace.by_clock());

    // A monitor that says nothing counts as one with 60.
    pace.set(0, true);
    CHECK(pace.turn() > 16ms);
    CHECK(pace.turn() < 17ms);
}
