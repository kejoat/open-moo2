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
// Next to a copy older than 1.31 the whole patch is laid over the copy (issue #584): all its files replace the older
// ones, as the patch itself does in an installed game, and the data is version 1.31. Only a complete patch whose files
// all have the known hashes, in a language the copy has, and only if the outcome is a known 1.31 edition; anything else
// is said in a note and only the texts are taken as above. The order of the sources does not matter, and with a patch
// as the only source the game that was imported earlier gets it.
// The source is only read. Re-running an import skips files that are already present and correct; interrupted runs
// leave whole files, *.part files and the mark kUnfinishedName, and the next run goes on from there.
// Where the data folder holds an import already, new files wait in the folder kStagedFolder until every one of them is
// there and checked; then they take the place of the old ones. So the old import stays whole when anything fails.
// The target must be a folder of ours (issue #319), so that the import never changes an installed game: missing, empty,
// with our manifest or the mark; or what an older version left half finished (see check_target in importer.cpp).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/prepared.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kManifestName = "import-manifest.json";
// Lies in the data folder from the first import's start to its end: the folder is ours, its files are not complete.
inline constexpr std::string_view kUnfinishedName = "import-unfinished.txt";
// Below the data folder while an import replaces an earlier one: the new files, and the old ones during the exchange.
inline constexpr std::string_view kStagedFolder = "import-new";
inline constexpr std::string_view kReplacedFolder = "import-old";
// In the folder of the new files during an exchange: which of them the earlier game never had. Under the second name it
// says that the exchange goes back (exchange.hpp, docs/design/first-start.md).
inline constexpr std::string_view kExchangeName = "exchange.txt";
inline constexpr std::string_view kWayBackName = "way-back.txt";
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
    // The code of the language the original of this copy starts in ("fr"), "" = the edition says it
    // (data_language.hpp).
    std::string original_language{};
    std::string english_texts{};  // patch level of the English text files in the data ("1.31", "1.30", ...)
    std::string text_source{};    // where the English 1.31 text files came from if not from `source`, else ""
    std::string patched_from{};   // edition id of the older copy the official 1.31 patch was laid over, else ""
    std::string patch_source{};   // where those patches came from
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
    // The official 1.31 patch laid over an older copy (issue #584): label of the older edition ("" = not done), the
    // patches, where they came from, and the files they replaced or added. `detection` is then the edition that came
    // out of it.
    std::string patched_from{};
    std::vector<std::string> patches{};
    std::string patch_source{};
    std::vector<std::string> patch_files{};
    std::filesystem::path source{};    // the main source: with a patch named first not ImportOptions::source
    bool from_earlier_import = false;  // the main source was the data folder itself (a patch added later)
    // Damaged files of the main source that a further source supplied (issue #292); "NAME" per file.
    std::vector<std::string> damaged_replaced{};
};

// Throws ImportError (codes in error.hpp).
[[nodiscard]] ImportResult import_data(const ImportOptions& options, const EditionTable& table);

// Ends what an import over an earlier one has left, before the data folder is used: an exchange that was broken off
// in the middle (the program was killed) goes to its end, one that has failed goes back. True when new files took their
// places. While another program holds a file or changes the folder it waits for the next call (earlier_files_wait).
bool finish_staged_import(const std::filesystem::path& data_dir);

// Earlier files are out of place or new files still lie beside them. The folder may hold a mixture of two games. Nothing
// is lost; the next start or import goes on. False in a folder where nothing was exchanged.
[[nodiscard]] bool earlier_files_wait(const std::filesystem::path& data_dir);

// For tests only: as long as one lives, `may` is asked before every step of an import that renames or removes a file
// (`to` is empty then). False = as if another program held the file, without any waiting. What it throws goes through
// like the end of the program, as long as it is no std::exception.
class ExchangeSteps {
public:
    using May = std::function<bool(const std::filesystem::path& from, const std::filesystem::path& to)>;
    explicit ExchangeSteps(May may);
    ~ExchangeSteps();
    ExchangeSteps(const ExchangeSteps&) = delete;
    ExchangeSteps& operator=(const ExchangeSteps&) = delete;
    ExchangeSteps(ExchangeSteps&&) = delete;
    ExchangeSteps& operator=(ExchangeSteps&&) = delete;

private:
    May may_;
};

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
