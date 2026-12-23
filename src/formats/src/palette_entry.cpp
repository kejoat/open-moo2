// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The palette entry of the game's data (256 VGA colours with marks, then the mouse cursors) and palette composing.
#include "openmoo2/formats/palette_entry.hpp"

#include <algorithm>
#include <format>
#include <memory>

#include "gfx_internal.hpp"

namespace openmoo2::formats {

Expected<PaletteEntry, GfxError> parse_palette_entry(detail::Span e, std::string_view name) {
    if (e.size() != kPaletteEntrySize) {
        return Unexpected{detail::make_gfx_error(
            GfxErrorCode::bad_palette_entry, name, 0,
            std::format("palette entry has {} bytes, expected {}", e.size(), kPaletteEntrySize))};
    }
    auto entry = std::make_unique<PaletteEntry>();
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        const Vga6 c{e[4 * i + 1], e[4 * i + 2], e[4 * i + 3]};
        if (std::max({c.r, c.g, c.b}) > 63) {
            return Unexpected{detail::make_gfx_error(
                GfxErrorCode::bad_palette_entry, name, 4 * i,
                std::format("colour {} = ({}, {}, {}) is not a 6-bit VGA value", i, c.r, c.g, c.b))};
        }
        entry->marks[i] = e[4 * i];
        entry->colours[i] = c;
    }
    constexpr std::size_t kCursorBytes = kCursorSize * kCursorSize;
    for (std::size_t i = 0; i < kCursorCount; ++i) {
        std::copy_n(e.begin() + static_cast<std::ptrdiff_t>(1024 + i * kCursorBytes), kCursorBytes,
                    entry->cursors[i].begin());
    }
    OPENMOO2_LOG_TRACE("formats", "{}: palette entry, {} cursors", log::untrusted(name), kCursorCount);
    return std::move(*entry);
}

Vga6Palette compose_palette(const Vga6Palette& base, std::span<const PalettePart* const> parts) {
    Vga6Palette out = base;
    for (const PalettePart* part : parts) {
        if (part == nullptr) {
            continue;
        }
        for (std::size_t i = 0; i < part->colours.size() && part->start + i < out.size(); ++i) {
            out[part->start + i] = part->colours[i];
        }
    }
    return out;
}

Palette to_palette(const Vga6Palette& colours) noexcept {
    Palette p;
    for (std::size_t i = 0; i < colours.size(); ++i) {
        p.colors[i] = {expand_6bit(colours[i].r), expand_6bit(colours[i].g), expand_6bit(colours[i].b)};
    }
    return p;
}

}  // namespace openmoo2::formats
