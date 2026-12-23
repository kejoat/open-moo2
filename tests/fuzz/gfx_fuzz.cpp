// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a picture, palette or font entry must never crash, hit undefined behaviour or
// allocate without bound. The first byte selects the reader (0 picture, 1 palette entry, 2 font), the rest is the
// entry. Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_gfx <corpus dir>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"

using namespace openmoo2::formats;

namespace {
// Parse an entry as picture, palette or font and use the result.
void fuzz_picture(std::span<const std::uint8_t> e) {
    const auto pic = parse_picture(e, "fuzz");
    if (!pic.has_value()) {
        return;
    }
    const std::size_t n = pic->frame_count;
    for (const std::size_t i : {std::size_t{0}, n / 2, n - 1}) {
        (void)decode_frame(e, *pic, i, "fuzz");
        (void)decode_frame_alone(e, *pic, i, "fuzz");
    }
    (void)decode_frame(e, *pic, n, "fuzz");  // out of range: an error, not a crash
    if (n <= 16) {
        (void)decode_frames(e, *pic, "fuzz");
    }
}

void fuzz_palette(std::span<const std::uint8_t> e) {
    const auto pe = parse_palette_entry(e, "fuzz");
    if (pe.has_value()) {
        (void)to_palette(pe->colours);
    }
}

void fuzz_font(std::span<const std::uint8_t> e) {
    const auto ff = parse_font_file(e, "fuzz");
    if (!ff.has_value()) {
        return;
    }
    for (std::size_t font = 0; font < kFontCount; ++font) {
        for (std::size_t code = 0; code < 256; code += 5) {
            (void)decode_glyph(*ff, font, code, "fuzz");
        }
        const std::array<std::uint8_t, kFontColourSlots> colours{1, 2, 3, 4, 5, 6, 7, 8};
        (void)render_styled(*ff, font, e.subspan(0, std::min<std::size_t>(e.size(), 12)), colours,
                            static_cast<unsigned>(e[0] % 6), 9, "fuzz");
    }
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::span<const std::uint8_t> entry(data + 1, size - 1);
    switch (data[0] % 3) {
        case 0:
            fuzz_picture(entry);
            break;
        case 1:
            fuzz_palette(entry);
            break;
        default:
            fuzz_font(entry);
            break;
    }
    return 0;
}
