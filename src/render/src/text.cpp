// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text in the game's own fonts: font sets, the text codes of the two languages, width and drawing.
#include "openmoo2/render/text.hpp"

#include <algorithm>
#include <atomic>

#include "openmoo2/core/log.hpp"

namespace openmoo2::render {
namespace {

// A code that ends a text, the first code with a glyph, and the last one a font file draws.
constexpr std::uint8_t kEndOfString = 21;
constexpr std::uint8_t kFirstPrintable = 32;
constexpr std::size_t kLastDrawnCode = 254;

std::span<const std::uint8_t> bytes_of(std::string_view s) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(s.data()),
            s.size()};  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

// The bytes of a text; a style's spacing, and the pen's advance for one code (a style may set the blank's).
std::int32_t hspace_of(const FontFace& face, const TextStyle& style) noexcept {
    return style.hspace.value_or(face.hspace);
}

std::int32_t advance_of(const FontFace& face, const TextStyle& style, std::uint8_t c) noexcept {
    return c == kFirstPrintable && style.space_width ? *style.space_width : face.advance[c];
}

// Draws every glyph once; `colour_of_slot` maps a pixel's slot to the palette index, `shift` moves the whole text.
template <typename ColourFn>
void draw_pass(Framebuffer8& fb, const FontFace& face, const TextStyle& style, Point origin,
               std::span<const std::uint8_t> text, const ClipRect* clip, ColourFn colour_of_slot) noexcept {
    const std::int32_t hspace = hspace_of(face, style);
    std::int32_t pen = origin.x;
    for (const std::uint8_t c : text) {
        if (c == 0 || c == kEndOfString) {
            break;
        }
        if (c < kFirstPrintable) {
            continue;
        }
        for (const GlyphPixel& p : face.glyphs[c]) {
            const Point at{pen + p.x, origin.y + p.y};
            if (clip != nullptr && (at.x < clip->x1 || at.x > clip->x2 || at.y < clip->y1 || at.y > clip->y2)) {
                continue;
            }
            fb.put(at, colour_of_slot(p.slot));
        }
        const std::int32_t advance = advance_of(face, style, c);
        if (!(style.zero_width_no_advance && advance == 0)) {
            pen += advance + hspace;
        }
    }
}

}  // namespace

Expected<FontSet, formats::GfxError> make_font_set(const formats::FontFile& file, std::string_view name) {
    // Every face: its metrics, then the set pixels of each glyph with a width.
    FontSet set;
    for (std::size_t f = 0; f < formats::kFontCount; ++f) {
        FontFace& face = set.faces[f];
        face.height = file.fonts[f].height;
        face.hspace = file.fonts[f].hspace;
        face.vspace = file.fonts[f].vspace;
        face.advance = file.fonts[f].widths;
        for (std::size_t code = 0; code <= kLastDrawnCode; ++code) {
            if (file.fonts[f].widths[code] == 0) {
                continue;
            }
            auto g = formats::decode_glyph(file, f, code, name);
            if (!g) {
                return Unexpected{g.error()};
            }
            for (std::size_t y = 0; y < g->rows.size(); ++y) {
                for (std::size_t x = 0; x < g->rows[y].size(); ++x) {
                    const std::uint8_t v = g->rows[y][x];
                    if (v != 0) {
                        face.glyphs[code].push_back({static_cast<std::int16_t>(x), static_cast<std::int16_t>(y),
                                                     static_cast<std::uint8_t>((v - 1U) & 7U)});
                    }
                }
            }
        }
    }
    OPENMOO2_LOG_TRACE("render", "font set of {}: {} faces decoded", log::untrusted(name), formats::kFontCount);
    return set;
}

FontSet with_composed_umlauts(FontSet fonts, bool german) {
    struct Composed {
        std::uint8_t code;
        std::uint8_t base;
    };
    constexpr std::array<Composed, 6> kCodes{
        {{0xC4, 'A'}, {0xD6, 'O'}, {0xDC, 'U'}, {0xE4, 'a'}, {0xF6, 'o'}, {0xFC, 'u'}}};
    // The German fonts' own letters (docs/re/formats/lbx-text.md "Letters beyond ASCII").
    constexpr std::array<Composed, 7> kGerman{
        {{0xC4, ']'}, {0xD6, '{'}, {0xDC, '$'}, {0xE4, '['}, {0xF6, '}'}, {0xFC, '#'}, {0xDF, '|'}}};
    // Each missing letter is built from its base letter and two dots; a missing sharp s from two s.
    for (FontFace& face : fonts.faces) {
        for (const Composed& c : kGerman) {
            if (german && face.advance[c.code] == 0 && face.glyphs[c.code].empty()) {
                face.glyphs[c.code] = face.glyphs[c.base];
                face.advance[c.code] = face.advance[c.base];
            }
        }
        for (const Composed& c : kCodes) {
            const std::vector<GlyphPixel>& base = face.glyphs[c.base];
            if (face.advance[c.code] != 0 || !face.glyphs[c.code].empty() || base.empty()) {
                continue;
            }
            std::int16_t top = base.front().y;
            std::int16_t left = base.front().x;
            std::int16_t right = base.front().x;
            std::array<std::int32_t, 8> used{};  // pixels per slot: the dots get the main one, not a soft corner's
            for (const GlyphPixel& p : base) {
                top = std::min(top, p.y);
                ++used[p.slot & 7U];
                left = std::min(left, p.x);
                right = std::max(right, p.x);
            }
            const auto slot = static_cast<std::uint8_t>(std::ranges::max_element(used) - used.begin());
            std::vector<GlyphPixel> glyph = base;
            const auto dot_y = static_cast<std::int16_t>(top - 2);
            const auto mid = static_cast<std::int16_t>((left + right) / 2);
            const auto gap = static_cast<std::int16_t>(right - left >= 5 ? 2 : 1);
            glyph.push_back({static_cast<std::int16_t>(mid - gap), dot_y, slot});
            glyph.push_back({static_cast<std::int16_t>(mid + gap), dot_y, slot});
            face.glyphs[c.code] = std::move(glyph);
            face.advance[c.code] = face.advance[c.base];
        }
        if (face.advance[0xDF] == 0 && face.glyphs[0xDF].empty() && !face.glyphs['s'].empty()) {  // "ss"
            const std::int32_t step = face.advance['s'] + face.hspace;
            std::vector<GlyphPixel> pair = face.glyphs['s'];
            for (const GlyphPixel& p : face.glyphs['s']) {
                pair.push_back({static_cast<std::int16_t>(p.x + step), p.y, p.slot});
            }
            face.glyphs[0xDF] = std::move(pair);
            face.advance[0xDF] = static_cast<std::uint8_t>(step + face.advance['s']);
        }
    }
    return fonts;
}

namespace {

constexpr std::array<FontLetter, 7> kGermanLetters{
    {{']', 0xC4}, {'{', 0xD6}, {'$', 0xDC}, {'[', 0xE4}, {'}', 0xF6}, {'#', 0xFC}, {'|', 0xDF}}};
constexpr std::array<FontLetter, 11> kFrenchLetters{{{'#', 0xE9},
                                                     {'$', 0xE2},
                                                     {'&', 0xE0},
                                                     {'<', 0xE7},
                                                     {'=', 0xEA},
                                                     {'>', 0xE8},
                                                     {'[', 0xEF},
                                                     {']', 0xEE},
                                                     {'{', 0xF4},
                                                     {'|', 0xFB},
                                                     {'}', 0xF9}}};
constexpr std::array<FontLetter, 11> kSpanishLetters{{{'#', 0xA1},
                                                      {'$', 0xBF},
                                                      {'<', 0xE1},
                                                      {'=', 0xDA},
                                                      {'>', 0xC1},
                                                      {'[', 0xC9},
                                                      {']', 0xE9},
                                                      {'`', 0xFA},
                                                      {'{', 0xED},
                                                      {'|', 0xF1},
                                                      {'}', 0xF3}}};
constexpr std::array<FontLetter, 6> kItalianLetters{
    {{'#', 0xE9}, {'&', 0xE0}, {'>', 0xE8}, {'{', 0xEC}, {'|', 0xF2}, {'}', 0xF9}}};

// The free codes for the signs that some fonts show as letters. None is a letter of with_composed_umlauts().
constexpr std::array<FontLetter, 12> kOwnSigns{{{'#', 0xA3},
                                                {'$', 0xA4},
                                                {'&', 0xA6},
                                                {'<', 0xBC},
                                                {'=', 0xBD},
                                                {'>', 0xBE},
                                                {'[', 0xDB},
                                                {']', 0xDD},
                                                {'`', 0xE0},
                                                {'{', 0xFB},
                                                {'|', 0xFE},
                                                {'}', 0xFD}}};
std::atomic<bool> own_signs{false};

// One Latin-1 character as UTF-8.
void add_latin1(std::string& out, std::uint8_t c) {
    out += static_cast<char>(0xC0U | (c >> 6U));
    out += static_cast<char>(0x80U | (c & 0x3FU));
}

}  // namespace

std::span<const FontLetter> font_letters(DataLanguage language) noexcept {
    switch (language) {
        case DataLanguage::german:
            return kGermanLetters;
        case DataLanguage::french:
            return kFrenchLetters;
        case DataLanguage::spanish:
            return kSpanishLetters;
        case DataLanguage::italian:
            return kItalianLetters;
        case DataLanguage::english:
        case DataLanguage::automatic:
            break;
    }
    return {};
}

FontSet with_own_signs(FontSet fonts, const FontSet& english) {
    for (std::size_t f = 0; f < fonts.faces.size(); ++f) {
        for (const FontLetter& own : kOwnSigns) {
            const auto from = static_cast<std::uint8_t>(own.sign);
            fonts.faces[f].glyphs[own.latin1] = english.faces[f].glyphs[from];
            fonts.faces[f].advance[own.latin1] = english.faces[f].advance[from];
        }
    }
    return fonts;
}

void use_own_signs(bool on) noexcept {
    own_signs = on;
}

std::string font_text_to_utf8(std::string_view codes, DataLanguage language) {
    const std::span<const FontLetter> letters = font_letters(language);
    std::string out;
    for (std::size_t i = 0; i < codes.size(); ++i) {
        const char c = codes[i];
        const auto b = static_cast<std::uint8_t>(c);
        const auto next = static_cast<std::uint8_t>(i + 1 < codes.size() ? codes[i + 1] : 0);
        if ((b == 0xC2 || b == 0xC3) && (next & 0xC0U) == 0x80) {
            out += c;
            out += codes[++i];
            continue;
        }
        const auto letter = std::ranges::find(letters, c, &FontLetter::sign);
        const auto own = std::ranges::find(kOwnSigns, b, &FontLetter::latin1);
        if (letter != letters.end()) {
            add_latin1(out, letter->latin1);
        } else if (std::ranges::find(kGermanLetters, b, &FontLetter::latin1) != kGermanLetters.end()) {
            add_latin1(out, b);  // composed (with_composed_umlauts)
        } else if (own != kOwnSigns.end()) {
            out += own->sign;
        } else if (b < 0x20 || b == 0x7F) {
            out += ' ';
        } else {
            out += b >= 0x80 ? '?' : c;
        }
    }
    return out;
}

std::string utf8_to_font_text(std::string_view utf8) {
    std::string out;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto b = static_cast<std::uint8_t>(utf8[i]);
        if (b < 0x80) {
            const auto own = own_signs ? std::ranges::find(kOwnSigns, utf8[i], &FontLetter::sign) : kOwnSigns.end();
            out += own != kOwnSigns.end() ? static_cast<char>(own->latin1) : utf8[i];
            ++i;
            continue;
        }
        const std::size_t len = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
        std::uint32_t cp = len == 4 ? (b & 0x07U) : len == 3 ? (b & 0x0FU) : len == 2 ? (b & 0x1FU) : 0xFFFDU;
        for (std::size_t k = 1; k < len && i + k < utf8.size(); ++k) {
            cp = (cp << 6) | (static_cast<std::uint8_t>(utf8[i + k]) & 0x3FU);
        }
        i += len;
        switch (cp) {
            case 0xC4:
                out += static_cast<char>(0xC4);
                break;
            case 0xD6:
                out += static_cast<char>(0xD6);
                break;
            case 0xDC:
                out += static_cast<char>(0xDC);
                break;
            case 0xE4:
                out += static_cast<char>(0xE4);
                break;
            case 0xF6:
                out += static_cast<char>(0xF6);
                break;
            case 0xFC:
                out += static_cast<char>(0xFC);
                break;
            case 0xDF:
                out += static_cast<char>(0xDF);
                break;
            case 0x2013:
            case 0x2014:
                out += '-';
                break;
            case 0x2018:
            case 0x2019:
                out += '\'';
                break;
            case 0x201C:
            case 0x201D:
            case 0x201E:
                out += '"';
                break;
            default:
                out += '?';
                break;
        }
    }
    return out;
}

std::int32_t text_width(const FontSet& fonts, const TextStyle& style, std::span<const std::uint8_t> text) noexcept {
    const FontFace& face = fonts.faces[std::min<std::size_t>(style.font, formats::kFontCount - 1)];
    const std::int32_t hspace = hspace_of(face, style);
    std::int32_t w = 0;
    for (const std::uint8_t c : text) {
        if (c == 0 || c == kEndOfString) {
            break;
        }
        if (c >= kFirstPrintable) {
            w += advance_of(face, style, c) + hspace;
        }
    }
    return w;
}

std::int32_t text_width(const FontSet& fonts, const TextStyle& style, std::string_view text) noexcept {
    return text_width(fonts, style, bytes_of(text));
}

TextStyle squeezed_style(const FontSet& fonts, TextStyle style, std::string_view text, std::int32_t width) noexcept {
    // Narrow the blank first, then the letter spacing, then take the next smaller font.
    style.font = std::min<std::size_t>(style.font, formats::kFontCount - 1);
    while (text_width(fonts, style, text) > width) {
        const FontFace& face = fonts.faces[style.font];
        const std::int32_t blank = style.space_width.value_or(face.advance[kFirstPrintable]);
        const std::int32_t hspace = hspace_of(face, style);
        if (blank > kSmallestBlank[style.font]) {
            style.space_width = blank - 1;
        } else if (hspace > 1) {
            style.hspace = hspace - 1;
        } else if (style.font > 0) {
            --style.font;
            style.space_width.reset();
            style.hspace.reset();
        } else {
            break;
        }
    }
    return style;
}

void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at,
               std::span<const std::uint8_t> text, const ClipRect* clip) noexcept {
    const FontFace& face = fonts.faces[std::min<std::size_t>(style.font, formats::kFontCount - 1)];
    // The outline passes first, the letters on top.
    for (const auto& [dx, dy] : formats::style_passes(style.outline_style)) {
        draw_pass(fb, face, style, {at.x + dx, at.y + dy}, text, clip, [&](std::uint8_t slot) noexcept {
            return slot == 0 ? style.outline_slot0.value_or(style.outline_colour) : style.outline_colour;
        });
    }
    draw_pass(fb, face, style, at, text, clip, [&](std::uint8_t slot) noexcept { return style.colours[slot]; });
}

void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at, std::string_view text,
               const ClipRect* clip) noexcept {
    draw_text(fb, fonts, style, at, bytes_of(text), clip);
}

void draw_squeezed_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at, std::string_view text,
                        std::int32_t width) noexcept {
    const TextStyle fitted = squeezed_style(fonts, style, text, width);
    const std::size_t meant = std::min<std::size_t>(style.font, formats::kFontCount - 1);
    const std::int32_t down = (fonts.faces[meant].height - fonts.faces[fitted.font].height) / 2;
    draw_text(fb, fonts, fitted, {at.x, at.y + down}, text, nullptr);
}

}  // namespace openmoo2::render
