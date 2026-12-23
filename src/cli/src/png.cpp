// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/png.hpp"

#include <algorithm>
#include <array>

namespace openmoo2::cli {
namespace {

using Bytes = std::vector<std::uint8_t>;

// CRC-32 table of the PNG chunks.
const std::array<std::uint32_t, 256>& crc_table() {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            }
            t[n] = c;
        }
        return t;
    }();
    return table;
}

// A big-endian number and a PNG chunk.
void put_be32(Bytes& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>((v >> shift) & 0xFFU));
    }
}

void add_chunk(Bytes& png, const char (&tag)[5], const Bytes& data) {
    put_be32(png, static_cast<std::uint32_t>(data.size()));
    Bytes body(tag, tag + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    put_be32(png, crc32(body));
}

}  // namespace

std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t seed) noexcept {
    std::uint32_t c = seed ^ 0xFFFFFFFFU;
    for (const std::uint8_t b : data) {
        c = crc_table()[(c ^ b) & 0xFFU] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFU;
}

std::uint32_t adler32(std::span<const std::uint8_t> data) noexcept {
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t v : data) {
        a = (a + v) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16) | a;
}

// An RGBA picture as a PNG with stored (uncompressed) blocks.
Bytes encode_png_rgba(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgba) {
    const std::size_t stride = std::size_t{width} * 4;
    if (width == 0 || height == 0 || rgba.size() != stride * height) {
        return {};
    }
    // Scanlines with filter byte 0.
    Bytes raw;
    raw.reserve((stride + 1) * height);
    for (std::size_t y = 0; y < height; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(y * stride),
                   rgba.begin() + static_cast<std::ptrdiff_t>((y + 1) * stride));
    }
    // zlib stream: header, stored blocks of at most 65535 bytes, Adler-32.
    Bytes z{0x78, 0x01};
    std::size_t pos = 0;
    do {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
        const bool last = pos + n == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n & 0xFFU));
        z.push_back(static_cast<std::uint8_t>(n >> 8));
        z.push_back(static_cast<std::uint8_t>(~n & 0xFFU));
        z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFFU));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                 raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
    } while (pos < raw.size());
    put_be32(z, adler32(raw));

    Bytes png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    Bytes ihdr;
    put_be32(ihdr, width);
    put_be32(ihdr, height);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8 bit, RGBA, deflate, no filter method variation, no interlace
    add_chunk(png, "IHDR", ihdr);
    add_chunk(png, "IDAT", z);
    add_chunk(png, "IEND", {});
    return png;
}

}  // namespace openmoo2::cli
