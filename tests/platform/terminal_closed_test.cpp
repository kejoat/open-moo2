// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The terminal or console window the game was started from is closed (#1581, #2161).
#include <catch2/catch_test_macros.hpp>

#if !defined(_WIN32)
#include <algorithm>
#include <csignal>

#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;

namespace {

// Sets what the signals do for one test, as they stand when the game starts: a run of the tests may ignore SIGHUP, and
// Catch2 catches SIGTERM.
class Hangup {
public:
    explicit Hangup(void (*handler)(int))
        : before_(std::signal(SIGHUP, handler)), term_before_(std::signal(SIGTERM, SIG_DFL)) {}
    ~Hangup() {
        static_cast<void>(std::signal(SIGHUP, before_));
        static_cast<void>(std::signal(SIGTERM, term_before_));
    }
    Hangup(const Hangup&) = delete;
    Hangup& operator=(const Hangup&) = delete;

private:
    void (*before_)(int);
    void (*term_before_)(int);
};

// The game runs, the terminal is closed: how often the main loop is asked by the system to end.
long asked_to_end() {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    static_cast<void>(window.poll_events());
    static_cast<void>(std::raise(SIGHUP));
    const auto events = window.poll_events();
    return std::ranges::count_if(
        events, [](const platform::Event& e) { return e.type == platform::EventType::quit && e.by_system; });
}

}  // namespace

TEST_CASE("closed terminal: the game is asked to end, so that it is saved (#1581)", "[platform]") {
    const Hangup usual(SIG_DFL);
    CHECK(asked_to_end() == 1);
}

TEST_CASE("closed terminal: a program that was told to stay stays (nohup)", "[platform]") {
    const Hangup told(SIG_IGN);
    CHECK(asked_to_end() == 0);
}
#endif

#if defined(_WIN32)
#include <algorithm>

#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;

TEST_CASE("closed console window: the game is asked to end, so that it is saved (#2161)", "[platform]") {
    constexpr std::uint32_t kCtrlC = 0, kBreak = 1, kClose = 2;  // as Windows numbers them
    CHECK_FALSE(platform::console_asks_to_end(kClose));          // no program runs yet
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    static_cast<void>(window.poll_events());
    CHECK_FALSE(platform::console_asks_to_end(kCtrlC));  // SDL's own
    for (const std::uint32_t signal : {kClose, kBreak}) {
        CHECK(platform::console_asks_to_end(signal));
        const auto events = window.poll_events();
        CHECK(std::ranges::count_if(events, [](const platform::Event& e) {
                  return e.type == platform::EventType::quit && e.by_system;
              }) == 1);
    }
    // A second Ctrl+Break is left to Windows, which ends a program that hangs; the window's close still asks.
    CHECK_FALSE(platform::console_asks_to_end(kBreak));
    CHECK(platform::console_asks_to_end(kClose));
}
#endif
