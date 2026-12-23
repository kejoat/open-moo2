// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Error type shared by the graphics readers of the LBX entries (pictures, palettes, fonts). All errors are values
// (Expected), never exceptions; the message names the entry, the byte offset and the values involved.
#include <cstdint>
#include <string>
#include <string_view>

namespace openmoo2::formats {

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class GfxErrorCode : std::uint8_t {
    too_short,           // fewer bytes than the fixed header
    not_a_picture,       // width, height or frame count zero
    too_large,           // picture area beyond kMaxPictureArea
    offset_table,        // the frame offset table does not fit into the entry
    frame_offsets,       // offsets not ascending or the last one is not the entry size
    palette_part,        // the embedded palette part is malformed
    frame_overlap,       // frame 0 starts inside the header or palette part
    frame_too_short,     // frame smaller than its fixed header / raw bitmap
    frame_truncated,     // RLE data ends before the frame is complete
    run_past_width,      // an RLE run passes the picture width
    unsupported_coding,  // frame coding 2 (screen background) or 3 (invalid)
    bad_palette_entry,   // wrong size or a colour above 63
    bad_font,            // font entry too short or a table value out of range
    glyph_truncated,     // glyph data ends inside a glyph
    bad_index,           // font number or character code out of range
};
// What a picture, palette or font reader refuses.
[[nodiscard]] std::string_view to_string(GfxErrorCode code) noexcept;

struct GfxError {
    GfxErrorCode code = GfxErrorCode::too_short;
    std::string name{};        // entry name as given by the caller, e.g. "FONTS.LBX:3"
    std::uint64_t offset = 0;  // byte offset in the entry where the problem was found
    std::string message{};     // complete text: name, offset and the values involved
};

}  // namespace openmoo2::formats
