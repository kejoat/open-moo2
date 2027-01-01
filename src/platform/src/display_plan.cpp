// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/display_plan.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <format>
#include <iterator>
#include <utility>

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

// The usual sizes of each shape (#2934), largest first; the list above stays as short as it was.
constexpr std::array<render::Size, 30> kShapedSizes{
    {{5120, 2160}, {5120, 1440}, {3840, 2160}, {3840, 1600}, {3840, 1080}, {3440, 1440}, {3200, 1800}, {2880, 2160},
     {2560, 1440}, {2560, 1080}, {2560, 720},  {1920, 1440}, {1920, 1080}, {1920, 810},  {1920, 540},  {1720, 720},
     {1706, 480},  {1600, 1200}, {1600, 900},  {1366, 768},  {1280, 960},  {1280, 720},  {1280, 540},  {1138, 480},
     {1024, 768},  {960, 720},   {960, 540},   {854, 480},   {800, 600},   {640, 480}}};

// Widest first, of two as wide the higher one; each once.
void sort_sizes(std::vector<render::Size>& sizes) {
    std::ranges::sort(sizes, [](render::Size a, render::Size b) { return a.w != b.w ? a.w > b.w : a.h > b.h; });
    const auto twice = std::ranges::unique(sizes);
    sizes.erase(twice.begin(), twice.end());
}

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

// The name of a monitor on one line, without blanks at its ends.
std::string plain_name(std::string_view name) {
    std::string out;
    for (const char c : name) {
        out += static_cast<unsigned char>(c) < ' ' ? ' ' : c;
    }
    out.erase(out.find_last_not_of(' ') + 1);
    out.erase(0, out.find_first_not_of(' '));
    return out;
}

// Whether `name` begins with `start`; the case of a to z does not count.
bool begins_with(std::string_view name, std::string_view start) {
    const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return name.size() >= start.size() && std::ranges::equal(name.substr(0, start.size()), start, {}, small, small);
}

// The monitors of that name, from left to right: those with the whole name, else those that begin with it.
std::vector<const Monitor*> called(std::span<const Monitor> monitors, std::string_view name) {
    std::vector<const Monitor*> whole;
    std::vector<const Monitor*> part;
    for (const Monitor& m : monitors) {
        const std::string own = plain_name(m.name);
        if (begins_with(own, name)) {
            (own.size() == name.size() ? whole : part).push_back(&m);
        }
    }
    std::vector<const Monitor*>& out = whole.empty() || name.empty() ? part : whole;
    if (name.empty()) {
        out.insert(out.end(), whole.begin(), whole.end());  // all of them
    }
    std::ranges::stable_sort(out, {}, [](const Monitor* m) { return std::pair{m->bounds.x, m->bounds.y}; });
    return std::move(out);
}

}  // namespace

const Monitor* find_named_monitor(std::span<const Monitor> monitors, std::string_view wanted) {
    if (wanted.empty()) {
        return nullptr;
    }
    if (wanted == "main") {
        return main_monitor(monitors);
    }
    if (const auto named = called(monitors, wanted); !named.empty()) {
        return named.front();
    }
    const std::size_t mark = wanted.rfind('#');
    if (mark == std::string_view::npos) {
        return nullptr;
    }
    std::size_t number = 0;
    const std::string_view digits = wanted.substr(mark + 1);
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    if (error != std::errc{} || end != digits.data() + digits.size()) {
        return nullptr;
    }
    const auto all = called(monitors, plain_name(wanted.substr(0, mark)));
    return number >= 1 && number <= all.size() ? all[number - 1] : nullptr;
}

std::string monitor_text(std::span<const Monitor> monitors, const Monitor& monitor) {
    const std::string name = plain_name(monitor.name);
    const auto finds = [&](const std::string& text) {
        const Monitor* found = find_named_monitor(monitors, text);
        return found != nullptr && found->id == monitor.id;
    };
    // The place among those of `base`, counted from 1.
    const auto numbered = [&](std::string_view base) {
        const auto all = called(monitors, base);
        const auto at = std::ranges::find(all, monitor.id, &Monitor::id);
        return std::format("{}{}#{}", base, base.empty() ? "" : " ", at - all.begin() + 1);
    };
    // A name that means something else in the file is no use there.
    const bool usable = !name.empty() && !begins_with("auto", name) && !begins_with("main", name);
    if (usable && called(monitors, name).size() == 1 && finds(name)) {
        return name;
    }
    if (usable) {
        if (std::string text = numbered(name); finds(text)) {
            return text;
        }
    }
    return numbered({});
}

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
    const Monitor* named = find_named_monitor(monitors, wish.monitor);
    const Monitor* on = named != nullptr ? named : remembered != nullptr ? remembered : main_monitor(monitors);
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
    if (remembered == on && has_window) {
        plan.window = fit_window(
            {on->bounds.x + wish.memory->window.x, on->bounds.y + wish.memory->window.y, size.w, size.h}, *on);
    } else {
        plan.window = centred_window(size, *on);
    }
    return plan;
}

bool has_shape(render::Size size, render::Size shape) noexcept {
    if (no_size(shape)) {
        return true;
    }
    constexpr std::int64_t kPart = 50;  // a fiftieth, two percent
    const std::int64_t wanted = std::int64_t{size.h} * shape.w;
    return size.w > 0 && size.h > 0 && std::abs(std::int64_t{size.w} * shape.h - wanted) * kPart <= wanted;
}

render::Size largest_of_shape(render::Size area, render::Size shape) noexcept {
    if (no_size(area) || has_shape(area, shape)) {
        return area;
    }
    const auto wide = static_cast<std::int32_t>(std::int64_t{area.h} * shape.w / shape.h);
    return wide <= area.w
               ? render::Size{std::max(wide, 1), area.h}
               : render::Size{area.w, std::max(static_cast<std::int32_t>(std::int64_t{area.w} * shape.h / shape.w), 1)};
}

std::vector<render::Size> full_screen_sizes(const Monitor& monitor, render::Size shape) {
    const render::Size own = monitor.pixels;
    std::vector<render::Size> out;
    const auto take = [&](render::Size s) {
        if (drawn_resolution(s, own) == s && (s.w >= s.h) == (own.w >= own.h) && has_shape(s, shape)) {
            out.push_back(s);
        }
    };
    std::ranges::for_each(monitor.modes, take);
    if (!no_size(shape)) {
        std::ranges::for_each(kShapedSizes, take);
    }
    sort_sizes(out);
    return out;
}

std::vector<render::Size> window_sizes(const Monitor& monitor, render::Size shape) {
    const render::Rect in = inside_area(monitor);
    std::vector<render::Size> out;
    const auto take = [&](render::Size s) {
        if (s.w <= in.w && s.h <= in.h && has_shape(s, shape)) {
            out.push_back(s);
        }
    };
    if (no_size(shape)) {
        std::ranges::for_each(kWindowSizes, take);
    } else {
        std::ranges::for_each(kShapedSizes, take);
    }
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
    return (key == keys::enter || key == keys::keypad_enter) && (modifiers & kModAlt) != 0 &&
           (modifiers & kModCtrl) == 0;
}

}  // namespace openmoo2::platform
