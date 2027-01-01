// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the window goes (#534, #535, #536, docs/design/display.md): which monitor, which place, which size, and which
// sizes the settings offer. Pure functions without SDL, so made-up monitors test them. Places and sizes of windows and
// monitors are in the system's window coordinates; `Monitor::pixels` and the resolutions are pixels.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::platform {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
// One monitor as the system reports it now.
struct Monitor {
    std::uint32_t id = 0;               // the system's number: only good while the program runs
    std::string name{};                 // UTF-8; may be empty
    render::Rect bounds{};              // the whole monitor on the desktop
    render::Rect usable{};              // without task bar and the like
    render::Size pixels{};              // its own resolution
    std::vector<render::Size> modes{};  // every resolution it reports, unsorted, with doubles
    std::int32_t title_bar = 32;        // height of a window's title bar here, about
    bool primary = false;
    friend bool operator==(const Monitor&, const Monitor&) = default;
};

// What a monitor is known by after a restart: its name and its place.
struct MonitorIdentity {
    std::string name{};
    render::Rect bounds{};  // empty = none known
    friend bool operator==(const MonitorIdentity&, const MonitorIdentity&) = default;
};
[[nodiscard]] MonitorIdentity identity_of(const Monitor& monitor);

// How the player left the window.
struct DisplayMemory {
    bool fullscreen = true;
    bool maximized = false;
    MonitorIdentity monitor{};
    render::Rect window{};      // the window when it is neither full screen nor maximized, from the monitor's corner
    render::Size resolution{};  // of the picture in full screen; empty = automatic (the monitor's own)
    friend bool operator==(const DisplayMemory&, const DisplayMemory&) = default;
};

// What the command line and the configuration file ask for, and what is remembered.
struct StartWish {
    std::optional<bool> fullscreen{};  // empty = as remembered, else full screen (a window when `size` is given)
    render::Size size{};               // of the window; empty = as remembered, else automatic
    render::Size base_size{640, 480};  // what the automatic size is a multiple of
    std::optional<DisplayMemory> memory{};
    std::string
        monitor{};        // as find_named_monitor reads it; empty or not there = the remembered one, else the main one
    bool unseen = false;  // a test run without a visible window: `size` counts, however small the monitor is (#625)
};

// How the window is made.
struct StartPlan {
    bool fullscreen = false;
    bool maximized = false;
    std::uint32_t monitor = 0;  // 0 = no monitor is known: the system chooses
    render::Rect window{};      // place and size on the desktop, also behind full screen
    friend bool operator==(const StartPlan&, const StartPlan&) = default;
};
// NOLINTEND(readability-redundant-member-init)

// No window is smaller, whatever a damaged window.ini, the command line or a drag of its edge says (#555): the picture
// at half size. Only a monitor that has less room gets less.
inline constexpr render::Size kSmallestWindow{320, 240};

// The remembered monitor among those there now: same name, of several the one nearest to the old place; without a name
// the same place and size. Null = it is missing.
[[nodiscard]] const Monitor* find_monitor(std::span<const Monitor> monitors, const MonitorIdentity& wanted) noexcept;
// A monitor as the player writes it into the configuration file (#601): "main", its name (the case does not count, the
// beginning is enough), "NAME #2" = the second of that name from the left, "#2" = the second of all from the left. Null
// = not there. monitor_text() gives the text that finds this monitor again.
[[nodiscard]] const Monitor* find_named_monitor(std::span<const Monitor> monitors, std::string_view wanted);
[[nodiscard]] std::string monitor_text(std::span<const Monitor> monitors, const Monitor& monitor);
// The system's main monitor, else the first; null without any.
[[nodiscard]] const Monitor* main_monitor(std::span<const Monitor> monitors) noexcept;
// The monitor that shows most of `window`; when none shows any of it, the nearest one.
[[nodiscard]] const Monitor* monitor_under(std::span<const Monitor> monitors, render::Rect window) noexcept;

// The largest whole multiple of `base` within 90 % of the monitor's usable area (at least 1); 2 without a monitor.
[[nodiscard]] render::Size automatic_window_size(render::Size base, const Monitor* monitor) noexcept;
// `size` in the middle of the usable area, and `window` moved and if need be made smaller until it lies wholly in it,
// with its title bar; never smaller than kSmallestWindow where that fits.
[[nodiscard]] render::Rect centred_window(render::Size size, const Monitor& monitor) noexcept;
[[nodiscard]] render::Rect fit_window(render::Rect window, const Monitor& monitor) noexcept;
// Whether enough of the title bar is visible to take hold of the window.
[[nodiscard]] bool reachable(render::Rect window, std::span<const Monitor> monitors) noexcept;

[[nodiscard]] StartPlan plan_start(std::span<const Monitor> monitors, const StartWish& wish);

// The shape of a picture (#2934) as two numbers, {16, 9}; empty = any. Whether a size has it: two percent more or less
// are the same, so 1366x768 is 16:9, and 2560x1080, 3440x1440 and 3840x1600 are all 21:9 (exactly 64:27).
[[nodiscard]] constexpr bool no_size(render::Size s) noexcept {
    return s.w <= 0 || s.h <= 0;
}
[[nodiscard]] bool has_shape(render::Size size, render::Size shape) noexcept;
// The largest picture of that shape in `area`; the whole of it when it has the shape itself or may have any.
[[nodiscard]] render::Size largest_of_shape(render::Size area, render::Size shape) noexcept;

// The resolutions to choose from in full screen, largest first: each once whatever its refresh rates, at least 640x480,
// smaller than the monitor's own (that is "automatic") and lying or standing as the monitor does. With a shape: those
// of it, and the usual ones of it that the monitor does not report; the picture is only enlarged, so each is possible.
[[nodiscard]] std::vector<render::Size> full_screen_sizes(const Monitor& monitor, render::Size shape = {});
// Window sizes to choose from that fit on the monitor, largest first; with a shape the usual ones of it.
[[nodiscard]] std::vector<render::Size> window_sizes(const Monitor& monitor, render::Size shape = {});
// The resolution to draw at: `chosen` when the monitor can hold it and it is smaller than its own; else empty.
[[nodiscard]] render::Size drawn_resolution(render::Size chosen, render::Size monitor_pixels) noexcept;

// F11 or Alt+Enter (also of the number block); not with Ctrl (AltGr counts as Ctrl+Alt on Windows).
[[nodiscard]] bool is_fullscreen_key(std::uint32_t key, std::uint8_t modifiers) noexcept;

}  // namespace openmoo2::platform
