// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/surface.hpp"

#include <algorithm>

namespace openmoo2::ui {

Surface::Surface() : pixels_(kScreenSize, 0) {}

void Surface::apply(const formats::PalettePart& part) noexcept {
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < palette_.size(); ++i) {
        palette_[part.start + i] = part.colours[i];
    }
    table_.reset();
}

const render::BlendTable* Surface::blend_table() {
    if (!blend_colours_) {
        return nullptr;
    }
    if (!table_) {
        table_ = render::make_blend_table(palette_, *blend_colours_);
    }
    return &*table_;
}

formats::Palette Surface::rgb_palette() const noexcept {
    return formats::to_palette(palette_);
}

formats::Palette Surface::rgb_palette(std::int32_t level) const noexcept {
    if (level >= 10) {
        return rgb_palette();
    }
    formats::Vga6Palette faded = palette_;
    const auto scale = static_cast<unsigned>(std::max(level, 0));
    for (formats::Vga6& c : faded) {
        c.r = static_cast<std::uint8_t>(c.r * scale / 10);
        c.g = static_cast<std::uint8_t>(c.g * scale / 10);
        c.b = static_cast<std::uint8_t>(c.b * scale / 10);
    }
    return formats::to_palette(faded);
}

void Surface::set_clip(render::ClipRect clip) noexcept {
    // As the original's clip setter: negative corners become 0, corners past the screen its last column / row.
    clip.x1 = std::max(clip.x1, 0);
    clip.y1 = std::max(clip.y1, 0);
    clip.x2 = std::min(clip.x2, pixels_.width() - 1);
    clip.y2 = std::min(clip.y2, pixels_.height() - 1);
    clip_ = clip;
}

void Surface::draw(const render::Sprite& sprite, render::Point at) noexcept {
    render::draw_sprite(pixels_, sprite, at, clip_ ? &*clip_ : nullptr, sprite.translucent ? blend_table() : nullptr);
}

}  // namespace openmoo2::ui
