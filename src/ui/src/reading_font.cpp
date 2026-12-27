// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/reading_font.hpp"

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {
namespace {

// The rows of the made file.
struct LetterTable {
    std::int16_t height, capitals, above, below;  // rows above and below the line the letters stand on
    std::uint32_t first, count;                   // its letters in kLetters
};
struct LetterPlace {
    std::uint16_t letter;
    std::int8_t advance, left, top, width, height;
    std::uint32_t dots;
};

#include "reading_letters.inc"

static_assert(kTables.size() == kReadingHeights.size());

// The next character of a UTF-8 text; a broken byte counts as one the font does not have.
char32_t next_letter(std::string_view text, std::size_t& at) noexcept {
    const std::size_t from = at;
    at = next_sign(text, at);
    const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(text[i])); };
    const std::uint32_t lead = byte(from);
    const std::size_t count = at - from;
    if (count == 1) {
        return lead < 0x80 ? static_cast<char32_t>(lead) : U'\0';
    }
    std::uint32_t out = lead & (count == 2 ? 0x1FU : count == 3 ? 0x0FU : 0x07U);
    for (std::size_t i = from + 1; i < at; ++i) {
        out = out << 6U | (byte(i) & 0x3FU);
    }
    return static_cast<char32_t>(out);
}

const LetterPlace* find_letter(const LetterTable& table, char32_t letter) noexcept {
    const auto all = std::span{kLetters}.subspan(table.first, table.count);
    const auto at =
        std::ranges::lower_bound(all, letter, {}, [](const LetterPlace& p) { return static_cast<char32_t>(p.letter); });
    return at != all.end() && at->letter == letter ? &*at : nullptr;
}

}  // namespace

std::int32_t ReadingLetter::cover(std::int32_t x, std::int32_t y) const noexcept {
    const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x);
    return i % 2 == 0 ? dots[i / 2] >> 4 : dots[i / 2] & 15;
}

ReadingFont::ReadingFont(std::int32_t height) noexcept
    : size_(static_cast<std::size_t>(std::clamp(height, kReadingHeights.front(), kReadingHeights.back()) -
                                     kReadingHeights.front())) {}

std::int32_t ReadingFont::height() const noexcept {
    return kTables[size_].height;
}
std::int32_t ReadingFont::capitals() const noexcept {
    return kTables[size_].capitals;
}
std::int32_t ReadingFont::pitch() const noexcept {
    return kTables[size_].above + kTables[size_].below;
}
std::int32_t ReadingFont::base() const noexcept {
    return kTables[size_].above;
}
bool ReadingFont::has(char32_t letter) const noexcept {
    return find_letter(kTables[size_], letter) != nullptr;
}

ReadingLetter ReadingFont::letter(char32_t letter) const noexcept {
    const LetterPlace* p = find_letter(kTables[size_], letter);
    if (p == nullptr) {
        p = find_letter(kTables[size_], U'?');
    }
    if (p == nullptr) {
        return {};
    }
    const std::size_t count = (static_cast<std::size_t>(p->width) * static_cast<std::size_t>(p->height) + 1) / 2;
    return {p->advance, p->left, p->top, {p->width, p->height}, std::span{kDots}.subspan(p->dots, count)};
}

std::int32_t ReadingFont::width(std::string_view utf8) const noexcept {
    std::int32_t out = 0;
    for (std::size_t at = 0; at < utf8.size();) {
        out += letter(next_letter(utf8, at)).advance;
    }
    return out;
}

TextWidth ReadingFont::measure() const {
    return [font = *this](std::string_view text) { return font.width(text); };
}

ReadingInk::ReadingInk(NativePainter& painter, ReadingFont font, formats::Vga6 colour)
    : painter_(&painter), font_(font), colour_(colour) {
    mixed_.fill(-1);
}

std::int32_t ReadingInk::line(render::Point at, std::string_view utf8) {
    render::Framebuffer8& canvas = painter_->surface().pixels();
    const formats::Vga6Palette& palette = painter_->surface().palette();
    std::int32_t x = at.x;
    for (std::size_t i = 0; i < utf8.size();) {
        const ReadingLetter l = font_.letter(next_letter(utf8, i));
        for (std::int32_t v = 0; v < l.size.h; ++v) {
            for (std::int32_t u = 0; u < l.size.w; ++u) {
                const std::int32_t cover = l.cover(u, v);
                const render::Point p{x + l.left + u, at.y + font_.base() - l.top + v};
                if (cover == 0 || p.x < 0 || p.y < 0 || p.x >= canvas.width() || p.y >= canvas.height()) {
                    continue;
                }
                const std::uint8_t under = canvas.at(p);
                std::int16_t& kept = mixed_[under * (kReadingFull + std::size_t{1}) + static_cast<std::size_t>(cover)];
                if (kept < 0) {
                    const formats::Vga6& back = palette[under];
                    const auto part = [&](std::uint8_t ink, std::uint8_t ground) {
                        return static_cast<std::uint8_t>(
                            (ink * cover + ground * (kReadingFull - cover) + kReadingFull / 2) / kReadingFull);
                    };
                    kept =
                        painter_->colour({part(colour_.r, back.r), part(colour_.g, back.g), part(colour_.b, back.b)});
                }
                canvas.put(p, static_cast<std::uint8_t>(kept));
            }
        }
        x += l.advance;
    }
    return x - at.x;
}

std::size_t ReadingInk::lines(render::Point at, std::string_view utf8, std::int32_t width, std::size_t most) {
    const std::vector<TextLine> all = text_lines(utf8, width, font_.measure());
    for (std::size_t i = 0; i < std::min(all.size(), most); ++i) {
        line({at.x, at.y + static_cast<std::int32_t>(i) * font_.pitch()},
             utf8.substr(all[i].from, all[i].to - all[i].from));
    }
    return all.size();
}

}  // namespace openmoo2::ui
