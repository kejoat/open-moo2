// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Full screen, monitor and place of the window while the program runs (#534, #535, #536): what a key, the settings, the
// player's mouse or a monitor that goes or comes does, and what is remembered. It acts through DisplayDevice: SDL in
// the program (window.cpp), made-up monitors in the tests.
#include <cstdint>
#include <utility>
#include <vector>

#include "openmoo2/platform/display_plan.hpp"

namespace openmoo2::platform {

// What the window looks like to the system.
struct Placement {
    render::Rect window{};
    bool maximized = false;
    bool minimized = false;
    std::uint32_t monitor = 0;  // only where the system does not tell places (Wayland): the monitor it names
};

// The system's side.
class DisplayDevice {
public:
    DisplayDevice() = default;
    DisplayDevice(const DisplayDevice&) = delete;
    DisplayDevice& operator=(const DisplayDevice&) = delete;
    DisplayDevice(DisplayDevice&&) = delete;
    DisplayDevice& operator=(DisplayDevice&&) = delete;
    virtual ~DisplayDevice() = default;

    [[nodiscard]] virtual std::vector<Monitor> monitors() const = 0;
    [[nodiscard]] virtual Placement placement() const = 0;
    // Borderless full screen on that monitor, also from another one. The desktop's resolution never changes.
    virtual bool fill_monitor(std::uint32_t monitor) = 0;
    virtual bool leave_full_screen() = 0;
    virtual void place(render::Rect window, bool maximized) = 0;
};

// Keeps the state of the window and what the player chose.
class DisplayControl {
public:
    DisplayControl(DisplayDevice& device, const StartPlan& plan, render::Size resolution, render::Size base_size);

    // F11, Alt+Enter and the settings. Full screen opens on the monitor that shows most of the window; back again the
    // window has its old size and place.
    void toggle();
    void set_full_screen(bool on);
    void choose_monitor(std::uint32_t monitor);
    void choose_window_size(render::Size size);  // empty = automatic
    void choose_resolution(render::Size size);   // empty = automatic
    // What the automatic size of a window is a multiple of from now on.
    void set_base_size(render::Size base) noexcept { base_size_ = base; }
    // The picture gets a shape (#2934): a window or a resolution of another one changes to the largest of it on this
    // monitor; a window behind full screen only when it is shown again. True = something is another one now.
    bool choose_shape(render::Size shape);
    // The size the window has got by the player's hand since the last call (dragged, maximized, snapped); empty = none.
    // What the game or a monitor that comes or goes does is not told.
    [[nodiscard]] render::Size take_player_size() noexcept { return std::exchange(by_hand_, {}); }

    // Once per round of events: takes over where the player moved the window. `now_ms`: any steady clock.
    void look(std::int64_t now_ms);
    // A monitor came, went, moved or turned.
    void monitors_changed(std::int64_t now_ms);
    // The system switched full screen by itself.
    void system_switched(bool full_screen);

    [[nodiscard]] bool full_screen() const noexcept { return full_screen_; }
    [[nodiscard]] const std::vector<Monitor>& monitors() const noexcept { return monitors_; }
    // The monitor the window is on now; null when none is known.
    [[nodiscard]] const Monitor* monitor() const noexcept;
    [[nodiscard]] render::Size window_size() const noexcept { return {window_.w, window_.h}; }
    [[nodiscard]] bool maximized() const noexcept { return maximized_; }
    [[nodiscard]] render::Size automatic_size() const noexcept;  // of a window on this monitor
    [[nodiscard]] bool automatic_window() const noexcept;        // the window has it
    // The player's resolution, and the one to draw at (empty in a window or when the monitor does not hold it).
    [[nodiscard]] render::Size chosen_resolution() const noexcept { return resolution_; }
    [[nodiscard]] render::Size resolution() const noexcept;
    // For the next start. While the player's monitor is missing this still names it.
    [[nodiscard]] DisplayMemory memory() const;
    // Everything as memory() told it earlier in this run (Cancel in the settings, #902).
    void restore(const DisplayMemory& earlier);

private:
    [[nodiscard]] const Monitor* under(const Placement& now) const noexcept;
    void adopt(const Monitor& monitor);
    void move_home(const Monitor& to);
    // Hands the window to the system and notes that its next changes are the game's own.
    void place(const render::Rect& window, bool maximized);
    void fit_shape(const Monitor& monitor);  // the window gets the largest size of shape_
    void watch_size(const Placement& now, std::int64_t now_ms);
    // The window to this place; while it is minimised not before it comes back, else it would pop up (#1851).
    void put(const render::Rect& window);

    DisplayDevice& device_;
    std::vector<Monitor> monitors_;
    MonitorIdentity home_;  // the monitor the player chose
    render::Rect window_;   // the window on the desktop when it is a plain window
    std::uint32_t on_ = 0;  // the monitor it is on now; another than home_ while that is missing
    render::Size resolution_;
    render::Size base_size_;
    bool full_screen_;
    bool maximized_;
    bool away_ = false;            // home_ is missing
    render::Rect away_window_;     // where the window waits
    bool waits_ = false;           // for the player to bring the window back: then it goes to its place
    std::int64_t settled_at_ = 0;  // until then the system moves windows by itself
    render::Size shape_{};         // chosen behind full screen: the window gets it when it is shown again
    // The size the window was seen with last, and whose the next change is.
    render::Size seen_{};
    bool seen_maximized_ = false;
    bool placed_ = true;          // the game has given the window a size since the last look
    std::int64_t own_until_ = 0;  // until then a new size is what the game asked for
    render::Size by_hand_{};
};

}  // namespace openmoo2::platform
