// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// WAV files for the tests, made here: a tone of a pitch and strength, in every form the game reads.
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>
#include <vector>

namespace openmoo2::test {

struct Tone {
    std::uint32_t rate = 22050;
    std::uint16_t channels = 1;
    std::uint16_t bits = 16;
    double seconds = 0.5;
    double strength = 0.5;  // of full scale
    double pitch = 441.0;   // Hz
};

inline void put_le(std::vector<std::uint8_t>& out, std::uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}
inline void put_text(std::vector<std::uint8_t>& out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
}

// A chunk of a WAV file with its head.
inline void put_chunk(std::vector<std::uint8_t>& out, std::string_view tag, const std::vector<std::uint8_t>& body) {
    put_text(out, tag);
    put_le(out, body.size(), 4);
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() % 2 != 0) {
        out.push_back(0);
    }
}

inline std::vector<std::uint8_t> wav_form(const Tone& t, std::uint16_t kind = 1) {
    std::vector<std::uint8_t> form;
    const std::uint32_t block = std::uint32_t{t.channels} * t.bits / 8;
    put_le(form, kind, 2);
    put_le(form, t.channels, 2);
    put_le(form, t.rate, 4);
    put_le(form, std::uint64_t{t.rate} * block, 4);
    put_le(form, block, 2);
    put_le(form, t.bits, 2);
    return form;
}

inline std::vector<std::uint8_t> tone_samples(const Tone& t) {
    std::vector<std::uint8_t> out;
    const auto frames = static_cast<std::uint32_t>(std::lround(t.seconds * t.rate));
    for (std::uint32_t n = 0; n < frames; ++n) {
        const double wave = t.strength * std::sin(2.0 * std::numbers::pi * t.pitch * n / t.rate);
        for (std::uint16_t c = 0; c < t.channels; ++c) {
            if (t.bits == 8) {
                put_le(out, static_cast<std::uint64_t>(std::lround(128.0 + wave * 127.0)), 1);
            } else {
                put_le(out, static_cast<std::uint64_t>(std::lround(wave * 32767.0)), t.bits / 8);
            }
        }
    }
    return out;
}

// The parts as one file.
inline std::vector<std::uint8_t> wav_of(const std::vector<std::uint8_t>& chunks) {
    std::vector<std::uint8_t> out;
    put_text(out, "RIFF");
    put_le(out, chunks.size() + 4, 4);
    put_text(out, "WAVE");
    out.insert(out.end(), chunks.begin(), chunks.end());
    return out;
}

inline std::vector<std::uint8_t> wav(const Tone& t) {
    std::vector<std::uint8_t> chunks;
    put_chunk(chunks, "fmt ", wav_form(t));
    put_chunk(chunks, "data", tone_samples(t));
    return wav_of(chunks);
}

}  // namespace openmoo2::test
