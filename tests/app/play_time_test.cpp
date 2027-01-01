// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The playing time of a campaign's map (#2929): only what was really played counts.
#include "openmoo2/app/play_time.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using namespace std::chrono_literals;

TEST_CASE("play time: it runs on the map, not in front of an empty chair", "[app][campaign][card]") {
    app::PlayTime time;
    const auto start = app::PlayTime::Clock::time_point{} + 100h;
    auto now = start;
    CHECK(time.seconds() == app::PlayTime::kUnknown);  // a run by a machine measures nothing
    time.pass(now, true, true);
    for (int i = 0; i < 60; ++i) {
        time.pass(now += 1s, i % 20 == 0, true);
    }
    CHECK(time.seconds() == 60);
    for (int i = 0; i < 60; ++i) {
        time.pass(now += 1s, true, false);  // the main menu, or the result of the map
    }
    CHECK(time.seconds() == 60);
    for (int i = 0; i < 3600; ++i) {
        time.pass(now += 1s, false, true);  // he has gone for an hour
    }
    CHECK(time.seconds() < 60 + 5 * 60);
    const std::int64_t before = time.seconds();
    time.pass(now += 8h, true, true);  // the PC has slept
    CHECK(time.seconds() == before + 60);

    time.begin(500);  // a save goes on
    time.pass(now += 1s, true, true);
    time.pass(now += 2s, true, true);
    CHECK(time.seconds() == 502);
    time.begin(app::PlayTime::kUnknown);  // one of an older program stays without it
    time.pass(now += 1s, true, true);
    time.pass(now += 2s, true, true);
    CHECK(time.seconds() == app::PlayTime::kUnknown);
    time.begin();
    CHECK(time.seconds() == app::PlayTime::kUnknown);
}
