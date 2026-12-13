#pragma once
// Pictures drawn the way the original draws them (docs/re/formats/lbx-images.md, section "Drawing and clipping",
// verified pixel for pixel on the galaxy map 2026-12-13). A sprite is one stored frame of a picture entry. RLE frames
// keep their runs, because the original's clipped blitter decides per run and differs from a plain masked copy:
//
//   * a sprite completely outside the clip rectangle is not drawn;
//   * completely inside (or no clip rectangle): every stored RLE byte is written, value 0 included; raw frames skip 0;
//   * partly outside, RLE: bytes of value 0 are transparent, and the right edge is cut per run: a run that starts on
//     or after the right limit is dropped, together with the rest of its row (see draw_sprite);
//   * partly outside, raw: a plain inclusive clip, value 0 transparent.
//
// Translucent pictures (blend classes 0xF0..0xFF) are drawn as plain indices for now (not checked against the
// original).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/gfx_error.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// Inclusive clip rectangle: the original keeps both corners (x2, y2 are the last drawn column and row).
struct ClipRect {
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    std::int32_t x2 = 0;
    std::int32_t y2 = 0;
    friend bool operator==(const ClipRect&, const ClipRect&) = default;
};

struct SpriteRun {
    std::int32_t row = 0;
    std::int32_t skip_from = 0;  // column before the run's skip (the original tests this one against the right limit)
    std::int32_t column = 0;     // first pixel column
    std::uint32_t offset = 0;    // into Sprite::bytes
    std::uint32_t count = 0;
};

struct Sprite {
    enum class Coding : std::uint8_t { rle, raw };
    Size size{};
    Coding coding = Coding::rle;
    bool translucent = false;
    std::vector<SpriteRun> runs{};      // rle
    std::vector<std::uint8_t> bytes{};  // rle: the run bytes back to back; raw: width * height, row-major
};

// The stored frame `frame` of a picture entry (no composition with earlier frames: the original draws only the stored
// frame; callers draw delta animations frame by frame). Errors name the entry, offset and values (GfxError).
[[nodiscard]] Expected<Sprite, formats::GfxError> make_sprite(std::span<const std::uint8_t> entry,
                                                              const formats::Picture& picture, std::size_t frame,
                                                              std::string_view name = "<entry>");

// Draws the sprite with its top-left corner at `at`. `clip` = nullptr: no clipping by the original's rules (the frame
// buffer bounds still apply). The right and bottom screen limits of the original (639, 479) are the frame buffer's
// last column and row here.
void draw_sprite(Framebuffer8& fb, const Sprite& sprite, Point at, const ClipRect* clip) noexcept;

}  // namespace openmoo2::render
