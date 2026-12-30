// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the first start of the program needs from the content layer (issue #292): where the player's data lives (also
// in portable mode), whether it is usable, discs in drives, and a read-only check of one source that says what was
// found in terms a screen can show. Nothing here writes into a source.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"

namespace openmoo2::content {

// Portable mode (ADR 0010): a file `portable.txt` next to the program makes everything the program keeps (imported
// game, saves, settings) live in the folder `userdata` beside it. Empty when the program is not portable.
[[nodiscard]] std::filesystem::path portable_root(const std::filesystem::path& program_dir);
// The folder in which the player has put the program: that of the AppImage (the variables APPIMAGE and APPDIR), when
// the program runs out of one, else its own (#1580).
[[nodiscard]] std::filesystem::path placed_dir(const std::filesystem::path& program_dir, const std::string& appimage,
                                               const std::string& appdir);
// Portable mode of the running program (executable_dir()).
[[nodiscard]] std::filesystem::path portable_root();

// What the data folder holds.
enum class DataState : std::uint8_t {
    usable,      // an import manifest and game archives are there
    no_data,     // the folder does not exist or holds no archives
    unfinished,  // archives but no manifest: an interrupted import
    incomplete,  // imported, but files are not there that nobody can play without (#1442)
    outdated     // data of version 1.1 or 1.2 without the official patch: no game can be played (#1799)
};
// Whether `dir` holds an imported game. A folder without manifest but with the archives of a finished game (the
// player named an installed game folder) is `usable` only when `require_manifest` is false.
// `chosen` = the language the player has chosen for the data: its files count.
[[nodiscard]] DataState data_state(const std::filesystem::path& dir, bool require_manifest = true,
                                   DataLanguage chosen = DataLanguage::automatic);

// The same for a data folder; empty for one without archives.
[[nodiscard]] std::vector<std::string> needed_files_missing(const DataFiles& files);
// The same for a data folder: a whole game of version 1.1 or 1.2 without the patch (older_than_playable).
[[nodiscard]] bool older_than_playable(const DataFiles& files);

// Discs: the roots of CD and DVD drives with a disc (Windows) or of mounted media (Linux: below /media and
// /run/media, macOS: /Volumes) that hold game files. Only drives that look like a game are returned.
// `on_folder`: as for find_data_root; what it throws as "cancelled" ends the search.
[[nodiscard]] std::vector<Candidate> discover_drives(const FileFn& on_folder = {});
// The folders in `parents`, each mounted medium once: a parent that lies in another one is no medium.
[[nodiscard]] std::vector<std::filesystem::path> mounts_below(const std::vector<std::filesystem::path>& parents);
// The testable core of the above: `mounts` are folders to look at.
[[nodiscard]] std::vector<Candidate> drives_among(const std::vector<std::filesystem::path>& mounts,
                                                  const FileFn& on_folder = {});

// The result of looking at one source (a folder, a disc image, a drive) without changing anything.
struct SourceCheck {
    Candidate source{};
    std::string label{};       // what to show: the folder, or the image with its volume name
    bool readable = false;     // false: `error_code` and `error` say why not
    std::string error_code{};  // ImportError::code()
    std::string error{};       // ImportError::what()
    Message error_message{};   // the same with key and values, for a screen in another language
    Detection detection{};     // only if readable
    // The extracted disc image (or the folder) the check looked at; the importer takes it instead of extracting the
    // image a second time. Null for a source that was not readable. The scratch folder goes when the last copy goes.
    std::shared_ptr<const PreparedSource> prepared{};
    std::vector<std::string> missing{};  // files of the closest edition the source lacks (names, upper case, sorted)
    // Issue #584: the official patches in this source, and the languages of those that this copy could still use.
    std::vector<PatchCheck> patches{};
    std::vector<std::string> wanted_patches{};
    // A complete official patch for that language.
    [[nodiscard]] bool has_patch(std::string_view language) const {
        for (const PatchCheck& p : patches) {
            if (p.complete() && p.language == language) {
                return true;
            }
        }
        return false;
    }
    // Ready on its own: a known edition that is a whole game (not a patch) and no damaged file.
    [[nodiscard]] bool importable() const noexcept {
        return readable && detection.importable() && detection.intact() && !detection.is_patch();
    }
    // A known edition with damaged files: not importable alone, but a second source with good files can repair it.
    [[nodiscard]] bool damaged() const noexcept {
        return readable && detection.importable() && !detection.intact() && !detection.is_patch();
    }
};

// Looks at the source: a disc image is extracted to a scratch folder first (kept in the result until it is dropped),
// then identified. The progress function of the options is called for the stages "extract" and "hash" and may throw an
// ImportError("cancelled") to stop. Never throws; errors end up in the result.
[[nodiscard]] SourceCheck check_source(const Candidate& source, const EditionTable& table,
                                       const PrepareOptions& options = {});

// The game imported earlier, when an official patch can still bring it to (or further towards) 1.31: a source for the
// import screen (issue #584). Reads the manifest only; nothing for any other data folder.
[[nodiscard]] std::optional<Candidate> earlier_import(const std::filesystem::path& data_dir, const EditionTable& table);

// The names of the closest edition's files that `detection` lacks.
[[nodiscard]] std::vector<std::string> missing_files(const EditionTable& table, const Detection& detection);

}  // namespace openmoo2::content
