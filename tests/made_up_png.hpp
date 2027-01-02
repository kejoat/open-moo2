// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// PNG files of any kind of colour for the tests, also with transparency, which the program itself never writes.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::test {

struct MadePng {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint8_t depth = 8;
    std::uint8_t colour_type = 6;             // 0 grey, 2 colours, 3 list, 4 grey + cover, 6 colours + cover
    std::vector<std::uint8_t> pixels{};       // row by row, without the filter bytes
    std::vector<std::uint8_t> colours{};      // PLTE; empty = none
    std::vector<std::uint8_t> transparent{};  // tRNS; empty = none
};

inline std::vector<std::uint8_t> png_file(const MadePng& png) {
    using ByteList = std::vector<std::uint8_t>;
    const auto be32 = [](ByteList& out, std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>((v >> shift) & 0xFFU));
        }
    };
    ByteList out{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const auto chunk = [&](std::string_view tag, const ByteList& body) {
        be32(out, static_cast<std::uint32_t>(body.size()));
        ByteList all(tag.begin(), tag.end());
        all.insert(all.end(), body.begin(), body.end());
        std::uint32_t crc = 0xFFFFFFFFU;
        for (const std::uint8_t b : all) {
            crc ^= b;
            for (int k = 0; k < 8; ++k) {
                crc = (crc & 1U) != 0 ? 0xEDB88320U ^ (crc >> 1U) : crc >> 1U;
            }
        }
        out.insert(out.end(), all.begin(), all.end());
        be32(out, crc ^ 0xFFFFFFFFU);
    };
    ByteList head;
    be32(head, png.width);
    be32(head, png.height);
    head.insert(head.end(), {png.depth, png.colour_type, 0, 0, 0});
    chunk("IHDR", head);
    if (!png.colours.empty()) {
        chunk("PLTE", png.colours);
    }
    if (!png.transparent.empty()) {
        chunk("tRNS", png.transparent);
    }
    ByteList raw;
    const std::size_t row = png.height == 0 ? 0 : png.pixels.size() / png.height;
    for (std::size_t y = 0; y < png.height && row > 0; ++y) {
        raw.push_back(0);
        const auto from = png.pixels.begin() + static_cast<std::ptrdiff_t>(y * row);
        raw.insert(raw.end(), from, from + static_cast<std::ptrdiff_t>(row));
    }
    // Unpacked blocks and their check sum (RFC 1950, 1951).
    ByteList packed{0x78, 0x01};
    for (std::size_t at = 0; at == 0 || at < raw.size(); at += 65535) {
        const std::size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        packed.push_back(at + n >= raw.size() ? 1 : 0);
        for (const std::size_t v : {n, ~n}) {
            packed.push_back(static_cast<std::uint8_t>(v & 0xFFU));
            packed.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
        }
        packed.insert(packed.end(), raw.begin() + static_cast<std::ptrdiff_t>(at),
                      raw.begin() + static_cast<std::ptrdiff_t>(at + n));
    }
    std::uint32_t a = 1, b = 0;
    for (const std::uint8_t v : raw) {
        a = (a + v) % 65521U;
        b = (b + a) % 65521U;
    }
    be32(packed, (b << 16U) | a);
    chunk("IDAT", packed);
    chunk("IEND", {});
    return out;
}

// A square of one colour (red, green, blue, cover).
inline std::vector<std::uint8_t> square_png(std::uint32_t side, const std::vector<std::uint8_t>& colour) {
    MadePng png{.width = side, .height = side};
    for (std::size_t i = 0; i < std::size_t{side} * side; ++i) {
        png.pixels.insert(png.pixels.end(), colour.begin(), colour.end());
    }
    return png_file(png);
}

}  // namespace openmoo2::test
