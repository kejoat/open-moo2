// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/render/text.hpp"

#include <algorithm>

namespace openmoo2::render {
namespace {

constexpr std::uint8_t kEndOfString = 21;
constexpr std::uint8_t kFirstPrintable = 32;
constexpr std::size_t kLastDrawnCode = 254;

std::span<const std::uint8_t> bytes_of(std::string_view s) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(s.data()),
            s.size()};  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

std::int32_t hspace_of(const FontFace& face, const TextStyle& style) noexcept {
    return style.hspace.value_or(face.hspace);
}

// Draws every glyph once; `colour_of_slot` maps a pixel's slot to the palette index, `shift` moves the whole text.
template <typename ColourFn>
void draw_pass(Framebuffer8& fb, const FontFace& face, std::int32_t hspace, bool zero_width_no_advance, Point origin,
               std::span<const std::uint8_t> text, const ClipRect* clip, ColourFn colour_of_slot) noexcept {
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
        if (!(zero_width_no_advance && face.advance[c] == 0)) {
            pen += face.advance[c] + hspace;
        }
    }
}

}  // namespace

Expected<FontSet, formats::GfxError> make_font_set(const formats::FontFile& file, std::string_view name) {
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
    return set;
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
            w += face.advance[c] + hspace;
        }
    }
    return w;
}

std::int32_t text_width(const FontSet& fonts, const TextStyle& style, std::string_view text) noexcept {
    return text_width(fonts, style, bytes_of(text));
}

void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at,
               std::span<const std::uint8_t> text, const ClipRect* clip) noexcept {
    const FontFace& face = fonts.faces[std::min<std::size_t>(style.font, formats::kFontCount - 1)];
    const std::int32_t hspace = hspace_of(face, style);
    for (const auto& [dx, dy] : formats::style_passes(style.outline_style)) {
        draw_pass(fb, face, hspace, style.zero_width_no_advance, {at.x + dx, at.y + dy}, text, clip,
                  [&](std::uint8_t slot) noexcept {
                      return slot == 0 ? style.outline_slot0.value_or(style.outline_colour) : style.outline_colour;
                  });
    }
    draw_pass(fb, face, hspace, style.zero_width_no_advance, at, text, clip,
              [&](std::uint8_t slot) noexcept { return style.colours[slot]; });
}

void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at, std::string_view text,
               const ClipRect* clip) noexcept {
    draw_text(fb, fonts, style, at, bytes_of(text), clip);
}

}  // namespace openmoo2::render
