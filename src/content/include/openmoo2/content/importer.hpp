// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Importer of the player's own game data (issue #30, ADR 0001): copies the data files the remake needs into
// OpenMOO2's data folder, verifies every copy by SHA-256 and writes an import manifest.
//
//   <data dir>/<NAME>.LBX         verified copies (upper-case names, as the game refers to them)
//   <data dir>/import-manifest.json  source, edition, languages and the list of files with size and SHA-256
//
// What is copied: the *.LBX files of the source folder (graphics, animation, sound, music, video, fonts and texts all
// live in LBX archives). Never executables, never rule tables from an executable (ADR 0001 amendment).
// Sources: an installed game folder, a folder with the content of a disc, or a disc image (ISO, BIN/CUE, IMG/CCD,
// issue #32; its LBX files are extracted to a scratch folder first). Further sources may supply the six English text
// files that exist under one name only (HESTRNGS, HELP, IFONTS, WARNING, INSTALL, FILEDATA): a French or German box
// CD carries the 1.30 versions, an English install or the GOG/Steam data the official 1.31 ones (issue #34). A file
// is taken from another source only if its SHA-256 is that of an official 1.31 English text file in the edition
// table; the result says which English text level the data has. An official 1.31 patch archive (.zip, or its
// extracted folder; issue #63) is such a source too: the English patch holds the English 1.31 texts, the German patch
// the German ones (HGSTRNGS, GER_HELP), which replace the 1.30 ones of a German box CD. A patch alone is no game.
// The source is only read. Re-running an import skips files that are already present and correct; interrupted runs
// leave whole files, *.part files and the mark kUnfinishedName, and the next run goes on from there.
// The target must be a folder of ours (issue #319), so that the import never changes an installed game: missing, empty,
// with our manifest or the mark; or what an older version left half finished (see check_target in importer.cpp).
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/prepared.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kManifestName = "import-manifest.json";
// Lies in the data folder from the first import's start to its end: the folder is ours, its files are not complete.
inline constexpr std::string_view kUnfinishedName = "import-unfinished.txt";
// The Classic texts warning was shown for this data folder (warnings.hpp).
inline constexpr std::string_view kTextsWarningName = "classic-texts-warning.shown";

// What to import, where to, and the hooks of the caller.
struct ImportOptions {
    std::filesystem::path source{};                     // game folder (or a folder above it, see find_data_root)
    std::filesystem::path data_dir{};                   // target; default_data_dir() if empty
    bool dry_run = false;                               // identify and plan only, change nothing
    bool allow_unknown = false;                         // import even if the edition is unknown or incomplete
    ProgressFn progress{};                              // stages "extract" (disc image), "hash" and "copy"
    FileFn on_file{};                                   // the file a step is on (may throw ImportError("cancelled"))
    std::vector<std::filesystem::path> text_sources{};  // further sources for the English 1.31 text files
    std::filesystem::path scratch_dir{};                // disc images are extracted here (default_scratch_dir())
    // A source the caller has prepared and identified already (the first-start screen checked it): the importer then
    // neither extracts a disc image nor hashes the files a second time. `source` is still the name that is shown.
    const PreparedSource* prepared = nullptr;
    const Detection* detection = nullptr;  // of `prepared` (or of the folder `source`), as detect() returned it
    // Tests: pretend the drive of the data folder has this much free space left (a full disk without a full disk).
    // Counted down by every copied file. Null = ask the file system.
    std::uint64_t* simulated_free_bytes = nullptr;
};

// One imported file as the manifest lists it.
struct ManifestFile {
    std::string name{};
    std::uint64_t size = 0;
    std::string sha256{};
    bool known = false;  // hash occurs in the edition table
};

// The manifest: where the data came from and which files it holds.
struct Manifest {
    std::string source{};
    std::string edition_id{};
    std::string edition_label{};
    std::string match{};
    std::string community_patch{};
    std::vector<std::string> languages{};
    std::string english_texts{};  // patch level of the English text files in the data ("1.31", "1.30", ...)
    std::string text_source{};    // where the English 1.31 text files came from if not from `source`, else ""
    std::vector<ManifestFile> files{};
};

// What an import did, or would do in a dry run.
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
    std::string source_label{};  // the folder, or the disc image with its volume name
    // English text files (issue #34): the patch level of what the data now holds, the files taken from another source
    // and where from, and a sentence for the user.
    std::string english_texts{};
    std::vector<std::string> text_files_replaced{};
    std::string text_source{};
    std::string english_texts_note{};
    Message english_texts_message{};  // the same sentence with key and values (message_text.hpp)
    // Where each text set came from (issue #63): the source label (folder, disc image, patch archive) of the English
    // text files, and of the German ones if the data has them ("" = none); the level of the German ones is
    // "1.31", "1.30" (older, no 1.31 source given) or "" (no German texts).
    std::string english_texts_source{};
    std::string german_texts{};
    std::string german_texts_source{};
    // True when the English texts are not the official 1.31 ones: the Classic mode is built for 1.31 and shows a
    // one-time warning (warnings.hpp, issue #63).
    bool classic_texts_warning = false;
    // Other things the user should know, e.g. data older than 1.31 or a source that could not be used (issue #39).
    std::vector<std::string> notes{};
    std::vector<Message> note_messages{};  // the same notes, one for one, with key and values (message_text.hpp)
    // Damaged files of the main source that a further source supplied (issue #292); "NAME" per file.
    std::vector<std::string> damaged_replaced{};
};

// Throws ImportError (codes in error.hpp).
[[nodiscard]] ImportResult import_data(const ImportOptions& options, const EditionTable& table);

// Result of checking the data folder against its manifest.
struct VerifyResult {
    std::filesystem::path data_dir{};
    Manifest manifest{};
    std::size_t ok = 0;
    std::vector<std::string> missing{};    // listed in the manifest, not in the folder
    std::vector<std::string> different{};  // size or hash differs from the manifest
    // Every listed file is there unchanged.
    [[nodiscard]] bool passed() const noexcept { return missing.empty() && different.empty(); }
};

// Reads import-manifest.json and re-hashes every listed file. Throws ImportError (no-manifest, bad-manifest).
[[nodiscard]] VerifyResult verify_data(const std::filesystem::path& data_dir, const ProgressFn& progress = {});

// The manifest of a data folder (no hashing). Throws ImportError (no-manifest, bad-manifest).
[[nodiscard]] Manifest read_manifest(const std::filesystem::path& data_dir);

}  // namespace openmoo2::content
