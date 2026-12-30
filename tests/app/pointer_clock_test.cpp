// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's clock at the pointer (#2477): its steps, seen in the running original (docs/re/mouse-pointer.md).
#include "openmoo2/app/pointer_clock.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "openmoo2/ui/pointer.hpp"

using openmoo2::app::PointerClock;

TEST_CASE("the clock at the pointer: four steps show the same picture, the 17th is the first again (#2477)",
          "[app][pointer]") {
    PointerClock clock;
    CHECK_FALSE(clock.shown());
    std::vector<int> seen;
    for (int step = 0; step < 18; ++step) {
        clock.show();
        CHECK(clock.shown());
        seen.push_back(clock.number());
    }
    CHECK(seen == std::vector<int>{7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 9, 9, 10, 10, 10, 10, 7, 7});
    clock.hide();
    CHECK_FALSE(clock.shown());
    CHECK(PointerClock::in_battle(7) == 15);
    CHECK(PointerClock::in_battle(10) == 18);
}

// Recorded: seven turns from stardate 3500.4 on, the first by hand, the others by themselves, saved automatically at
// 3500.4 and 3500.8, the counter at 3 before them and at 11 behind.
TEST_CASE("the clock at the pointer: a save moves it and does not show it (#2477)", "[app][pointer]") {
    PointerClock clock;
    for (int before = 0; before < 3; ++before) {
        clock.count();
    }
    clock.count();  // the save of 3500.4
    CHECK_FALSE(clock.shown());
    std::vector<int> seen;
    for (int date = 35005; date <= 35010; ++date) {
        clock.show();
        if (date % 4 == 0) {
            clock.count();
        }
        seen.push_back(clock.number());
    }
    CHECK(seen == std::vector<int>{8, 8, 8, 8, 9, 9});
    CHECK(clock.next() == 9);  // counter 11
}

TEST_CASE("the clock at the pointer stays over the map, its note and the turn only (#2477)", "[app][pointer]") {
    CHECK(PointerClock::stays_over("galaxy-map"));
    CHECK(PointerClock::stays_over("turn-note"));
    CHECK(PointerClock::stays_over("turn-battles"));
    CHECK_FALSE(PointerClock::stays_over("colony"));
    CHECK_FALSE(PointerClock::stays_over("message-box"));
}

TEST_CASE("the clock at the pointer: a set can have no picture for it (#2506)", "[app][pointer]") {
    openmoo2::formats::PaletteEntry images{};
    images.cursors[7 - 1][300] = 5;
    CHECK(openmoo2::ui::has_pointer_picture(images, 7));
    for (const int number : {-1, 0, 6, 8, 20, 21}) {
        INFO(number);
        CHECK_FALSE(openmoo2::ui::has_pointer_picture(images, number));
    }
}
