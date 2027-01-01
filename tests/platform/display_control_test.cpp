// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Full screen, monitors and the window's place while the program runs (#534, #535, #536), on a made-up window system.
#include "openmoo2/platform/display_control.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>

#include "made_up_monitors.hpp"

using namespace openmoo2;
using platform::DisplayMemory;
using render::Rect;
using render::Size;

namespace {

constexpr Size kBase{640, 480};

// A program run: the window as the plan says, then the control.
struct Run {
    test::MadeUpDevice device;
    std::optional<platform::DisplayControl> control;
    std::int64_t clock = 100000;

    explicit Run(const std::optional<DisplayMemory>& memory = std::nullopt, std::optional<bool> fullscreen = false,
                 std::vector<platform::Monitor> monitors = test::two_monitors()) {
        device.all = std::move(monitors);
        const platform::StartPlan plan =
            platform::plan_start(device.all, {.fullscreen = fullscreen, .base_size = kBase, .memory = memory});
        if (plan.fullscreen) {
            device.fill_monitor(plan.monitor);
        } else {
            device.place(plan.window, plan.maximized);
        }
        device.fills = device.places = 0;
        control.emplace(device, plan, memory ? memory->resolution : Size{}, kBase);
    }
    // The player's hand, some time later.
    void drag(Rect window) {
        device.now.window = window;
        clock += 60000;
        control->look(clock);
    }
    void monitors(std::vector<platform::Monitor> now) {
        device.all = std::move(now);
        clock += 60000;
        control->monitors_changed(clock);
        control->look(clock);
    }
};

}  // namespace

TEST_CASE("display control: full screen opens on the monitor under the window and gives the window back",
          "[platform][display]") {
    Run run;
    const Rect right{2100, 150, 1000, 700};
    run.drag(right);
    run.control->toggle();
    CHECK(run.device.full);
    CHECK(run.device.now.window == Rect{1920, 0, 2560, 1440});
    CHECK(run.control->full_screen());
    run.control->look(run.clock);
    run.control->toggle();
    CHECK_FALSE(run.device.full);
    CHECK(run.device.now.window == right);
    // Dragged to the other one: that one is filled, also when a part still lies on the first.
    const Rect across{1200, 100, 1000, 700};
    run.drag(across);
    run.control->toggle();
    CHECK(run.device.now.window == Rect{0, 0, 1920, 1080});
    run.control->toggle();
    CHECK(run.device.now.window == across);
    // A system that refuses leaves everything as it was.
    run.device.refuses = true;
    run.control->toggle();
    CHECK_FALSE(run.control->full_screen());
}

TEST_CASE("display control: a maximized window comes back maximized", "[platform][display]") {
    Run run;
    const Rect plain{100, 100, 1000, 700};
    run.drag(plain);
    run.device.now = {.window = {0, 32, 1920, 1008}, .maximized = true};
    run.control->look(run.clock += 10000);
    CHECK(run.control->memory().maximized);
    CHECK(run.control->memory().window == plain);  // the size behind it is kept
    run.control->toggle();
    run.control->toggle();
    CHECK(run.device.now.maximized);
    CHECK(run.device.now.window == plain);
}

TEST_CASE("display control: what is left comes back at the next start", "[platform][display]") {
    Run first;
    first.drag({2100, 150, 1000, 700});
    first.control->toggle();
    first.control->choose_resolution({1280, 720});
    const DisplayMemory left = first.control->memory();
    CHECK(left.fullscreen);
    CHECK(left.monitor.name == "Right");

    Run second(left, std::nullopt);
    CHECK(second.device.now.window == Rect{1920, 0, 2560, 1440});
    CHECK(second.control->resolution() == Size{1280, 720});
    CHECK(second.control->memory() == left);
    second.control->toggle();
    CHECK(second.device.now.window == Rect{2100, 150, 1000, 700});
    CHECK(second.control->resolution() == Size{});  // only in full screen
}

TEST_CASE("display control: monitor, window size and resolution from the settings", "[platform][display]") {
    Run run;
    run.drag({100, 150, 1000, 700});
    run.control->choose_monitor(2);
    CHECK(run.device.now.window == Rect{2020, 150, 1000, 700});
    run.control->set_full_screen(true);
    run.control->choose_monitor(1);
    CHECK(run.device.now.window == Rect{0, 0, 1920, 1080});
    CHECK(run.control->monitor()->id == 1);
    run.control->choose_monitor(77);  // not there
    CHECK(run.control->monitor()->id == 1);
    run.control->set_full_screen(false);
    CHECK(run.device.now.window == Rect{100, 150, 1000, 700});

    run.control->choose_window_size({800, 600});
    CHECK(run.device.now.window == Rect{200, 200, 800, 600});  // round the same middle
    CHECK_FALSE(run.control->automatic_window());
    run.control->choose_window_size({});
    CHECK(run.control->window_size() == Size{640, 480});
    CHECK(run.control->automatic_window());

    // A resolution the other monitor does not hold is not used there, but not forgotten.
    run.control->choose_monitor(2);
    run.control->set_full_screen(true);
    run.control->choose_resolution({1920, 1080});
    CHECK(run.control->resolution() == Size{1920, 1080});
    run.control->choose_monitor(1);
    CHECK(run.control->resolution() == Size{});
    run.control->choose_monitor(2);
    CHECK(run.control->resolution() == Size{1920, 1080});
}

TEST_CASE("display control: the monitor goes to sleep and comes back", "[platform][display]") {
    const auto both = test::two_monitors();
    const std::vector<platform::Monitor> left_only{both[0]};
    for (const bool full : {false, true}) {
        INFO("full screen " << full);
        Run run;
        run.drag({2100, 150, 1000, 700});
        run.control->set_full_screen(full);
        const DisplayMemory before = run.control->memory();
        run.monitors(left_only);
        CHECK(run.control->monitor()->id == 1);
        CHECK(run.device.full == full);
        CHECK(platform::monitor_under(both, run.device.now.window)->id == 1);
        CHECK(run.control->memory() == before);  // quitting now does not forget the player's monitor
        run.monitors({});                        // all of them asleep
        CHECK(run.control->memory() == before);
        run.monitors(both);
        CHECK(run.device.now.window == (full ? Rect{1920, 0, 2560, 1440} : Rect{2100, 150, 1000, 700}));
        CHECK(run.control->memory() == before);
    }
}

TEST_CASE("display control: who moves the window while the monitor is missing stays there", "[platform][display]") {
    const auto both = test::two_monitors();
    Run run;
    run.drag({2100, 150, 1000, 700});
    run.monitors({both[0]});
    // The system pushes the window about at once: not the player.
    run.device.now.window = {40, 60, 1000, 700};
    run.control->look(run.clock + 500);
    CHECK(run.control->memory().monitor.name == "Right");
    // Later the player does.
    run.drag({300, 200, 900, 650});
    CHECK(run.control->memory().monitor.name == "Left");
    const int places = run.device.places;
    run.monitors(both);
    CHECK(run.device.places == places);
    CHECK(run.device.now.window == Rect{300, 200, 900, 650});
}

TEST_CASE("display control: a monitor is moved, turned or gets another resolution", "[platform][display]") {
    auto monitors = test::two_monitors();
    Run run;
    run.drag({2100, 150, 1000, 700});
    monitors[1] = test::made_up(2, "Right", {-1440, 0, 1440, 2560});
    run.monitors(monitors);
    CHECK(run.device.now.window == Rect{-1260, 150, 1000, 700});
    run.control->toggle();
    CHECK(run.device.now.window == Rect{-1440, 0, 1440, 2560});
    // In full screen the picture takes the new shape.
    monitors[1] = test::made_up(2, "Right", {-3440, 0, 3440, 1440});
    run.monitors(monitors);
    CHECK(run.device.now.window == Rect{-3440, 0, 3440, 1440});
    // Another task bar alone moves nothing that can still be reached.
    run.control->toggle();
    const int places = run.device.places;
    monitors[1].usable.h -= 20;
    run.monitors(monitors);
    CHECK(run.device.places == places);
}

TEST_CASE("display control: the system takes the picture to another monitor or out of full screen",
          "[platform][display]") {
    Run run(std::nullopt, true);
    CHECK(run.control->monitor()->id == 1);
    run.drag({1920, 0, 2560, 1440});
    CHECK(run.control->monitor()->id == 2);
    CHECK(run.control->memory().monitor.name == "Right");
    run.control->system_switched(false);
    CHECK_FALSE(run.control->full_screen());
    // Minimized windows say nothing about their place.
    const DisplayMemory before = run.control->memory();
    run.device.now = {.window = {-32000, -32000, 160, 28}, .minimized = true};
    run.control->look(run.clock += 10000);
    CHECK(run.control->memory() == before);
}

TEST_CASE("display control: a system that names the monitor but not the place", "[platform][display]") {
    Run run;
    run.device.now = {.window = {0, 0, 1000, 700}, .monitor = 2};
    run.control->look(run.clock += 10000);
    run.control->toggle();
    CHECK(run.device.now.window == Rect{1920, 0, 2560, 1440});
}

TEST_CASE("display control: a window that no longer fits a smaller monitor is made to fit (#1851)",
          "[platform][display]") {
    auto monitors = test::two_monitors();
    Run run;
    run.drag({100, 100, 1600, 900});
    monitors[0] = test::made_up(1, "Left", {0, 0, 1280, 720});
    run.monitors(monitors);
    const Rect inside = monitors[0].usable;
    const auto whole = [&](Rect w) {
        return w.x >= inside.x && w.y >= inside.y + monitors[0].title_bar && w.x + w.w <= inside.x + inside.w &&
               w.y + w.h <= inside.y + inside.h;
    };
    CHECK(whole(run.device.now.window));

    SECTION("a window that still fits keeps its size") {
        run.drag({50, 50, 700, 500});
        monitors[0] = test::made_up(1, "Left", {0, 0, 1024, 768});
        run.monitors(monitors);
        CHECK(run.control->window_size() == Size{700, 500});
    }
}

TEST_CASE("display control: after full screen on a monitor that became smaller the window fits (#1851)",
          "[platform][display]") {
    auto monitors = test::two_monitors();
    Run run;
    run.drag({100, 100, 1600, 900});
    run.control->toggle();
    monitors[0] = test::made_up(1, "Left", {0, 0, 1280, 720});
    run.monitors(monitors);
    run.control->toggle();
    CHECK(run.device.now.window.w <= 1280);
    CHECK(run.device.now.window.h <= 720 - monitors[0].title_bar);
}

TEST_CASE("display control: a maximized window gives back a size that fits the smaller monitor (#1851)",
          "[platform][display]") {
    auto monitors = test::two_monitors();
    Run run;
    run.drag({100, 100, 1600, 900});
    run.device.now = {.window = {0, 32, 1920, 1008}, .maximized = true};
    run.control->look(run.clock += 10000);
    monitors[0] = test::made_up(1, "Left", {0, 0, 1280, 720});
    run.device.all = monitors;
    run.clock += 60000;
    run.control->monitors_changed(run.clock);
    CHECK(run.device.now.maximized);
    CHECK(run.device.now.window.w <= 1280);
    CHECK(run.device.now.window.h <= 720);
}

TEST_CASE("display control: a maximized window on the monitor that waits for a missing one fits it (#1851)",
          "[platform][display]") {
    auto monitors = test::two_monitors();
    Run run;
    run.drag({2000, 100, 2400, 1300});
    run.device.now = {.window = {1920, 32, 2560, 1408}, .maximized = true};
    run.control->look(run.clock += 10000);
    monitors.pop_back();
    run.device.all = monitors;
    run.clock += 60000;
    run.control->monitors_changed(run.clock);
    CHECK(run.device.now.maximized);
    CHECK(run.device.now.window.w <= 1920);
    CHECK(run.device.now.window.h <= 1080);
}

TEST_CASE("display control: a minimised window does not pop up when its monitor shrinks or goes (#1851)",
          "[platform][display]") {
    for (const bool goes : {false, true}) {
        INFO("the monitor goes: " << goes);
        auto monitors = test::two_monitors();
        Run run;
        run.drag({2000, 100, 2400, 1300});
        run.device.now = {.window = {1920, 32, 2560, 1408}, .maximized = true};
        run.control->look(run.clock += 10000);
        run.device.now.minimized = true;
        const int places = run.device.places;
        if (goes) {
            monitors.pop_back();
        } else {
            monitors[1] = test::made_up(2, "Right", {1920, 0, 1280, 720});
        }
        run.monitors(monitors);
        CHECK(run.device.places == places);
        CHECK(run.device.now.minimized);
        // The player brings it back: it fits, and is maximized as before.
        run.device.now.minimized = false;
        run.control->look(run.clock += 60000);
        CHECK(run.device.places == places + 1);
        CHECK(run.device.now.maximized);
        CHECK(run.device.now.window.w <= (goes ? 1920 : 1280));
        CHECK(run.device.now.window.h <= (goes ? 1080 : 720));
        run.control->look(run.clock += 10000);
        CHECK(run.device.places == places + 1);
    }
}

TEST_CASE("display control: only the player's hand counts as another size (#2934)", "[platform][display][shape]") {
    Run run;
    const auto round = [&run](std::int64_t later) {
        run.clock += later;
        run.control->look(run.clock);
        return run.control->take_player_size();
    };
    CHECK(round(0) == Size{});  // the first look
    CHECK(round(5000) == Size{});
    // Dragged at its edge: told once. Moved only: not at all.
    run.device.now.window = {100, 100, 900, 700};
    CHECK(round(16) == Size{900, 700});
    CHECK(round(16) == Size{});
    run.device.now.window = {300, 120, 900, 700};
    CHECK(round(16) == Size{});
    // Maximized by hand, and back.
    run.device.now = {.window = {0, 32, 1920, 1008}, .maximized = true};
    CHECK(round(16) == Size{1920, 1008});
    run.device.now = {.window = {300, 120, 900, 700}};
    CHECK(round(16) == Size{900, 700});
    // What the game does is not told, also when the system takes its time and cuts a little off.
    run.control->choose_window_size({1280, 720});
    CHECK(round(16) == Size{});
    run.device.now.window.h = 718;
    CHECK(round(200) == Size{});
    CHECK(round(5000) == Size{});
    run.control->toggle();
    CHECK(round(16) == Size{});
    run.control->toggle();
    CHECK(round(16) == Size{});
    run.control->choose_monitor(2);
    CHECK(round(16) == Size{});
    CHECK(round(5000) == Size{});
    // Nor what a monitor does that goes.
    run.monitors({test::made_up(2, "Left", {0, 0, 1280, 720}, true)});
    CHECK(run.control->take_player_size() == Size{});
}

TEST_CASE("display control: a shape changes what has another one to the largest of it (#2934)",
          "[platform][display][shape]") {
    constexpr Size k16_9{16, 9}, k21_9{64, 27};
    Run run(std::nullopt, false, {test::made_up(1, "Wide", {0, 0, 5120, 2160}, true)});
    CHECK(run.control->choose_shape(k16_9));
    CHECK(run.control->window_size() == Size{3200, 1800});
    CHECK(Size{run.device.now.window.w, run.device.now.window.h} == Size{3200, 1800});
    run.control->choose_window_size({1280, 720});
    const int places = run.device.places;
    CHECK_FALSE(run.control->choose_shape(k16_9));  // it has that shape
    CHECK_FALSE(run.control->choose_shape({}));
    CHECK(run.device.places == places);
    // Behind full screen the window waits until it is seen again; a resolution of another shape goes at once.
    run.control->toggle();
    run.control->choose_resolution({1920, 1080});
    CHECK(run.control->choose_shape(k21_9));
    CHECK(run.control->resolution() == Size{});
    CHECK(run.control->window_size() == Size{1280, 720});
    CHECK_FALSE(run.control->choose_shape({}));  // changed the mind: the window is as it was
    run.control->toggle();
    CHECK(run.control->window_size() == Size{1280, 720});
    run.control->toggle();
    CHECK_FALSE(run.control->choose_shape(k21_9));
    run.control->toggle();
    CHECK(run.control->window_size() == Size{3840, 1600});
    CHECK_FALSE(run.control->full_screen());
    CHECK(Size{run.device.now.window.w, run.device.now.window.h} == Size{3840, 1600});
}
