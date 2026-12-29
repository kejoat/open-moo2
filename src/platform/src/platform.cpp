// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/platform.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <csignal>
#include <format>
#include <string>
#include <string_view>

// Only for SDL_SetMainReady(): our main() stays a plain main().
#define SDL_MAIN_HANDLED
#define SDL_MAIN_NOIMPL
#include <SDL3/SDL_main.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "sdl_error.hpp"

namespace openmoo2::platform {
namespace {

// Set while a Platform exists.
std::atomic<bool> g_alive{false};

#if defined(_WIN32)
// Set by the first Ctrl+Break of this Platform (console_asks_to_end).
std::atomic<bool> g_break_heard{false};
#endif

// SDL's packed version number as text.
std::string version_text(int v) {
    return std::format("{}.{}.{}", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
}

std::string_view text_or(const char* text, std::string_view fallback) {
    return text != nullptr ? std::string_view{text} : fallback;
}

// SDL's own messages go to the "sdl" log module at the matching level.
void SDLCALL sdl_log_output(void* /*userdata*/, int category, SDL_LogPriority priority, const char* message) {
    const std::string_view text = text_or(message, "");
    switch (priority) {
        case SDL_LOG_PRIORITY_TRACE:
        case SDL_LOG_PRIORITY_VERBOSE:
            OPENMOO2_LOG_TRACE("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_DEBUG:
            OPENMOO2_LOG_DEBUG("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_INFO:
            OPENMOO2_LOG_INFO("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_WARN:
            OPENMOO2_LOG_WARN("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_ERROR:
        case SDL_LOG_PRIORITY_CRITICAL:
            OPENMOO2_LOG_ERROR("sdl", "[cat {}] {}", category, text);
            break;
        default:
            OPENMOO2_LOG_INFO("sdl", "[cat {} prio {}] {}", category, static_cast<int>(priority), text);
            break;
    }
}

// Sets an SDL hint; a failure is only a warning.
void set_hint(const char* name, const char* value, SDL_HintPriority priority = SDL_HINT_NORMAL) {
    if (!SDL_SetHintWithPriority(name, value, priority)) {
        detail::warn_sdl_error("SDL_SetHintWithPriority", std::format("{}={}", name, value));
    }
}

// The video drivers this SDL has, for the log and errors.
std::string list_video_drivers() {
    std::string list;
    const int count = SDL_GetNumVideoDrivers();
    for (int i = 0; i < count; ++i) {
        list += (i == 0 ? "" : ",");
        list += text_or(SDL_GetVideoDriver(i), "?");
    }
    return list;
}

#if defined(_WIN32)
// Runs in a thread of its own. For a closed window Windows ends the program when this returns, or after some seconds:
// until then the main loop saves the game and ends.
BOOL WINAPI console_signal(DWORD what) {
    if (!console_asks_to_end(what)) {
        return FALSE;
    }
    if (what == CTRL_CLOSE_EVENT) {
        Sleep(INFINITE);  // the end of the program ends this thread
    }
    return TRUE;
}
#endif

// A terminal that is closed ends the programs started in it with SIGHUP. SDL makes a quit event of SIGTERM only, so
// that one is passed on, and the game is saved (#1581). Who ignores the signal (nohup) goes on without the terminal.
void end_with_the_terminal() {
#if defined(_WIN32)
    static const bool watched = SetConsoleCtrlHandler(console_signal, TRUE) != FALSE;
    if (!watched) {
        OPENMOO2_LOG_WARN("platform", "a closed console window ends the game without a save (error {})",
                          GetLastError());
    }
#else
    struct sigaction now{};
    if (sigaction(SIGHUP, nullptr, &now) != 0 || now.sa_handler != SIG_DFL) {  // NOLINT(*-union-access)
        return;
    }
    struct sigaction pass_on{};
    pass_on.sa_handler = [](int) { static_cast<void>(std::raise(SIGTERM)); };  // NOLINT(*-union-access)
    pass_on.sa_flags = SA_RESTART;
    sigemptyset(&pass_on.sa_mask);
    if (sigaction(SIGHUP, &pass_on, nullptr) != 0) {
        OPENMOO2_LOG_WARN("platform", "SIGHUP cannot be handled: a closed terminal ends the game without a save");
    }
#endif
}

}  // namespace

bool console_asks_to_end(std::uint32_t what) {
#if defined(_WIN32)
    // Ctrl+C is SDL's own already; signing out and shutting down reach the window (session_end.hpp).
    if ((what != CTRL_CLOSE_EVENT && what != CTRL_BREAK_EVENT) || !g_alive) {
        return false;
    }
    // A second Ctrl+Break: the first one was not heard, so Windows ends the program that hangs.
    if (what == CTRL_BREAK_EVENT && g_break_heard.exchange(true)) {
        return false;
    }
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    return SDL_PushEvent(&quit);
#else
    static_cast<void>(what);
    return false;
#endif
}

// Starts SDL (video and events); headless takes dummy drivers and the software renderer.
Platform::Platform(const InitOptions& options) : headless_(options.headless) {
    OPENMOO2_LOG_SCOPE("Platform::Platform", "app={} headless={}", options.app_name, options.headless);
    if (g_alive.exchange(true)) {
        OPENMOO2_LOG_ERROR("platform", "a second Platform was created while one is alive (app={})", options.app_name);
        throw PlatformError("Platform", "", "only one openmoo2::platform::Platform may exist at a time");
    }
#if defined(_WIN32)
    g_break_heard = false;
#endif
    // We use our own main(), not SDL_main.h.
    SDL_SetMainReady();
    SDL_SetLogOutputFunction(sdl_log_output, nullptr);
    if (log::level("sdl") <= log::Level::debug) {
        SDL_SetLogPriorities(log::level("sdl") == log::Level::trace ? SDL_LOG_PRIORITY_VERBOSE
                                                                    : SDL_LOG_PRIORITY_DEBUG);
    }

    const Version v = version();
    const std::string app_version = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    if (!SDL_SetAppMetadata(options.app_name.c_str(), app_version.c_str(), nullptr)) {
        detail::warn_sdl_error("SDL_SetAppMetadata", options.app_name);
    }
    // ADR 0004: raw mouse in relative mode, no OS acceleration curve, no extra speed scale.
    set_hint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "0");
    set_hint(SDL_HINT_MOUSE_RELATIVE_SPEED_SCALE, "1");
    // SDL's quit event then only comes from the system, never after a click on the window's X (Event::by_system).
    set_hint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    // SDL keeps the screen awake, as for a game played with a pad. This one can stand open for hours: only a film or a
    // scene does that (Window::show, #1850).
    set_hint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    if (options.headless) {
        // "dummy", not "offscreen": the offscreen driver initialises EGL, whose Mesa drivers leak at exit under
        // LeakSanitizer.
        set_hint(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        set_hint(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        set_hint(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE);
    }

    // Video and events only: this program never opens an audio device here.
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        const std::string drivers = list_video_drivers();
        SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
        g_alive = false;
        detail::throw_sdl_error(
            "SDL_Init", std::format("flags=VIDEO|EVENTS headless={} available video drivers={} SDL_VIDEO_DRIVER={}",
                                    options.headless, drivers, text_or(SDL_getenv("SDL_VIDEO_DRIVER"), "(unset)")));
    }

    // Said once more: where SDL's video part was up already, the hint above is not read.
    static_cast<void>(SDL_EnableScreenSaver());
    end_with_the_terminal();

    info_.sdl_compiled = version_text(SDL_VERSION);
    info_.sdl_linked = version_text(SDL_GetVersion());
    info_.platform = text_or(SDL_GetPlatform(), "?");
    info_.video_driver = text_or(SDL_GetCurrentVideoDriver(), "?");
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect usable{};
    if (display != 0 && SDL_GetDisplayUsableBounds(display, &usable)) {
        info_.display_width = usable.w;
        info_.display_height = usable.h;
    }
    OPENMOO2_LOG_INFO("platform",
                      "SDL {} (compiled against {}) on {}, video driver '{}' (available: {}), usable display {}x{}",
                      info_.sdl_linked, info_.sdl_compiled, info_.platform, info_.video_driver, list_video_drivers(),
                      info_.display_width, info_.display_height);
}

// Stops SDL.
Platform::~Platform() {
    OPENMOO2_LOG_DEBUG("platform", "SDL_Quit");
    SDL_Quit();
    SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
    g_alive = false;
}

}  // namespace openmoo2::platform
