// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The letters for texts that are read and written for a long time (campaign editor, decision S101, #1726,
// docs/design/reading-font.md): pictures of the free font Inter in six sizes, made at build time by
// tools/make_reading_letters.cpp. Headings, buttons and whatever a player of a campaign sees keep the game's fonts.
// Remake only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

class NativePainter;

// The heights of a small x in pixels, smallest size first.
inline constexpr std::array<std::int32_t, 6> kReadingHeights{7, 8, 9, 10, 11, 12};
inline constexpr std::uint8_t kReadingFull = 15;  // cover of a pixel that is all letter

// One letter: its picture begins `left` pixels right of the pen, its first row lies `top` rows above the line the
// letters stand on; two pixels in a byte, the first in the upper half.
struct ReadingLetter {
    std::int32_t advance = 0;
    std::int32_t left = 0;
    std::int32_t top = 0;
    render::Size size{};
    std::span<const std::uint8_t> dots{};
    [[nodiscard]] std::int32_t cover(std::int32_t x, std::int32_t y) const noexcept;
};

// One size of the font. Texts are UTF-8; a character without a picture shows as a question mark.
class ReadingFont {
public:
    // The size whose small x is `height` pixels high, else the nearest one there is.
    explicit ReadingFont(std::int32_t height) noexcept;
    [[nodiscard]] std::int32_t height() const noexcept;    // of a small x
    [[nodiscard]] std::int32_t capitals() const noexcept;  // of a capital
    [[nodiscard]] std::int32_t pitch() const noexcept;     // from line to line
    [[nodiscard]] std::int32_t base() const noexcept;      // from the top of a line to where its letters stand
    [[nodiscard]] bool has(char32_t letter) const noexcept;
    [[nodiscard]] ReadingLetter letter(char32_t letter) const noexcept;
    [[nodiscard]] std::int32_t width(std::string_view utf8) const noexcept;
    [[nodiscard]] TextWidth measure() const;

private:
    std::size_t size_;
};

// Writes lines in one colour. Edges are mixed with what lies under them; the mixtures are kept, so make one of these
// for all texts of a colour in a drawing.
class ReadingInk {
public:
    ReadingInk(NativePainter& painter, ReadingFont font, formats::Vga6 colour);
    // `at` = the upper left corner of the line. Returns the text's width.
    std::int32_t line(render::Point at, std::string_view utf8);
    // Lines of at most `width` pixels, at most `most` of them; returns how many the text has.
    std::size_t lines(render::Point at, std::string_view utf8, std::int32_t width, std::size_t most);
    [[nodiscard]] const ReadingFont& font() const noexcept { return font_; }

private:
    NativePainter* painter_;
    ReadingFont font_;
    formats::Vga6 colour_;
    std::array<std::int16_t, 256 * (kReadingFull + std::size_t{1})> mixed_{};  // -1 = not asked for yet
};

}  // namespace openmoo2::ui
