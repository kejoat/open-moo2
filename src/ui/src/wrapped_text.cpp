// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wrapped_text.hpp"

#include <algorithm>
#include <string>

namespace openmoo2::ui {

namespace {

// A word may break at code 8 (a soft hyphen of the German texts), with a hyphen; it has no width otherwise (#272).
constexpr char kSoftHyphen = 8;

// Takes the soft hyphens out of a word.
std::string without_soft_hyphens(std::string_view word) {
    std::string out;
    for (const char c : word) {
        if (c != kSoftHyphen) {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace

// Breaks a text into lines of a width.
std::vector<WrappedLine> wrap_text(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
                                   std::int32_t width) {
    const render::FontFace& face = fonts.faces[style.font];
    const std::int32_t space = style.space_width.value_or(face.advance[static_cast<std::uint8_t>(' ')]);
    // The gap after the last glyph of a line does not count against the width.
    const std::int32_t gap = style.hspace.value_or(face.hspace);
    std::vector<std::string> words;
    for (std::size_t i = 0; i < text.size();) {
        // A second blank makes an empty word: it is a gap of its own, also when the line is widened.
        const std::size_t end = std::min(text.find_first_of(" \n", i), text.size());
        words.emplace_back(text.substr(i, end - i));
        i = end + 1;
    }
    while (!words.empty() && words.back().empty()) {
        words.pop_back();
    }
    std::vector<WrappedLine> lines;
    for (std::size_t first = 0; first < words.size();) {
        if (words[first].empty()) {  // no blanks at the start of a line
            ++first;
            continue;
        }
        WrappedLine line;
        words[first] = without_soft_hyphens(words[first]);
        line.width = render::text_width(fonts, style, words[first]);
        line.words.push_back(words[first]);
        std::size_t last = first;
        while (last + 1 < words.size()) {
            const std::string plain = without_soft_hyphens(words[last + 1]);
            const std::int32_t next = line.width + space + render::text_width(fonts, style, plain);
            if (next - gap > width) {
                // The longest start of the word that fits with a hyphen ends the line; the rest opens the next one.
                const std::string& word = words[last + 1];
                for (std::size_t at = word.rfind(kSoftHyphen); at != std::string::npos && at > 0;
                     at = word.rfind(kSoftHyphen, at - 1)) {
                    const std::string piece = without_soft_hyphens(word.substr(0, at)) + "-";
                    const std::int32_t with_piece = line.width + space + render::text_width(fonts, style, piece);
                    if (with_piece - gap <= width) {
                        line.width = with_piece;
                        line.words.push_back(piece);
                        words[last + 1] = word.substr(at + 1);
                        break;
                    }
                }
                break;
            }
            words[last + 1] = plain;
            line.width = next;
            line.words.push_back(words[++last]);
        }
        while (line.words.back().empty()) {  // nor at its end
            line.words.pop_back();
            line.width -= space;
        }
        line.last = last + 1 >= words.size();
        lines.push_back(std::move(line));
        first = last + 1;
    }
    return lines;
}

// Draws the lines, centred or justified; returns their number.
std::size_t draw_wrapped_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                              render::Point at, std::int32_t width, std::int32_t pitch, std::string_view text,
                              TextAlign align) {
    const std::int32_t space =
        style.space_width.value_or(fonts.faces[style.font].advance[static_cast<std::uint8_t>(' ')]);
    const std::vector<WrappedLine> lines = wrap_text(fonts, style, text, width);
    std::int32_t y = at.y;
    for (const WrappedLine& line : lines) {
        std::int32_t x = at.x;
        std::int32_t extra = 0;
        if (align == TextAlign::centred) {
            x += (width - line.width - 1) / 2;
        } else if (!line.last && line.words.size() > 1) {
            extra = std::max<std::int32_t>(0, width - line.width);
        }
        for (std::size_t k = 0; k < line.words.size(); ++k) {
            render::draw_text(surface.pixels(), fonts, style, {x, y}, line.words[k], nullptr);
            x += render::text_width(fonts, style, line.words[k]);
            if (k + 1 < line.words.size()) {
                const auto remaining = static_cast<std::int32_t>(line.words.size() - 1 - k);
                const std::int32_t share = extra > 0 ? (extra + remaining - 1) / remaining : 0;
                extra -= share;
                x += space + share;
            }
        }
        y += pitch;
    }
    return lines.size();
}

}  // namespace openmoo2::ui
