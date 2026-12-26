// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/quiet_line.hpp"

#include <algorithm>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kSmallFont = 1;
constexpr std::size_t kLargestFont = 3;
constexpr std::int32_t kLeading = 2;            // rows between two lines
constexpr formats::Vga6 kCalmBlue{30, 34, 41};  // the letters of the original's own quiet read-outs in a battle
constexpr unsigned kRim = 4;                    // a black line around the letters: a ship may be behind them

render::TextStyle letters(std::size_t font) {
    render::TextStyle style;
    style.font = font;
    return style;
}

}  // namespace

QuietText quiet_text(const render::FontSet& fonts, std::string_view utf8, render::Size room, bool large) {
    const std::string text = render::utf8_to_font_text(utf8);
    for (std::size_t font = large ? kLargestFont : kSmallFont; !text.empty() && font >= kSmallFont; --font) {
        QuietText out{.font = font, .pitch = fonts.faces[font].height + kLeading};
        bool fits = true;
        for (const WrappedLine& line : wrap_text(fonts, letters(font), text, room.w)) {
            std::string joined;
            for (const std::string& word : line.words) {
                joined += joined.empty() ? "" : " ";
                joined += word;
            }
            fits = fits && render::text_width(fonts, letters(font), joined) <= room.w;
            out.lines.push_back(std::move(joined));
        }
        if (fits && static_cast<std::int32_t>(out.lines.size()) * out.pitch - kLeading <= room.h) {
            return out;
        }
    }
    return {};
}

void draw_quiet_line(Surface& surface, const render::FontSet& fonts, std::string_view utf8, render::Rect room,
                     QuietAlign align) {
    const QuietText text = quiet_text(fonts, utf8, {room.w, room.h}, access_look().large_boxes);
    if (text.lines.empty()) {
        return;
    }
    const ColourFinder finder(surface.palette());
    render::TextStyle style = letters(text.font);
    style.colours.fill(finder.closest(kCalmBlue));
    style.colours[0] = finder.closest({kCalmBlue.r / 2, kCalmBlue.g / 2, kCalmBlue.b / 2});
    style.outline_style = kRim;
    style.outline_colour = 0;
    surface.clear_clip();
    std::int32_t y = room.y + room.h - static_cast<std::int32_t>(text.lines.size()) * text.pitch + kLeading;
    for (const std::string& line : text.lines) {
        const std::int32_t spare = room.w - render::text_width(fonts, style, line);
        render::draw_text(surface.pixels(), fonts, style, {room.x + (align == QuietAlign::centre ? spare / 2 : 0), y},
                          line, nullptr);
        y += text.pitch;
    }
}

}  // namespace openmoo2::ui
