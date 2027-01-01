// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where the window goes at a start and which sizes are offered (#534, #535, #536), with made-up monitors.
#include "openmoo2/platform/display_plan.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <functional>

#include "made_up_monitors.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;
using platform::DisplayMemory;
using platform::Monitor;
using platform::StartPlan;
using render::Rect;
using render::Size;
using test::made_up;

namespace {

// The inside of `window` and its title bar lie in the usable area.
bool wholly_visible(Rect window, const Monitor& m) {
    const Rect with_bar{window.x, window.y - m.title_bar, window.w, window.h + m.title_bar};
    return render::intersect(with_bar, m.usable) == with_bar;
}

// A window of 800x600 at 100,200 of the right monitor.
DisplayMemory on_the_right(bool fullscreen) {
    return {.fullscreen = fullscreen,
            .monitor = {.name = "Right", .bounds = {1920, 0, 2560, 1440}},
            .window = {100, 200, 800, 600}};
}

}  // namespace

TEST_CASE("display: the first start is full screen on the main monitor", "[platform][display]") {
    const auto monitors = test::two_monitors();
    const StartPlan plan = platform::plan_start(monitors, {});
    CHECK(plan.fullscreen);
    CHECK_FALSE(plan.maximized);
    CHECK(plan.monitor == 1);
    CHECK(Size{plan.window.w, plan.window.h} == Size{640, 480});  // waits behind it
    CHECK(wholly_visible(plan.window, monitors[0]));
    // A size asked for makes a window, unless full screen is asked for too.
    CHECK_FALSE(platform::plan_start(monitors, {.size = {800, 600}}).fullscreen);
    CHECK(platform::plan_start(monitors, {.fullscreen = true, .size = {800, 600}}).fullscreen);
    CHECK_FALSE(platform::plan_start(monitors, {.fullscreen = false}).fullscreen);
}

TEST_CASE("display: a start is as the window was left", "[platform][display]") {
    const auto monitors = test::two_monitors();
    StartPlan plan = platform::plan_start(monitors, {.memory = on_the_right(false)});
    CHECK_FALSE(plan.fullscreen);
    CHECK(plan.monitor == 2);
    CHECK(plan.window == Rect{2020, 200, 800, 600});
    plan = platform::plan_start(monitors, {.memory = on_the_right(true)});
    CHECK(plan.fullscreen);
    CHECK(plan.monitor == 2);
    // What is asked for wins; the rest stays as remembered.
    CHECK(platform::plan_start(monitors, {.fullscreen = true, .memory = on_the_right(false)}).fullscreen);
    plan = platform::plan_start(monitors, {.size = {640, 480}, .memory = on_the_right(false)});
    CHECK(plan.window == Rect{2020, 200, 640, 480});
    DisplayMemory large = on_the_right(false);
    large.maximized = true;
    CHECK(platform::plan_start(monitors, {.memory = large}).maximized);
}

TEST_CASE("display: a missing monitor, and none at all", "[platform][display]") {
    const std::vector<Monitor> one{made_up(7, "Left", {0, 0, 1920, 1080}, true)};
    const StartPlan plan = platform::plan_start(one, {.memory = on_the_right(false)});
    CHECK(plan.monitor == 7);
    CHECK(Size{plan.window.w, plan.window.h} == Size{800, 600});
    CHECK(wholly_visible(plan.window, one[0]));
    const StartPlan blind = platform::plan_start({}, {.memory = on_the_right(false)});
    CHECK(blind.monitor == 0);
    CHECK(Size{blind.window.w, blind.window.h} == Size{800, 600});
    CHECK(platform::plan_start({}, {}).window == Rect{0, 0, 1280, 960});
}

TEST_CASE("display: monitors are known by name and place, not by number", "[platform][display]") {
    using platform::find_monitor;
    // The same two with other numbers and in another order.
    const std::vector<Monitor> swapped{made_up(9, "Right", {1920, 0, 2560, 1440}, true),
                                       made_up(3, "Left", {0, 0, 1920, 1080})};
    CHECK(find_monitor(swapped, {.name = "Right", .bounds = {1920, 0, 2560, 1440}})->id == 9);
    // Moved to the left side and turned: still the same one.
    const std::vector<Monitor> turned{made_up(1, "Left", {0, 0, 1920, 1080}, true),
                                      made_up(2, "Right", {-1440, 0, 1440, 2560})};
    CHECK(find_monitor(turned, {.name = "Right", .bounds = {1920, 0, 2560, 1440}})->id == 2);
    const StartPlan plan = platform::plan_start(turned, {.memory = on_the_right(false)});
    CHECK(plan.window == Rect{-1340, 200, 800, 600});
    // Two of the same kind: the one nearest to the old place.
    const std::vector<Monitor> twins{made_up(1, "Same", {0, 0, 1920, 1080}, true),
                                     made_up(2, "Same", {1920, 0, 1920, 1080})};
    CHECK(find_monitor(twins, {.name = "Same", .bounds = {1920, 0, 1920, 1080}})->id == 2);
    CHECK(find_monitor(twins, {.name = "Same", .bounds = {0, 0, 1920, 1080}})->id == 1);
    // Another one at the same place is not it, unless a name is missing.
    CHECK(find_monitor(twins, {.name = "Other", .bounds = {0, 0, 1920, 1080}}) == nullptr);
    CHECK(find_monitor(twins, {.name = "", .bounds = {1920, 0, 1920, 1080}})->id == 2);
    CHECK(find_monitor(twins, {.name = "", .bounds = {5, 0, 1920, 1080}}) == nullptr);
    CHECK(find_monitor(twins, {}) == nullptr);
}

TEST_CASE("display: the monitor that shows most of the window", "[platform][display]") {
    const auto monitors = test::two_monitors();
    CHECK(platform::monitor_under(monitors, {1000, 100, 1200, 800})->id == 1);  // 920 of 1200 columns on the left one
    CHECK(platform::monitor_under(monitors, {1500, 100, 1200, 800})->id == 2);
    CHECK(platform::monitor_under(monitors, {5000, 100, 300, 300})->id == 2);  // outside: the nearest one
    CHECK(platform::monitor_under(monitors, {-900, 100, 300, 300})->id == 1);
    CHECK(platform::monitor_under({}, {0, 0, 10, 10}) == nullptr);
}

TEST_CASE("display: a window never lies outside the visible area", "[platform][display]") {
    const auto monitors = test::two_monitors();
    for (const Monitor& m : monitors) {
        for (const Rect r : {Rect{-5000, -5000, 800, 600}, Rect{9000, 9000, 800, 600}, Rect{0, 0, 9000, 9000},
                             Rect{m.bounds.x, m.bounds.y, 800, 600}, m.bounds}) {
            CHECK(wholly_visible(platform::fit_window(r, m), m));
        }
    }
    CHECK(platform::reachable({100, 100, 800, 600}, monitors));
    CHECK(platform::reachable({1500, 100, 800, 600}, monitors));     // across both
    CHECK_FALSE(platform::reachable({100, 0, 800, 600}, monitors));  // the title bar is above the screen
    CHECK_FALSE(platform::reachable({100, 1200, 800, 600}, monitors));
    CHECK_FALSE(platform::reachable({-780, 100, 800, 600}, monitors));  // 20 columns are not enough to take hold of
}

TEST_CASE("display: a window nobody sees keeps the size asked for (#625)", "[platform][display]") {
    const auto monitors = test::two_monitors();
    const Size large{7680, 4320};
    const auto plan = platform::plan_start(monitors, {.fullscreen = false, .size = large, .unseen = true});
    CHECK(Size{plan.window.w, plan.window.h} == large);
    // Without the size, and for a window the player sees, as always.
    CHECK(platform::plan_start(monitors, {.fullscreen = false, .unseen = true}) ==
          platform::plan_start(monitors, {.fullscreen = false}));
    const auto seen = platform::plan_start(monitors, {.fullscreen = false, .size = large});
    CHECK(wholly_visible(seen.window, monitors.front()));
}

TEST_CASE("display: a window is never too small to see (#555)", "[platform][display]") {
    const auto monitors = test::two_monitors();
    const Size least = platform::kSmallestWindow;
    // A damaged window.ini, on its monitor, without it and without any monitor; only one side too small.
    for (const Rect damaged : {Rect{0, 0, 1, 1}, Rect{100, 200, 319, 239}}) {
        DisplayMemory memory = on_the_right(false);
        memory.window = damaged;
        for (const auto& present : {monitors, std::vector<Monitor>{monitors[0]}, std::vector<Monitor>{}}) {
            const StartPlan plan = platform::plan_start(present, {.memory = memory});
            CHECK(Size{plan.window.w, plan.window.h} == least);
        }
    }
    CHECK(platform::fit_window({100, 100, 5, 600}, monitors[0]) == Rect{100, 100, 320, 600});
    CHECK(platform::plan_start(monitors, {.size = {10, 10}}).window.w == 320);
    // The smallest size itself stays, and a monitor without that much room is filled.
    CHECK(platform::fit_window({100, 100, 320, 240}, monitors[0]) == Rect{100, 100, 320, 240});
    const Monitor tiny = made_up(1, "Tiny", {0, 0, 300, 200}, true);
    CHECK(wholly_visible(platform::fit_window({0, 0, 1, 1}, tiny), tiny));
}

TEST_CASE("display: monitors with different scaling", "[platform][display]") {
    auto monitors = test::two_monitors();
    monitors[1].title_bar = 48;  // 150 %
    CHECK(platform::fit_window({1920, 0, 800, 600}, monitors[1]).y == 48);
    CHECK(platform::fit_window({0, 0, 800, 600}, monitors[0]).y == 32);
    // A system that counts in points: the sizes of the window are points, the resolutions pixels.
    Monitor points = made_up(1, "Points", {0, 0, 1280, 720}, true);
    points.pixels = {2560, 1440};
    CHECK(platform::full_screen_sizes(points) == std::vector<Size>{{1920, 1080}, {1280, 720}, {640, 480}});
    CHECK(platform::window_sizes(points) == std::vector<Size>{{800, 600}, {640, 480}});
}

TEST_CASE("display: the sizes to choose from are cleaned", "[platform][display]") {
    const auto monitors = test::two_monitors();
    CHECK(platform::full_screen_sizes(monitors[1]) == std::vector<Size>{{1920, 1080}, {1280, 720}, {640, 480}});
    CHECK(platform::full_screen_sizes(monitors[0]) == std::vector<Size>{{1280, 720}, {640, 480}});  // not its own again
    Monitor standing = made_up(1, "Standing", {0, 0, 1440, 2560}, true);
    standing.modes = {{1080, 1920}, {1920, 1080}, {1080, 1920}};
    CHECK(platform::full_screen_sizes(standing) == std::vector<Size>{{1080, 1920}});
    for (const Size s : platform::window_sizes(monitors[0])) {
        CHECK((s.w <= 1920 && s.h <= 1080 - 40 - 32));
    }
    CHECK(platform::window_sizes(monitors[0]).front() == Size{1600, 900});
    CHECK(platform::drawn_resolution({1280, 720}, {2560, 1440}) == Size{1280, 720});
    CHECK(platform::drawn_resolution({3840, 2160}, {2560, 1440}) == Size{});  // chosen on another monitor
    CHECK(platform::drawn_resolution({2560, 1440}, {2560, 1440}) == Size{});
    CHECK(platform::drawn_resolution({}, {2560, 1440}) == Size{});
}

TEST_CASE("display: the keys that switch full screen", "[platform][display]") {
    using platform::is_fullscreen_key;
    namespace keys = platform::keys;
    CHECK(is_fullscreen_key(keys::f11, 0));
    CHECK(is_fullscreen_key(keys::enter, platform::kModAlt));
    CHECK(is_fullscreen_key(0x40000058, platform::kModAlt));
    CHECK_FALSE(is_fullscreen_key(keys::enter, 0));
    CHECK_FALSE(is_fullscreen_key(keys::enter, platform::kModShift));
    CHECK_FALSE(is_fullscreen_key(keys::enter, platform::kModAlt | platform::kModCtrl));
    CHECK_FALSE(is_fullscreen_key(keys::space, platform::kModAlt));
}

TEST_CASE("display: a monitor named in the configuration file (#601)", "[platform][display]") {
    using platform::find_named_monitor;
    using platform::monitor_text;
    // Not in the order they stand on the desk; two of the same kind, one without a name.
    const std::vector<Monitor> monitors{
        made_up(1, "Same", {1920, 0, 1920, 1080}, true), made_up(2, "Same", {0, 0, 1920, 1080}),
        made_up(3, " Wide One\n", {3840, 0, 2560, 1440}), made_up(4, "", {-1280, 0, 1280, 1024}),
        made_up(5, "Odd #2", {6400, 0, 1920, 1080})};
    const auto id = [&](std::string_view text) {
        const Monitor* m = find_named_monitor(monitors, text);
        return m == nullptr ? 0U : m->id;
    };
    CHECK(id("main") == 1);
    CHECK(id("Same") == 2);  // the left one
    CHECK(id("same #2") == 1);
    CHECK(id("Wide One") == 3);
    CHECK(id("wide") == 3);
    CHECK(id("#1") == 4);
    CHECK(id("#5") == 5);
    CHECK(id("Odd #2") == 5);
    for (const std::string_view nobody : {"", "Other", "Same #3", "#0", "#6", "#", "Same #x", "#-1"}) {
        INFO(nobody);
        CHECK(id(nobody) == 0);
    }
    CHECK(find_named_monitor({}, "main") == nullptr);
    // What the program writes finds the same one again.
    CHECK(monitor_text(monitors, monitors[0]) == "Same #2");
    CHECK(monitor_text(monitors, monitors[2]) == "Wide One");
    CHECK(monitor_text(monitors, monitors[3]) == "#1");
    for (const Monitor& m : monitors) {
        CHECK(id(monitor_text(monitors, m)) == m.id);
    }
    const std::vector<Monitor> strange{made_up(1, "Main", {0, 0, 800, 600}, true),
                                       made_up(2, "auto", {800, 0, 800, 600})};
    CHECK(monitor_text(strange, strange[1]) == "#2");
}

TEST_CASE("display: the named monitor wins over the remembered one, a missing one counts as open (#601)",
          "[platform][display]") {
    const auto monitors = test::two_monitors();
    const DisplayMemory memory = on_the_right(true);
    CHECK(platform::plan_start(monitors, {.memory = memory}).monitor == 2);
    const StartPlan left = platform::plan_start(monitors, {.memory = memory, .monitor = "Left"});
    CHECK(left.monitor == 1);
    CHECK(left.fullscreen);
    CHECK(wholly_visible(left.window, monitors[0]));
    CHECK(platform::plan_start(monitors, {.monitor = "Right"}).monitor == 2);
    CHECK(platform::plan_start(monitors, {.memory = memory, .monitor = "Gone"}) ==
          platform::plan_start(monitors, {.memory = memory}));
    CHECK(platform::plan_start(monitors, {.monitor = "Gone"}).monitor == 1);
    // The remembered place counts on its own monitor.
    CHECK(platform::plan_start(monitors, {.memory = memory, .monitor = "Right"}) ==
          platform::plan_start(monitors, {.memory = memory}));
}

TEST_CASE("display plan: the shape of a size, and the largest part of an area that has it (#2934)",
          "[platform][display][shape]") {
    constexpr Size k4_3{4, 3}, k16_9{16, 9}, k21_9{64, 27}, k32_9{32, 9};
    for (const Size s : {Size{2560, 1080}, Size{3440, 1440}, Size{3840, 1600}, Size{5120, 2160}, Size{1280, 540}}) {
        CAPTURE(s.w, s.h);
        CHECK(platform::has_shape(s, k21_9));
        CHECK_FALSE(platform::has_shape(s, k16_9));
        CHECK_FALSE(platform::has_shape(s, k32_9));
    }
    CHECK(platform::has_shape({1366, 768}, k16_9));
    CHECK(platform::has_shape({5120, 1440}, k32_9));
    CHECK(platform::has_shape({640, 480}, k4_3));
    CHECK_FALSE(platform::has_shape({1280, 1024}, k4_3));
    CHECK_FALSE(platform::has_shape({1920, 1200}, k16_9));
    CHECK(platform::has_shape({1920, 1200}, {}));  // any
    CHECK_FALSE(platform::has_shape({0, 0}, k16_9));
    CHECK(platform::largest_of_shape({5120, 2160}, k16_9) == Size{3840, 2160});
    CHECK(platform::largest_of_shape({5120, 2160}, k21_9) == Size{5120, 2160});
    CHECK(platform::largest_of_shape({3440, 1440}, k21_9) == Size{3440, 1440});  // no bar of a few pixels
    CHECK(platform::largest_of_shape({5120, 2160}, k32_9) == Size{5120, 1440});
    CHECK(platform::largest_of_shape({1920, 1080}, k21_9) == Size{1920, 810});
    CHECK(platform::largest_of_shape({1920, 1080}, k4_3) == Size{1440, 1080});
    CHECK(platform::largest_of_shape({1920, 1080}, {}) == Size{1920, 1080});
}

TEST_CASE("display plan: with a shape only sizes of that one are offered (#2934)", "[platform][display][shape]") {
    const Monitor wide = made_up(1, "Wide", {0, 0, 5120, 2160}, true);
    const Monitor usual = made_up(2, "Usual", {0, 0, 1920, 1080});
    for (const Size shape : {Size{4, 3}, Size{16, 9}, Size{64, 27}, Size{32, 9}}) {
        CAPTURE(shape.w, shape.h);
        for (const Monitor& m : {wide, usual}) {
            CAPTURE(m.name);
            for (const auto& sizes : {platform::window_sizes(m, shape), platform::full_screen_sizes(m, shape)}) {
                CHECK_FALSE(sizes.empty());
                CHECK(std::ranges::is_sorted(sizes, std::greater{}, &Size::w));
                for (const Size s : sizes) {
                    CAPTURE(s.w, s.h);
                    CHECK(platform::has_shape(s, shape));
                    CHECK(s.w <= m.pixels.w);
                    CHECK(s.h <= m.pixels.h);
                }
            }
        }
    }
    CHECK(platform::window_sizes(wide, {64, 27}).front() == Size{3840, 1600});  // below the title bar
    CHECK(platform::window_sizes(wide, {16, 9}).front() == Size{3200, 1800});
    CHECK(platform::window_sizes(wide, {32, 9}).front() == Size{5120, 1440});
    CHECK(platform::full_screen_sizes(wide, {64, 27}).front() == Size{3840, 1600});
    CHECK(platform::window_sizes(usual, {64, 27}).front() == Size{1920, 810});
}
