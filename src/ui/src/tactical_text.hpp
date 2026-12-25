// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The text styles and print functions of the battle's bottom panel, for the panel itself and its windows on a wide
// canvas (battle_windows.cpp).
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kTitleFont = 2, kListFont = 1;

// Colour slots of the panel's texts (slot 0, the others).
inline render::TextStyle style_of(std::size_t font, std::uint8_t first, std::uint8_t rest) {
    render::TextStyle s;
    s.font = font;
    s.colours.fill(rest);
    s.colours[0] = first;
    s.outline_style = 1;  // shadow to the lower right, colour 0
    s.outline_colour = 0;
    return s;
}
// The titles' and list lines' text styles; a line's colours say lit, used, off or normal.
inline render::TextStyle title_style(std::size_t font) {
    return style_of(font, 0x81, 0x89);
}
inline render::TextStyle line_style(TacticalPanelLine::Look look) {
    render::TextStyle s;
    using Look = TacticalPanelLine::Look;
    switch (look) {
        case Look::lit:
            s = style_of(kListFont, 0x53, 0x56);
            break;
        case Look::used:
            s = style_of(kListFont, 0xDF, 0xDC);
            break;
        case Look::off:
            s = style_of(kListFont, 0x48, 0x4A);
            break;
        case Look::normal:
            s = style_of(kListFont, 0x50, 0x53);
            break;
    }
    s.hspace = 1;
    return s;
}

// Text drawing: left, right aligned and centred at x.
inline void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                  std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}
inline void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                        std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x + 1 - render::text_width(fonts, style, text), y, text);
}
inline void print_centred(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                          std::int32_t x, std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x - render::text_width(fonts, style, text) / 2, y, text);
}
// A line through words of the list from column x1 to x2: a weapon that is switched off in every way.
inline void strike(Surface& surface, const render::TextStyle& style, std::int32_t x1, std::int32_t x2, std::int32_t y) {
    constexpr std::int32_t kMiddle = 4;  // of the list's letters
    const auto& clip = surface.clip();
    const std::int32_t from = std::max(x1, clip ? clip->x1 : 0);
    const std::int32_t to = std::min(x2, clip ? clip->x2 : surface.width() - 1);
    if (y + kMiddle < (clip ? clip->y1 : 0) || y + kMiddle > (clip ? clip->y2 : surface.height() - 1)) {
        return;
    }
    const auto row = surface.pixels().row(y + kMiddle);
    for (std::int32_t x = from; x <= to; ++x) {
        row[static_cast<std::size_t>(x)] = style.colours[1];
    }
}
// The style of a line of the lists; with `line_colours` blue for what works and orange for what is out of order.
inline render::TextStyle shown_style(const Surface& surface, TacticalPanelLine::Look look) {
    using Look = TacticalPanelLine::Look;
    render::TextStyle s = line_style(look);
    if (look != Look::used) {
        access_battle_text(surface, s, look != Look::off, look == Look::lit);
    }
    return s;
}

}  // namespace openmoo2::ui
