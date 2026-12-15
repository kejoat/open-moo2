// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Minimal PNG writer for the tool's image exports (8-bit RGBA). No third-party library: the deflate stream uses stored
// (uncompressed) blocks, so files are large but valid; the exports are for inspection and modding, not for shipping.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace openmoo2::cli {

// `rgba` holds width * height * 4 bytes, row-major, straight (non-premultiplied) alpha. A size mismatch gives an
// empty result.
[[nodiscard]] std::vector<std::uint8_t> encode_png_rgba(std::uint32_t width, std::uint32_t height,
                                                        std::span<const std::uint8_t> rgba);

[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t seed = 0) noexcept;
[[nodiscard]] std::uint32_t adler32(std::span<const std::uint8_t> data) noexcept;

}  // namespace openmoo2::cli
