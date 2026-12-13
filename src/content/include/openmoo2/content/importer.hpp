#pragma once
// Importer of the player's own game data (issue #30, ADR 0001): copies the data files the remake needs into
// OpenMOO2's data folder, verifies every copy by SHA-256 and writes an import manifest.
//
//   <data dir>/<NAME>.LBX         verified copies (upper-case names, as the game refers to them)
//   <data dir>/import-manifest.json  source, edition, languages and the list of files with size and SHA-256
//
// What is copied: the *.LBX files of the source folder (graphics, animation, sound, music, video, fonts and texts all
// live in LBX archives). Never executables, never rule tables from an executable (ADR 0001 amendment).
// The source is only read. Re-running an import skips files that are already present and correct; interrupted runs
// leave only *.part files that the next run replaces.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/edition.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kManifestName = "import-manifest.json";

struct ImportOptions {
    std::filesystem::path source{};    // game folder (or a folder above it, see find_data_root)
    std::filesystem::path data_dir{};  // target; default_data_dir() if empty
    bool dry_run = false;              // identify and plan only, change nothing
    bool allow_unknown = false;        // import even if the edition is unknown or incomplete
    ProgressFn progress{};             // stages "hash" and "copy"
};

struct ManifestFile {
    std::string name{};
    std::uint64_t size = 0;
    std::string sha256{};
    bool known = false;  // hash occurs in the edition table
};

struct Manifest {
    std::string source{};
    std::string edition_id{};
    std::string edition_label{};
    std::string match{};
    std::string community_patch{};
    std::vector<std::string> languages{};
    std::vector<ManifestFile> files{};
};

struct ImportResult {
    Detection detection{};
    std::filesystem::path data_dir{};
    std::filesystem::path manifest_path{};
    bool dry_run = false;
    std::size_t files = 0;
    std::size_t copied = 0;   // (dry run: would be copied)
    std::size_t skipped = 0;  // already present and correct
    std::size_t removed = 0;  // files of an earlier import that the source no longer has
    std::uint64_t bytes_total = 0;
    std::uint64_t bytes_copied = 0;
};

// Throws ImportError (codes in error.hpp).
[[nodiscard]] ImportResult import_data(const ImportOptions& options, const EditionTable& table);

struct VerifyResult {
    std::filesystem::path data_dir{};
    Manifest manifest{};
    std::size_t ok = 0;
    std::vector<std::string> missing{};    // listed in the manifest, not in the folder
    std::vector<std::string> different{};  // size or hash differs from the manifest
    [[nodiscard]] bool passed() const noexcept { return missing.empty() && different.empty(); }
};

// Reads import-manifest.json and re-hashes every listed file. Throws ImportError (no-manifest, bad-manifest).
[[nodiscard]] VerifyResult verify_data(const std::filesystem::path& data_dir, const ProgressFn& progress = {});

// The manifest of a data folder (no hashing). Throws ImportError (no-manifest, bad-manifest).
[[nodiscard]] Manifest read_manifest(const std::filesystem::path& data_dir);

}  // namespace openmoo2::content
