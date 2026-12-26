// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the player's own pictures (#1177): any bytes are a picture of the size its header names or an
// error, in every format (JPEG, WebP, BMP, TGA, GIF through Wuffs; PNG has fuzz_png too), and never more memory than
// the limits allow. Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run:
// fuzz_picture <corpus dir>. Seeds: py -3 -I tests/fuzz/make_picture_seeds.py
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/formats/picture_file.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::formats;
    // Small pictures only: the same code, but thousands of files a second.
    constexpr std::uint64_t kMostPixels = 128 * 1024;
    const std::span<const std::uint8_t> bytes{data, size};
    const auto named = picture_size(bytes, kMostPixels);
    const auto picture = decode_picture(bytes, kMostPixels);
    if (!picture) {
        return 0;
    }
    // What was read has the size that was named before, within the limit, and all its pixels.
    if (!named || named->width != picture->width || named->height != picture->height ||
        std::uint64_t{picture->width} * picture->height > kMostPixels ||
        picture->rgb.size() != std::size_t{3} * picture->width * picture->height) {
        __builtin_trap();
    }
    return 0;
}
