// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text in the game's own fonts: font sets, the text codes of the two languages, width and drawing.
#include "openmoo2/render/text.hpp"

#include <algorithm>
#include <atomic>

#include "openmoo2/core/font_letters.hpp"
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

// The free codes for the signs that some fonts show as letters. None is a letter of any language's fonts, so a name may
// hold both (turned_name), and none looks like the second byte of a UTF-8 character to a text field.
constexpr std::array<FontLetter, 12> kOwnSigns{{{'#', 0xCA},
                                                {'$', 0xCB},
                                                {'&', 0xCC},
                                                {'<', 0xCD},
                                                {'=', 0xCE},
                                                {'>', 0xCF},
                                                {'[', 0xD0},
                                                {']', 0xD1},
                                                {'`', 0xD2},
                                                {'{', 0xD3},
                                                {'|', 0xD4},
                                                {'}', 0xD5}}};
// The codes of ten of them until 2026-12-29: a game of before may have one in a name. Those of ` and { are letters.
constexpr std::array<FontLetter, 10> kOlderSigns{{{'#', 0xA3},
                                                  {'$', 0xA4},
                                                  {'&', 0xA6},
                                                  {'<', 0xBC},
                                                  {'=', 0xBD},
                                                  {'>', 0xBE},
                                                  {'[', 0xDB},
                                                  {']', 0xDD},
                                                  {'|', 0xFE},
                                                  {'}', 0xFD}}};
// The two signs of the Spanish fonts below 0xC0 get such a code, too, in a name for other data. `sign` = what is drawn.
struct LowSign {
    char sign;
    std::uint8_t latin1;
    std::uint8_t code;
};
constexpr std::array<LowSign, 2> kLowSigns{{{'!', 0xA1, 0xD7}, {'?', 0xBF, 0xD8}}};
std::atomic<bool> own_signs{false};
std::atomic<DataLanguage> data_letters{DataLanguage::english};

// The letters of Latin-1 from 0xC0 on without their accents; "?" where there is none to take.
constexpr std::string_view kPlainLetters = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
static_assert(kPlainLetters.size() == 64);

// A character the fonts have no code of their own for: the open data's sign, the plain letter, or '?'.
std::string_view other_sign(char32_t code) noexcept {
    const std::span<const FontLetter> letters = font_letters(data_letters);
    const auto found = std::ranges::find_if(letters, [code](const FontLetter& l) { return l.latin1 == code; });
    if (found != letters.end()) {
        return {&found->sign, 1};
    }
    if (code >= 0xC0 && code <= 0xFF && code != 0xD7 && code != 0xF7) {
        return kPlainLetters.substr(code - 0xC0, 1);
    }
    return "?";
}

// The Latin-1 letter that this code of a name means with every data: one that some language's fonts have; else 0.
std::uint8_t letter_of_code(std::uint8_t code) noexcept {
    if (const auto low = std::ranges::find(kLowSigns, code, &LowSign::code); low != kLowSigns.end()) {
        return low->latin1;
    }
    constexpr std::array kAll{std::span<const FontLetter>{kGermanLetters}, std::span<const FontLetter>{kFrenchLetters},
                              std::span<const FontLetter>{kSpanishLetters},
                              std::span<const FontLetter>{kItalianLetters}};
    const bool letter = code >= 0xC0 && std::ranges::any_of(kAll, [code](std::span<const FontLetter> letters) {
                            return std::ranges::find(letters, code, &FontLetter::latin1) != letters.end();
                        });
    return letter ? code : std::uint8_t{0};
}

// The sign that stands on this free code, else 0.
char own_sign_of(std::uint8_t code) noexcept {
    for (const std::span<const FontLetter> signs :
         {std::span<const FontLetter>{kOwnSigns}, std::span<const FontLetter>{kOlderSigns}}) {
        if (const auto own = std::ranges::find(signs, code, &FontLetter::latin1); own != signs.end()) {
            return own->sign;
        }
    }
    return '\0';
}

// What the fonts draw for a letter they do not have: the one without its accent.
char plain_letter(std::uint8_t latin1) noexcept {
    const auto low = std::ranges::find(kLowSigns, latin1, &LowSign::latin1);
    return low != kLowSigns.end() ? low->sign : latin1 >= 0xC0 ? kPlainLetters[latin1 - 0xC0U] : '?';
}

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

FontSet with_own_signs(FontSet fonts, const FontSet& english, bool only_free) {
    for (std::size_t f = 0; f < fonts.faces.size(); ++f) {
        FontFace& face = fonts.faces[f];
        const auto take = [&](std::span<const FontLetter> signs) {
            for (const FontLetter& own : signs) {
                if (only_free && (face.advance[own.latin1] != 0 || !face.glyphs[own.latin1].empty())) {
                    continue;
                }
                const auto from = static_cast<std::uint8_t>(own.sign);
                face.glyphs[own.latin1] = english.faces[f].glyphs[from];
                face.advance[own.latin1] = english.faces[f].advance[from];
            }
        };
        take(kOwnSigns);
        if (!only_free) {
            take(kOlderSigns);
        }
    }
    return fonts;
}

FontSet with_plain_letters(FontSet fonts) {
    for (FontFace& face : fonts.faces) {
        for (unsigned code = 0xC0; code <= 0xFF; ++code) {
            const std::uint8_t letter = letter_of_code(static_cast<std::uint8_t>(code));
            if (letter != 0 && face.advance[code] == 0 && face.glyphs[code].empty()) {
                const auto plain = static_cast<std::uint8_t>(plain_letter(letter));
                face.glyphs[code] = face.glyphs[plain];
                face.advance[code] = face.advance[plain];
            }
        }
    }
    return fonts;
}

FontSet with_free_letter_codes(FontSet fonts) {
    for (FontFace& face : fonts.faces) {
        for (unsigned code = 0x80; code <= 0xFF; ++code) {
            if (letter_of_code(static_cast<std::uint8_t>(code)) != 0) {
                face.glyphs[code].clear();
                face.advance[code] = 0;
            }
        }
    }
    return fonts;
}

FontSet with_whole_letters(FontSet fonts, DataLanguage language) {
    constexpr std::uint8_t kSmallE = 0xE9, kSmallO = 0xF3;
    for (std::size_t f = 0; f < fonts.faces.size(); ++f) {
        FontFace& face = fonts.faces[f];
        const auto same = [&face](std::uint8_t a, std::uint8_t b) {
            return std::ranges::equal(face.glyphs[a], face.glyphs[b], [](const GlyphPixel& p, const GlyphPixel& q) {
                return p.x == q.x && p.y == q.y && p.slot == q.slot;
            });
        };
        for (const FontLetter& own : font_letters(language)) {
            const auto code = static_cast<std::uint8_t>(own.sign);
            const auto plain = static_cast<std::uint8_t>(plain_letter(own.latin1));
            const bool unreadable = f == 0 && language == DataLanguage::spanish && own.latin1 == kSmallE;
            if (face.glyphs[plain].empty() ||
                !(face.glyphs[code].empty() || unreadable || (plain == 'E' && same(code, 'O')))) {
                continue;
            }
            std::vector<GlyphPixel> glyph = face.glyphs[plain];
            std::int16_t top = glyph.front().y;
            std::int16_t right = glyph.front().x;
            std::array<std::int32_t, 8> used{};  // the accent has the letter's main colour
            for (const GlyphPixel& p : glyph) {
                top = std::min(top, p.y);
                right = std::max(right, p.x);
                ++used[p.slot & 7U];
            }
            if ((own.latin1 == kSmallE || own.latin1 == kSmallO) && top > 0) {
                const auto slot = static_cast<std::uint8_t>(std::ranges::max_element(used) - used.begin());
                glyph.push_back({right, static_cast<std::int16_t>(top - 1), slot});
            }
            face.glyphs[code] = std::move(glyph);
            face.advance[code] = face.advance[plain];
        }
    }
    return fonts;
}

std::string turned_name(std::string_view codes, DataLanguage from, DataLanguage to) {
    std::string out{codes};
    if (from == to) {
        return out;
    }
    const std::span<const FontLetter> had = font_letters(from), has = font_letters(to);
    for (char& c : out) {
        // The letter or sign that the code showed.
        auto meant = static_cast<std::uint8_t>(c);
        if (const auto letter = std::ranges::find(had, c, &FontLetter::sign); letter != had.end()) {
            meant = letter->latin1;
        } else if (const char own = own_sign_of(meant); own != '\0') {
            meant = static_cast<std::uint8_t>(own);
        } else if (const std::uint8_t kept = letter_of_code(meant); kept != 0) {
            meant = kept;
        }
        // The code that shows it now.
        const auto sign = std::ranges::find(has, meant, &FontLetter::latin1);
        const auto low = std::ranges::find(kLowSigns, meant, &LowSign::latin1);
        const auto own = std::ranges::find(kOwnSigns, static_cast<char>(meant), &FontLetter::sign);
        const bool taken = std::ranges::find(has, static_cast<char>(meant), &FontLetter::sign) != has.end() ||
                           (to == DataLanguage::spanish && meant == '&');  // drawn as an i there
        c = sign != has.end()                 ? sign->sign
            : low != kLowSigns.end()          ? static_cast<char>(low->code)
            : taken && own != kOwnSigns.end() ? static_cast<char>(own->latin1)
                                              : static_cast<char>(meant);
    }
    return out;
}

std::string name_for_original(std::string_view codes, DataLanguage language) {
    std::string out{codes};
    const std::span<const FontLetter> letters = font_letters(language);
    for (char& c : out) {
        const auto code = static_cast<std::uint8_t>(c);
        if (code <= 0x7E) {
            continue;
        }
        const std::uint8_t letter = letter_of_code(code);
        const auto sign = std::ranges::find(letters, letter, &FontLetter::latin1);
        const char own = own_sign_of(code);
        c = own != '\0' ? own : sign != letters.end() ? sign->sign : plain_letter(letter != 0 ? letter : code);
    }
    return out;
}

void use_data_letters(DataLanguage language) noexcept {
    data_letters = language;
}

std::string without_own_codes(std::string text) {
    std::erase_if(text, [](char c) { return own_sign_of(static_cast<std::uint8_t>(c)) != '\0'; });
    return text;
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
        if (c == '\b') {
            continue;  // where a long German word may be parted: a blank would tear it in two (#2643)
        }
        const auto letter = std::ranges::find(letters, c, &FontLetter::sign);
        const char own = own_sign_of(b);
        if (letter != letters.end()) {
            add_latin1(out, letter->latin1);
        } else if (const std::uint8_t kept = letter_of_code(b); kept != 0) {
            add_latin1(out, kept);  // composed (with_composed_umlauts), or of other data (turned_name)
        } else if (own != '\0') {
            out += own;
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
    while (!utf8.empty()) {
        const std::size_t length = utf8_sign(utf8);
        const auto own = own_signs ? std::ranges::find(kOwnSigns, utf8.front(), &FontLetter::sign) : kOwnSigns.end();
        if (own != kOwnSigns.end()) {
            out += static_cast<char>(own->latin1);
        } else {
            const char32_t code = code_point(utf8, length);
            const std::optional<std::string_view> sign = font_sign(code);
            out += sign ? *sign : other_sign(code);
        }
        utf8.remove_prefix(length);
    }
    return out;
}

std::string font_text_with(std::string_view utf8, std::span<const std::string> values) {
    constexpr std::string_view kPlace = "{}";
    std::string out;
    for (const std::string& value : values) {
        const std::size_t at = utf8.find(kPlace);
        if (at == std::string_view::npos) {
            break;
        }
        out += utf8_to_font_text(utf8.substr(0, at)) + value;
        utf8.remove_prefix(at + kPlace.size());
    }
    return out + utf8_to_font_text(utf8);
}

std::string font_text_with(std::string_view utf8, std::initializer_list<std::string> values) {
    return font_text_with(utf8, std::span<const std::string>{values.begin(), values.size()});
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
                        std::int32_t width, const ClipRect* clip) noexcept {
    const TextStyle fitted = squeezed_style(fonts, style, text, width);
    const std::size_t meant = std::min<std::size_t>(style.font, formats::kFontCount - 1);
    const std::int32_t down = (fonts.faces[meant].height - fonts.faces[fitted.font].height) / 2;
    draw_text(fb, fonts, fitted, {at.x, at.y + down}, text, clip);
}

}  // namespace openmoo2::render
