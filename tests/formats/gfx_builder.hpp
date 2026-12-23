// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Synthetic picture, palette and font entries for tests (no game data). Written independently of the production
// decoder on purpose, following the specs in docs/re/formats/lbx-images.md, lbx-palettes.md and lbx-fonts.md.
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "lbx_builder.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::test {

using formats::Bytes;

// RLE frame: u16 1, u16 first row, records, end record (0, 1000).
class RleFrame {
public:
    explicit RleFrame(std::uint16_t first_row = 0) {
        put(b_, 1, 2);
        put(b_, first_row, 2);
    }
    RleFrame& run(std::uint16_t skip, const Bytes& pixels) {
        put(b_, pixels.size(), 2);
        put(b_, skip, 2);
        b_.insert(b_.end(), pixels.begin(), pixels.end());
        if ((pixels.size() & 1U) != 0) {
            b_.push_back(0);
        }
        return *this;
    }
    RleFrame& down(std::uint16_t rows) {
        put(b_, 0, 2);
        put(b_, rows, 2);
        return *this;
    }
    [[nodiscard]] Bytes done() {
        down(1000);
        return b_;
    }

private:
    Bytes b_;
};

// The palette part of a picture entry: first colour index and the colours.
struct PartSpec {
    std::int16_t start = 0;
    std::vector<std::array<std::uint8_t, 3>> colours;
};

// Picture entry: header, offset table, optional palette part (flag 0x10 is set by this function), frames.
inline Bytes make_picture(std::uint16_t w, std::uint16_t h, const std::vector<Bytes>& frames, std::uint8_t flags = 0,
                          std::uint8_t loop = 0, std::uint8_t key = 0, const std::optional<PartSpec>& part = {}) {
    if (part) {
        flags |= 0x10;
    }
    Bytes e;
    put(e, w, 2);
    put(e, h, 2);
    put(e, 0, 2);
    put(e, frames.size(), 2);
    put(e, loop, 1);
    put(e, key, 1);
    put(e, 0, 1);
    put(e, flags, 1);
    Bytes part_bytes;
    if (part) {
        put(part_bytes, static_cast<std::uint16_t>(part->start), 2);
        put(part_bytes, part->colours.size(), 2);
        for (const auto& c : part->colours) {
            part_bytes.push_back(0);
            part_bytes.insert(part_bytes.end(), c.begin(), c.end());
        }
    }
    std::uint64_t pos = 12 + 4 * (frames.size() + 1) + part_bytes.size();
    for (const Bytes& f : frames) {
        put(e, pos, 4);
        pos += f.size();
    }
    put(e, pos, 4);
    e.insert(e.end(), part_bytes.begin(), part_bytes.end());
    for (const Bytes& f : frames) {
        e.insert(e.end(), f.begin(), f.end());
    }
    return e;
}

// Palette entry: colour c = (c % 64, (c * 2) % 64, (c * 3) % 64), mark 1; cursor k pixel 0 = k + 1, the rest 0.
inline Bytes make_palette_entry() {
    Bytes e;
    for (unsigned c = 0; c < 256; ++c) {
        e.push_back(1);
        e.push_back(static_cast<std::uint8_t>(c % 64));
        e.push_back(static_cast<std::uint8_t>((c * 2) % 64));
        e.push_back(static_cast<std::uint8_t>((c * 3) % 64));
    }
    for (unsigned k = 0; k < 20; ++k) {
        Bytes cursor(24 * 24, 0);
        cursor[0] = static_cast<std::uint8_t>(k + 1);
        e.insert(e.end(), cursor.begin(), cursor.end());
    }
    return e;
}

// Font entry with blend colours, font 0 (height 2, hspace 1, vspace 1) holding the glyphs of 'A' (width 3) and
// 'B' (width 2, one pixel right of its advance width), and the rest empty.
//   A row 0: slot 0 at x0, skip 1, slot 1 at x2     row 1: skip 2, slot 0 at x2
//   B row 0: slot 2 at x0                            row 1: skip 3, slot 0 at x3 (beyond the width)
inline Bytes make_font_entry() {
    Bytes e(0x239C, 0);
    for (unsigned i = 0; i < 16; ++i) {
        e[4 * i] = static_cast<std::uint8_t>(10 * i);  // percent
        e[4 * i + 1] = static_cast<std::uint8_t>(i);
        e[4 * i + 2] = static_cast<std::uint8_t>(2 * i);
        e[4 * i + 3] = static_cast<std::uint8_t>(3 * i);
    }
    const auto set16 = [&](std::size_t at, std::int16_t v) {
        e[at] = static_cast<std::uint8_t>(v & 0xFF);
        e[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    const std::size_t base = 64;
    set16(base + 1324, 2);  // height of font 0
    set16(base + 1340, 1);  // hspace
    set16(base + 1356, 1);  // vspace
    e[base + 1372 + 'A'] = 3;
    e[base + 1372 + 'B'] = 2;
    const Bytes glyphs{0x01, 0x81, 0x02, 0x80, 0x82, 0x01, 0x80,  // A: 7 bytes
                       0x03, 0x80, 0x83, 0x01, 0x80};             // B
    const auto set32 = [&](std::size_t at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            e[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
        }
    };
    set32(base + 2908 + 4 * 'A', 0);
    set32(base + 2908 + 4 * 'B', 7);
    e.insert(e.end(), glyphs.begin(), glyphs.end());
    return e;
}

}  // namespace openmoo2::test
