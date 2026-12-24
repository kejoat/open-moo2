// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/menu_colours.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {

// Starts on the palette the menu is made for: nothing is recoloured.
MenuColours::MenuColours(const formats::Vga6Palette& made_for) : made_for_(made_for), screen_(made_for) {
    for (std::size_t i = 0; i < remap_.size(); ++i) {
        remap_[i] = static_cast<std::uint8_t>(i);
    }
}

// Makes the table for a new palette and drops the pictures made with the old one.
void MenuColours::follow(const formats::Vga6Palette& screen) {
    if (screen == screen_) {
        return;
    }
    screen_ = screen;
    copies_.clear();
    ++tables_;
    const ColourFinder finder(screen_);
    int changed = 0;
    // Colour 0 stays 0: it is the clear value of the pictures, and black in every palette of the game.
    for (std::size_t i = 1; i < remap_.size(); ++i) {
        remap_[i] = made_for_[i] == screen_[i] ? static_cast<std::uint8_t>(i) : finder.closest(made_for_[i]);
        changed += remap_[i] != i ? 1 : 0;
    }
    same_ = changed == 0;
    OPENMOO2_LOG_DEBUG("ui", "menu colours: {} of 256 colour numbers replaced for the palette below", changed);
}

render::TextStyle MenuColours::style(render::TextStyle style) const noexcept {
    for (std::uint8_t& c : style.colours) {
        c = colour(c);
    }
    style.outline_colour = colour(style.outline_colour);
    style.outline_colour = colour(style.outline_colour);
    if (style.outline_slot0) {
        style.outline_slot0 = colour(*style.outline_slot0);
    }
    return style;
}

// Draws a recoloured copy, made at the first draw after a change of palette.
void MenuColours::draw(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (!sprite) {
        return;
    }
    if (same_) {
        surface.draw(*sprite, at);
        return;
    }
    Copy& copy = copies_[sprite.get()];
    if (!copy.recoloured) {
        render::Sprite made = *sprite;
        for (std::uint8_t& value : made.bytes) {
            // Blend classes of a translucent picture are not colour numbers: they follow the screen's palette anyway.
            if (!made.translucent || value < 0xF0) {
                value = remap_[value];
            }
        }
        copy = {sprite, std::make_shared<const render::Sprite>(std::move(made))};
    }
    surface.draw(*copy.recoloured, at);
}

}  // namespace openmoo2::ui
