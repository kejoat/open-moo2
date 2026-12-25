// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A source made ready for identification and copying (issue #32): a folder is used as it is; a disc image (ISO,
// BIN/CUE, IMG/CCD, MDS/MDF) or an official patch archive (.zip, issue #63) has its *.LBX files extracted into a
// scratch folder, which is removed again when the object goes away. Executables in an archive are never extracted. The
// image is only read. The scratch folder needs about as much space as the LBX files (the retail CD: ~330 MB); it lives
// in $OPENMOO2_SCRATCH_DIR or the system temp folder unless the caller names one.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/content/edition.hpp"

namespace openmoo2::content {

// What a source may unpack to: some times what the largest one has (the retail CD: about 330 MB in 150 files).
inline constexpr std::uint64_t kMostUnpackedBytes = 1024ULL * 1024 * 1024;
inline constexpr std::size_t kMostUnpackedFiles = 1000;

// How a source is unpacked.
struct PrepareOptions {
    std::filesystem::path scratch_dir{};  // base folder for the extraction; default_scratch_dir() if empty
    // Only extract files whose upper-case name satisfies this (all LBX files if empty); folders are never filtered.
    std::function<bool(std::string_view)> keep{};
    ProgressFn progress{};                          // stage "extract"
    FileFn on_file{};                               // the file being extracted (may throw ImportError("cancelled"))
    std::uint64_t most_bytes = kMostUnpackedBytes;  // more than this is refused before anything is written
};

// A source ready to read; owns its scratch folder.
class PreparedSource {
public:
    // Movable only, since the destructor removes the scratch folder.
    PreparedSource() = default;
    PreparedSource(const PreparedSource&) = delete;
    PreparedSource& operator=(const PreparedSource&) = delete;
    PreparedSource(PreparedSource&& other) noexcept;
    PreparedSource& operator=(PreparedSource&& other) noexcept;
    ~PreparedSource();

    std::filesystem::path root{};  // the folder that directly holds the *.LBX files
    std::string label{};           // what to show: the folder, or "<image> (disc image, volume 'ID')"
    bool from_disc_image = false;
    bool from_archive = false;  // an official patch archive (.zip)

private:
    friend PreparedSource prepare_source(const std::filesystem::path&, const PrepareOptions&);
    std::filesystem::path staging_{};  // removed by the destructor
};

// $OPENMOO2_SCRATCH_DIR, else the system temp folder.
[[nodiscard]] std::filesystem::path default_scratch_dir();

// Throws ImportError: source-not-found, no-game-data, disc-image-unsupported (NRG, CHD and other types),
// disc-image-invalid (damaged or not an ISO 9660 disc), archive-invalid / archive-unsupported (zip), io-error.
[[nodiscard]] PreparedSource prepare_source(const std::filesystem::path& given, const PrepareOptions& options = {});

}  // namespace openmoo2::content
