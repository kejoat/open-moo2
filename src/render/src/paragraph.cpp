// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Paragraphs as the original sets them: colour and align codes, tabs, line breaks and squeezing into a box.
#include "openmoo2/render/paragraph.hpp"

#include <algorithm>
#include <utility>

namespace openmoo2::render {
namespace {

// Control codes in a text, and the narrowest spacing squeezing goes to.
constexpr char kSoftHyphen = 8;  // a word may break here, with a hyphen
constexpr char kAlignCode = 26;
constexpr char kColourCode = 27;
constexpr std::int32_t kMinSqueezeSpacing = 2;

constexpr char kTab = 9;

// One character of the line being built.
struct Cell {
    char ch = 0;
    std::uint8_t set = 0;
    std::int32_t stop = 0;  // of a tab: where the next character goes
    bool holds = false;     // a blank at which no line ends
};

// Whether the next character that is seen behind `at` is a "%" that belongs to the number before it. Some data write
// "%70": that one begins a word.
bool percent_follows(std::string_view text, std::size_t at) noexcept {
    std::size_t next = at + 1;
    while (next < text.size() && (text[next] == kColourCode || text[next] == kAlignCode)) {
        next += 2;
    }
    if (next >= text.size() || text[next] != '%') {
        return false;
    }
    return next + 1 == text.size() || text[next + 1] < '0' || text[next + 1] > '9';
}

// The width of a character without the letter spacing (a style may set the blank's), and the pen move with it.
std::int32_t glyph_of(const FontFace& face, std::optional<std::int32_t> blank, char c) noexcept {
    return c == ' ' && blank ? *blank : face.advance[static_cast<std::uint8_t>(c)];
}
std::int32_t advance_of(const FontFace& face, std::int32_t hspace, std::optional<std::int32_t> blank, char c) noexcept {
    return c == kSoftHyphen ? 0 : glyph_of(face, blank, c) + hspace;
}

std::int32_t hspace_of(const FontFace& face, const ParagraphStyle& style) noexcept {
    return style.hspace.value_or(face.hspace);
}

// Runs of equal colour set; left runs get their offsets from the glyph advances (`advance` adds one character's pen
// move), right runs are placed by the caller.
template <typename AdvanceFn>
std::vector<ParagraphRun> runs_of(const std::vector<Cell>& cells, bool right, AdvanceFn advance) {
    std::vector<ParagraphRun> runs;
    std::int32_t x = 0;
    bool jumped = false;
    for (const Cell& c : cells) {
        if (c.ch == kTab) {
            x = c.stop;
            jumped = true;
            continue;
        }
        if (std::exchange(jumped, false) || runs.empty() || runs.back().colour_set != c.set) {
            runs.push_back({.text = {}, .colour_set = c.set, .right = right, .x = x});
        }
        runs.back().text.push_back(c.ch);
        x += advance(c.ch);
    }
    return runs;
}

}  // namespace

ParagraphLayout layout_paragraph(const FontSet& fonts, const ParagraphStyle& style, std::string_view text,
                                 std::int32_t width) {
    const FontFace& face = fonts.faces[std::min<std::size_t>(style.font, formats::kFontCount - 1)];
    const std::int32_t hsp = hspace_of(face, style);
    const std::optional<std::int32_t> blank = style.space_width;
    ParagraphLayout out;
    out.style = style;
    out.width = width;
    out.pitch = face.height + face.vspace;
    out.glyph_height = face.height;

    std::vector<Cell> left;   // the text of the current line that is aligned left
    std::vector<Cell> right;  // the right-aligned part
    std::int32_t cur = 0;     // pen position after `left`
    bool right_mode = false;
    std::uint8_t set = 0;

    // Closes the current line: the left part as runs, the right part placed against the right edge.
    const auto finish_line = [&](bool hyphenated = false) {
        std::erase_if(left, [](const Cell& c) { return c.ch == kSoftHyphen; });
        ParagraphLine line;
        line.hyphenated = hyphenated;
        line.runs = runs_of(left, false, [&](char ch) { return advance_of(face, hsp, blank, ch); });
        std::int32_t w = 0;
        for (const Cell& c : right) {
            w += advance_of(face, hsp, blank, c.ch);
        }
        // The right edge of the last glyph is one pixel past the box (verified for font 2, spacing 2: 3 - spacing).
        auto tail = runs_of(right, true, [&](char ch) { return advance_of(face, hsp, blank, ch); });
        const std::int32_t start = width + 1 - (w - hsp);
        for (ParagraphRun& r : tail) {
            r.x += start;
            line.runs.push_back(std::move(r));
        }
        out.lines.push_back(std::move(line));
        left.clear();
        right.clear();
        cur = 0;
        right_mode = false;
    };

    // Codes first, then the character goes on the line or starts the next one.
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == kColourCode || c == kAlignCode) {
            const char digit = i + 1 < text.size() ? text[i + 1] : '0';
            ++i;
            const auto value = static_cast<std::uint8_t>(digit - '0');
            if (c == kColourCode) {
                set = std::min<std::uint8_t>(value, kParagraphColourSets - 1);
            } else {
                right_mode = value == 1;
            }
            continue;
        }
        if (c == '\n' || c == '\r') {
            finish_line();
            continue;
        }
        if (c == kSoftHyphen && !right_mode && cur + face.advance[static_cast<std::uint8_t>('-')] <= width) {
            left.push_back({.ch = c, .set = set});
            continue;
        }
        if (c == kTab && !right_mode) {
            const auto stop = std::ranges::find_if(style.tabs, [cur](std::int32_t at) { return at > cur; });
            if (stop != style.tabs.end()) {
                left.push_back({.ch = kTab, .set = set, .stop = *stop});
                cur = *stop;
            }
            continue;
        }
        if (static_cast<unsigned char>(c) < 32) {
            continue;
        }
        if (right_mode) {
            right.push_back({.ch = c, .set = set});
            continue;
        }
        const std::int32_t glyph = glyph_of(face, blank, c);
        const bool holds = style.whole_percent && c == ' ' && percent_follows(text, i);
        if (cur + glyph > width) {
            // A blank that holds still ends a line that has no other place for it.
            const bool other_place = std::ranges::any_of(
                left, [](const Cell& k) { return k.ch == kSoftHyphen || (k.ch == ' ' && !k.holds); });
            // Break at the last space of the line when there is one; a space that does not fit only ends the line.
            if (c == ' ' && (!holds || !other_place)) {
                finish_line();
                continue;
            }
            std::vector<Cell> carry;
            bool hyphen = false;
            for (std::size_t k = left.size(); k > 0 && left[k - 1].ch != kTab; --k) {
                hyphen = left[k - 1].ch == kSoftHyphen;
                if (hyphen || (left[k - 1].ch == ' ' && (!left[k - 1].holds || !other_place))) {
                    carry.assign(left.begin() + static_cast<std::ptrdiff_t>(k), left.end());
                    left.resize(k - 1);
                    if (hyphen) {
                        // Nothing after the soft hyphen fitted: the original's pen already stands behind the hyphen
                        // when it prints it (0x1041BB).
                        if (carry.empty()) {
                            left.push_back(
                                {.ch = kTab, .set = set, .stop = cur + face.advance[static_cast<std::uint8_t>('-')]});
                        }
                        left.push_back({.ch = '-', .set = set});
                    }
                    break;
                }
            }
            finish_line(hyphen);
            left = std::move(carry);
            for (const Cell& k : left) {
                cur += advance_of(face, hsp, blank, k.ch);
            }
        }
        left.push_back({.ch = c, .set = set, .holds = holds});
        cur += advance_of(face, hsp, blank, c);
    }
    if (!left.empty() || !right.empty() || out.lines.empty()) {
        finish_line();
    }
    return out;
}

ParagraphLayout fitted_paragraph(const FontSet& fonts, const ParagraphStyle& style, std::string_view text,
                                 std::int32_t width) {
    // Set once, then again as narrow as the widest line.
    ParagraphLayout layout = layout_paragraph(fonts, style, text, width);
    const FontFace& face = fonts.faces[std::min<std::size_t>(style.font, formats::kFontCount - 1)];
    const std::int32_t hsp = hspace_of(face, style);
    std::int32_t widest = 0;
    for (const ParagraphLine& line : layout.lines) {
        if (!line.runs.empty()) {
            std::int32_t end = line.runs.back().x - hsp;
            for (const char c : line.runs.back().text) {
                end += advance_of(face, hsp, style.space_width, c);
            }
            widest = std::max(widest, end);
        }
    }
    return widest > 0 && widest < width ? layout_paragraph(fonts, style, text, widest) : layout;
}

ParagraphLayout squeeze_paragraph(const FontSet& fonts, const ParagraphStyle& style, std::string_view text,
                                  std::int32_t width, std::int32_t max_height, bool narrow_blanks) {
    // Narrower blanks, tighter spacing, then smaller fonts, until the height fits.
    ParagraphStyle s = style;
    ParagraphLayout layout = layout_paragraph(fonts, s, text, width);
    while (layout.height() > max_height) {
        const std::size_t font = std::min<std::size_t>(s.font, formats::kFontCount - 1);
        const FontFace& face = fonts.faces[font];
        const std::int32_t hsp = hspace_of(face, s);
        const std::int32_t blank = glyph_of(face, s.space_width, ' ');
        if (narrow_blanks && blank > kSmallestBlank[font]) {
            s.space_width = blank - 1;
        } else if (hsp > kMinSqueezeSpacing) {
            s.hspace = hsp - 1;
        } else if (s.font > 0) {
            --s.font;
            s.hspace.reset();
            s.space_width.reset();
            s.outline_style = 0;
        } else {
            break;
        }
        layout = layout_paragraph(fonts, s, text, width);
    }
    return layout;
}

void draw_paragraph(Framebuffer8& fb, const FontSet& fonts, const ParagraphLayout& layout, Point origin,
                    const ClipRect* clip) {
    for (std::size_t l = 0; l < layout.lines.size(); ++l) {
        const std::int32_t y = origin.y + static_cast<std::int32_t>(l) * layout.pitch;
        for (const ParagraphRun& run : layout.lines[l].runs) {
            TextStyle ts;
            ts.font = layout.style.font;
            ts.colours = layout.style.colours[std::min<std::size_t>(run.colour_set, kParagraphColourSets - 1)];
            ts.outline_style = layout.style.outline_style;
            ts.outline_colour = layout.style.outline_colour;
            ts.hspace = layout.style.hspace;
            ts.space_width = layout.style.space_width;
            draw_text(fb, fonts, ts, {origin.x + run.x, y}, run.text, clip);
        }
    }
}

}  // namespace openmoo2::render
