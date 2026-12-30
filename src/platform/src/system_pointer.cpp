// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "system_pointer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>

#include "openmoo2/core/log.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace openmoo2::platform::detail {
namespace {

// The size as the system has it, 0 = not known.
std::int32_t asked_side() {
#if defined(_WIN32)
    DWORD side = 0;
    DWORD bytes = sizeof(side);
    // Settings > Accessibility > Mouse pointer. GetSystemMetrics does not know it.
    const LSTATUS answer = RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Cursors", L"CursorBaseSize",
                                        RRF_RT_REG_DWORD, nullptr, &side, &bytes);
    return answer == ERROR_SUCCESS && side <= 1024 ? static_cast<std::int32_t>(side) : 0;
#else
    const char* const text = SDL_getenv("XCURSOR_SIZE");
    return text != nullptr ? static_cast<std::int32_t>(SDL_atoi(text)) : 0;
#endif
}

#if !defined(_WIN32)
// The size libXcursor gives the pointers of this X server, which knows the desktop's setting, too; 0 = not there. SDL
// loads the same library for its own pointers.
std::int32_t x11_side(SDL_Window* window) {
    void* const display =
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    SDL_SharedObject* const library = display != nullptr ? SDL_LoadObject("libXcursor.so.1") : nullptr;
    const SDL_FunctionPointer asked = library != nullptr ? SDL_LoadFunction(library, "XcursorGetDefaultSize") : nullptr;
    return asked != nullptr ? static_cast<std::int32_t>(reinterpret_cast<int (*)(void*)>(asked)(display)) : 0;
}
#endif

}  // namespace

PointerSide chosen_pointer_side([[maybe_unused]] SDL_Window* window) {
    const char* const driver = SDL_GetCurrentVideoDriver();
    // A run without a screen has no pointer; tooltips begin below it all the same, at the same place on every PC.
    if (driver != nullptr && without_screen(driver)) {
        return {.side = 32, .scaled = true};
    }
#if defined(_WIN32)
    constexpr std::int32_t kUsual = 32;
    const bool real_pixels = false;
#else
    constexpr std::int32_t kUsual = 24;
    const bool real_pixels = driver != nullptr && SDL_strcmp(driver, "x11") == 0;
#endif
    static const PointerSide known = [&] {
        std::int32_t asked = 0;
#if !defined(_WIN32)
        asked = x11_side(window);
#endif
        asked = asked > 0 ? asked : asked_side();
        const PointerSide out{asked > 0 ? std::clamp(asked, 16, 256) : kUsual, asked <= 0 || !real_pixels};
        OPENMOO2_LOG_DEBUG("platform", "the system's pointer has a side of {} (it says {}), scaled {}", out.side, asked,
                           out.scaled);
        return out;
    }();
    return known;
}

}  // namespace openmoo2::platform::detail
