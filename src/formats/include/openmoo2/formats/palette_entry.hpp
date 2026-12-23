// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Palette entries of the font archives (FONTS.LBX and the language sets): palette n = archive entry n + 1, each with
// the 20 mouse cursors. Spec: docs/re/formats/lbx-palettes.md (verified); Python reference original/tools/lbxgfx.py.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/gfx_error.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/picture.hpp"

namespace openmoo2::formats {

inline constexpr std::size_t kPaletteEntrySize = 12544;  // 256 * 4 colour bytes + 20 cursors of 24 x 24
inline constexpr std::size_t kCursorSize = 24;
inline constexpr std::size_t kCursorCount = 20;

using Vga6Palette = std::array<Vga6, Palette::kColors>;

// A palette entry: marks, VGA colours and mouse cursors.
struct PaletteEntry {
    Vga6Palette colours{};
    std::array<std::uint8_t, Palette::kColors> marks{};  // first byte of every colour (1 in the files)
    // 20 cursors of 24 x 24 colour indices, row-major; 0 = transparent
    std::array<std::array<std::uint8_t, kCursorSize * kCursorSize>, kCursorCount> cursors{};
};

// Exactly 12,544 bytes, every colour value 0..63.
[[nodiscard]] Expected<PaletteEntry, GfxError> parse_palette_entry(std::span<const std::uint8_t> entry,
                                                                   std::string_view name = "<entry>");

// Screen palette = a base palette with the parts of the pictures drawn later on top (in the given order).
[[nodiscard]] Vga6Palette compose_palette(const Vga6Palette& base, std::span<const PalettePart* const> parts);

// 6-bit DAC values to the 8-bit palette (rounded, see expand_6bit).
[[nodiscard]] Palette to_palette(const Vga6Palette& colours) noexcept;

}  // namespace openmoo2::formats
