// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's own 3x5 font, so lists and messages need no game data.
#include "openmoo2/viewer/mini_font.hpp"

#include <array>

namespace openmoo2::viewer {
namespace {

struct GlyphDef {
    char ch;
    std::array<const char*, 5> rows;
};

// 'X' = pixel set, '.' = clear.
constexpr GlyphDef kGlyphs[] = {
    {'A', {".X.", "X.X", "XXX", "X.X", "X.X"}},  {'B', {"XX.", "X.X", "XX.", "X.X", "XX."}},
    {'C', {".XX", "X..", "X..", "X..", ".XX"}},  {'D', {"XX.", "X.X", "X.X", "X.X", "XX."}},
    {'E', {"XXX", "X..", "XX.", "X..", "XXX"}},  {'F', {"XXX", "X..", "XX.", "X..", "X.."}},
    {'G', {".XX", "X..", "X.X", "X.X", ".XX"}},  {'H', {"X.X", "X.X", "XXX", "X.X", "X.X"}},
    {'I', {"XXX", ".X.", ".X.", ".X.", "XXX"}},  {'J', {"..X", "..X", "..X", "X.X", ".X."}},
    {'K', {"X.X", "X.X", "XX.", "X.X", "X.X"}},  {'L', {"X..", "X..", "X..", "X..", "XXX"}},
    {'M', {"X.X", "XXX", "XXX", "X.X", "X.X"}},  {'N', {"XX.", "X.X", "X.X", "X.X", "X.X"}},
    {'O', {".X.", "X.X", "X.X", "X.X", ".X."}},  {'P', {"XX.", "X.X", "XX.", "X..", "X.."}},
    {'Q', {".X.", "X.X", "X.X", "XXX", ".XX"}},  {'R', {"XX.", "X.X", "XX.", "X.X", "X.X"}},
    {'S', {".XX", "X..", ".X.", "..X", "XX."}},  {'T', {"XXX", ".X.", ".X.", ".X.", ".X."}},
    {'U', {"X.X", "X.X", "X.X", "X.X", "XXX"}},  {'V', {"X.X", "X.X", "X.X", "X.X", ".X."}},
    {'W', {"X.X", "X.X", "XXX", "XXX", "X.X"}},  {'X', {"X.X", "X.X", ".X.", "X.X", "X.X"}},
    {'Y', {"X.X", "X.X", ".X.", ".X.", ".X."}},  {'Z', {"XXX", "..X", ".X.", "X..", "XXX"}},
    {'0', {"XXX", "X.X", "X.X", "X.X", "XXX"}},  {'1', {".X.", "XX.", ".X.", ".X.", "XXX"}},
    {'2', {"XX.", "..X", ".X.", "X..", "XXX"}},  {'3', {"XX.", "..X", ".X.", "..X", "XX."}},
    {'4', {"X.X", "X.X", "XXX", "..X", "..X"}},  {'5', {"XXX", "X..", "XX.", "..X", "XX."}},
    {'6', {".XX", "X..", "XXX", "X.X", "XXX"}},  {'7', {"XXX", "..X", ".X.", ".X.", ".X."}},
    {'8', {"XXX", "X.X", "XXX", "X.X", "XXX"}},  {'9', {"XXX", "X.X", "XXX", "..X", "XX."}},
    {' ', {"...", "...", "...", "...", "..."}},  {'.', {"...", "...", "...", "...", ".X."}},
    {',', {"...", "...", "...", ".X.", "X.."}},  {':', {"...", ".X.", "...", ".X.", "..."}},
    {';', {"...", ".X.", "...", ".X.", "X.."}},  {'-', {"...", "...", "XXX", "...", "..."}},
    {'_', {"...", "...", "...", "...", "XXX"}},  {'/', {"..X", "..X", ".X.", "X..", "X.."}},
    {'\\', {"X..", "X..", ".X.", "..X", "..X"}}, {'(', {".X.", "X..", "X..", "X..", ".X."}},
    {')', {".X.", "..X", "..X", "..X", ".X."}},  {'[', {"XX.", "X..", "X..", "X..", "XX."}},
    {']', {".XX", "..X", "..X", "..X", ".XX"}},  {'+', {"...", ".X.", "XXX", ".X.", "..."}},
    {'=', {"...", "XXX", "...", "XXX", "..."}},  {'*', {"...", "X.X", ".X.", "X.X", "..."}},
    {'\'', {".X.", ".X.", "...", "...", "..."}}, {'"', {"X.X", "X.X", "...", "...", "..."}},
    {'<', {"..X", ".X.", "X..", ".X.", "..X"}},  {'>', {"X..", ".X.", "..X", ".X.", "X.."}},
    {'%', {"X.X", "..X", ".X.", "X..", "X.X"}},  {'#', {"X.X", "XXX", "X.X", "XXX", "X.X"}},
    {'!', {".X.", ".X.", ".X.", "...", ".X."}},  {'?', {"XX.", "..X", ".X.", "...", ".X."}},
    {'@', {".X.", "X.X", "XXX", "X..", ".XX"}},  {'|', {".X.", ".X.", ".X.", ".X.", ".X."}},
    {'^', {".X.", "X.X", "...", "...", "..."}},  {'~', {"...", ".XX", "XX.", "...", "..."}},
    {'$', {".XX", "XX.", ".X.", ".XX", "XX."}},  {'&', {".X.", "X.X", ".X.", "X.X", ".XX"}},
    {'{', {".XX", ".X.", "XX.", ".X.", ".XX"}},  {'}', {"XX.", ".X.", ".XX", ".X.", "XX."}},
    {'`', {"X..", ".X.", "...", "...", "..."}},
};
constexpr std::array<const char*, 5> kUnknown = {"XXX", "X.X", "X.X", "X.X", "XXX"};

// Lower case shows as upper case; unknown characters as a box.
const std::array<const char*, 5>& glyph_for(char c) noexcept {
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    for (const GlyphDef& g : kGlyphs) {
        if (g.ch == c) {
            return g.rows;
        }
    }
    return kUnknown;
}

}  // namespace

std::int32_t text_width(std::string_view text, std::int32_t scale) noexcept {
    if (text.empty()) {
        return 0;
    }
    return (static_cast<std::int32_t>(text.size()) * (kGlyphW + 1) - 1) * scale;
}

std::int32_t draw_text(render::Framebuffer8& canvas, std::int32_t x, std::int32_t y, std::string_view text,
                       std::uint8_t colour, std::int32_t scale) {
    for (const char c : text) {
        const auto& rows = glyph_for(c);
        for (std::int32_t gy = 0; gy < kGlyphH; ++gy) {
            for (std::int32_t gx = 0; gx < kGlyphW; ++gx) {
                if (rows[static_cast<std::size_t>(gy)][gx] == 'X') {
                    canvas.fill_rect({x + gx * scale, y + gy * scale, scale, scale}, colour);
                }
            }
        }
        x += (kGlyphW + 1) * scale;
    }
    return x;
}

}  // namespace openmoo2::viewer
