// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target (#1321): opening a disc image with the small file that describes it must never crash, hit undefined
// behaviour or throw, and must never open anything outside its own folder.
// Input: byte 0 chooses the kind (even: fuzz.cue with fuzz.bin, odd: fuzz.mds with fuzz.mdf) and, with bit 1, that the
// player chose the data file instead; bytes 1 and 2 are the length of the descriptor (little-endian), then the
// descriptor, then the data file. The files stand in a folder of this process, removed at the end.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_disc_open <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_disc_seeds.py
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/formats/disc.hpp"

namespace {

namespace fs = std::filesystem;

// Writes a file anew; a folder without room must not look like a passed run.
void write(const fs::path& path, std::span<const std::uint8_t> bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) {
        __builtin_trap();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2::formats;
    if (size < 3) {
        return 0;
    }
    static const fs::path root = [] {
        const fs::path dir = openmoo2::test::unique_root("moo2-fuzz-disc-open");
        fs::create_directories(dir / "cue");
        fs::create_directories(dir / "mds");
        return dir;
    }();
    const std::span<const std::uint8_t> rest(data + 3, size - 3);
    const std::size_t length = std::min<std::size_t>(data[1] | (static_cast<std::size_t>(data[2]) << 8), rest.size());
    const bool alcohol = (data[0] & 1U) != 0;
    const fs::path dir = root / (alcohol ? "mds" : "cue");
    const fs::path descriptor = dir / (alcohol ? "fuzz.mds" : "fuzz.cue");
    const fs::path image_file = dir / (alcohol ? "fuzz.mdf" : "fuzz.bin");
    write(descriptor, rest.first(length));
    write(image_file, rest.subspan(length));

    const auto image = open_disc_image((data[0] & 2U) != 0 ? image_file : descriptor);
    if (!image.has_value()) {
        return 0;
    }
    if (fs::path(image->name()).parent_path() != dir) {
        __builtin_trap();
    }
    // Every sector of the track lies inside the file: reading the first and the last never asks for bytes behind it.
    std::array<std::uint8_t, kUserSectorSize> sector{};
    for (const std::uint32_t n : {0U, image->track().sectors - 1}) {
        if (const auto error = image->read_sector(n, sector); error && error->code == DiscErrorCode::out_of_range) {
            __builtin_trap();
        }
    }
    const auto iso = Iso9660::open(*image);
    if (!iso.has_value()) {
        return 0;
    }
    if (const auto files = iso->list_files(); files.has_value() && !files->empty()) {
        std::vector<std::uint8_t> buffer(std::min<std::size_t>(files->front().size, 1U << 16));
        (void)iso->read_file(files->front(), 0, buffer);
    }
    return 0;
}
