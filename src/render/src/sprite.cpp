#include "openmoo2/render/sprite.hpp"

#include <algorithm>

namespace openmoo2::render {
namespace {

void put_if_inside(Framebuffer8& fb, std::int32_t x, std::int32_t y, std::uint8_t v) noexcept {
    fb.put({x, y}, v);
}

// Unclipped RLE draw: every stored byte is written, 0 included (the original's fast blitter).
void draw_rle_whole(Framebuffer8& fb, const Sprite& s, Point at) noexcept {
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
void draw_rle_clipped(Framebuffer8& fb, const Sprite& s, Point at, const ClipRect& c) noexcept {
    const std::int32_t screen_right = fb.width() - 1;
    const std::int32_t screen_bottom = fb.height() - 1;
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
                put_if_inside(fb, x + k, y, v);
            }
        }
    }
}

// Raw frames: value 0 is transparent; `c` (inclusive) limits the drawn area.
void draw_raw(Framebuffer8& fb, const Sprite& s, Point at, const ClipRect& c) noexcept {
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

void draw_sprite(Framebuffer8& fb, const Sprite& sprite, Point at, const ClipRect* clip) noexcept {
    const ClipRect screen{0, 0, fb.width() - 1, fb.height() - 1};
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
