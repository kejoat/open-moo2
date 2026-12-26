// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The end of the Windows session reaches the program (#603). The messages go to a window that Windows never shows
// (HWND_MESSAGE).
#include "openmoo2/platform/session_end.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <stdexcept>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace openmoo2;

TEST_CASE("session end: without a window nothing is watched", "[platform]") {
    int ended = 0;
    const platform::SessionEndWatch watch(nullptr, [&ended] { ++ended; });
    CHECK_FALSE(watch.watching());
    CHECK(ended == 0);
}

#if defined(_WIN32)
TEST_CASE("session end: only the real end is told, inside the message", "[platform]") {
    HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    REQUIRE(window != nullptr);
    int ended = 0;
    std::optional<platform::SessionEndWatch> watch;
    watch.emplace(window, [&ended] { ++ended; });
    REQUIRE(watch->watching());
    CHECK(SendMessageW(window, WM_QUERYENDSESSION, 0, 0) != 0);  // the shutdown may go on
    CHECK(ended == 0);
    SendMessageW(window, WM_ENDSESSION, FALSE, 0);  // another program has stopped it
    CHECK(ended == 0);
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    CHECK(ended == 1);
    watch.reset();
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    CHECK(ended == 1);
    // An error must not leave through the system's own code.
    watch.emplace(window, [&ended] {
        ++ended;
        throw std::runtime_error("made up");
    });
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    CHECK(ended == 2);
    watch.reset();
    DestroyWindow(window);
}
#endif
