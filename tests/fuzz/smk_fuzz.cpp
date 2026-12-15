// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a Smacker 2 file must never crash or hit undefined behaviour; every frame of an
// accepted file is decoded (errors are fine, they just stop the clip).
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_smk <corpus dir>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/formats/smk.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    auto decoder = openmoo2::formats::SmkDecoder::open(bytes, "fuzz.smk");
    if (!decoder.has_value()) {
        return 0;
    }
    // Cap the work per input: a header may claim millions of frames of a 16k x 16k picture.
    for (std::uint32_t i = 0; i < 64 && !decoder->done(); ++i) {
        if (!decoder->decode_next().has_value()) {
            break;
        }
    }
    return 0;
}
