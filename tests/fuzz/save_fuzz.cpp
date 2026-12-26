// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a save must never crash or hit undefined behaviour; an accepted save must
// serialise to exactly the input bytes, describing a record of each table must work, and so must the steps of loading:
// the links, the map's and the turn's state (save_steps.hpp). Input forms: a file of at least kTailOffset bytes is the
// save itself; a shorter input is a patch list (records of 5 bytes: u32 little-endian offset, u8 value), so small seeds
// reach every table. With bytes left over behind the last record the list changes a made-up game that can be loaded,
// else an all-zero 208,000-byte save. Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset
// linux-clang-sanitize); run: fuzz_save <corpus dir>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/save/save.hpp"
#include "save_steps.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::save;
    Bytes buffer;
    std::span<const std::uint8_t> bytes(data, size);
    if (size < kTailOffset) {
        static const Bytes game = openmoo2::fuzz::playable_game();
        buffer = size % 5 == 0 ? Bytes(kStandardSize, 0) : game;
        openmoo2::fuzz::patch(buffer, bytes);
        bytes = buffer;
    }
    const auto save = parse_save(bytes, "fuzz.gam");
    if (!save.has_value()) {
        return 0;  // rejected: fine
    }
    const auto out = serialize_save(*save, "fuzz.gam");
    if (!out.has_value() || out->size() != bytes.size() || !std::equal(out->begin(), out->end(), bytes.begin())) {
        __builtin_trap();
    }
    openmoo2::fuzz::after_parsing(*save);
    // One record of each table: all of them take half a second, and the fuzzer would see a few hundred inputs only.
    const std::size_t pick = size == 0 ? 0 : data[size - 1];
    const std::size_t fields = describe(save->header).size() +
                               describe(save->colonies[pick % save->colonies.size()]).size() +
                               describe(save->planets[pick % save->planets.size()]).size() +
                               describe(save->stars[pick % save->stars.size()]).size() +
                               describe(save->players[pick % save->players.size()]).size() +
                               describe(save->ships[pick % save->ships.size()]).size();
    return fields == 0 ? 1 : 0;
}
