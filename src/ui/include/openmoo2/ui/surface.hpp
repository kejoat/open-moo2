// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The picture a screen draws into: the original's 640x480 screen memory with its 256-colour screen palette and clip
// rectangle (docs/design/ui-screens.md). Screens always draw at the original's coordinates; how the 640x480 picture is
// shown (Classic, Modern) is the app's job. Only a wide screen (Screen::wide) may get more than 640 columns and 480
// rows (docs/design/widescreen.md, docs/design/tall-screens.md).
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

inline constexpr render::Size kScreenSize{640, 480};
inline constexpr render::ClipRect kWholeScreen{0, 0, kScreenSize.w - 1, kScreenSize.h - 1};

// The canvas the screens draw into.
class Surface {
public:
    Surface();  // 640x480, all index 0, black palette, clipping off

    // Changes the size (at least 640x480); the picture is cleared when it changes. set_width: with 480 rows.
    void set_size(render::Size size);
    void set_width(std::int32_t columns) { set_size({columns, kScreenSize.h}); }
    [[nodiscard]] std::int32_t width() const noexcept { return pixels_.width(); }
    [[nodiscard]] std::int32_t height() const noexcept { return pixels_.height(); }
    // The part of a larger surface that starts at `corner`, with its palette, pointer images and blend colours: a popup
    // over a wide screen draws into such a part at its usual coordinates.
    void take_frame(const Surface& from, render::Point corner, render::Size size = kScreenSize);
    void give_frame(Surface& to, render::Point corner) const;
    // The same at the top of a surface.
    void take_frame(const Surface& from, std::int32_t left) { take_frame(from, render::Point{left, 0}); }
    void give_frame(Surface& to, std::int32_t left) const { give_frame(to, render::Point{left, 0}); }

    [[nodiscard]] render::Framebuffer8& pixels() noexcept { return pixels_; }
    [[nodiscard]] const render::Framebuffer8& pixels() const noexcept { return pixels_; }

    // Screen palette in 6-bit VGA values, as the original's DAC.
    [[nodiscard]] const formats::Vga6Palette& palette() const noexcept { return palette_; }
    void set_palette(const formats::Vga6Palette& palette) noexcept {
        palette_ = palette;
        table_.reset();
    }
    // A picture's palette part: replaces colours start .. start + count - 1 (what the original does when it draws it).
    void apply(const formats::PalettePart& part) noexcept;
    // 8-bit palette for presentation (round(v * 255 / 63)).
    [[nodiscard]] formats::Palette rgb_palette() const noexcept;
    // The same during a fade of the whole picture (docs/re/new-game.md "Fades"): `level` 0..10, every 6-bit value is
    // multiplied by level / 10 and rounded down, as the original's fade does; 10 = unchanged.
    [[nodiscard]] formats::Palette rgb_palette(std::int32_t level) const noexcept;

    // The mouse pointer images that fit the screen palette (the FONTS.LBX palette entry the screen loaded); null =
    // the screen has none, no original pointer is drawn (ui/pointer.hpp). Like the palette, a screen sets it in draw().
    [[nodiscard]] const std::shared_ptr<const formats::PaletteEntry>& pointer_images() const noexcept {
        return pointer_images_;
    }
    void set_pointer_images(std::shared_ptr<const formats::PaletteEntry> images) noexcept {
        pointer_images_ = std::move(images);
    }

    // Clip rectangle for the following draws, inclusive; limited to the screen like the original's. clear_clip()
    // switches clipping off (sprites are then only kept inside the frame buffer).
    void set_clip(render::ClipRect clip) noexcept;
    void clear_clip() noexcept { clip_.reset(); }
    [[nodiscard]] const std::optional<render::ClipRect>& clip() const noexcept { return clip_; }

    // The 16 blend colours of the font archive: translucent pictures (blend classes 0xF0..0xFF) then replace the pixel
    // underneath through the blend tables, which follow the current palette (render/blend.hpp). Without them the
    // blend values are drawn as plain indices.
    void set_blend_colours(const std::array<formats::BlendColour, formats::kFontBlendCount>& colours) noexcept {
        blend_colours_ = colours;
        table_.reset();
    }
    [[nodiscard]] const render::BlendTable* blend_table();
    // Builds the blend tables from the palette with `part` in it although the palette itself stays; they hold until the
    // palette changes. The original does this where it draws with one palette and shows the result in another.
    void blend_with(const formats::PalettePart& part);

    // Draws with the original's rules and the current clip (render/sprite.hpp).
    void draw(const render::Sprite& sprite, render::Point at) noexcept;
    void fill(std::uint8_t index) noexcept { pixels_.fill(index); }
    // Palette, pointer images and blend colours of another surface.
    void take_colours(const Surface& from);

private:
    render::Framebuffer8 pixels_;
    formats::Vga6Palette palette_{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images_;
    std::optional<render::ClipRect> clip_;
    std::optional<std::array<formats::BlendColour, formats::kFontBlendCount>> blend_colours_;
    std::optional<render::BlendTable> table_;  // built when first needed after a palette or colour change
};

// The clip rectangle of everything that is there, as kWholeScreen on a 640x480 surface.
[[nodiscard]] inline render::ClipRect whole_surface(const Surface& surface) noexcept {
    return {0, 0, surface.width() - 1, surface.height() - 1};
}

}  // namespace openmoo2::ui
