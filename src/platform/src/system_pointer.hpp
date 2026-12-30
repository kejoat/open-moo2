// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How large the system shows its own mouse pointer (#2425).
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace openmoo2::platform::detail {

// SDL's drivers that show nothing.
[[nodiscard]] constexpr bool without_screen(std::string_view driver) noexcept {
    return driver == "dummy" || driver == "offscreen";
}

// Pixels of the window in the units a pointer's picture counts in: larger ones where a monitor's scale is no matter of
// the program's (Wayland, macOS), `density` pixels each.
[[nodiscard]] inline std::int32_t pointer_units(std::int32_t pixels, float density) noexcept {
    return density > 0.0F ? std::max(static_cast<std::int32_t>(std::lround(static_cast<float>(pixels) / density)), 1)
                          : pixels;
}

// The side of the pointer's square: the size the player has chosen in Windows, that of the X server's pointer library,
// or XCURSOR_SIZE; the usual size when nothing is known. `scaled`: it counts at a display scale of 100 %; on X11 real
// pixels.
struct PointerSide {
    std::int32_t side = 0;
    bool scaled = true;
};
// Asked once, for the first window.
[[nodiscard]] PointerSide chosen_pointer_side(SDL_Window* window);

}  // namespace openmoo2::platform::detail
