// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Picture entries of the LBX archives (sprites, backgrounds, animations). Spec: docs/re/formats/lbx-images.md
// (verified pixel for pixel against the running game; Python reference original/tools/lbxgfx.py).
//
// One picture per entry: a 12-byte header, a table of frame offsets, an optional palette part and the frames (RLE
// sprite or raw bitmap). Delta frames are composed from the key frames here; complete-frame pictures stand alone.
// Pure functions on byte spans, bounds-checked, errors as values.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/gfx_error.hpp"

namespace openmoo2::formats {

inline constexpr std::size_t kPictureHeaderSize = 12;
// Largest accepted width * height (the files hold at most 640 x 480); keeps hostile headers from asking for gigabytes.
inline constexpr std::uint64_t kMaxPictureArea = 1U << 20;

inline constexpr std::uint8_t kFlagCoding = 0x03;       // bits 0-1: frame coding
inline constexpr std::uint8_t kFlagComplete = 0x04;     // every frame is complete and drawn alone
inline constexpr std::uint8_t kFlagTranslucent = 0x08;  // pixel values 0xF0..0xFF are blend classes
inline constexpr std::uint8_t kFlagPalette = 0x10;      // palette part after the offset table
inline constexpr std::uint8_t kFlagLoopMode = 0x20;     // other end-of-animation rule
inline constexpr std::uint8_t kBlendFirst = 0xF0;

// How a picture's frames are stored.
enum class FrameCoding : std::uint8_t { rle = 0, raw = 1, screen = 2, invalid = 3 };
[[nodiscard]] std::string_view to_string(FrameCoding coding) noexcept;

// One colour of 6-bit VGA DAC values (0..63).
struct Vga6 {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    friend bool operator==(const Vga6&, const Vga6&) = default;
};

// The palette part of a picture: colours start .. start + colours.size() - 1 of the screen palette.
struct PalettePart {
    std::uint16_t start = 0;
    std::vector<Vga6> colours{};
    std::vector<std::uint8_t> marks{};  // first byte of every 4-byte colour (0 in the files)
};

// Header of a picture entry with its frame table and optional palette part.
struct Picture {
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint16_t current_frame = 0;  // run-time state of the animation player, 0 in the files
    std::uint16_t frame_count = 0;
    std::uint8_t loop_frame = 0;
    std::uint8_t key_interval = 0;  // 0: only frame 0 is a key frame
    std::uint8_t reserved = 0;      // byte 10, 0 in the files
    std::uint8_t flags = 0;
    std::vector<std::uint32_t> frame_starts{};  // frame_count + 1 offsets; the last one is the entry size
    std::optional<PalettePart> palette{};

    [[nodiscard]] FrameCoding coding() const noexcept { return static_cast<FrameCoding>(flags & kFlagCoding); }
    [[nodiscard]] bool complete_frames() const noexcept { return (flags & kFlagComplete) != 0; }
    [[nodiscard]] bool translucent() const noexcept { return (flags & kFlagTranslucent) != 0; }
    [[nodiscard]] std::size_t area() const noexcept { return std::size_t{width} * height; }
};

// A decoded frame: width * height colour indices (row-major) and a mask (1 = drawn, 0 = transparent).
struct Frame {
    std::vector<std::uint8_t> pixels{};
    std::vector<std::uint8_t> mask{};
    std::size_t used = 0;  // bytes of the frame data the decoder consumed
    std::size_t size = 0;  // bytes between this frame's offset and the next one
};

// One run of pixels of an RLE frame as stored in the file (picture coordinates). The original's clipped blitter decides
// per run, so drawing code that must match it pixel for pixel needs the runs, not only the decoded frame
// (docs/re/formats/lbx-images.md "Drawing and clipping").
struct RleRun {
    std::size_t row = 0;
    std::size_t skip_from = 0;               // column before the record's skip was added (the original tests this one)
    std::size_t column = 0;                  // first column of the pixels
    std::span<const std::uint8_t> pixels{};  // the stored bytes, 0 included
};

// Header, offset table and palette part of an entry. `name` appears in the error messages.
[[nodiscard]] Expected<Picture, GfxError> parse_picture(std::span<const std::uint8_t> entry,
                                                        std::string_view name = "<entry>");

// Only the pixels stored in frame `index` (for delta animations usually the difference to the previous frame).
[[nodiscard]] Expected<Frame, GfxError> decode_frame_alone(std::span<const std::uint8_t> entry, const Picture& picture,
                                                           std::size_t index, std::string_view name = "<entry>");

// Frame `index` as the game shows it: complete-frame and raw pictures stand alone; other RLE pictures draw the frames
// from the last key frame (0, or a multiple of the key interval) up to `index` on a blank picture.
[[nodiscard]] Expected<Frame, GfxError> decode_frame(std::span<const std::uint8_t> entry, const Picture& picture,
                                                     std::size_t index, std::string_view name = "<entry>");

// Calls `visit(index, frame)` for every frame in order, composed as decode_frame() does, without keeping them.
// Stops at the first error.
[[nodiscard]] Expected<std::size_t, GfxError> for_each_frame(
    std::span<const std::uint8_t> entry, const Picture& picture,
    const std::function<void(std::size_t, const Frame&)>& visit, std::string_view name = "<entry>");

// Calls `visit` for every run of the stored RLE frame `index` (no composition with earlier frames), in file order, with
// the same checks as decode_frame_alone(). Raw pictures give unsupported_coding. Returns the bytes consumed.
[[nodiscard]] Expected<std::size_t, GfxError> for_each_rle_run(std::span<const std::uint8_t> entry,
                                                               const Picture& picture, std::size_t index,
                                                               const std::function<void(const RleRun&)>& visit,
                                                               std::string_view name = "<entry>");

// Every frame (memory: frame_count * width * height * 2 bytes; use for_each_frame for big animations).
[[nodiscard]] Expected<std::vector<Frame>, GfxError> decode_frames(std::span<const std::uint8_t> entry,
                                                                   const Picture& picture,
                                                                   std::string_view name = "<entry>");

}  // namespace openmoo2::formats
