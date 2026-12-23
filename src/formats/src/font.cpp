// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's bitmap fonts: the font file, glyph decoding, text rendering and the outline styles.
#include "openmoo2/formats/font.hpp"

#include <algorithm>
#include <format>

#include "gfx_internal.hpp"

namespace openmoo2::formats {
namespace {

using detail::make_gfx_error;
using detail::Span;

// Layout of a font entry: blend table, then per-font tables at these offsets behind it.
constexpr std::size_t kBlendBytes = 64;
constexpr std::size_t kHeightTable = 1324;
constexpr std::size_t kHspaceTable = 1340;
constexpr std::size_t kVspaceTable = 1356;
constexpr std::size_t kWidthTable = 1372;
constexpr std::size_t kOffsetTable = 2908;

// Pixel offsets the outline styles repeat the text at.
const std::vector<std::pair<int, int>> kLowerRight{{1, 1}, {0, 1}, {1, 0}};
const std::vector<std::pair<int, int>> kUpperLeft{{-1, 0}, {-1, -1}, {0, -1}};
const std::vector<std::pair<int, int>> kThick{{2, 2}, {1, 2}, {2, 1}};

void append(std::vector<std::pair<int, int>>& to, const std::vector<std::pair<int, int>>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

}  // namespace

Expected<FontFile, GfxError> parse_font_file(Span e, std::string_view name) {
    if (e.size() < kFontGlyphStart) {
        return Unexpected{
            make_gfx_error(GfxErrorCode::bad_font, name, 0,
                           std::format("font entry has {} bytes, needs at least {}", e.size(), kFontGlyphStart))};
    }
    FontFile ff;
    for (std::size_t i = 0; i < kFontBlendCount; ++i) {
        ff.blends[i] = {e[4 * i], e[4 * i + 1], e[4 * i + 2], e[4 * i + 3]};
    }
    const Span h = e.subspan(kBlendBytes);
    for (std::size_t f = 0; f < kFontCount; ++f) {
        Font& font = ff.fonts[f];
        font.height = detail::s16_at(h, kHeightTable + 2 * f);
        font.hspace = detail::s16_at(h, kHspaceTable + 2 * f);
        font.vspace = detail::s16_at(h, kVspaceTable + 2 * f);
        if (font.height < 0 || font.height > static_cast<int>(kMaxFontHeight)) {
            return Unexpected{
                make_gfx_error(GfxErrorCode::bad_font, name, kBlendBytes + kHeightTable + 2 * f,
                               std::format("font {} has height {}, expected 0..{}", f, font.height, kMaxFontHeight))};
        }
        for (std::size_t c = 0; c < 256; ++c) {
            font.widths[c] = h[kWidthTable + 256 * f + c];
            font.offsets[c] = detail::u32_at(h, kOffsetTable + 1024 * f + 4 * c);
        }
    }
    ff.glyph_data.assign(e.begin() + static_cast<std::ptrdiff_t>(kFontGlyphStart), e.end());
    OPENMOO2_LOG_TRACE("formats", "{}: font file, {} fonts, {} bytes of glyph data", log::untrusted(name), kFontCount,
                       ff.glyph_data.size());
    return ff;
}

Expected<Glyph, GfxError> decode_glyph(const FontFile& ff, std::size_t font, std::size_t code, std::string_view name) {
    if (font >= kFontCount || code >= 256) {
        return Unexpected{make_gfx_error(
            GfxErrorCode::bad_index, name, 0,
            std::format("font {} character {} out of range (fonts 0..{}, codes 0..255)", font, code, kFontCount - 1))};
    }
    const Font& fo = ff.fonts[font];
    Glyph g;
    g.advance = fo.widths[code];
    g.rows.assign(static_cast<std::size_t>(fo.height), std::vector<std::uint8_t>(g.advance, 0));
    if (g.advance == 0) {
        return g;
    }
    // Rows of runs: 0x80 ends a row, a byte above it skips pixels, else it is one pixel.
    std::size_t p = fo.offsets[code];
    const auto& data = ff.glyph_data;
    for (std::size_t y = 0; y < g.rows.size(); ++y) {
        std::size_t x = 0;
        auto& row = g.rows[y];
        for (;;) {
            if (p >= data.size()) {
                return Unexpected{
                    make_gfx_error(GfxErrorCode::glyph_truncated, name, kFontGlyphStart + data.size(),
                                   std::format("font {} char {}: glyph data ends in row {}", font, code, y))};
            }
            const std::uint8_t b = data[p++];
            if (b == 0x80) {
                break;
            }
            if (b > 0x80) {
                x += b & 0x7FU;
                continue;
            }
            if (b != 0) {
                // The game draws past the advance width (no clipping); keep the pixel.
                if (x >= row.size()) {
                    row.resize(x + 1, 0);
                }
                row[x] = b;
            }
            ++x;
        }
    }
    return g;
}

Expected<RenderedText, GfxError> render_text(const FontFile& ff, std::size_t font, std::span<const std::uint8_t> text,
                                             const std::array<std::uint8_t, kFontColourSlots>& colours,
                                             std::string_view name) {
    if (font >= kFontCount) {
        return Unexpected{make_gfx_error(GfxErrorCode::bad_index, name, 0,
                                         std::format("font {} out of range (0..{})", font, kFontCount - 1))};
    }
    const Font& fo = ff.fonts[font];
    RenderedText out;
    out.height = static_cast<std::uint32_t>(fo.height);
    std::int64_t x = 0;
    for (const std::uint8_t c : text) {
        auto g = decode_glyph(ff, font, c, name);
        if (!g) {
            return Unexpected{g.error()};
        }
        for (std::size_t y = 0; y < g->rows.size(); ++y) {
            for (std::size_t dx = 0; dx < g->rows[y].size(); ++dx) {
                const std::uint8_t v = g->rows[y][dx];
                if (v != 0) {
                    out.pixels.push_back({static_cast<std::int32_t>(x + static_cast<std::int64_t>(dx)),
                                          static_cast<std::int32_t>(y), colours[(v - 1U) & 7U]});
                }
            }
        }
        x += fo.widths[c] + fo.hspace;
    }
    out.advance = static_cast<std::uint32_t>(std::max<std::int64_t>(x, 0));
    return out;
}

std::vector<std::pair<int, int>> style_passes(unsigned style) {
    std::vector<std::pair<int, int>> v;
    switch (style) {
        case 1:
            append(v, kLowerRight);
            break;
        case 2:
            append(v, kUpperLeft);
            break;
        case 3:
            append(v, kLowerRight);
            append(v, kThick);
            break;
        case 4:
            append(v, kLowerRight);
            append(v, kUpperLeft);
            v.insert(v.end(), {{1, -1}, {-1, 1}});
            break;
        case 5:
            append(v, kLowerRight);
            append(v, kUpperLeft);
            append(v, kThick);
            v.insert(v.end(), {{1, -1}, {-1, 1}, {2, 0}, {0, 2}});
            break;
        default:
            break;
    }
    return v;
}

Expected<RenderedText, GfxError> render_styled(const FontFile& ff, std::size_t font, std::span<const std::uint8_t> text,
                                               const std::array<std::uint8_t, kFontColourSlots>& colours,
                                               unsigned style, std::uint8_t outline, std::string_view name) {
    std::array<std::uint8_t, kFontColourSlots> outline_colours{};
    outline_colours.fill(outline);
    auto outline_text = render_text(ff, font, text, outline_colours, name);
    if (!outline_text) {
        return Unexpected{outline_text.error()};
    }
    RenderedText out;
    out.height = outline_text->height;
    out.advance = outline_text->advance;
    for (const auto& [dx, dy] : style_passes(style)) {
        for (const TextPixel& p : outline_text->pixels) {
            out.pixels.push_back({p.x + dx, p.y + dy, p.colour});
        }
    }
    auto plain = render_text(ff, font, text, colours, name);
    if (!plain) {
        return Unexpected{plain.error()};
    }
    out.pixels.insert(out.pixels.end(), plain->pixels.begin(), plain->pixels.end());
    return out;
}

}  // namespace openmoo2::formats
