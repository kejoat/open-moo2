// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Paragraphs of the original's formatted-text printer (docs/re/colonies-list.md "Texts", docs/re/formats/lbx-fonts.md):
// the subset the colonies list uses and the captures confirm pixel for pixel. A string is laid out in a box: lines
// break at spaces and at newlines (code 10 or 13), code 27 + a digit switches to colour set 0, 1 or 2 for the text
// after it, code 26 + a digit switches the alignment of the text after it (0 left, 1 right; a right-aligned part sits
// at the end of its line). Code 8 is a place where a long word may break, with a hyphen. The squeeze printer makes a
// paragraph fit a box height: a font of the same family one size smaller (without the outline) while it is too tall.
// A tab goes on at the next of the style's tab stops.
// Not modelled: the codes that set the tab stops, centred and justified alignment, the other command codes, the
// reduction of the space width (docs/re/colonies-list.md lists what is open).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"

namespace openmoo2::render {

inline constexpr std::size_t kParagraphColourSets = 3;

struct ParagraphStyle {
    std::size_t font = 2;
    // Palette index per colour slot, for the sets switched by code 27 + 0, 1, 2.
    std::array<std::array<std::uint8_t, formats::kFontColourSlots>, kParagraphColourSets> colours{};
    unsigned outline_style = 1;  // formats::style_passes; 0 = none
    std::uint8_t outline_colour = 0x50;
    std::optional<std::int32_t> hspace{};       // replaces the font's horizontal spacing
    std::optional<std::int32_t> space_width{};  // replaces the width of the blank
    std::vector<std::int32_t> tabs{};           // the tab stops, from the left edge
    // Remake: no line begins with a "%" that stands behind a blank; it takes its number along (#2859). Off, lines break
    // as in the original.
    bool whole_percent = false;
};

// One piece of a line in one colour set; `right` pieces end at the right edge of the box, `x` is the offset from the
// box's left edge.
struct ParagraphRun {
    std::string text{};
    std::uint8_t colour_set = 0;
    bool right = false;
    std::int32_t x = 0;
    friend bool operator==(const ParagraphRun&, const ParagraphRun&) = default;
};

struct ParagraphLine {
    std::vector<ParagraphRun> runs{};
    bool hyphenated = false;  // the line ends inside a word, at a soft hyphen
    friend bool operator==(const ParagraphLine&, const ParagraphLine&) = default;
};

struct ParagraphLayout {
    ParagraphStyle style{};  // the style after squeezing (font, outline, spacing as drawn)
    std::int32_t width = 0;
    std::int32_t pitch = 0;         // line feed: font height + vertical spacing
    std::int32_t glyph_height = 0;  // font height
    std::vector<ParagraphLine> lines{};

    // The height the squeeze and the vertical centring use: the lines' feeds and the last line's glyph height (no
    // vertical spacing after the last line; verified with one line of font 2 and two lines of font 1).
    [[nodiscard]] std::int32_t height() const noexcept {
        return lines.empty() ? 0 : pitch * (static_cast<std::int32_t>(lines.size()) - 1) + glyph_height;
    }
};

[[nodiscard]] ParagraphLayout layout_paragraph(const FontSet& fonts, const ParagraphStyle& style, std::string_view text,
                                               std::int32_t width);

// As the notice boxes print (0xA5EBF): measured in `width`, then laid out again in the width of the widest line. The
// lines stay, but a hyphen at the end of one can move.
[[nodiscard]] ParagraphLayout fitted_paragraph(const FontSet& fonts, const ParagraphStyle& style, std::string_view text,
                                               std::int32_t width);

// The squeeze printer's choice: the layout in `width` x `max_height`; while the paragraph is taller than that it
// reduces the horizontal spacing down to 2 and then takes the next smaller font (outline off, that font's own spacing).
// `narrow_blanks`: the blank gets narrower before all that (0x102FD8, seen in the offer of a leader).
[[nodiscard]] ParagraphLayout squeeze_paragraph(const FontSet& fonts, const ParagraphStyle& style,
                                                std::string_view text, std::int32_t width, std::int32_t max_height,
                                                bool narrow_blanks = false);

// Draws a layout with the top-left corner of the first line at `origin`.
void draw_paragraph(Framebuffer8& fb, const FontSet& fonts, const ParagraphLayout& layout, Point origin,
                    const ClipRect* clip);

}  // namespace openmoo2::render
