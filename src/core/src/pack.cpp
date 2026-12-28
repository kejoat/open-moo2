// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The packer of pack.hpp. The packed form is a row of steps: one byte with two half bytes (how many plain bytes follow,
// how many bytes are repeated less kLeast), the plain bytes, and how far back the repeated ones begin (two bytes, low
// one first). A half byte of 15 goes on in further bytes, up to the first that is not 255. The last step repeats
// nothing and ends with its plain bytes.
#include "openmoo2/core/pack.hpp"

#include <algorithm>
#include <cstring>

namespace openmoo2 {
namespace {

constexpr std::size_t kLeast = 4;         // shorter repeats are not worth a step
constexpr std::size_t kFarthest = 65535;  // two bytes
constexpr std::size_t kHalf = 15;         // the largest half byte
constexpr unsigned kPlaceBits = 16;       // of the table of places

std::uint32_t four_bytes(const std::uint8_t* at) noexcept {
    std::uint32_t out = 0;
    std::memcpy(&out, at, sizeof(out));
    return out;
}

// The rest of a number whose half byte is full.
void put_rest(std::vector<std::uint8_t>& out, std::size_t value) {
    if (value < kHalf) {
        return;
    }
    for (value -= kHalf; value >= 255; value -= 255) {
        out.push_back(255);
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

// One step: the plain bytes, then `repeated` bytes from `back` bytes before. The last step has neither of the two.
void put_step(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> plain, std::size_t repeated,
              std::size_t back) {
    const std::size_t more = repeated == 0 ? 0 : repeated - kLeast;
    out.push_back(static_cast<std::uint8_t>(std::min(plain.size(), kHalf) << 4U | std::min(more, kHalf)));
    put_rest(out, plain.size());
    out.insert(out.end(), plain.begin(), plain.end());
    if (repeated != 0) {
        out.push_back(static_cast<std::uint8_t>(back & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(back >> 8U));
        put_rest(out, more);
    }
}

}  // namespace

std::vector<std::uint8_t> pack_bytes(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> out;
    out.reserve(data.size() / 2 + 16);
    // For four bytes: one more than the last place where such ones stood. Others can have the same number in the table,
    // so the bytes themselves decide.
    std::vector<std::uint32_t> places(std::size_t{1} << kPlaceBits, 0);
    std::size_t plain = 0;  // the first byte that no step has yet
    std::size_t at = 0;
    while (at + kLeast <= data.size()) {
        const std::uint32_t four = four_bytes(&data[at]);
        std::uint32_t& place = places[(four * 2654435761U) >> (32U - kPlaceBits)];
        const std::size_t before = place;
        place = static_cast<std::uint32_t>(at + 1);
        if (before == 0 || at + 1 - before > kFarthest || four_bytes(&data[before - 1]) != four) {
            ++at;
            continue;
        }
        std::size_t length = kLeast;
        while (at + length < data.size() && data[before - 1 + length] == data[at + length]) {
            ++length;
        }
        put_step(out, data.subspan(plain, at - plain), length, at + 1 - before);
        at += length;
        plain = at;
    }
    put_step(out, data.subspan(plain), 0, 0);
    return out;
}

bool unpack_bytes(std::span<const std::uint8_t> packed, std::size_t size, std::vector<std::uint8_t>& out) {
    // One packed byte stands for at most 255, so a wrong size costs no memory.
    if (size / 255 > packed.size()) {
        return false;
    }
    const std::size_t begin = out.size();
    out.resize(begin + size);
    std::uint8_t* const to = out.data() + begin;
    std::size_t done = 0;  // of the `size` bytes
    std::size_t at = 0;
    // The rest of a number whose half byte was full; false at the end of the data.
    const auto rest = [&](std::size_t& value) {
        if (value < kHalf) {
            return true;
        }
        while (at < packed.size() && value <= size) {
            const std::uint8_t b = packed[at++];
            value += b;
            if (b != 255) {
                return true;
            }
        }
        return false;
    };
    while (at < packed.size()) {
        const std::uint8_t step = packed[at++];
        std::size_t plain = step >> 4U;
        if (!rest(plain) || plain > packed.size() - at || plain > size - done) {
            return false;
        }
        std::copy_n(packed.data() + at, plain, to + done);
        done += plain;
        at += plain;
        if (at == packed.size()) {
            return (step & kHalf) == 0 && done == size;
        }
        if (packed.size() - at < 2) {
            return false;
        }
        const std::size_t back = packed[at] | std::size_t{packed[at + 1]} << 8U;
        at += 2;
        std::size_t repeated = step & kHalf;
        if (!rest(repeated)) {
            return false;
        }
        repeated += kLeast;
        if (back == 0 || back > done || repeated > size - done) {
            return false;
        }
        // Byte by byte: what is repeated may reach into itself.
        for (const std::size_t end = done + repeated; done < end; ++done) {
            to[done] = to[done - back];
        }
    }
    return false;  // the last step is missing
}

}  // namespace openmoo2
