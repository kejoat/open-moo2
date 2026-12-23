// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pictures of the LBX entries: header, frame table, palette part and the RLE and raw frame codings.
#include "openmoo2/formats/picture.hpp"

#include <algorithm>
#include <format>

#include "gfx_internal.hpp"

namespace openmoo2::formats {
namespace {

using detail::make_gfx_error;
using detail::Span;
using detail::u16_at;
using detail::u32_at;

constexpr std::size_t kPaletteHeaderSize = 4;   // s16 start, s16 count
constexpr std::size_t kPaletteColourBytes = 4;  // mark, r, g, b

// Short form of the shared error builder.
GfxError err(GfxErrorCode code, std::string_view name, std::uint64_t offset, const std::string& detail) {
    return make_gfx_error(code, name, offset, detail);
}

// Walks the records of RLE frame `index` and calls visit(run) for every pixel run; returns the bytes consumed. Layout:
// u16 (ignored), u16 first row, then records (u16 count, u16 value): count 0 = go down `value` rows (back to column 0),
// otherwise skip `value` pixels, copy `count` pixel bytes and align to an even offset. Every run is checked against the
// frame end and the picture width before it is visited.
template <typename Visit>
Expected<std::size_t, GfxError> walk_rle(Span e, const Picture& pic, std::size_t index, std::string_view name,
                                         Visit&& visit) {
    const std::size_t w = pic.width;
    const std::size_t h = pic.height;
    const std::size_t start = pic.frame_starts[index];
    const std::size_t end = pic.frame_starts[index + 1];
    if (end - start < 4) {
        return Unexpected{err(GfxErrorCode::frame_too_short, name, start,
                              std::format("frame {}: {} bytes, too short for an RLE frame", index, end - start))};
    }
    std::size_t y = u16_at(e, start + 2);
    std::size_t p = start + 4;
    std::size_t x = 0;
    while (y < h) {
        if (p + 4 > end) {
            return Unexpected{
                err(GfxErrorCode::frame_truncated, name, p,
                    std::format("frame {}: data ends at {} of {} bytes in row {}", index, p - start, end - start, y))};
        }
        const std::size_t count = u16_at(e, p);
        const std::size_t value = u16_at(e, p + 2);
        p += 4;
        if (count == 0) {
            y += value;
            x = 0;
            continue;
        }
        const std::size_t before_skip = x;
        x += value;
        if (p + count > end) {
            return Unexpected{err(GfxErrorCode::frame_truncated, name, p,
                                  std::format("frame {}: run of {} at offset {} passes the frame end ({})", index,
                                              count, p - start, end - start))};
        }
        if (x + count > w) {
            return Unexpected{
                err(GfxErrorCode::run_past_width, name, p,
                    std::format("frame {}: run x={} count={} passes the width {} in row {}", index, x, count, w, y))};
        }
        visit(RleRun{.row = y, .skip_from = before_skip, .column = x, .pixels = e.subspan(p, count)});
        x += count;
        p += count + (count & 1U);
    }
    return p - start;
}

// Draws RLE frame `index` onto pixels/mask (pixel bytes are copied as they are, 0 included); returns the bytes
// consumed.
Expected<std::size_t, GfxError> draw_rle(Span e, const Picture& pic, std::size_t index, std::vector<std::uint8_t>& px,
                                         std::vector<std::uint8_t>& mask, std::string_view name) {
    const std::size_t w = pic.width;
    return walk_rle(e, pic, index, name, [&](const RleRun& run) {
        const auto at = static_cast<std::ptrdiff_t>(run.row * w + run.column);
        std::ranges::copy(run.pixels, px.begin() + at);
        std::fill_n(mask.begin() + at, run.pixels.size(), std::uint8_t{1});
    });
}

// Raw bitmap: width * height bytes, row-major; value 0 is transparent.
Expected<std::size_t, GfxError> draw_raw(Span e, const Picture& pic, std::size_t index, std::vector<std::uint8_t>& px,
                                         std::vector<std::uint8_t>& mask, std::string_view name) {
    const std::size_t n = pic.area();
    const std::size_t start = pic.frame_starts[index];
    const std::size_t end = pic.frame_starts[index + 1];
    if (end - start < n) {
        return Unexpected{err(GfxErrorCode::frame_too_short, name, start,
                              std::format("frame {}: raw bitmap needs {} bytes, frame has {}", index, n, end - start))};
    }
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t v = e[start + i];
        if (v != 0) {
            px[i] = v;
            mask[i] = 1;
        }
    }
    return n;
}

// Draws one frame by the picture's coding.
Expected<std::size_t, GfxError> draw_frame(Span e, const Picture& pic, std::size_t index, std::vector<std::uint8_t>& px,
                                           std::vector<std::uint8_t>& mask, std::string_view name) {
    switch (pic.coding()) {
        case FrameCoding::rle:
            return draw_rle(e, pic, index, px, mask, name);
        case FrameCoding::raw:
            return draw_raw(e, pic, index, px, mask, name);
        case FrameCoding::screen:
        case FrameCoding::invalid:
            break;
    }
    return Unexpected{err(GfxErrorCode::unsupported_coding, name, 11,
                          std::format("frame coding {} (flags 0x{:02X}) is not supported",
                                      static_cast<unsigned>(pic.coding()), pic.flags))};
}

// An empty frame of the picture's size.
Frame blank(const Picture& pic, std::size_t index) {
    Frame f;
    f.pixels.assign(pic.area(), 0);
    f.mask.assign(pic.area(), 0);
    f.size = pic.frame_starts[index + 1] - pic.frame_starts[index];
    return f;
}

// Whether a frame needs no earlier one, whether it starts anew, and whether the number exists.
bool stands_alone(const Picture& pic) noexcept {
    return pic.coding() != FrameCoding::rle || pic.complete_frames();
}

bool is_key_frame(const Picture& pic, std::size_t index) noexcept {
    return index == 0 || (pic.key_interval != 0 && index % pic.key_interval == 0);
}

std::optional<GfxError> check_index(const Picture& pic, std::size_t index, std::string_view name) {
    if (index >= pic.frame_count) {
        return err(GfxErrorCode::bad_index, name, 6,
                   std::format("frame {} requested, the picture has {} frames", index, pic.frame_count));
    }
    return std::nullopt;
}

}  // namespace

std::string_view to_string(FrameCoding coding) noexcept {
    switch (coding) {
        case FrameCoding::rle:
            return "rle";
        case FrameCoding::raw:
            return "raw";
        case FrameCoding::screen:
            return "screen";
        case FrameCoding::invalid:
            return "invalid";
    }
    return "invalid";
}

Expected<Picture, GfxError> parse_picture(Span e, std::string_view name) {
    if (e.size() < kPictureHeaderSize + 8) {
        return Unexpected{
            err(GfxErrorCode::too_short, name, 0, std::format("{} bytes, too short for a picture header", e.size()))};
    }
    Picture pic;
    pic.width = u16_at(e, 0);
    pic.height = u16_at(e, 2);
    pic.current_frame = u16_at(e, 4);
    pic.frame_count = u16_at(e, 6);
    pic.loop_frame = e[8];
    pic.key_interval = e[9];
    pic.reserved = e[10];
    pic.flags = e[11];
    // Refuse what is no picture, then the frame offsets and the optional palette part.
    const std::size_t n = pic.frame_count;
    if (n < 1 || pic.width == 0 || pic.height == 0) {
        return Unexpected{err(GfxErrorCode::not_a_picture, name, 0,
                              std::format("not a picture (width {}, height {}, frames {})", pic.width, pic.height, n))};
    }
    if (pic.area() > kMaxPictureArea) {
        return Unexpected{err(
            GfxErrorCode::too_large, name, 0,
            std::format("picture of {}x{} exceeds the limit of {} pixels", pic.width, pic.height, kMaxPictureArea))};
    }
    const std::size_t table_end = kPictureHeaderSize + 4 * (n + 1);
    if (table_end > e.size()) {
        return Unexpected{
            err(GfxErrorCode::offset_table, name, kPictureHeaderSize,
                std::format("frame offset table of {} frames ends at {}, entry has {} bytes", n, table_end, e.size()))};
    }
    pic.frame_starts.resize(n + 1);
    for (std::size_t i = 0; i <= n; ++i) {
        pic.frame_starts[i] = u32_at(e, kPictureHeaderSize + 4 * i);
    }
    bool ascending = pic.frame_starts[n] == e.size();
    for (std::size_t i = 0; ascending && i < n; ++i) {
        ascending = pic.frame_starts[i] <= pic.frame_starts[i + 1];
    }
    if (!ascending) {
        return Unexpected{err(GfxErrorCode::frame_offsets, name, kPictureHeaderSize,
                              std::format("frame offsets {}..{} not ascending to the entry size {}",
                                          pic.frame_starts[0], pic.frame_starts[n], e.size()))};
    }
    std::size_t data_start = table_end;
    if ((pic.flags & kFlagPalette) != 0) {
        if (table_end + kPaletteHeaderSize > e.size()) {
            return Unexpected{err(GfxErrorCode::palette_part, name, table_end,
                                  "palette flag set but no room for the palette header")};
        }
        const std::int16_t start = detail::s16_at(e, table_end);
        const std::int16_t count = detail::s16_at(e, table_end + 2);
        const std::size_t end =
            table_end + kPaletteHeaderSize + kPaletteColourBytes * static_cast<std::size_t>(std::max<int>(count, 0));
        if (start < 0 || count < 0 || start + count > 256 || end > pic.frame_starts[0]) {
            return Unexpected{err(GfxErrorCode::palette_part, name, table_end,
                                  std::format("palette part start {} count {} (ends at {}, frame 0 at {})", start,
                                              count, end, pic.frame_starts[0]))};
        }
        PalettePart part;
        part.start = static_cast<std::uint16_t>(start);
        for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
            const std::size_t at = table_end + kPaletteHeaderSize + kPaletteColourBytes * i;
            part.marks.push_back(e[at]);
            part.colours.push_back({e[at + 1], e[at + 2], e[at + 3]});
        }
        pic.palette = std::move(part);
        data_start = end;
    }
    if (pic.frame_starts[0] < data_start) {
        return Unexpected{
            err(GfxErrorCode::frame_overlap, name, pic.frame_starts[0],
                std::format("frame 0 at {} overlaps the header ({} bytes)", pic.frame_starts[0], data_start))};
    }
    OPENMOO2_LOG_TRACE("formats", "{}: picture {}x{}, {} frames, flags 0x{:02X}, {} bytes", log::untrusted(name),
                       pic.width, pic.height, pic.frame_count, pic.flags, e.size());
    return pic;
}

Expected<Frame, GfxError> decode_frame_alone(Span e, const Picture& pic, std::size_t index, std::string_view name) {
    if (auto bad = check_index(pic, index, name)) {
        return Unexpected{*bad};
    }
    Frame f = blank(pic, index);
    auto used = draw_frame(e, pic, index, f.pixels, f.mask, name);
    if (!used) {
        return Unexpected{used.error()};
    }
    f.used = *used;
    return f;
}

Expected<Frame, GfxError> decode_frame(Span e, const Picture& pic, std::size_t index, std::string_view name) {
    if (auto bad = check_index(pic, index, name)) {
        return Unexpected{*bad};
    }
    if (stands_alone(pic)) {
        return decode_frame_alone(e, pic, index, name);
    }
    std::size_t first = 0;
    if (pic.key_interval != 0) {
        first = (index / pic.key_interval) * pic.key_interval;
    }
    Frame f = blank(pic, index);
    for (std::size_t i = first; i <= index; ++i) {
        auto used = draw_frame(e, pic, i, f.pixels, f.mask, name);
        if (!used) {
            return Unexpected{used.error()};
        }
        f.used = *used;
    }
    return f;
}

Expected<std::size_t, GfxError> for_each_frame(Span e, const Picture& pic,
                                               const std::function<void(std::size_t, const Frame&)>& visit,
                                               std::string_view name) {
    const bool alone = stands_alone(pic);
    Frame f = blank(pic, 0);
    for (std::size_t i = 0; i < pic.frame_count; ++i) {
        if (alone || is_key_frame(pic, i)) {
            std::ranges::fill(f.pixels, std::uint8_t{0});
            std::ranges::fill(f.mask, std::uint8_t{0});
        }
        f.size = pic.frame_starts[i + 1] - pic.frame_starts[i];
        auto used = draw_frame(e, pic, i, f.pixels, f.mask, name);
        if (!used) {
            return Unexpected{used.error()};
        }
        f.used = *used;
        visit(i, f);
    }
    return std::size_t{pic.frame_count};
}

Expected<std::size_t, GfxError> for_each_rle_run(Span e, const Picture& pic, std::size_t index,
                                                 const std::function<void(const RleRun&)>& visit,
                                                 std::string_view name) {
    if (auto bad = check_index(pic, index, name)) {
        return Unexpected{*bad};
    }
    if (pic.coding() != FrameCoding::rle) {
        return Unexpected{err(GfxErrorCode::unsupported_coding, name, 11,
                              std::format("frame coding {} (flags 0x{:02X}) has no runs; only RLE pictures do",
                                          to_string(pic.coding()), pic.flags))};
    }
    return walk_rle(e, pic, index, name, visit);
}

Expected<std::vector<Frame>, GfxError> decode_frames(Span e, const Picture& pic, std::string_view name) {
    std::vector<Frame> out;
    out.reserve(pic.frame_count);
    auto r = for_each_frame(e, pic, [&out](std::size_t, const Frame& f) { out.push_back(f); }, name);
    if (!r) {
        return Unexpected{r.error()};
    }
    return out;
}

}  // namespace openmoo2::formats
