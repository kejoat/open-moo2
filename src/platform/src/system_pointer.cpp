// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "system_pointer.hpp"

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
#else
#include <SDL3/SDL.h>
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

}  // namespace

std::int32_t chosen_pointer_side() {
#if defined(_WIN32)
    constexpr std::int32_t kUsual = 32;
#else
    constexpr std::int32_t kUsual = 24;
#endif
    static const std::int32_t side = [] {
        const std::int32_t asked = asked_side();
        const std::int32_t out = asked > 0 ? std::clamp(asked, 16, 256) : kUsual;
        OPENMOO2_LOG_DEBUG("platform", "the system's pointer has a side of {} (it says {})", out, asked);
        return out;
    }();
    return side;
}

}  // namespace openmoo2::platform::detail
