// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's loop beside the window (#2408): pictures go on while it works, and nothing is ever half handed over.
#include "openmoo2/platform/side_loop.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using openmoo2::platform::SideLoop;

namespace {

// A made-up window: a picture is a row of equal numbers.
struct MadeUp {
    SideLoop side;
    std::vector<int> place = std::vector<int>(5000, 0);
    std::vector<int> texture;
    std::vector<int> seen;       // the number of each picture that was shown
    int halves = 0;              // pictures of two numbers
    std::atomic<int> again = 0;  // the last one once more
    int slices = 1;              // so many rounds until a picture is taken
    int left = 0;
    std::function<void()> look = [] {};
    std::function<void()> shows = [] {};

    SideLoop::Window window() {
        return {.look = [this] { look(); },
                .due = [] { return SideLoop::Clock::now() + 1ms; },
                .show =
                    [this](bool full) {
                        shows();
                        if (!full) {
                            ++again;
                            return false;
                        }
                        if (left == 0) {
                            left = slices;
                        }
                        if (--left > 0) {
                            return false;
                        }
                        texture = place;
                        halves += std::ranges::count(texture, texture.front()) != std::ssize(texture) ? 1 : 0;
                        seen.push_back(texture.front());
                        return true;
                    }};
    }
    void give(int number) {
        side.hand_over([&] { std::ranges::fill(place, number); });
    }
};

}  // namespace

TEST_CASE("side loop: every picture of the loop is shown whole and in its order", "[platform][side_loop]") {
    for (const int slices : {1, 3}) {
        MadeUp w;
        w.slices = slices;
        CHECK(w.side.run(
            [&] {
                for (int i = 1; i <= 300; ++i) {
                    w.give(i);
                }
                w.side.await_picture();
                w.side.await_picture();
                w.side.await_picture();
            },
            w.window()));
        CHECK(w.halves == 0);
        REQUIRE(w.seen.size() == 300);
        for (int i = 0; i < 300; ++i) {
            CHECK(w.seen[static_cast<std::size_t>(i)] == i + 1);
        }
    }
}

TEST_CASE("side loop: a picture that comes while the last one is shown is not lost", "[platform][side_loop]") {
    MadeUp w;
    SideLoop::Window window = w.window();
    const auto show = window.show;
    window.show = [&](bool full) {  // as a window nobody sees, which takes whatever there is
        std::this_thread::sleep_for(1ms);
        return show(full) || !full;
    };
    CHECK(w.side.run(
        [&] {
            for (int i = 1; i <= 100; ++i) {
                w.side.await_picture();
                w.give(i);
            }
            w.side.await_picture();
            w.side.await_picture();
        },
        window));
    CHECK(w.seen.size() == 100);
}

TEST_CASE("side loop: the last picture is shown on while the loop works", "[platform][side_loop]") {
    MadeUp w;
    int during = 0;
    CHECK(w.side.run(
        [&] {
            w.give(1);
            w.side.await_picture();
            // A turn is worked out until the window has shown it often enough; asking the window for it would wake it.
            const int before = w.again;
            const auto limit = std::chrono::steady_clock::now() + 60s;
            while (w.again - before <= 5 && std::chrono::steady_clock::now() < limit) {
                std::this_thread::sleep_for(1ms);
            }
            during = w.again - before;
        },
        w.window()));
    CHECK(during > 5);
    CHECK(w.seen == std::vector{1});
}

TEST_CASE("side loop: the loop's calls run on the window's thread, and their errors come back",
          "[platform][side_loop]") {
    MadeUp w;
    const auto here = std::this_thread::get_id();
    CHECK_FALSE(w.side.aside());
    bool beside = false;
    bool on_window = false;
    std::string error;
    CHECK(w.side.run(
        [&] {
            beside = std::this_thread::get_id() != here && w.side.aside();
            w.side.call([&] { on_window = std::this_thread::get_id() == here && !w.side.aside(); });
            try {
                w.side.call([] { throw std::runtime_error("no"); });
            } catch (const std::runtime_error& e) {
                error = e.what();
            }
            w.give(7);
        },
        w.window()));
    CHECK(beside);
    CHECK(on_window);
    CHECK(error == "no");
    CHECK_FALSE(w.side.aside());
    // The next loop begins anew.
    CHECK(w.side.run([&] { w.side.call([] {}); }, w.window()));
}

TEST_CASE("side loop: an error of the loop or of the picture ends both", "[platform][side_loop]") {
    MadeUp loop_fails;
    CHECK_THROWS_AS(loop_fails.side.run([] { throw std::out_of_range("loop"); }, loop_fails.window()),
                    std::out_of_range);

    MadeUp card_fails;
    card_fails.shows = [] { throw std::runtime_error("card"); };
    bool still_served = false;
    CHECK_THROWS_AS(card_fails.side.run(
                        [&] {
                            try {
                                for (;;) {
                                    card_fails.give(1);
                                }
                            } catch (const std::runtime_error&) {
                                card_fails.side.call([&] { still_served = true; });  // the last save asks something
                                throw;
                            }
                        },
                        card_fails.window()),
                    std::runtime_error);
    CHECK(still_served);

    MadeUp look_fails;
    look_fails.look = [] { throw std::runtime_error("look"); };
    CHECK_THROWS_AS(look_fails.side.run(
                        [&] {
                            for (;;) {
                                look_fails.side.await_picture();
                            }
                        },
                        look_fails.window()),
                    std::runtime_error);
}

TEST_CASE("side loop: the end of the session is worked on by the loop", "[platform][side_loop]") {
    // The system tells the window while the loop waits for its events, for its picture, or works on.
    for (const int way : {0, 1, 2}) {
        MadeUp w;
        const auto here = std::this_thread::get_id();
        bool asked = false;
        bool by_loop = false;
        bool nested = false;
        const auto ended = [&] {
            by_loop = std::this_thread::get_id() != here;
            w.side.call([&] { nested = std::this_thread::get_id() == here; });  // where the window stands
        };
        const auto tell = [&] {
            if (!asked) {
                asked = true;
                w.side.ask_loop(ended);
            }
        };
        if (way == 1) {
            w.look = tell;
        }
        CHECK(w.side.run(
            [&] {
                if (way == 0) {
                    w.side.call(tell, true);
                } else if (way == 1) {
                    std::this_thread::sleep_for(20ms);
                    w.give(1);
                    w.give(2);
                    w.side.await_picture();
                }
            },
            w.window()));
        if (way == 2) {  // no loop any more: whoever is told does it
            tell();
            CHECK(asked);
            CHECK_FALSE(by_loop);
        } else {
            CHECK(by_loop);
        }
        CHECK(nested);
    }
}

TEST_CASE("side loop: the end of the session comes while a call is served that does not answer",
          "[platform][side_loop]") {
    MadeUp w;
    const auto here = std::this_thread::get_id();
    bool by_loop = false;
    bool answered = false;
    CHECK(w.side.run(
        [&] {
            // A text of another program is pasted, and the system uses the moment.
            w.side.call(
                [&] { answered = w.side.ask_loop([&] { by_loop = std::this_thread::get_id() != here; }, 20ms, 5s); });
        },
        w.window()));
    CHECK(answered);
    CHECK(by_loop);
}

TEST_CASE("side loop: a loop that is busy is not waited for without end, and saves when it comes by",
          "[platform][side_loop]") {
    for (const bool comes_by : {true, false}) {
        CAPTURE(comes_by);
        MadeUp w;
        std::atomic<bool> busy = false;
        std::atomic<bool> given_up = false;
        bool asked = false;
        bool answered = true;
        int saved = 0;
        w.look = [&] {
            if (busy && !asked) {
                asked = true;
                answered = w.side.ask_loop([&] { ++saved; }, 5ms, 30ms);
                given_up = true;
            }
        };
        CHECK(w.side.run(
            [&] {
                busy = true;
                while (!given_up) {
                    std::this_thread::sleep_for(1ms);
                }
                if (comes_by) {
                    w.give(1);
                }
            },
            w.window()));
        CHECK_FALSE(answered);
        CHECK(saved == 1);
    }
}

TEST_CASE("side loop: the last picture is read again only while nobody writes", "[platform][side_loop]") {
    MadeUp w;
    int read = 0;
    int refused = 0;
    int halves = 0;
    w.look = [&] {
        const bool ran = w.side.read_again([&] {
            ++read;
            halves += std::ranges::count(w.place, w.place.front()) != std::ssize(w.place) ? 1 : 0;
        });
        refused += ran ? 0 : 1;
    };
    CHECK(w.side.run(
        [&] {
            for (int i = 1; i <= 200; ++i) {
                w.side.hand_over([&] {
                    for (int& value : w.place) {
                        value = i;
                    }
                    std::this_thread::sleep_for(200us);
                });
            }
        },
        w.window()));
    CHECK(read > 0);
    CHECK(halves == 0);
    CHECK(w.halves == 0);
}
