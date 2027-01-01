// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the windows of a network game have in common (S207): the metal box of the hot-seat set-up made larger, its
// title, and the lines in it. The room (net_room_screen.cpp) and the page to join (net_join_screen.cpp).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui::net_box {

// Colours of the console's palette (hotseat_screens.cpp has the same): six entries for each banner.
inline constexpr int kSeatColours = 0x70, kBright = 4, kDim = 3;
inline constexpr std::uint8_t kPlainShade = kSeatColours + 6 * 3,
                              kPlain = kPlainShade + kDim;  // the silver of the fourth banner
inline constexpr std::uint8_t kWordShade = 0x9A, kWord = 0x9F;

inline constexpr std::int32_t kButtonHeight = 24;
inline constexpr std::int32_t kMiddle = kScreenSize.w / 2, kWide = 520;  // of the lines about the whole game

// The metal box, larger than the original's, and the dark field in it.
inline constexpr render::Rect kBoxAt{16, 25, 608, 430};
inline constexpr render::Rect kField{26, 54, 556, 318};  // in the box

inline constexpr std::int32_t kTitleTop = 49;

// The capitals of the box's painted title, in our own drawing.
inline constexpr LetterStyle kBoxTitle{.height = 15,
                                       .width = 15,
                                       .stem = {20, 20, 18, 16, 14},
                                       .shrink = {0, 1, 3, 4, 6},
                                       .gap = {2, 2, 2, 1, 1},
                                       .bar = 13,
                                       .thin = 14,
                                       .round = 6,
                                       .space = 9};

// A line of the room in the console's letters.
struct Line {
    std::size_t font = 2;
    std::uint8_t shade = kWordShade, body = kWord;
};
inline render::TextStyle style_of(const Line& line) {
    render::TextStyle style;
    style.font = line.font;
    style.colours.fill(line.body);
    style.colours[0] = line.shade;
    return style;
}

// `words` in the codes of the fonts, shortened with "..." where the room ends.
inline void write(Surface& surface, const render::FontSet& fonts, const Line& line, render::Point at, std::string words,
                  std::int32_t room, TextPlace place = TextPlace::left) {
    const render::TextStyle style = style_of(line);
    std::int32_t width = render::text_width(fonts, style, words);
    for (std::string whole = words; width > room && !whole.empty();) {
        whole.pop_back();
        words = whole + "...";
        width = render::text_width(fonts, style, words);
    }
    const std::int32_t left = place == TextPlace::centre  ? at.x - width / 2
                              : place == TextPlace::right ? at.x - width
                                                          : at.x;
    render::draw_text(surface.pixels(), fonts, style, {left, at.y}, words, nullptr);
}

// A text of the program in lines of at most `room` pixels, `most` of them: "..." where it is longer, and whole words
// give way to the dots.
inline std::vector<std::string> box_lines(const render::FontSet& fonts, std::size_t font, std::string_view utf8,
                                          std::int32_t room, std::size_t most) {
    const std::string text = render::utf8_to_font_text(utf8);
    const auto fits = [&fonts, room, style = style_of({.font = font})](const std::string& line) {
        return render::text_width(fonts, style, line) <= room;
    };
    std::vector<std::string> out;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t end = std::min(text.find(' ', from), text.size());
        const std::string word = text.substr(from, end - from);
        from = end + 1;
        if (!out.empty() && fits(out.back() + " " + word)) {
            out.back() += " " + word;
        } else if (out.size() < most) {
            out.push_back(word);
        } else {
            std::string& last = out.back();
            while (!last.empty() && !fits(last + "...")) {
                const std::size_t blank = last.find_last_of(' ');
                last.erase(blank == std::string::npos ? 0 : blank);
            }
            last += "...";
            break;
        }
    }
    return out;
}

// The box with its title.
inline void draw_box(NativePainter& painter, const NetRoomArt& art, std::string_view utf8) {
    painter.image(art.box, {kBoxAt.x, kBoxAt.y});
    constexpr std::int32_t kPlate = 440;
    const std::string title = upper_utf8(utf8);
    if (can_letter(title)) {
        const LetterWord word = fitted_word(title, kBoxTitle, kPlate);
        draw_word(painter, word, {.body = {30, 29, 25}, .shadow = formats::Vga6{4, 4, 3}},
                  {kMiddle - word.size.w / 2, kTitleTop});
    } else {
        write(painter.surface(), *art.base.fonts, {.font = 4}, {kMiddle, kTitleTop}, render::utf8_to_font_text(title),
              kPlate, TextPlace::centre);
    }
}

}  // namespace openmoo2::ui::net_box
