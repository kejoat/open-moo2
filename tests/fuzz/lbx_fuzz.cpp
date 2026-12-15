// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as an LBX file must never crash or hit undefined behaviour; an accepted archive
// must serialise to exactly the input bytes (padding and tail are kept).
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_lbx <corpus dir>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/formats/lbx.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    const auto file = openmoo2::formats::parse_lbx_file(bytes, "fuzz.lbx");
    if (!file.has_value()) {
        return 0;  // rejected: fine
    }
    if (file->kind == openmoo2::formats::LbxFileKind::archive) {
        const auto out = file->archive.serialize("fuzz.lbx");
        if (!out.has_value() || out->size() != size || !std::equal(out->begin(), out->end(), data)) {
            __builtin_trap();
        }
    }
    return 0;
}
