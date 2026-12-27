// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/quiet_line.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"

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
        const auto fits = [&](const std::string& line, std::int32_t width) {
            return render::text_width(fonts, letters(font), line) <= width;
        };
        // Word by word, measured as the line is drawn. No lines = a word is wider than that.
        const auto wrapped = [&](std::int32_t width) {
            std::vector<std::string> lines;
            for (std::size_t from = 0; from < text.size();) {
                const std::size_t end = std::min(text.find(' ', from), text.size());
                const std::string word = text.substr(from, end - from);
                if (!lines.empty() && fits(lines.back() + ' ' + word, width)) {
                    lines.back() += ' ' + word;
                } else if (fits(word, width)) {
                    lines.push_back(word);
                } else {
                    return std::vector<std::string>{};
                }
                from = end + 1;
            }
            return lines;
        };
        QuietText out{.font = font, .pitch = fonts.faces[font].height + kLeading, .lines = wrapped(room.w)};
        if (out.lines.empty() || static_cast<std::int32_t>(out.lines.size()) * out.pitch - kLeading > room.h) {
            continue;
        }
        // Narrower as long as it takes no line more: no single word is left over below a full line.
        for (std::int32_t width = room.w - 1; out.lines.size() > 1; --width) {
            std::vector<std::string> narrower = wrapped(width);
            if (narrower.size() != out.lines.size()) {
                break;
            }
            out.lines = std::move(narrower);
        }
        return out;
    }
    return {};
}

void draw_quiet_line(Surface& surface, const render::FontSet& fonts, std::string_view utf8, render::Rect room,
                     std::int32_t lift) {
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
    const std::int32_t rows = static_cast<std::int32_t>(text.lines.size()) * text.pitch - kLeading;
    std::int32_t y = room.y + room.h - rows - std::min(lift, room.h - rows);
    for (const std::string& line : text.lines) {
        const std::int32_t spare = room.w - render::text_width(fonts, style, line);
        render::draw_text(surface.pixels(), fonts, style, {room.x + spare / 2, y}, line, nullptr);
        y += text.pitch;
    }
}

}  // namespace openmoo2::ui
