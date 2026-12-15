// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: uniform handling of failed SDL calls (log with call, values and SDL_GetError(), then throw).
#include <SDL3/SDL_error.h>

#include <format>
#include <source_location>
#include <string>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/platform.hpp"

namespace openmoo2::platform::detail {

// Logs "<call> failed (<values>): <SDL error>" at the caller's location and throws PlatformError.
[[noreturn]] inline void throw_sdl_error(std::string_view call, std::string_view values,
                                         const std::source_location& loc = std::source_location::current()) {
    const std::string sdl_error = SDL_GetError();
    static log::Module& mod = log::module("platform");
    if (mod.enabled(log::Level::error)) {
        log::detail::write(mod, log::Level::error, loc, "{} failed ({}): {}", call, values, sdl_error);
    }
    throw PlatformError(std::string{call}, sdl_error, std::format("{} failed ({}): {}", call, values, sdl_error));
}

// Same, but only logs a warning and returns (for optional features such as vsync).
inline void warn_sdl_error(std::string_view call, std::string_view values,
                           const std::source_location& loc = std::source_location::current()) {
    static log::Module& mod = log::module("platform");
    if (mod.enabled(log::Level::warn)) {
        log::detail::write(mod, log::Level::warn, loc, "{} failed ({}): {}", call, values,
                           std::string_view{SDL_GetError()});
    }
}

}  // namespace openmoo2::platform::detail
