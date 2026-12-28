// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// FLAC files for the tests, made here from the published description of the format (RFC 9639): a tone, packed in each
// of the ways the format knows. No code of others, so the reader is not tested against itself.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <string_view>
#include <vector>

#include "wav_builder.hpp"

namespace openmoo2::test {

enum class FlacWay : std::uint8_t { verbatim, fixed, predicted };

struct Flac {
    Tone tone{};  // its bits: 8 to 24
    FlacWay way = FlacWay::fixed;
    std::uint32_t block = 1024;  // frames in one block
    bool side = false;           // stereo as the left channel and the difference
    bool says_length = true;     // else its head leaves that open
    bool wrong_sums = false;     // of every block
};

// Bits, the highest first.
struct BitWriter {
    std::vector<std::uint8_t> bytes{};
    unsigned used = 0;  // of the last byte
    void put(std::uint64_t value, unsigned bits) {
        while (bits-- > 0) {
            if (used == 0) {
                bytes.push_back(0);
            }
            bytes.back() = static_cast<std::uint8_t>(bytes.back() | ((value >> bits & 1U) << (7 - used)));
            used = (used + 1) % 8;
        }
    }
    void put_signed(std::int64_t value, unsigned bits) {
        put(static_cast<std::uint64_t>(value) & ((std::uint64_t{1} << bits) - 1), bits);
    }
    void fill() { used = 0; }
};

inline std::uint8_t flac_crc8(std::span<const std::uint8_t> bytes) {
    unsigned crc = 0;
    for (const std::uint8_t b : bytes) {
        crc ^= b;
        for (int i = 0; i < 8; ++i) {
            crc = (crc << 1 ^ ((crc & 0x80U) != 0 ? 0x07U : 0U)) & 0xFFU;
        }
    }
    return static_cast<std::uint8_t>(crc);
}
inline std::uint16_t flac_crc16(std::span<const std::uint8_t> bytes) {
    unsigned crc = 0;
    for (const std::uint8_t b : bytes) {
        crc ^= static_cast<unsigned>(b) << 8;
        for (int i = 0; i < 8; ++i) {
            crc = (crc << 1 ^ ((crc & 0x8000U) != 0 ? 0x8005U : 0U)) & 0xFFFFU;
        }
    }
    return static_cast<std::uint16_t>(crc);
}

// The samples of one channel; the second one is half as strong, so that a mix-up would show.
inline std::vector<std::int32_t> flac_samples(const Tone& t, std::uint16_t channel = 0) {
    std::vector<std::int32_t> out;
    const auto frames = static_cast<std::uint32_t>(std::lround(t.seconds * t.rate));
    const double full = static_cast<double>((1 << (t.bits - 1)) - 1) * t.strength / (channel + 1);
    for (std::uint32_t n = 0; n < frames; ++n) {
        out.push_back(
            static_cast<std::int32_t>(std::lround(full * std::sin(2.0 * std::numbers::pi * t.pitch * n / t.rate))));
    }
    return out;
}

// What a prediction left over, as Rice codes in one part.
inline void put_flac_rest(BitWriter& w, std::span<const std::int64_t> rest, unsigned order_of_parts = 0) {
    std::uint64_t sum = 0;
    for (const std::int64_t r : rest) {
        sum += static_cast<std::uint64_t>(r < 0 ? -r : r);
    }
    unsigned k = 0;
    while (k < 14 && (std::uint64_t{rest.size()} << k) < sum) {
        ++k;
    }
    w.put(0, 2);  // codes with 4 bits for k
    w.put(order_of_parts, 4);
    w.put(k, 4);
    for (const std::int64_t r : rest) {
        const std::uint64_t u = r < 0 ? static_cast<std::uint64_t>(-r) * 2 - 1 : static_cast<std::uint64_t>(r) * 2;
        for (std::uint64_t n = 0; n < u >> k; ++n) {
            w.put(0, 1);
        }
        w.put(1, 1);
        w.put(u & ((std::uint64_t{1} << k) - 1), k);
    }
}

// One channel of a block.
inline void put_flac_channel(BitWriter& w, const Flac& f, std::span<const std::int32_t> x, unsigned bits) {
    constexpr std::size_t kOrder = 2;
    if (std::ranges::all_of(x, [&](std::int32_t s) { return s == x[0]; })) {
        w.put(0, 8);
        w.put_signed(x[0], bits);
        return;
    }
    if (f.way == FlacWay::verbatim || x.size() <= kOrder) {
        w.put(1U << 1, 8);
        for (const std::int32_t s : x) {
            w.put_signed(s, bits);
        }
        return;
    }
    // A sine wave follows from its last two samples: 2 cos(step) times the last one, minus the one before.
    constexpr unsigned kPrecision = 14, kShift = 11;
    const auto first = static_cast<std::int64_t>(
        std::lround(2.0 * std::cos(2.0 * std::numbers::pi * f.tone.pitch / f.tone.rate) * (1 << kShift)));
    const std::int64_t second = -(std::int64_t{1} << kShift);
    const bool fixed = f.way == FlacWay::fixed;
    w.put((fixed ? 8U + kOrder : 32U + kOrder - 1) << 1, 8);
    for (const std::int32_t s : x.first(kOrder)) {
        w.put_signed(s, bits);
    }
    if (!fixed) {
        w.put(kPrecision - 1, 4);
        w.put(kShift, 5);
        w.put_signed(first, kPrecision);
        w.put_signed(second, kPrecision);
    }
    std::vector<std::int64_t> rest;
    for (std::size_t n = kOrder; n < x.size(); ++n) {
        const std::int64_t a = x[n - 1], b = x[n - 2];
        rest.push_back(x[n] - (fixed ? 2 * a - b : (first * a + second * b) >> kShift));
    }
    put_flac_rest(w, rest);
}

// A part before the sound: its head and what is in it.
inline void put_flac_part(std::vector<std::uint8_t>& out, unsigned kind, const std::vector<std::uint8_t>& body,
                          bool last) {
    BitWriter w;
    w.put(last ? 1 : 0, 1);
    w.put(kind, 7);
    w.put(body.size(), 24);
    out.insert(out.end(), w.bytes.begin(), w.bytes.end());
    out.insert(out.end(), body.begin(), body.end());
}

// The part that says how the sound lies.
inline std::vector<std::uint8_t> flac_form(const Flac& f, std::uint64_t frames) {
    BitWriter w;
    w.put(f.block, 16);
    w.put(f.block, 16);
    w.put(0, 48);
    w.put(f.tone.rate, 20);
    w.put(f.tone.channels - 1U, 3);
    w.put(f.tone.bits - 1U, 5);
    w.put(f.says_length ? frames : 0, 36);
    w.bytes.resize(34);  // no check sum of the samples
    return w.bytes;
}

// All blocks.
inline std::vector<std::uint8_t> flac_blocks(const Flac& f) {
    std::vector<std::uint8_t> out;
    std::vector<std::vector<std::int32_t>> channels;
    for (std::uint16_t c = 0; c < f.tone.channels; ++c) {
        channels.push_back(flac_samples(f.tone, c));
    }
    const std::size_t frames = channels[0].size();
    for (std::size_t at = 0, number = 0; at < frames; at += f.block, ++number) {
        const std::size_t n = std::min<std::size_t>(f.block, frames - at);
        BitWriter w;
        w.put(0xFFF8, 16);
        w.put(7, 4);  // the size of the block follows in 16 bits
        w.put(0, 4);  // the rate stands in the head of the file
        w.put(f.side ? 8U : f.tone.channels - 1U, 4);
        w.put(0, 4);          // so do the bits
        if (number < 0x80) {  // as in UTF-8
            w.put(number, 8);
        } else if (number < 0x800) {
            w.put(0xC0 | number >> 6, 8);
            w.put(0x80 | (number & 0x3F), 8);
        } else {
            w.put(0xE0 | number >> 12, 8);
            w.put(0x80 | (number >> 6 & 0x3F), 8);
            w.put(0x80 | (number & 0x3F), 8);
        }
        w.put(n - 1, 16);
        w.put(flac_crc8(w.bytes), 8);
        for (std::size_t c = 0; c < channels.size(); ++c) {
            const bool side = f.side && c == 1;
            std::vector<std::int32_t> x(channels[c].begin() + static_cast<std::ptrdiff_t>(at),
                                        channels[c].begin() + static_cast<std::ptrdiff_t>(at + n));
            for (std::size_t i = 0; side && i < n; ++i) {
                x[i] = channels[0][at + i] - x[i];
            }
            put_flac_channel(w, f, x, f.tone.bits + (side ? 1U : 0U));
        }
        w.fill();
        w.put(flac_crc16(w.bytes) ^ (f.wrong_sums ? 1U : 0U), 16);
        out.insert(out.end(), w.bytes.begin(), w.bytes.end());
    }
    return out;
}

inline std::vector<std::uint8_t> flac(const Flac& f) {
    std::vector<std::uint8_t> out;
    put_text(out, "fLaC");
    put_flac_part(out, 0, flac_form(f, flac_samples(f.tone).size()), true);
    const std::vector<std::uint8_t> blocks = flac_blocks(f);
    out.insert(out.end(), blocks.begin(), blocks.end());
    return out;
}

}  // namespace openmoo2::test
