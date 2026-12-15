// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a zip archive (end record, central directory, entries stored or deflated) and
// as a raw deflate stream must never crash or hit undefined behaviour; errors are values.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_zip <corpus dir>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "openmoo2/formats/zip.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::formats;
    const std::span<const std::uint8_t> input(data, size);
    (void)inflate_raw(input, 1U << 16, "fuzz");
    auto zip = ZipArchive::open(std::make_shared<MemorySource>("fuzz.zip", input));
    if (!zip.has_value()) {
        return 0;
    }
    std::size_t budget = 8U << 20;  // decompressed bytes per input
    for (const ZipEntry& e : zip->entries()) {
        if (e.size > budget) {
            continue;
        }
        if (const auto bytes = zip->read(e)) {
            budget -= bytes->size();
        }
    }
    return 0;
}
