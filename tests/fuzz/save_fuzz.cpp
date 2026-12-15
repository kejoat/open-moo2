// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a save must never crash or hit undefined behaviour; an accepted save must
// serialise to exactly the input bytes, and describing every record must work.
// Input forms: a file of at least kTailOffset bytes is the save itself; a shorter input is a patch list on an all-zero
// 208,000-byte save (records of 5 bytes: u32 little-endian offset, u8 value), so small seeds reach every table.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_save <corpus dir>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/save/save.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::save;
    Bytes buffer;
    std::span<const std::uint8_t> bytes(data, size);
    if (size < kTailOffset) {
        buffer.assign(kStandardSize, 0);
        for (std::size_t i = 0; i + 5 <= size; i += 5) {
            const std::uint32_t off =
                static_cast<std::uint32_t>(data[i]) | (static_cast<std::uint32_t>(data[i + 1]) << 8) |
                (static_cast<std::uint32_t>(data[i + 2]) << 16) | (static_cast<std::uint32_t>(data[i + 3]) << 24);
            buffer[off % kStandardSize] = data[i + 4];
        }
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
    std::size_t fields = describe(save->header).size();
    for (const auto& c : save->colonies) {
        fields += describe(c).size();
    }
    for (const auto& s : save->stars) {
        fields += describe(s).size();
    }
    for (const auto& p : save->players) {
        fields += describe(p).size();
    }
    return fields == 0 ? 1 : 0;
}
