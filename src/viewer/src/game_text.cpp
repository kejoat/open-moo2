// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Texts drawn with the game's own font of their language, control codes as small tokens.
#include "openmoo2/viewer/game_text.hpp"

#include <algorithm>
#include <format>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "openmoo2/viewer/text_tokens.hpp"

namespace openmoo2::viewer {
namespace {

constexpr std::size_t kTextFont = 1;  // one of the six fonts of the file (a small, plain one)
constexpr std::int32_t kCodeScale = 2;
constexpr std::int32_t kCodeAdvance = 4 * kCodeScale;

// Prefix test, and the language letters the font files are named with.
bool starts_with(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(0, p.size()) == p;
}

char letter_of(char c) noexcept {
    switch (c) {
        case 'G':
        case 'F':
        case 'I':
        case 'S':
            return c;
        default:
            return 0;
    }
}

}  // namespace

std::string mark_codes(std::string_view text) {
    std::string out;
    for (const formats::TextToken& t : formats::tokenize(text)) {
        if (t.kind == formats::TokenKind::literal) {
            out += t.text;
            continue;
        }
        const char one = static_cast<char>(t.code);
        out += kCodeOpen;
        out += render_tokens(std::string_view(&one, 1));
        out += kCodeClose;
    }
    return out;
}

// The language of a text archive from its name; 0 for English or unknown.
char text_language(std::string_view stem) noexcept {
    if (starts_with(stem, "ESTR")) {  // ESTRGERM ESTRFREN ESTRITAL ESTRSPAN (ESTRPOLI: no font; ESTRINGS: English)
        const std::string_view rest = stem.substr(4);
        return rest == "GERM" || rest == "FREN" || rest == "ITAL" || rest == "SPAN" ? rest[0] : char{0};
    }
    if (stem.size() == 8 && stem[0] == 'H' && stem.substr(2) == "STRNGS") {  // H?STRNGS
        return letter_of(stem[1]);
    }
    if (starts_with(stem, "DIPLOMS") && stem.size() == 8) {
        return letter_of(stem[7]);
    }
    if (starts_with(stem, "EVENTMS") && stem.size() == 8) {
        return letter_of(stem[7]);
    }
    if (starts_with(stem, "HERODAT") && stem.size() == 8) {
        return letter_of(stem[7]);
    }
    for (std::string_view p : {"GER", "FRE", "ITA", "SPA"}) {  // GER_HELP, GERTECD, ...
        if (starts_with(stem, p) && (stem.substr(3) == "_HELP" || stem.substr(3) == "TECD")) {
            return p[0];
        }
    }
    if (starts_with(stem, "RSTRING") &&
        stem.size() == 8) {  // language number: 1 German, 2 French, 3 Spanish, 4 Italian
        switch (stem[7]) {
            case '1':
                return 'G';
            case '2':
                return 'F';
            case '3':
                return 'S';
            case '4':
                return 'I';
            default:
                return 0;
        }
    }
    return 0;
}

TextStyle TextStyle::mini() {
    return {};
}

// The language's font file if the data has it, else the English one, else the viewer's small font.
TextStyle TextStyle::open(Catalog& catalog, std::string_view stem) {
    TextStyle s;
    std::vector<std::string> names;
    if (const char l = text_language(stem); l != 0) {
        names.push_back(std::format("FONTS{}.LBX", l));
    }
    names.emplace_back("FONTS.LBX");
    for (const std::string& name : names) {
        auto ff = catalog.fonts(name);
        if (!ff || ff->fonts[kTextFont].height <= 0) {
            continue;
        }
        const formats::Font& f = ff->fonts[kTextFont];
        for (std::size_t c = 0; c < 256; ++c) {
            if (f.widths[c] == 0) {
                continue;
            }
            if (auto g = formats::decode_glyph(*ff, kTextFont, c, name)) {
                s.glyphs_[c] = std::move(*g);
            }
        }
        s.row_height_ = std::max<std::int32_t>(f.height + f.vspace, kCodeScale * kGlyphH) + 2;
        s.source_ = std::format("{} font {}", name, kTextFont);
        s.file_ = std::move(*ff);
        break;
    }
    OPENMOO2_LOG_DEBUG("viewer", "text font for {}: {}", log::untrusted(stem),
                       s.file_ ? s.source_ : std::string{"the viewer's own"});
    return s;
}

std::int32_t TextStyle::advance(std::uint8_t code) const noexcept {
    const formats::Font& f = file_->fonts[kTextFont];
    return f.widths[code] == 0 ? 0 : f.widths[code] + f.hspace;
}

std::size_t TextStyle::width(std::string_view line) const {
    std::int32_t w = 0;
    bool in_code = false;
    for (const char ch : line) {
        if (ch == kCodeOpen || ch == kCodeClose) {
            in_code = ch == kCodeOpen;
            continue;
        }
        if (in_code || !file_) {
            w += kCodeAdvance;
        } else {
            w += advance(static_cast<std::uint8_t>(ch));
        }
    }
    return static_cast<std::size_t>(w);
}

void TextStyle::draw(render::Framebuffer8& canvas, std::int32_t x, std::int32_t y, std::string_view line,
                     std::uint8_t text_colour, std::uint8_t code_colour) const {
    bool in_code = false;
    for (const char ch : line) {
        if (ch == kCodeOpen || ch == kCodeClose) {
            in_code = ch == kCodeOpen;
            continue;
        }
        if (in_code || !file_) {
            const char one[2] = {ch, 0};
            draw_text(canvas, x, y + 1, std::string_view(one, 1), in_code ? code_colour : text_colour, kCodeScale);
            x += kCodeAdvance;
            continue;
        }
        const auto code = static_cast<std::uint8_t>(ch);
        const formats::Glyph& g = glyphs_[code];
        for (std::size_t r = 0; r < g.rows.size(); ++r) {
            for (std::size_t c = 0; c < g.rows[r].size(); ++c) {
                if (g.rows[r][c] != 0) {
                    canvas.put({x + static_cast<std::int32_t>(c), y + static_cast<std::int32_t>(r)}, text_colour);
                }
            }
        }
        x += advance(code);
    }
}

}  // namespace openmoo2::viewer
