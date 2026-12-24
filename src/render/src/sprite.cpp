// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sprites made from the game's pictures, and drawing them as the original's blitters do.
#include "openmoo2/render/sprite.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::render {
namespace {

// Where the pixels go: the frame buffer, and for a translucent sprite the blend table that turns the values 0xF0..0xFF
// into the colour that replaces the pixel underneath (null: they stay plain indices).
struct Target {
    Framebuffer8& fb;
    const BlendTable* blend;
};

// One pixel, blended with what is underneath when the sprite is translucent.
void put_if_inside(const Target& t, std::int32_t x, std::int32_t y, std::uint8_t v) noexcept {
    if (t.blend != nullptr && v >= formats::kBlendFirst) {
        if (x < 0 || y < 0 || x >= t.fb.width() || y >= t.fb.height()) {
            return;
        }
        v = t.blend->apply(static_cast<std::uint8_t>(v - formats::kBlendFirst), t.fb.at({x, y}));
    }
    t.fb.put({x, y}, v);
}

// Unclipped RLE draw: every stored byte is written, 0 included (the original's fast blitter).
void draw_rle_whole(const Target& fb, const Sprite& s, Point at) noexcept {
    for (const SpriteRun& r : s.runs) {
        const std::int32_t y = at.y + r.row;
        for (std::uint32_t k = 0; k < r.count; ++k) {
            put_if_inside(fb, at.x + r.column + static_cast<std::int32_t>(k), y, s.bytes[r.offset + k]);
        }
    }
}

// Clipped RLE draw, step by step as the original's clipped blitter: per run, the row must be at or below the top
// limit and the column before the run's skip left of the right limit (else the run is dropped and, since the column
// does not advance, every later run of the row too); the part left of the left limit is cut; a run that reaches past
// the right limit keeps right - x + 1 pixels only when that is more than one pixel away (a run starting exactly on the
// right limit draws nothing); bytes of value 0 are not written.
void draw_rle_clipped(const Target& t, const Sprite& s, Point at, const ClipRect& c) noexcept {
    const std::int32_t screen_right = t.fb.width() - 1;
    const std::int32_t screen_bottom = t.fb.height() - 1;
    const std::int32_t w = s.size.w;
    const std::int32_t h = s.size.h;
    const std::int32_t left = std::max(at.x, c.x1);
    const std::int32_t top = std::max(at.y, c.y1);
    const std::int32_t right = c.x2 < at.x + w ? c.x2 : screen_right;
    const std::int32_t bottom = c.y2 < at.y + h ? c.y2 : screen_bottom;
    const std::int32_t last_row = at.y + h < bottom ? at.y + h : bottom;
    for (const SpriteRun& r : s.runs) {
        const std::int32_t y = at.y + r.row;
        if (y > last_row) {
            break;
        }
        if (y < top || at.x + r.skip_from >= right) {
            continue;
        }
        std::int32_t x = at.x + r.column;
        std::int32_t src = 0;
        auto count = static_cast<std::int32_t>(r.count);
        if (x < left) {
            const std::int32_t cut = left - x;
            src += cut;
            count -= cut;
            x = left;
        }
        std::int32_t n = 0;
        if (x + count > right) {
            n = right - x > 0 ? right - x + 1 : 0;
        } else if (count > 0) {
            n = count;
        }
        for (std::int32_t k = 0; k < n; ++k) {
            const std::uint8_t v = s.bytes[r.offset + static_cast<std::uint32_t>(src + k)];
            if (v != 0) {
                put_if_inside(t, x + k, y, v);
            }
        }
    }
}

// Raw frames: value 0 is transparent; `c` (inclusive) limits the drawn area.
void draw_raw(const Target& fb, const Sprite& s, Point at, const ClipRect& c) noexcept {
    const std::int32_t x0 = std::max(at.x, c.x1);
    const std::int32_t y0 = std::max(at.y, c.y1);
    const std::int32_t x1 = std::min(at.x + s.size.w - 1, c.x2);
    const std::int32_t y1 = std::min(at.y + s.size.h - 1, c.y2);
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            const auto i = static_cast<std::size_t>(y - at.y) * static_cast<std::size_t>(s.size.w) +
                           static_cast<std::size_t>(x - at.x);
            if (s.bytes[i] != 0) {
                put_if_inside(fb, x, y, s.bytes[i]);
            }
        }
    }
}

}  // namespace

Expected<Sprite, formats::GfxError> make_sprite(std::span<const std::uint8_t> entry, const formats::Picture& picture,
                                                std::size_t frame, std::string_view name) {
    OPENMOO2_LOG_TRACE("render", "sprite from {}: frame {}, {}x{}", log::untrusted(name), frame, picture.width,
                       picture.height);
    // Raw frames are kept as pixels, coded ones as their runs.
    Sprite s;
    s.size = {picture.width, picture.height};
    s.translucent = picture.translucent();
    if (picture.coding() == formats::FrameCoding::raw) {
        auto f = formats::decode_frame_alone(entry, picture, frame, name);
        if (!f) {
            return Unexpected{f.error()};
        }
        s.coding = Sprite::Coding::raw;
        s.bytes = std::move(f->pixels);  // decode_frame_alone leaves 0 where the raw frame is transparent
        return s;
    }
    auto walked = formats::for_each_rle_run(
        entry, picture, frame,
        [&s](const formats::RleRun& run) {
            s.runs.push_back({.row = static_cast<std::int32_t>(run.row),
                              .skip_from = static_cast<std::int32_t>(run.skip_from),
                              .column = static_cast<std::int32_t>(run.column),
                              .offset = static_cast<std::uint32_t>(s.bytes.size()),
                              .count = static_cast<std::uint32_t>(run.pixels.size())});
            s.bytes.insert(s.bytes.end(), run.pixels.begin(), run.pixels.end());
        },
        name);
    if (!walked) {
        return Unexpected{walked.error()};
    }
    return s;
}

namespace {

// One outline pass over `count` lines of `length` pixels each, `step` between pixels and `line` between lines: a blank
// pixel (0 or the outline colour) after an opaque one, and the blank one before an opaque one, becomes the outline
// colour. The state restarts on every line, as in the original.
void outline_pass(std::vector<std::uint8_t>& b, std::size_t length, std::size_t count, std::size_t step,
                  std::size_t line, std::uint8_t colour) noexcept {
    for (std::size_t l = 0; l < count; ++l) {
        bool after_opaque = false;
        bool after_blank = false;
        for (std::size_t k = 0; k < length; ++k) {
            const std::size_t i = l * line + k * step;
            if (b[i] != 0 && b[i] != colour) {
                if (after_blank) {
                    b[i - step] = colour;
                }
                after_blank = false;
                after_opaque = true;
            } else {
                if (after_opaque) {
                    b[i] = colour;
                }
                after_opaque = false;
                after_blank = true;
            }
        }
    }
}

}  // namespace

Sprite make_outlined_sprite(const Sprite& src, Point offset, Size canvas, std::uint8_t colour) {
    // The source on a blank canvas of the new size, then the two outline passes.
    Sprite out;
    out.size = canvas;
    out.coding = Sprite::Coding::raw;
    out.translucent = false;
    out.bytes.assign(static_cast<std::size_t>(canvas.w) * static_cast<std::size_t>(canvas.h), 0);
    const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
        x += offset.x;
        y += offset.y;
        if (x >= 0 && y >= 0 && x < canvas.w && y < canvas.h) {
            out.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas.w) + static_cast<std::size_t>(x)] =
                v;
        }
    };
    if (src.coding == Sprite::Coding::raw) {
        for (std::int32_t y = 0; y < src.size.h; ++y) {
            for (std::int32_t x = 0; x < src.size.w; ++x) {
                put(x, y,
                    src.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(src.size.w) +
                              static_cast<std::size_t>(x)]);
            }
        }
    } else {
        for (const SpriteRun& r : src.runs) {
            for (std::uint32_t k = 0; k < r.count; ++k) {
                put(r.column + static_cast<std::int32_t>(k), r.row, src.bytes[r.offset + k]);
            }
        }
    }
    const auto w = static_cast<std::size_t>(canvas.w);
    const auto h = static_cast<std::size_t>(canvas.h);
    outline_pass(out.bytes, w, h, 1, w, colour);  // along the rows
    outline_pass(out.bytes, h, w, w, 1, colour);  // then down the columns
    return out;
}

namespace {

// A sprite's pixels row by row, whatever its coding.
std::vector<std::uint8_t> flat_pixels(const Sprite& src) {
    if (src.coding == Sprite::Coding::raw) {
        return src.bytes;
    }
    std::vector<std::uint8_t> flat(static_cast<std::size_t>(src.size.w) * static_cast<std::size_t>(src.size.h), 0);
    for (const SpriteRun& r : src.runs) {
        const std::size_t at =
            static_cast<std::size_t>(r.row) * static_cast<std::size_t>(src.size.w) + static_cast<std::size_t>(r.column);
        std::copy_n(src.bytes.begin() + static_cast<std::ptrdiff_t>(r.offset), r.count,
                    flat.begin() + static_cast<std::ptrdiff_t>(at));
    }
    return flat;
}

}  // namespace

void draw_resized_sprite(Framebuffer8& framebuffer, const Sprite& src, Point at, std::int32_t to, std::int32_t from,
                         const ClipRect& clip, const BlendTable* blend) {
    const auto scaled = [&](std::int32_t n) {
        return static_cast<std::int32_t>(std::max<std::int64_t>(std::int64_t{n} * to / from, 1));
    };
    // The pixel of the picture a new one shows, from its middle.
    const auto shown = [&](std::int32_t n, std::int32_t size) {
        return static_cast<std::int32_t>(
            std::min<std::int64_t>((2 * std::int64_t{n} + 1) * from / (2 * std::int64_t{to}), size - 1));
    };
    const std::int32_t x0 = std::max({at.x, clip.x1, 0});
    const std::int32_t y0 = std::max({at.y, clip.y1, 0});
    const std::int32_t x1 = std::min({at.x + scaled(src.size.w) - 1, clip.x2, framebuffer.width() - 1});
    const std::int32_t y1 = std::min({at.y + scaled(src.size.h) - 1, clip.y2, framebuffer.height() - 1});
    if (x0 > x1 || y0 > y1 || src.size.w <= 0 || src.size.h <= 0) {
        return;
    }
    const std::vector<std::uint8_t> flat = flat_pixels(src);
    std::vector<std::size_t> columns;
    columns.reserve(static_cast<std::size_t>(x1 - x0 + 1));
    for (std::int32_t x = x0; x <= x1; ++x) {
        columns.push_back(static_cast<std::size_t>(shown(x - at.x, src.size.w)));
    }
    const Target fb{framebuffer, src.translucent ? blend : nullptr};
    for (std::int32_t y = y0; y <= y1; ++y) {
        const std::size_t row =
            static_cast<std::size_t>(shown(y - at.y, src.size.h)) * static_cast<std::size_t>(src.size.w);
        for (std::int32_t x = x0; x <= x1; ++x) {
            const std::uint8_t v = flat[row + columns[static_cast<std::size_t>(x - x0)]];
            if (v != 0) {
                put_if_inside(fb, x, y, v);
            }
        }
    }
}

// Nearest pixel, from the middle of every new one.
Sprite make_resized_sprite(const Sprite& src, std::int32_t to, std::int32_t from) {
    const auto pixels = [](Size s) { return static_cast<std::size_t>(s.w) * static_cast<std::size_t>(s.h); };
    const std::vector<std::uint8_t> flat = flat_pixels(src);
    Sprite out;
    out.size = {std::max(src.size.w * to / from, 1), std::max(src.size.h * to / from, 1)};
    out.coding = Sprite::Coding::raw;
    out.translucent = src.translucent;
    out.bytes.reserve(pixels(out.size));
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const std::int32_t row = std::min((2 * y + 1) * from / (2 * to), src.size.h - 1);
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::int32_t column = std::min((2 * x + 1) * from / (2 * to), src.size.w - 1);
            out.bytes.push_back(flat[static_cast<std::size_t>(row) * static_cast<std::size_t>(src.size.w) +
                                     static_cast<std::size_t>(column)]);
        }
    }
    return out;
}

void draw_sprite(Framebuffer8& framebuffer, const Sprite& sprite, Point at, const ClipRect* clip,
                 const BlendTable* blend) noexcept {
    // Without a limit, outside of it (nothing), or partly inside: the original has a blitter for each.
    const Target fb{framebuffer, sprite.translucent ? blend : nullptr};
    const ClipRect screen{0, 0, framebuffer.width() - 1, framebuffer.height() - 1};
    if (clip == nullptr) {
        if (sprite.coding == Sprite::Coding::raw) {
            draw_raw(fb, sprite, at, screen);
        } else {
            draw_rle_whole(fb, sprite, at);
        }
        return;
    }
    const ClipRect& c = *clip;
    const std::int32_t x_end = at.x + sprite.size.w - 1;
    const std::int32_t y_end = at.y + sprite.size.h - 1;
    if (at.x > c.x2 || at.y > c.y2 || x_end < c.x1 || y_end < c.y1) {
        return;
    }
    const bool partly = at.x < c.x1 || at.y < c.y1 || x_end > c.x2 || y_end > c.y2;
    if (sprite.coding == Sprite::Coding::raw) {
        draw_raw(fb, sprite, at, partly ? c : screen);
    } else if (partly) {
        draw_rle_clipped(fb, sprite, at, c);
    } else {
        draw_rle_whole(fb, sprite, at);
    }
}

}  // namespace openmoo2::render
