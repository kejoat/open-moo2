// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The text printer of the original's item descriptions and boxes (docs/re/build-screen.md "Text"): a glyph is followed
// by one pixel, a space advances by its glyph only, words wrap at the box width; lines are either justified (every
// line but the last is widened at its first gaps to fill the width) or centred.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// How the lines of a text are aligned.
enum class TextAlign : std::uint8_t { justified, centred };

// One line's words and width.
struct WrappedLine {
    std::vector<std::string> words{};
    std::int32_t width = 0;  // natural width (words and plain spaces)
    bool last = false;
};

// Wraps `text` into lines of at most `width` pixels with `style` (its hspace is the gap after every glyph).
[[nodiscard]] std::vector<WrappedLine> wrap_text(const render::FontSet& fonts, const render::TextStyle& style,
                                                 std::string_view text, std::int32_t width);

// Draws the lines from `at` (top-left of the box), `pitch` pixels apart. Returns the number of lines.
std::size_t draw_wrapped_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                              render::Point at, std::int32_t width, std::int32_t pitch, std::string_view text,
                              TextAlign align);

}  // namespace openmoo2::ui
