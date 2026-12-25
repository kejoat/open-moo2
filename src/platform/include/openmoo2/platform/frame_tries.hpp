// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a window does when a frame cannot be drawn: the graphics driver was reset or renewed while the program runs, so
// the pictures it held are gone, or the whole device. They are made anew and the frame is drawn once more, a few times
// with a longer pause each. Without SDL, so a made-up failure tests it.
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>

namespace openmoo2::platform {

// What is made anew before the next try.
enum class Renewal : std::uint8_t {
    pictures,  // the textures: enough after a reset the driver got over
    renderer,  // everything that draws
};

// The pauses before the tries after the first one. The driver needs a moment to come back.
inline constexpr std::array<std::chrono::milliseconds, 4> kFramePauses{
    std::chrono::milliseconds{0}, std::chrono::milliseconds{100}, std::chrono::milliseconds{400},
    std::chrono::milliseconds{1500}};

// Runs `draw`. Each PlatformError of it, or of `renew`, costs one try; the first renewal is of the pictures, every
// later one of the renderer. The error of the last try goes on to the caller; every other exception does so at once.
void draw_with_tries(const std::function<void()>& draw, const std::function<void(Renewal)>& renew,
                     const std::function<void(std::chrono::milliseconds)>& pause);

}  // namespace openmoo2::platform
