// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Platform layer: the only module that talks to SDL3 (ADR 0004). Its headers expose no SDL types; window and events are
// wrapped in own types.
//
//   openmoo2::platform::Platform platform({.app_name = "openmoo2", .headless = false});
//   openmoo2::platform::Window window({.title = "OpenMOO2"});
//
// Errors: every failed SDL call logs an ERROR with the call, the values passed and SDL_GetError(), then throws
// PlatformError.
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace openmoo2::platform {

// A failed SDL call: the call, SDL's error and the message.
class PlatformError : public std::runtime_error {
public:
    PlatformError(std::string call, std::string sdl_error, const std::string& message)
        : std::runtime_error(message), call_(std::move(call)), sdl_error_(std::move(sdl_error)) {}

    // Name of the failed SDL function, e.g. "SDL_CreateWindow".
    [[nodiscard]] const std::string& call() const noexcept { return call_; }
    // SDL_GetError() at the time of the failure.
    [[nodiscard]] const std::string& sdl_error() const noexcept { return sdl_error_; }

private:
    std::string call_;
    std::string sdl_error_;
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct InitOptions {
    std::string app_name = "OpenMOO2";
    // Dummy video and audio drivers and the software renderer (tests, CI, machines without a display).
    // Set with override priority, so SDL_VIDEO_DRIVER etc. in the environment cannot undo it.
    bool headless = false;
};
// NOLINTEND(readability-redundant-member-init)

// Versions and drivers, for logs, crash reports and diagnostics.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct SystemInfo {
    std::string sdl_compiled{};  // "3.4.2"
    std::string sdl_linked{};
    std::string platform{};      // "Windows", "Linux", ...
    std::string video_driver{};  // "windows", "x11", "wayland", "offscreen", ...
    int display_width = 0;       // primary display, usable area in pixels; 0 when unknown
    int display_height = 0;
};
// NOLINTEND(readability-redundant-member-init)

// Owns SDL initialisation (video + events, never audio): exactly one instance at a time, created before any Window
// and destroyed after the last one. Also routes SDL's own log messages into the "sdl" log module.
class Platform {
public:
    explicit Platform(const InitOptions& options);
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;
    Platform(Platform&&) = delete;
    Platform& operator=(Platform&&) = delete;
    ~Platform();

    [[nodiscard]] const SystemInfo& info() const noexcept { return info_; }
    [[nodiscard]] bool headless() const noexcept { return headless_; }

private:
    SystemInfo info_;
    bool headless_ = false;
};

// Windows: what a signal of the console the program was started from does (the numbers of CTRL_CLOSE_EVENT and its
// siblings). true = the closed window or Ctrl+Break asked the running program to end, as the system does, so the game
// is saved (#2161). false = not ours: no program runs, another signal, another system, or a second Ctrl+Break (the
// first one was not heard: Windows ends the program). Public for its test.
[[nodiscard]] bool console_asks_to_end(std::uint32_t what);

}  // namespace openmoo2::platform
