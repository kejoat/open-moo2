// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the links and counts of a save (#1045): a game with some bytes changed is either refused or can
// be used. The input is a patch list on a small synthetic game: records of 5 bytes, u32 little-endian offset, u8 value.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_links <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_reader_seeds.py
#include <cstddef>
#include <cstdint>

#include "../save/synthetic_save.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::save;
    static const Bytes base = openmoo2::test::loadable_galaxy_save_bytes();
    Bytes bytes = base;
    for (std::size_t i = 0; i + 5 <= size; i += 5) {
        const std::uint32_t off = static_cast<std::uint32_t>(data[i]) | (static_cast<std::uint32_t>(data[i + 1]) << 8) |
                                  (static_cast<std::uint32_t>(data[i + 2]) << 16) |
                                  (static_cast<std::uint32_t>(data[i + 3]) << 24);
        bytes[off % bytes.size()] = data[i + 4];
    }
    auto save = parse_save(bytes, "fuzz.gam");
    if (!save.has_value() || broken_link(*save).has_value()) {
        return 0;  // refused: fine
    }
    (void)read_galaxy_block(*save, "fuzz.gam");
    (void)to_turn_state(*save, "fuzz.gam");
    const auto state = to_game_state(*save, "fuzz.gam");
    if (!state.has_value()) {
        return 0;
    }
    // What was read and is written back changes no byte.
    if (apply_game_state(*save, *state, "fuzz.gam").has_value()) {
        __builtin_trap();
    }
    const auto again = serialize_save(*save, "fuzz.gam");
    if (!again.has_value() || *again != bytes) {
        __builtin_trap();
    }
    return 0;
}
