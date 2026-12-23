// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Synthetic text tables and WAV entries for tests (no game data).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "lbx_builder.hpp"

namespace openmoo2::test {

// u16 count, u16 size, payload padded with `fill` up to count * size.
inline formats::Bytes make_table(std::uint16_t count, std::uint16_t size, std::string_view payload,
                                 std::uint8_t fill = 0) {
    formats::Bytes b;
    put(b, count, 2);
    put(b, size, 2);
    b.insert(b.end(), payload.begin(), payload.end());
    b.resize(4 + static_cast<std::size_t>(count) * size, fill);
    return b;
}

// A diplomacy entry: flag, used count, slots of 200 bytes (up to 26).
inline formats::Bytes make_diplomacy(std::uint8_t flag, const std::vector<std::string>& slots) {
    std::string payload;
    payload += static_cast<char>(flag);
    payload += static_cast<char>(slots.size());
    for (const std::string& s : slots) {
        payload += s;
        payload.append(200 - s.size(), '\0');
    }
    return make_table(1, 5202, payload);
}

// RIFF/WAVE, PCM, with optional extra chunks after the data.
inline formats::Bytes make_wav(std::uint16_t channels, std::uint32_t rate, std::uint16_t bits, std::size_t data_bytes,
                               // A RIFF WAVE entry with a format and a data chunk; `extra` goes in between.
                               const formats::Bytes& extra = {}) {
    formats::Bytes body = bytes_of("WAVE");
    const formats::Bytes fmt_tag = bytes_of("fmt ");
    body.insert(body.end(), fmt_tag.begin(), fmt_tag.end());
    put(body, 16, 4);
    put(body, 1, 2);
    put(body, channels, 2);
    put(body, rate, 4);
    put(body, static_cast<std::uint64_t>(rate) * channels * bits / 8, 4);
    put(body, static_cast<std::uint64_t>(channels) * bits / 8, 2);
    put(body, bits, 2);
    const formats::Bytes data_tag = bytes_of("data");
    body.insert(body.end(), data_tag.begin(), data_tag.end());
    put(body, data_bytes, 4);
    body.insert(body.end(), data_bytes, 0x80);
    if ((data_bytes & 1U) != 0) {
        body.push_back(0);
    }
    body.insert(body.end(), extra.begin(), extra.end());
    formats::Bytes out = bytes_of("RIFF");
    put(out, body.size(), 4);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// 20-byte NUL padded names, padded to `slots` slots.
inline formats::Bytes make_name_list(const std::vector<std::string>& names, std::size_t slots) {
    formats::Bytes b;
    for (const std::string& n : names) {
        b.insert(b.end(), n.begin(), n.end());
        b.insert(b.end(), 20 - n.size(), 0);
    }
    b.resize(slots * 20, 0);
    return b;
}

}  // namespace openmoo2::test
