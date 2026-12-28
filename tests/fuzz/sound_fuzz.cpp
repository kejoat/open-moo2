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
#include "openmoo2/formats/zip.hpp"

namespace {

// The same bytes as the packed data of an entry: bit by bit it is what it is at once, or both are damaged.
void unpack(std::span<const std::uint8_t> packed) {
    using namespace openmoo2::formats;
    constexpr std::uint64_t kLimit = std::uint64_t{1} << 20;
    const auto whole = inflate(packed, kLimit);
    const auto archive = std::make_shared<MemorySource>("fuzz", packed);
    ZipEntry entry{
        .name = "a.wav", .method = 8, .compressed_size = packed.size(), .size = whole ? whole->size() : kLimit};
    entry.crc32 = whole ? crc32_of(*whole) : 0;
    const auto file = std::make_shared<EntrySource>(archive, entry, 0);
    (void)openmoo2::audio::OwnSound::open(file, false);
    while (file->unpack(1000) == EntrySource::State::more) {
    }
    if ((file->state() == EntrySource::State::whole) != static_cast<bool>(whole)) {
        __builtin_trap();
    }
    std::vector<std::uint8_t> out(whole ? whole->size() : 0);
    if (whole && (file->read(0, out) || out != *whole)) {
        __builtin_trap();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    unpack({data, size});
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
