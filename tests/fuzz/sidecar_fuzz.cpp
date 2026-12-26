// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target (#1321): arbitrary bytes as the companion file of a save must never crash or hit undefined
// behaviour; an accepted file can be written, and the written one reads back to the same text.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_sidecar <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_sidecar_seeds.py
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "openmoo2/save/sidecar.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::save;
    const auto read = parse_sidecar(std::string_view(reinterpret_cast<const char*>(data), size), "fuzz.openmoo2");
    if (!read.has_value()) {
        return 0;  // rejected: fine
    }
    const auto text = serialize_sidecar(*read, "fuzz.openmoo2");
    if (!text.has_value()) {
        __builtin_trap();
    }
    const auto again = parse_sidecar(*text, "fuzz.openmoo2");
    if (!again.has_value() || again->unknown != read->unknown || again->journal != read->journal ||
        again->options != read->options || again->from_newer != read->from_newer) {
        __builtin_trap();
    }
    const auto twice = serialize_sidecar(*again, "fuzz.openmoo2");
    if (!twice.has_value() || *twice != *text) {
        __builtin_trap();
    }
    (void)match_sidecar(*read, std::span<const std::uint8_t>(data, size));
    return 0;
}
