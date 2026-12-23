// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Names of the graphics readers' error codes.
#include "openmoo2/formats/gfx_error.hpp"

namespace openmoo2::formats {

std::string_view to_string(GfxErrorCode code) noexcept {
    switch (code) {
        case GfxErrorCode::too_short:
            return "too-short";
        case GfxErrorCode::not_a_picture:
            return "not-a-picture";
        case GfxErrorCode::too_large:
            return "too-large";
        case GfxErrorCode::offset_table:
            return "offset-table";
        case GfxErrorCode::frame_offsets:
            return "frame-offsets";
        case GfxErrorCode::palette_part:
            return "palette-part";
        case GfxErrorCode::frame_overlap:
            return "frame-overlap";
        case GfxErrorCode::frame_too_short:
            return "frame-too-short";
        case GfxErrorCode::frame_truncated:
            return "frame-truncated";
        case GfxErrorCode::run_past_width:
            return "run-past-width";
        case GfxErrorCode::unsupported_coding:
            return "unsupported-coding";
        case GfxErrorCode::bad_palette_entry:
            return "bad-palette-entry";
        case GfxErrorCode::bad_font:
            return "bad-font";
        case GfxErrorCode::glyph_truncated:
            return "glyph-truncated";
        case GfxErrorCode::bad_index:
            return "bad-index";
    }
    return "unknown";
}

}  // namespace openmoo2::formats
