// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the WAV files of mods and of the player (#1883): any bytes are a sound whose samples lie wholly
// in the file, or an error; reading and measuring it never leaves the file. Seeds: py -3 -I
// tests/fuzz/make_sound_seeds.py
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "openmoo2/audio/own_sound.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    for (const bool music : {false, true}) {
        const auto file = std::make_shared<formats::MemorySource>("fuzz", std::span{data, size});
        const auto sound = audio::OwnSound::open(file, music);
        if (!sound) {
            if (sound.error().en.empty() || sound.error().de.empty()) {
                __builtin_trap();
            }
            continue;
        }
        const formats::WavShape& shape = (*sound)->shape();
        const std::uint32_t most = music ? formats::kLongestMusicSeconds : formats::kLongestEffectSeconds;
        if (shape.frames() == 0 || shape.data_at + shape.data_bytes > size ||
            shape.frames() > std::uint64_t{most} * shape.rate || shape.rate > formats::kHighestSoundRate) {
            __builtin_trap();
        }
        const double loud = (*sound)->loudness();
        if (!(loud >= 0.0 && loud <= 1.0)) {
            __builtin_trap();
        }
        std::vector<float> out;
        const auto frames = static_cast<std::size_t>(shape.frames());
        if (!(*sound)->read(0, frames, 1.0F, out) || out.size() != frames * shape.channels ||
            (*sound)->read(1, frames, 1.0F, out)) {
            __builtin_trap();
        }
    }
    return 0;
}
