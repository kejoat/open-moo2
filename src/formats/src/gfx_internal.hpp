// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Private helpers of the graphics readers (not installed): bounds-checked little-endian reads and error building.
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/gfx_error.hpp"

namespace openmoo2::formats::detail {

using Span = std::span<const std::uint8_t>;

// Callers check the size first; an out-of-range read gives 0 instead of undefined behaviour.
inline std::uint32_t read_le(Span data, std::size_t offset, std::size_t width) noexcept {
    if (offset > data.size() || width > data.size() - offset) {
        return 0;
    }
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < width; ++i) {
        v |= static_cast<std::uint32_t>(data[offset + i]) << (8 * i);
    }
    return v;
}
// 16-bit, 32-bit and signed 16-bit reads.
inline std::uint16_t u16_at(Span d, std::size_t o) noexcept {
    return static_cast<std::uint16_t>(read_le(d, o, 2));
}
inline std::uint32_t u32_at(Span d, std::size_t o) noexcept {
    return read_le(d, o, 4);
}
inline std::int16_t s16_at(Span d, std::size_t o) noexcept {
    return static_cast<std::int16_t>(read_le(d, o, 2));
}

// Every refusal of the picture, palette and font readers is made here.
inline GfxError make_gfx_error(GfxErrorCode code, std::string_view name, std::uint64_t offset,
                               const std::string& detail) {
    OPENMOO2_LOG_DEBUG("formats", "{}: {} refused at offset {}: {}", log::untrusted(name), to_string(code), offset,
                       detail);
    return {.code = code,
            .name = std::string{name},
            .offset = offset,
            .message = std::format("{}: offset {}: {}", name, offset, detail)};
}

}  // namespace openmoo2::formats::detail
