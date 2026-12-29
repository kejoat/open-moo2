// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tests' own measure of work (#2435): if it always said 0, no test would see that something is done far too often.
#include "../work_time.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <thread>

using namespace openmoo2;

TEST_CASE("work time: work counts, also that of another thread, and a wait does not (#2435)", "[core]") {
    std::uint32_t number = 1;
    const auto works = [&number] {
        const double before = test::worked_seconds();
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (test::worked_seconds() - before < 0.1 && std::chrono::steady_clock::now() < end) {
            for (int i = 0; i < 10000; ++i) {
                number = number * 1664525U + 1013904223U;
            }
        }
    };
    CHECK(test::worked_seconds_of(works) >= 0.1);
    CHECK(test::worked_seconds_of([&works] { std::thread(works).join(); }) >= 0.1);
    CHECK(test::worked_seconds_of([] { std::this_thread::sleep_for(std::chrono::milliseconds(500)); }) < 0.4);
    CHECK(number != 0);
}
