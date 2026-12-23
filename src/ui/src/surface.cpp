// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/surface.hpp"

#include <algorithm>

namespace openmoo2::ui {

// The 640 x 480 canvas with palette and clip rectangle.
Surface::Surface() : pixels_(kScreenSize, 0) {}

// Changes the size of the canvas; a new size starts black.
void Surface::set_size(render::Size size) {
    size = {std::max(size.w, kScreenSize.w), std::max(size.h, kScreenSize.h)};
    if (size != pixels_.size()) {
        pixels_.resize(size);
        pixels_.fill(0);
        clip_.reset();
    }
}

// Colours and frames passed between the wide and the original's canvas.
void Surface::take_colours(const Surface& from) {
    palette_ = from.palette_;
    pointer_images_ = from.pointer_images_;
    blend_colours_ = from.blend_colours_;
    table_ = from.table_;
}

void Surface::take_frame(const Surface& from, render::Point corner, render::Size size) {
    set_size(size);
    clear_clip();
    pixels_.blit(from.pixels_, {-corner.x, -corner.y});
    take_colours(from);
}

void Surface::give_frame(Surface& to, render::Point corner) const {
    to.pixels_.blit(pixels_, corner);
    to.take_colours(*this);
}

// Puts a part of a palette into the current one.
void Surface::apply(const formats::PalettePart& part) noexcept {
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < palette_.size(); ++i) {
        palette_[part.start + i] = part.colours[i];
    }
    table_.reset();
}

// The table for translucent pictures, made when first needed.
const render::BlendTable* Surface::blend_table() {
    if (!blend_colours_) {
        return nullptr;
    }
    if (!table_) {
        table_ = render::make_blend_table(palette_, *blend_colours_);
    }
    return &*table_;
}

// A blend table that uses another palette part, without changing the colours shown.
void Surface::blend_with(const formats::PalettePart& part) {
    if (!blend_colours_) {
        return;
    }
    const formats::Vga6Palette kept = palette_;
    apply(part);
    table_ = render::make_blend_table(palette_, *blend_colours_);
    palette_ = kept;
}

// The palette as RGB, at full strength or faded (10 = full).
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

// Sets the clip rectangle, limited to the canvas.
void Surface::set_clip(render::ClipRect clip) noexcept {
    // As the original's clip setter: negative corners become 0, corners past the screen its last column / row.
    clip.x1 = std::max(clip.x1, 0);
    clip.y1 = std::max(clip.y1, 0);
    clip.x2 = std::min(clip.x2, pixels_.width() - 1);
    clip.y2 = std::min(clip.y2, pixels_.height() - 1);
    clip_ = clip;
}

// Draws a picture through the clip.
void Surface::draw(const render::Sprite& sprite, render::Point at) noexcept {
    render::draw_sprite(pixels_, sprite, at, clip_ ? &*clip_ : nullptr, sprite.translucent ? blend_table() : nullptr);
}

}  // namespace openmoo2::ui
