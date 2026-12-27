// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The time of day in the zone the system has now (core/local_time.hpp, #1854).
#include "openmoo2/core/local_time.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

namespace {

// The zone of this test's process, as the system would hand it on; null takes the variable away.
void take_zone(const char* zone) {
#if defined(_WIN32)
    static_cast<void>(_putenv_s("TZ", zone != nullptr ? zone : ""));
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe): one thread
    static_cast<void>(zone != nullptr ? setenv("TZ", zone, 1) : unsetenv("TZ"));
#endif
}

}  // namespace

TEST_CASE("a time zone taken while the program runs counts at once (#1854)", "[core][time]") {
    take_zone("UTC0");
    const auto first = openmoo2::local_time(0);
    take_zone("XXX-5");  // five hours east
    const auto then = openmoo2::local_time(0);
    take_zone(nullptr);
    REQUIRE(first);
    REQUIRE(then);
    CHECK(first->tm_hour == 0);
    CHECK(then->tm_hour == 5);
}
