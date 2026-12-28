// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Builder of synthetic zip archives for the tests (no game data): entries are stored, or carry caller-supplied raw
// deflate bytes (made with an independent compressor and embedded in the test).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/formats/zip.hpp"

namespace openmoo2::test {

// One entry of the archive to build.
struct ZipItem {
    std::string name;
    std::vector<std::uint8_t> data{};      // the real content (size and CRC are taken from it)
    std::vector<std::uint8_t> deflated{};  // empty: stored; else the raw deflate stream of `data`
};

// Appends a little-endian value.
inline void put16(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.push_back(static_cast<std::uint8_t>(x));
    v.push_back(static_cast<std::uint8_t>(x >> 8));
}
inline void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    put16(v, x);
    put16(v, x >> 16);
}

// `data` as a raw deflate stream: one block with the fixed codes and every byte by itself. It gets no smaller, but it
// has to be unpacked like any other.
inline std::vector<std::uint8_t> packed_plainly(const std::vector<std::uint8_t>& data) {
    std::vector<std::uint8_t> out;
    out.reserve(data.size() + data.size() / 8 + 8);
    std::uint32_t waiting = 0;
    unsigned count = 0;
    const auto bit = [&](std::uint32_t b) {
        waiting |= b << count;
        if (++count == 8) {
            out.push_back(static_cast<std::uint8_t>(waiting));
            waiting = count = 0;
        }
    };
    const auto code = [&](std::uint32_t value, unsigned length) {  // the highest bit first
        while (length-- > 0) {
            bit((value >> length) & 1U);
        }
    };
    bit(1);  // the last block
    bit(1);  // fixed codes: 01, the lowest bit first
    bit(0);
    for (const std::uint8_t b : data) {
        if (b < 144) {
            code(0x30U + b, 8);
        } else {
            code(0x190U + b - 144U, 9);
        }
    }
    code(0, 7);
    while (count != 0) {
        bit(0);
    }
    return out;
}

// The whole archive; `crc_xor` falsifies the stored checksum of every entry.
inline std::vector<std::uint8_t> build_zip(const std::vector<ZipItem>& items, std::uint32_t crc_xor = 0) {
    std::vector<std::uint8_t> out;
    std::vector<std::uint8_t> central;
    for (const ZipItem& it : items) {
        const auto offset = static_cast<std::uint32_t>(out.size());
        const bool stored = it.deflated.empty();
        const std::vector<std::uint8_t>& body = stored ? it.data : it.deflated;
        const std::uint32_t crc = openmoo2::formats::crc32_of(it.data) ^ crc_xor;
        const std::uint16_t method = stored ? 0 : 8;
        put32(out, 0x04034B50U);
        put16(out, 20);
        put16(out, 0);
        put16(out, method);
        put32(out, 0);  // time and date
        put32(out, crc);
        put32(out, static_cast<std::uint32_t>(body.size()));
        put32(out, static_cast<std::uint32_t>(it.data.size()));
        put16(out, static_cast<std::uint32_t>(it.name.size()));
        put16(out, 0);
        out.insert(out.end(), it.name.begin(), it.name.end());
        out.insert(out.end(), body.begin(), body.end());

        put32(central, 0x02014B50U);
        put16(central, 20);
        put16(central, 20);
        put16(central, 0);
        put16(central, method);
        put32(central, 0);
        put32(central, crc);
        put32(central, static_cast<std::uint32_t>(body.size()));
        put32(central, static_cast<std::uint32_t>(it.data.size()));
        put16(central, static_cast<std::uint32_t>(it.name.size()));
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        central.insert(central.end(), it.name.begin(), it.name.end());
    }
    const auto cd_offset = static_cast<std::uint32_t>(out.size());
    out.insert(out.end(), central.begin(), central.end());
    put32(out, 0x06054B50U);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<std::uint32_t>(items.size()));
    put16(out, static_cast<std::uint32_t>(items.size()));
    put32(out, static_cast<std::uint32_t>(central.size()));
    put32(out, cd_offset);
    put16(out, 0);
    return out;
}

}  // namespace openmoo2::test
