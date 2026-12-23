// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Synthetic LBX files for tests (no game data). Written independently of the production serialiser on purpose.
#include <cstdint>
#include <string_view>
#include <vector>

#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::test {

// Appends `v` little-endian in `width` bytes.
inline void put(formats::Bytes& b, std::uint64_t v, int width) {
    for (int i = 0; i < width; ++i) {
        b.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    }
}

// The characters of a string as bytes.
inline formats::Bytes bytes_of(std::string_view s) {
    return {s.begin(), s.end()};
}

// Archive with `entries`, header region padded to `data_start` bytes with `pad_byte` (default as in the real files:
// 2048), plus `tail` after the last entry.
inline formats::Bytes make_lbx(const std::vector<formats::Bytes>& entries, std::uint8_t pad_byte = 0x5A,
                               // An archive of the given entries: header with count and offsets, the data from
                               // `data_start`, then `tail`.
                               std::size_t data_start = 2048, const formats::Bytes& tail = {}) {
    formats::Bytes b;
    put(b, entries.size(), 2);
    put(b, 0xFEAD, 4);
    put(b, 0, 2);
    std::uint64_t pos = data_start;
    put(b, pos, 4);
    for (const auto& e : entries) {
        pos += e.size();
        put(b, pos, 4);
    }
    b.resize(data_start, pad_byte);
    for (const auto& e : entries) {
        b.insert(b.end(), e.begin(), e.end());
    }
    b.insert(b.end(), tail.begin(), tail.end());
    return b;
}

// Image entry in the layout of the survey: w, h, 0, frames, ?, flags, offsets[frames + 1], one byte of pixels per
// frame.
inline formats::Bytes make_image_entry(std::uint16_t w, std::uint16_t h, std::uint16_t frames) {
    formats::Bytes e;
    put(e, w, 2);
    put(e, h, 2);
    put(e, 0, 2);
    put(e, frames, 2);
    put(e, 0, 2);
    put(e, 0, 2);
    const std::uint32_t table = 12 + 4 * (frames + 1u);
    for (std::uint32_t i = 0; i <= frames; ++i) {
        put(e, table + i, 4);
    }
    e.resize(table + frames, 7);
    return e;
}

// A text table entry: record count and size, then records filled with one byte.
inline formats::Bytes make_text_table(std::uint16_t count, std::uint16_t size, std::uint8_t fill) {
    formats::Bytes e;
    put(e, count, 2);
    put(e, size, 2);
    e.resize(4u + static_cast<std::size_t>(count) * size, fill);
    return e;
}

// The header of a Smacker video, as far as the listing reads it.
inline formats::Bytes make_smacker(std::string_view sig, std::uint32_t w, std::uint32_t h, std::uint32_t frames) {
    formats::Bytes b = bytes_of(sig);
    put(b, w, 4);
    put(b, h, 4);
    put(b, frames, 4);
    b.resize(40, 0);
    return b;
}

}  // namespace openmoo2::test
