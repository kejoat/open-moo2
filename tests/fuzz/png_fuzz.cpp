// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the PNG reader and its inflate (#1045): any bytes are a picture of the size it names or an
// error, never more memory than the limits allow. The first byte chooses: a bare zlib stream, a file as it is, or a
// file whose checksums are made right first, so that the fuzzer gets behind them. Build: cmake
// -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_png <corpus dir> Seeds: py -3 -I
// tests/fuzz/make_reader_seeds.py
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/formats/png.hpp"
#include "openmoo2/formats/zip.hpp"

namespace {

constexpr std::size_t kSignature = 8;

// Puts the right checksum behind every piece of the file that is whole.
void right_checksums(std::vector<std::uint8_t>& png) {
    std::size_t at = kSignature;
    while (at + 12 <= png.size()) {
        const std::size_t length = (std::size_t{png[at]} << 24) | (std::size_t{png[at + 1]} << 16) |
                                   (std::size_t{png[at + 2]} << 8) | png[at + 3];
        if (length > png.size() - at - 12) {
            return;
        }
        const std::uint32_t crc = openmoo2::formats::crc32_of(std::span{png}.subspan(at + 4, 4 + length));
        for (std::size_t k = 0; k < 4; ++k) {
            png[at + 8 + length + k] = static_cast<std::uint8_t>(crc >> (24 - 8 * k));
        }
        at += 12 + length;
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::formats;
    if (size == 0) {
        return 0;
    }
    std::vector<std::uint8_t> bytes(data + 1, data + size);
    if (data[0] % 3 == 0) {
        constexpr std::size_t kMost = 1U << 20;
        const auto out = inflate_zlib(bytes, kMost);
        if (out.has_value() && out->size() > kMost) {
            __builtin_trap();
        }
        return 0;
    }
    if (data[0] % 3 == 1) {
        right_checksums(bytes);
    }
    const auto image = decode_png(bytes);
    if (image.has_value() && image->rgb.size() != std::size_t{3} * image->width * image->height) {
        __builtin_trap();
    }
    // With its transparency (#2426) the same file is good or not.
    const auto with = decode_png_rgba(bytes);
    if (with.has_value() != image.has_value() ||
        (with.has_value() && with->rgba.size() != std::size_t{4} * with->width * with->height)) {
        __builtin_trap();
    }
    return 0;
}
