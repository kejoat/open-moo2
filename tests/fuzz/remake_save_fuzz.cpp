// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the Remake save format (#157): arbitrary bytes must never crash or hit undefined behaviour.
// Every input is parsed twice: with the checksum check (what the program does) and without it, so the fuzzer reaches
// the sections behind the SHA-256. An accepted file must serialise to a file that parses to the same content, and the
// export to the original's layout must either work or fail with a value.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_remake_save <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_remake_save_seeds.py
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/save/remake_save.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::save;
    const std::span<const std::uint8_t> bytes(data, size);
    (void)parse_remake_save(bytes, "fuzz.omsave");
    auto save = parse_remake_save(bytes, "fuzz.omsave", RemakeReadOptions{.check_integrity = false});
    if (!save.has_value()) {
        return 0;  // rejected: fine
    }
    const auto out = serialize_remake_save(*save, "fuzz.omsave");
    if (!out.has_value()) {
        // Everything the parser accepts must be writable; only the canonical text (a final line break added) may grow
        // past a size limit the input just met.
        if (out.error().code != RemakeErrorCode::too_large) {
            __builtin_trap();
        }
        return 0;
    }
    auto again = parse_remake_save(*out, "fuzz.omsave");
    if (!again.has_value()) {
        __builtin_trap();
    }
    // The writer always writes the newest version; everything else must survive.
    again->format_minor = save->format_minor;
    again->from_newer = save->from_newer;
    if (!(*again == *save)) {
        __builtin_trap();
    }
    (void)to_original_save(*save, "fuzz.omsave");
    (void)to_game_save(*save, "fuzz.omsave");
    return 0;
}
