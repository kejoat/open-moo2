// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/display_plan.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>

#include "openmoo2/platform/window.hpp"

namespace openmoo2::platform {
namespace {

constexpr std::array<render::Size, 14> kWindowSizes{{{3840, 2160},
                                                     {3440, 1440},
                                                     {2560, 1440},
                                                     {2560, 1080},
                                                     {1920, 1440},
                                                     {1920, 1080},
                                                     {1600, 1200},
                                                     {1600, 900},
                                                     {1280, 960},
                                                     {1280, 720},
                                                     {1024, 768},
                                                     {960, 720},
                                                     {800, 600},
                                                     {640, 480}}};
constexpr std::uint32_t kKeypadEnter = 0x40000058;

std::int64_t area(render::Rect r) noexcept {
    return r.empty() ? 0 : std::int64_t{r.w} * r.h;
}

// How far two corners are apart (both axes added).
std::int64_t corner_distance(render::Rect a, render::Rect b) noexcept {
    return std::abs(std::int64_t{a.x} - b.x) + std::abs(std::int64_t{a.y} - b.y);
}

// How far the middle of `window` is from `monitor`; 0 inside.
std::int64_t distance_to(render::Rect window, render::Rect monitor) noexcept {
    const std::int64_t x = std::int64_t{window.x} + window.w / 2;
    const std::int64_t y = std::int64_t{window.y} + window.h / 2;
    const auto outside = [](std::int64_t at, std::int64_t from, std::int64_t size) {
        return at < from ? from - at : std::max<std::int64_t>(0, at - (from + size - 1));
    };
    return outside(x, monitor.x, monitor.w) + outside(y, monitor.y, monitor.h);
}

// The area a window's inside may use: below the title bar.
render::Rect inside_area(const Monitor& m) noexcept {
    const render::Rect u = m.usable.empty() ? m.bounds : m.usable;
    const std::int32_t bar = std::clamp(m.title_bar, 0, u.h / 2);
    return {u.x, u.y + bar, u.w, u.h - bar};
}

}  // namespace

MonitorIdentity identity_of(const Monitor& monitor) {
    return {.name = monitor.name, .bounds = monitor.bounds};
}

const Monitor* find_monitor(std::span<const Monitor> monitors, const MonitorIdentity& wanted) noexcept {
    if (wanted.bounds.empty()) {
        return nullptr;
    }
    const Monitor* best = nullptr;
    for (const Monitor& m : monitors) {
        if (m.name.empty() || wanted.name.empty()) {
            if (m.bounds == wanted.bounds) {
                return &m;
            }
        } else if (m.name == wanted.name && (best == nullptr || corner_distance(m.bounds, wanted.bounds) <
                                                                    corner_distance(best->bounds, wanted.bounds))) {
            best = &m;
        }
    }
    return best;
}

const Monitor* main_monitor(std::span<const Monitor> monitors) noexcept {
    const auto at = std::ranges::find(monitors, true, &Monitor::primary);
    return at != monitors.end() ? &*at : monitors.empty() ? nullptr : &monitors.front();
}

const Monitor* monitor_under(std::span<const Monitor> monitors, render::Rect window) noexcept {
    const Monitor* best = nullptr;
    std::int64_t most = 0;
    for (const Monitor& m : monitors) {
        if (const std::int64_t shown = area(render::intersect(window, m.bounds)); shown > most) {
            most = shown;
            best = &m;
        }
    }
    if (best != nullptr) {
        return best;
    }
    for (const Monitor& m : monitors) {
        if (best == nullptr || distance_to(window, m.bounds) < distance_to(window, best->bounds)) {
            best = &m;
        }
    }
    return best;
}

render::Size automatic_window_size(render::Size base, const Monitor* monitor) noexcept {
    const render::Rect u = monitor == nullptr ? render::Rect{} : monitor->usable;
    if (u.empty()) {
        return {base.w * 2, base.h * 2};
    }
    const std::int32_t k = std::max(1, std::min(u.w * 9 / 10 / base.w, u.h * 9 / 10 / base.h));
    return {base.w * k, base.h * k};
}

render::Rect fit_window(render::Rect window, const Monitor& monitor) noexcept {
    const render::Rect in = inside_area(monitor);
    if (in.empty()) {
        return window;
    }
    const std::int32_t w = std::clamp(window.w, std::min(kSmallestWindow.w, in.w), in.w);
    const std::int32_t h = std::clamp(window.h, std::min(kSmallestWindow.h, in.h), in.h);
    return {std::clamp(window.x, in.x, in.x + in.w - w), std::clamp(window.y, in.y, in.y + in.h - h), w, h};
}

render::Rect centred_window(render::Size size, const Monitor& monitor) noexcept {
    const render::Rect in = inside_area(monitor);
    return fit_window({in.x + ((in.w - size.w) / 2), in.y + ((in.h - size.h) / 2), size.w, size.h}, monitor);
}

bool reachable(render::Rect window, std::span<const Monitor> monitors) noexcept {
    constexpr std::int32_t kGrip = 100;  // so much of the title bar's width
    return std::ranges::any_of(monitors, [&](const Monitor& m) {
        const render::Rect bar{window.x, window.y - m.title_bar, window.w, m.title_bar};
        const render::Rect seen = render::intersect(bar, m.usable.empty() ? m.bounds : m.usable);
        return seen.w >= std::min(kGrip, window.w) && seen.h * 2 >= m.title_bar;
    });
}

// Command line and configuration file first, then what is remembered, then the default: full screen on the main
// monitor.
StartPlan plan_start(std::span<const Monitor> monitors, const StartWish& wish) {
    StartPlan plan;
    const bool sized = wish.size.w > 0 && wish.size.h > 0;
    plan.fullscreen = wish.fullscreen.value_or(wish.memory ? wish.memory->fullscreen : !sized);
    plan.maximized = wish.memory && wish.memory->maximized && !sized;
    const Monitor* remembered = wish.memory ? find_monitor(monitors, wish.memory->monitor) : nullptr;
    const Monitor* on = remembered != nullptr ? remembered : main_monitor(monitors);
    const bool has_window = wish.memory && !wish.memory->window.empty();
    const render::Size size = sized        ? wish.size
                              : has_window ? render::Size{wish.memory->window.w, wish.memory->window.h}
                                           : automatic_window_size(wish.base_size, on);
    if (on == nullptr) {
        plan.window = {0, 0, std::max(size.w, kSmallestWindow.w), std::max(size.h, kSmallestWindow.h)};
        return plan;
    }
    plan.monitor = on->id;
    if (wish.unseen && sized) {  // nobody has to reach its edges
        plan.window = {on->bounds.x, on->bounds.y, std::max(size.w, kSmallestWindow.w),
                       std::max(size.h, kSmallestWindow.h)};
        return plan;
    }
    if (remembered != nullptr && has_window) {
        plan.window = fit_window(
            {on->bounds.x + wish.memory->window.x, on->bounds.y + wish.memory->window.y, size.w, size.h}, *on);
    } else {
        plan.window = centred_window(size, *on);
    }
    return plan;
}

std::vector<render::Size> full_screen_sizes(const Monitor& monitor) {
    const render::Size own = monitor.pixels;
    std::vector<render::Size> out;
    for (const render::Size s : monitor.modes) {
        if (drawn_resolution(s, own) == s && (s.w >= s.h) == (own.w >= own.h)) {
            out.push_back(s);
        }
    }
    std::ranges::sort(out, [](render::Size a, render::Size b) { return a.w != b.w ? a.w > b.w : a.h > b.h; });
    const auto twice = std::ranges::unique(out);
    out.erase(twice.begin(), twice.end());
    return out;
}

std::vector<render::Size> window_sizes(const Monitor& monitor) {
    const render::Rect in = inside_area(monitor);
    std::vector<render::Size> out;
    std::ranges::copy_if(kWindowSizes, std::back_inserter(out),
                         [&](render::Size s) { return s.w <= in.w && s.h <= in.h; });
    return out;
}

render::Size drawn_resolution(render::Size chosen, render::Size monitor_pixels) noexcept {
    const bool holds = chosen.w >= 640 && chosen.h >= 480 && chosen.w <= monitor_pixels.w &&
                       chosen.h <= monitor_pixels.h && !(chosen == monitor_pixels);
    return holds ? chosen : render::Size{};
}

bool is_fullscreen_key(std::uint32_t key, std::uint8_t modifiers) noexcept {
    if (key == keys::f11) {
        return true;
    }
    return (key == keys::enter || key == kKeypadEnter) && (modifiers & kModAlt) != 0 && (modifiers & kModCtrl) == 0;
}

}  // namespace openmoo2::platform
