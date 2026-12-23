// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// 256-colour palette: the original draws with VGA mode 13h-style indexed colour (hypothesis, ADR 0004).
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::formats {

// An 8-bit colour; 256 of them make a palette.
struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    friend bool operator==(const Rgb&, const Rgb&) = default;
};

// 256 colours, 8 bits per channel.
struct Palette {
    static constexpr std::size_t kColors = 256;
    std::array<Rgb, kColors> colors{};
    friend bool operator==(const Palette&, const Palette&) = default;
};

// Widens a 6-bit VGA DAC value (0..63) to 8 bits as round(v * 255 / 63); values above 63 are clamped to 63.
[[nodiscard]] std::uint8_t expand_6bit(std::uint8_t v) noexcept;

// Greyscale ramp (entry i = i, i, i).
[[nodiscard]] Palette greyscale_palette();

}  // namespace openmoo2::formats
