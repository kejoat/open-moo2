// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Made-up monitors and a made-up window for the tests of the display (#534, #535, #536): nothing real is touched.
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/platform/display_control.hpp"

namespace openmoo2::test {

// A monitor with a task bar of 40 at the bottom.
inline platform::Monitor made_up(std::uint32_t id, std::string name, render::Rect bounds, bool primary = false) {
    return {.id = id,
            .name = std::move(name),
            .bounds = bounds,
            .usable = {bounds.x, bounds.y, bounds.w, bounds.h - 40},
            .pixels = {bounds.w, bounds.h},
            .modes = {{640, 480}, {bounds.w, bounds.h}, {1280, 720}, {1280, 720}, {1920, 1080}, {320, 240}},
            .title_bar = 32,
            .primary = primary};
}

// Two monitors side by side: the main one, and a larger one right of it.
inline std::vector<platform::Monitor> two_monitors() {
    return {made_up(1, "Left", {0, 0, 1920, 1080}, true), made_up(2, "Right", {1920, 0, 2560, 1440})};
}

// A window system in memory. Like a real one it puts full screen on a whole monitor.
class MadeUpDevice final : public platform::DisplayDevice {
public:
    std::vector<platform::Monitor> all = two_monitors();
    platform::Placement now{};
    bool full = false;
    int fills = 0;
    int places = 0;
    bool refuses = false;

    [[nodiscard]] std::vector<platform::Monitor> monitors() const override { return all; }
    [[nodiscard]] platform::Placement placement() const override { return now; }
    bool fill_monitor(std::uint32_t id) override {
        const auto at = std::ranges::find(all, id, &platform::Monitor::id);
        if (refuses || at == all.end()) {
            return false;
        }
        ++fills;
        full = true;
        now = {.window = at->bounds};
        return true;
    }
    bool leave_full_screen() override {
        full = false;
        now = {.window = {5, 5, 100, 100}};  // systems differ in what they restore: the program puts it right
        return true;
    }
    void place(render::Rect window, bool maximized) override {
        ++places;
        now = {.window = window, .maximized = maximized};
    }
};

}  // namespace openmoo2::test
