// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one place for the colours of the menus of a running game (#546): their pictures and texts are made for the galaxy
// map's palette; over a screen with another palette (a battle) each colour gets the closest one of that palette.
#include <map>
#include <memory>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/picture_remap.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class MenuColours {
public:
    // `made_for`: the palette the menu's colour numbers mean (galaxy_map_palette()).
    explicit MenuColours(const formats::Vga6Palette& made_for);
    // Takes the palette the menu is about to be drawn on. The table and the recoloured pictures are made again only
    // when that palette differs from the last one.
    void follow(const formats::Vga6Palette& screen);
    // The colour number on that palette.
    [[nodiscard]] std::uint8_t colour(std::uint8_t index) const noexcept { return remap_[index]; }
    // A text style with every colour recoloured.
    [[nodiscard]] render::TextStyle style(render::TextStyle style) const noexcept;
    // Draws the picture recoloured, with the surface's clip; on the map's own colours it is the picture itself.
    void draw(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at);
    // How often the table was made (tests).
    [[nodiscard]] int tables() const noexcept { return tables_; }

private:
    struct Copy {
        std::shared_ptr<const render::Sprite> source{};  // kept: the pointer is the key
        std::shared_ptr<const render::Sprite> recoloured{};
    };
    formats::Vga6Palette made_for_{};
    formats::Vga6Palette screen_{};
    PictureRemap remap_{};
    bool same_ = true;  // every colour number stays
    int tables_ = 0;
    std::map<const render::Sprite*, Copy> copies_{};
};

}  // namespace openmoo2::ui
