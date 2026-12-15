// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a disc image (layout detection, ISO 9660 listing, reading the files) and as a
// cue sheet and as an Alcohol MDS descriptor must never crash or hit undefined behaviour; errors are values.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_disc <corpus dir>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/formats/disc.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::formats;
    (void)parse_cue(std::string_view(reinterpret_cast<const char*>(data), size), "fuzz.cue");
    (void)parse_mds(std::span<const std::uint8_t>(data, size), "fuzz.mds");

    auto image =
        sniff_disc_image(std::make_shared<MemorySource>("fuzz.bin", std::span<const std::uint8_t>(data, size)));
    if (!image.has_value()) {
        return 0;
    }
    auto iso = Iso9660::open(*image);
    if (!iso.has_value()) {
        return 0;
    }
    const auto files = iso->list_files();
    if (!files.has_value()) {
        return 0;
    }
    std::size_t budget = 4U << 20;  // bytes read per input
    for (const IsoFile& f : *files) {
        const std::size_t take = std::min<std::size_t>({f.size, budget, 1U << 16});
        std::vector<std::uint8_t> buffer(take);
        (void)iso->read_file(f, 0, buffer);
        budget -= take;
        if (budget == 0) {
            break;
        }
    }
    return 0;
}
