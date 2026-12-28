// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the sounds of mods and of the player (#1883, #2091, #2123): any bytes are a WAV file whose samples lie
// wholly in it, a FLAC or OGG file that keeps to its limits, or an error; reading and measuring it never leaves the
// file. In fuzz_flac the library believes every check sum, so that made-up blocks get further; those of OGG pages are
// put right here. Seeds: py -3 -I tests/fuzz/make_sound_seeds.py; the OGG files lie there ready-made.
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include "../formats/ogg_pages.hpp"
#include "openmoo2/audio/own_sound.hpp"
#include "openmoo2/formats/zip.hpp"

// libFLAC as fuzz_flac has it asks these whether it gets memory: from its nth wish on it gets none.
extern "C" {
int alloc_check_threshold = std::numeric_limits<std::int32_t>::max();
int alloc_check_counter = 0;
int alloc_check_keep_failing = 1;
}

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

// The file as an effect and as music.
void play(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    for (const bool music : {false, true}) {
        const auto file = std::make_shared<formats::MemorySource>("fuzz", std::span{data, size});
        alloc_check_counter = 0;
        alloc_check_threshold =
            size > 0 && size % 8 == 0 ? data[size - 1] % 32 : std::numeric_limits<std::int32_t>::max();
        const auto sound = audio::OwnSound::open(file, music);
        if (!sound) {
            if (sound.error().en.empty() || sound.error().de.empty()) {
                __builtin_trap();
            }
            continue;
        }
        const formats::SoundShape& shape = (*sound)->shape();
        const std::uint32_t most = music ? formats::kLongestMusicSeconds : formats::kLongestEffectSeconds;
        const bool wav = shape.kind == formats::SoundKind::wav;
        while ((*sound)->prepare(std::chrono::microseconds{1000}) == audio::OwnSound::State::more) {
        }
        alloc_check_threshold = std::numeric_limits<std::int32_t>::max();
        if ((*sound)->state() == audio::OwnSound::State::damaged) {
            if (wav || (*sound)->problem() == nullptr) {
                __builtin_trap();
            }
            continue;
        }
        if (shape.frames() == 0 || (wav && shape.data_at + shape.data_bytes > size) ||
            shape.frames() > std::uint64_t{most} * shape.rate || shape.rate > formats::kHighestSoundRate) {
            __builtin_trap();
        }
        const double loud = (*sound)->loudness();
        if (!(loud >= 0.0 && loud <= 1.0 + 1e-9)) {
            __builtin_trap();
        }
        std::vector<float> out;
        const auto frames = static_cast<std::size_t>(shape.frames());
        if (!(*sound)->read(0, frames, 1.0F, out) || out.size() != frames * shape.channels ||
            (*sound)->read(1, frames, 1.0F, out)) {
            __builtin_trap();
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    unpack({data, size});
    play(data, size);
    std::vector<std::uint8_t> right(data, data + size);  // the same with the check sum every page should have
    std::span<std::uint8_t> rest{right};
    while (const std::size_t page = openmoo2::test::page_size(rest)) {
        openmoo2::test::sum_page(rest.first(page));
        rest = rest.subspan(page);
    }
    if (rest.size() != size) {
        play(right.data(), size);
    }
    return 0;
}
