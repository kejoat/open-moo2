// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Text drawing for the viewer's text views (issue #72): the game's own font of the text archive's language, so every
// byte shows the glyph the game would print (the German letters live at codes that ASCII uses for brackets, '#', '$'
// and so on), with the viewer's mini font as the fallback when no font file can be read. Codes inside the text (control
// bytes, placeholders) are drawn as tokens in the mini font so they stay apart from the glyph of the same ASCII value.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/viewer/catalog.hpp"

namespace openmoo2::viewer {

inline constexpr char kCodeOpen = '\x01';   // marks the start of a code token inside a line
inline constexpr char kCodeClose = '\x02';  // and its end

// The string with its control codes, placeholders and high bytes as tokens, each between kCodeOpen and kCodeClose
// (same token text as render_tokens()).
[[nodiscard]] std::string mark_codes(std::string_view text);

// Language letter of a text archive (stem without ".LBX"): 'G' German, 'F' French, 'I' Italian, 'S' Spanish, 0 for
// English or an archive that has no language. The font archive is "FONTS" + letter.
[[nodiscard]] char text_language(std::string_view stem) noexcept;

class TextStyle {
public:
    // Font of the language of `stem`; falls back to FONTS.LBX, then to the mini font. Never fails.
    static TextStyle open(Catalog& catalog, std::string_view stem);
    // The mini font only (tests, missing data).
    static TextStyle mini();

    [[nodiscard]] bool game_font() const noexcept { return file_.has_value(); }
    [[nodiscard]] const std::string& source() const noexcept { return source_; }  // "FONTSG.LBX font 1", "mini font"
    [[nodiscard]] std::int32_t row_height() const noexcept { return row_height_; }
    // Width in pixels of a line that may hold marked code tokens.
    [[nodiscard]] std::size_t width(std::string_view line) const;
    // Draws the line at (x, y) (top left); text in `text_colour`, code tokens in `code_colour`.
    void draw(render::Framebuffer8& canvas, std::int32_t x, std::int32_t y, std::string_view line,
              std::uint8_t text_colour, std::uint8_t code_colour) const;

private:
    [[nodiscard]] std::int32_t advance(std::uint8_t code) const noexcept;

    std::optional<formats::FontFile> file_{};
    std::array<formats::Glyph, 256> glyphs_{};
    std::int32_t row_height_ = 12;
    std::string source_ = "mini font";
};

}  // namespace openmoo2::viewer
