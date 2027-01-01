// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/display_control.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::platform {
namespace {

// So long after a monitor came or went the system may still move windows; that is not the player's hand.
constexpr std::int64_t kSettleMs = 3000;
// So long the system may need for a size the game has asked for.
constexpr std::int64_t kPlaceMs = 1000;

const Monitor* with_id(const std::vector<Monitor>& monitors, std::uint32_t id) noexcept {
    const auto at = std::ranges::find(monitors, id, &Monitor::id);
    return at == monitors.end() ? nullptr : &*at;
}

}  // namespace

DisplayControl::DisplayControl(DisplayDevice& device, const StartPlan& plan, render::Size resolution,
                               render::Size base_size)
    : device_(device),
      monitors_(device.monitors()),
      window_(plan.window),
      on_(plan.monitor),
      resolution_(resolution),
      base_size_(base_size),
      full_screen_(plan.fullscreen),
      maximized_(plan.maximized) {
    if (const Monitor* m = monitor()) {
        home_ = identity_of(*m);
    }
}

const Monitor* DisplayControl::monitor() const noexcept {
    const Monitor* m = with_id(monitors_, on_);
    return m != nullptr ? m : main_monitor(monitors_);
}

const Monitor* DisplayControl::under(const Placement& now) const noexcept {
    const Monitor* named = now.monitor != 0 ? with_id(monitors_, now.monitor) : nullptr;
    return named != nullptr ? named : monitor_under(monitors_, now.window);
}

// The player is on this monitor from now on.
void DisplayControl::adopt(const Monitor& monitor) {
    home_ = identity_of(monitor);
    on_ = monitor.id;
    away_ = false;
}

// The window at the same distance from the corner of another monitor.
void DisplayControl::move_home(const Monitor& to) {
    const Monitor* from = monitor();
    if (from != nullptr && from->id != to.id) {
        const render::Rect place = away_ ? away_window_ : window_;
        window_ = fit_window(
            {place.x - from->bounds.x + to.bounds.x, place.y - from->bounds.y + to.bounds.y, place.w, place.h}, to);
    }
    adopt(to);
}

void DisplayControl::place(const render::Rect& window, bool maximized) {
    placed_ = true;
    device_.place(window, maximized);
}

// The largest usual size; a monitor too small for all of them gets what fits.
void DisplayControl::fit_shape(const Monitor& monitor) {
    const std::vector<render::Size> sizes = window_sizes(monitor, shape_);
    const render::Rect room = fit_window(monitor.bounds, monitor);
    choose_window_size(sizes.empty() ? largest_of_shape({room.w, room.h}, shape_) : sizes.front());
}

bool DisplayControl::choose_shape(render::Size shape) {
    shape_ = {};
    const Monitor* here = monitor();
    if (no_size(shape) || here == nullptr) {
        return false;
    }
    bool other = false;
    if (!no_size(resolution_) && !has_shape(resolution_, shape)) {
        choose_resolution({});
        other = true;
    }
    if (maximized_ || !has_shape(window_size(), shape)) {
        shape_ = shape;
        if (!full_screen_) {
            fit_shape(*here);
            shape_ = {};
            other = true;
        }
    }
    return other;
}

void DisplayControl::watch_size(const Placement& now, std::int64_t now_ms) {
    if (std::exchange(placed_, false)) {
        own_until_ = now_ms + kPlaceMs;
    }
    const render::Size size{now.window.w, now.window.h};
    const bool other = size != seen_ || now.maximized != seen_maximized_;
    seen_ = size;
    seen_maximized_ = now.maximized;
    if (other && now_ms >= own_until_ && now_ms >= settled_at_) {
        by_hand_ = size;
    }
}

void DisplayControl::toggle() {
    set_full_screen(!full_screen_);
}

void DisplayControl::set_full_screen(bool on) {
    if (on == full_screen_) {
        return;
    }
    if (on) {
        const Placement now = device_.placement();
        if (!now.minimized) {
            maximized_ = now.maximized;
            if (!now.maximized) {
                window_ = now.window;
            }
            if (const Monitor* here = under(now)) {
                adopt(*here);
            }
        }
        if (!device_.fill_monitor(on_)) {
            return;
        }
    } else {
        if (away_) {
            // The player settles for the monitor the picture is on.
            if (const Monitor* here = monitor()) {
                window_ = away_window_;
                adopt(*here);
            }
        }
        if (!device_.leave_full_screen()) {
            return;
        }
        if (const Monitor* here = monitor(); here != nullptr && !reachable(window_, monitors_)) {
            window_ = fit_window(window_, *here);
        }
        full_screen_ = false;
        if (const Monitor* here = monitor(); here != nullptr && !no_size(shape_)) {
            fit_shape(*here);
            shape_ = {};
        } else {
            place(window_, maximized_);
        }
    }
    full_screen_ = on;
    OPENMOO2_LOG_INFO("platform", "{} (monitor {} of {}), window {}x{} at {},{}", on ? "full screen" : "window", on_,
                      monitors_.size(), window_.w, window_.h, window_.x, window_.y);
}

void DisplayControl::choose_monitor(std::uint32_t id) {
    const Monitor* to = with_id(monitors_, id);
    if (to == nullptr || (id == on_ && !away_)) {
        return;
    }
    move_home(*to);
    OPENMOO2_LOG_INFO("platform", "monitor {} chosen", id);
    if (full_screen_) {
        (void)device_.fill_monitor(id);
    } else {
        place(window_, maximized_);
    }
}

render::Size DisplayControl::automatic_size() const noexcept {
    return automatic_window_size(base_size_, monitor());
}

bool DisplayControl::automatic_window() const noexcept {
    return !maximized_ && window_size() == automatic_size();
}

// The window keeps its middle, as far as the monitor allows.
void DisplayControl::choose_window_size(render::Size size) {
    const Monitor* here = monitor();
    if (size.w <= 0 || size.h <= 0) {
        size = automatic_window_size(base_size_, here);
    }
    const render::Rect old = away_ ? away_window_ : window_;
    window_ = {old.x + ((old.w - size.w) / 2), old.y + ((old.h - size.h) / 2), size.w, size.h};
    if (here != nullptr) {
        window_ = fit_window(window_, *here);
        adopt(*here);
    }
    maximized_ = false;
    OPENMOO2_LOG_INFO("platform", "window size {}x{} chosen", window_.w, window_.h);
    if (!full_screen_) {
        place(window_, false);
    }
}

void DisplayControl::choose_resolution(render::Size size) {
    resolution_ = size;
    OPENMOO2_LOG_INFO("platform", "resolution in full screen: {}x{} (0x0 = the monitor's own)", size.w, size.h);
}

render::Size DisplayControl::resolution() const noexcept {
    const Monitor* here = monitor();
    return full_screen_ && here != nullptr ? drawn_resolution(resolution_, here->pixels) : render::Size{};
}

void DisplayControl::look(std::int64_t now_ms) {
    const Placement now = device_.placement();
    const Monitor* here = under(now);
    if (now.minimized || now.window.empty() || here == nullptr) {
        return;
    }
    if (std::exchange(waits_, false) && !full_screen_) {
        place(away_ ? away_window_ : window_, maximized_);
        return;
    }
    const bool settling = now_ms < settled_at_;
    if (full_screen_) {
        // The system's own keys can take the picture to another monitor.
        if (!settling && here->id != on_ && now.window == here->bounds) {
            move_home(*here);
        }
        return;
    }
    watch_size(now, now_ms);
    maximized_ = now.maximized;
    if (away_) {
        if (settling || now.window == away_window_) {
            away_window_ = now.window;  // moved by the system, or not at all
            on_ = here->id;
            return;
        }
    } else if (settling && here->id != on_) {
        return;
    }
    if (!now.maximized) {
        window_ = now.window;
    }
    adopt(*here);
}

void DisplayControl::put(const render::Rect& window) {
    waits_ = device_.placement().minimized;
    if (!waits_) {
        place(window, maximized_);
    }
}

void DisplayControl::monitors_changed(std::int64_t now_ms) {
    std::vector<Monitor> now = device_.monitors();
    if (now.empty() || now == monitors_) {
        return;  // all asleep: wait for them
    }
    monitors_ = std::move(now);
    settled_at_ = now_ms + kSettleMs;
    const Monitor* home = find_monitor(monitors_, home_);
    if (home == nullptr) {
        // The player's monitor is gone: wait on the main one, and remember the old place.
        const Monitor* refuge = main_monitor(monitors_);
        OPENMOO2_LOG_INFO("platform", "the window's monitor is missing, now on monitor {} of {}", refuge->id,
                          monitors_.size());
        const bool moved = !away_ || on_ != refuge->id;
        const render::Rect waited = away_window_;
        away_ = true;
        on_ = refuge->id;
        away_window_ = fit_window({refuge->bounds.x + window_.x - home_.bounds.x,
                                   refuge->bounds.y + window_.y - home_.bounds.y, window_.w, window_.h},
                                  *refuge);
        if (full_screen_) {
            (void)device_.fill_monitor(on_);
        } else {
            // Also a maximized one is told a smaller size: it is what it gives back (#1851).
            const render::Rect& had = moved ? window_ : waited;
            if ((moved && !maximized_) || away_window_.w < had.w || away_window_.h < had.h) {
                put(away_window_);
            }
        }
        return;
    }
    const bool back = away_;
    const bool changed = !(home->bounds == home_.bounds);
    const bool smaller = home->bounds.w < home_.bounds.w || home->bounds.h < home_.bounds.h;
    if (changed) {
        window_.x += home->bounds.x - home_.bounds.x;
        window_.y += home->bounds.y - home_.bounds.y;
    }
    adopt(*home);
    // A window that no longer fits on the smaller monitor would have its buttons off the screen (#1851). Also behind
    // full screen and a maximized window: it is the size they give back.
    const render::Rect fitted = fit_window(window_, *home);
    const bool too_large = smaller && (fitted.w < window_.w || fitted.h < window_.h);
    if (too_large) {
        window_ = fitted;
    }
    if (full_screen_) {
        if (back || changed) {
            OPENMOO2_LOG_INFO("platform", "full screen on monitor {} again", on_);
            (void)device_.fill_monitor(on_);
        }
        return;
    }
    const bool lost = !reachable(window_, monitors_);
    if (lost) {
        window_ = fit_window(window_, *home);
    }
    if (back || lost || too_large || (changed && !maximized_)) {
        OPENMOO2_LOG_INFO("platform", "window put to {},{} {}x{} on monitor {}", window_.x, window_.y, window_.w,
                          window_.h, on_);
        put(window_);
    }
}

void DisplayControl::system_switched(bool full_screen) {
    if (full_screen != full_screen_) {
        OPENMOO2_LOG_INFO("platform", "the system switched to {}", full_screen ? "full screen" : "window");
        full_screen_ = full_screen;
        placed_ = true;
    }
}

void DisplayControl::restore(const DisplayMemory& earlier) {
    resolution_ = earlier.resolution;
    shape_ = {};
    const Monitor* home = find_monitor(monitors_, earlier.monitor);
    if (home == nullptr) {  // pulled out meanwhile: only how the picture is shown
        set_full_screen(earlier.fullscreen);
        return;
    }
    const bool moves = home->id != on_;
    window_ = {earlier.window.x + home->bounds.x, earlier.window.y + home->bounds.y, earlier.window.w,
               earlier.window.h};
    maximized_ = earlier.maximized;
    adopt(*home);
    if (earlier.fullscreen) {
        if ((!full_screen_ || moves) && device_.fill_monitor(on_)) {
            full_screen_ = true;
        }
    } else if (!full_screen_ || device_.leave_full_screen()) {
        full_screen_ = false;
        place(window_, maximized_);
    }
    OPENMOO2_LOG_INFO("platform", "back to {} on monitor {}, window {}x{} at {},{}",
                      full_screen_ ? "full screen" : "window", on_, window_.w, window_.h, window_.x, window_.y);
}

DisplayMemory DisplayControl::memory() const {
    return {.fullscreen = full_screen_,
            .maximized = maximized_,
            .monitor = home_,
            .window = {window_.x - home_.bounds.x, window_.y - home_.bounds.y, window_.w, window_.h},
            .resolution = resolution_};
}

}  // namespace openmoo2::platform
