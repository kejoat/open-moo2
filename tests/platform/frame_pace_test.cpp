// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How evenly the pictures reach the monitor (#2408): what is counted and what the log says.
#include "openmoo2/platform/frame_pace.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>

using namespace openmoo2;
using namespace std::chrono_literals;
using platform::FramePace;
using platform::ShowPart;

TEST_CASE("the time between two pictures is counted for each screen", "[platform][pace]") {
    FramePace pace;
    pace.set_turn(6ms);
    FramePace::Clock::time_point now{};
    CHECK_FALSE(pace.finish());
    // One round: sending it takes `scene`, the rest of the 6 ms the wait for the screen.
    const auto round = [&](const char* screen, std::chrono::microseconds scene) {
        pace.begin(now);
        now += scene;
        pace.ended(ShowPart::send, now);
        now += 6ms;
        pace.ended(ShowPart::show, now);
        return pace.shown(screen, now);
    };
    CHECK_FALSE(round("map", 0ms));  // the first picture has none before it
    for (int i = 0; i < 100; ++i) {
        CHECK_FALSE(round("map", i == 50 ? 12ms : i == 70 ? 40ms : 0ms));
    }
    const auto map = round("news", 200ms);  // another screen: the report of the one before
    REQUIRE(map);
    CHECK(map->screen == "map");
    CHECK(map->pictures == 100);
    CHECK(map->middle_us == 6000);
    CHECK(map->longest_us == 46'000);
    CHECK(map->longest[static_cast<std::size_t>(ShowPart::send)] == 40'000);
    CHECK(map->longest[static_cast<std::size_t>(ShowPart::show)] == 6'000);
    CHECK(map->missed == 2);
    CHECK(map->over_sixty == 2);
    CHECK(map->over_slowest == 1);
    CHECK(platform::pace_text(*map) ==
          "pictures on 'map': 100 times between two, middle 6.0 ms, 99 of 100 within 46.0, longest 46.0 (send 40.0, "
          "show 6.0), 2 missed a turn, 2 over 16.7, 1 over 20.8, first after 0.0");

    // The picture in which a screen came stands for itself; after a pause nothing is counted over it.
    CHECK_FALSE(round("news", 0ms));
    pace.pause();
    now += 5s;
    CHECK_FALSE(round("news", 0ms));
    const auto news = pace.finish();
    REQUIRE(news);
    CHECK(news->pictures == 1);
    CHECK(news->longest_us == 6'000);
    CHECK(news->entry_us == 206'000);
    CHECK_FALSE(pace.finish());

    // A screen that stays is reported once a period.
    int reports = 0;
    for (int i = 0; i < 4000; ++i) {
        reports += round("map", 0ms) ? 1 : 0;
    }
    CHECK(reports == 2);  // 24 seconds
}
