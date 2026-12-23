// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Palette basics: 6-bit VGA colour widening and a grey palette.
#include "openmoo2/formats/palette.hpp"

#include <algorithm>

namespace openmoo2::formats {

std::uint8_t expand_6bit(std::uint8_t v) noexcept {
    const unsigned clamped = std::min<unsigned>(v, 63U);
    return static_cast<std::uint8_t>((clamped * 255U + 31U) / 63U);
}

Palette greyscale_palette() {
    Palette palette;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette.colors[i] = Rgb{v, v, v};
    }
    return palette;
}

}  // namespace openmoo2::formats
