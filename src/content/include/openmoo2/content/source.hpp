// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Finding the player's own installation (issue #30, #33): GOG (registry; on Linux and macOS also Heroic, Lutris and
// Wine prefixes), Steam (registry or the usual folders, libraryfolders.vdf, appmanifest_410980.acf), a folder or a
// disc image given by the user (#32). Everything here only reads.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/edition.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kGogProductId = "1207661633";
inline constexpr std::string_view kSteamAppId = "410980";

// Where a source comes from.
// `imported`: the program's own data folder with an earlier import (a patch can be laid over it later, issue #584).
enum class SourceKind { gog, steam, folder, disc_image, patch_archive, imported };
[[nodiscard]] std::string_view to_string(SourceKind kind) noexcept;

// A game folder that was found.
struct Candidate {
    SourceKind kind = SourceKind::folder;
    std::filesystem::path root{};  // the game folder as the store or the user names it (not yet the data folder)
    std::string note{};            // where it came from
};

// Where to look; filled from the machine by system_locations(), by hand in tests.
struct Locations {
    std::vector<std::filesystem::path> gog_game_dirs{};  // GOG: install folders of product 1207661633
    std::vector<std::filesystem::path> steam_roots{};    // Steam installation folders (the one with steamapps/)
    // Linux and macOS (issue #33), all optional:
    std::vector<std::filesystem::path> heroic_installed_files{};  // Heroic gog_store/installed.json
    std::vector<std::filesystem::path> lutris_game_dirs{};        // folders with Lutris game configs (*.yml)
    std::vector<std::filesystem::path> wine_prefixes{};           // Wine prefixes (folders with drive_c)
    std::vector<std::filesystem::path> wine_prefix_parents{};  // folders whose sub folders (2 levels) may be prefixes
    std::vector<std::filesystem::path> game_parents{};  // folders whose sub folders may be the game ("GOG Games")
};

// The environment values the Unix locations depend on (empty = unset).
struct UnixEnvironment {
    std::string xdg_config_home{};
    std::string xdg_data_home{};
    std::string wineprefix{};
};

// The places to look on Linux (`macos` false) or macOS (`macos` true) for a given home folder: Steam libraries, the
// Heroic config (native and Flatpak), the Lutris game configs (native and Flatpak), Wine prefixes (~/.wine,
// $WINEPREFIX, Bottles, CrossOver and Whisky on macOS, sub folders of ~/Games) and unpack folders such as
// ~/GOG Games. Pure path computation, no file access (testable everywhere).
[[nodiscard]] Locations unix_locations(const std::filesystem::path& home, const UnixEnvironment& env, bool macos);

// Game folders listed in Heroic's installed.json for the GOG product `app_id` ("appName" entries, "install_path").
// Lenient text scan, no full JSON parser; unknown layouts give an empty list.
[[nodiscard]] std::vector<std::filesystem::path> parse_heroic_installed(std::string_view json, std::string_view app_id);

// What a Lutris game config (*.yml) says about the game: it belongs to Master of Orion II when the slug or name
// matches or the GOG service id is 1207661633; `paths` holds the values of exe, main_file, working_dir and prefix.
struct LutrisGame {
    bool is_moo2 = false;
    std::vector<std::filesystem::path> paths{};
};
// Reads the few keys needed of a Lutris game file.
[[nodiscard]] LutrisGame parse_lutris_game(std::string_view yml);

// True for folder names that look like Master of Orion II ("Master of Orion 2", "MOO2", "master-of-orion-2", ...);
// Master of Orion (the first game) is not a match.
[[nodiscard]] bool looks_like_moo2(std::string_view name);

// Windows: registry (HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1207661633 "path", HKCU\Software\Valve\Steam
// "SteamPath"); Linux and macOS: unix_locations() for $HOME. Missing keys and folders are not errors.
[[nodiscard]] Locations system_locations();

// Existing game folders that hold *.LBX files, without duplicates, GOG first (registry, Heroic, Lutris, Wine
// prefixes, unpack folders), then Steam.
[[nodiscard]] std::vector<Candidate> discover_sources(const Locations& where);

// Text parsers (public for tests). Both take the file's text, not a path.
// libraryfolders.vdf: the library folders, new format ("path" per entry) and old format (entry value = path).
[[nodiscard]] std::vector<std::filesystem::path> parse_library_folders(std::string_view vdf);
// The wanted keys of a Steam app manifest.
struct SteamAppManifest {
    std::string installdir{};
    std::string buildid{};
    std::string name{};
};
// appmanifest_<id>.acf: nullopt if there is no "installdir".
[[nodiscard]] std::optional<SteamAppManifest> parse_app_manifest(std::string_view acf);

// True for the file extensions of disc images (.iso .bin .cue .img .ccd .mdf .mds), any letter case.
[[nodiscard]] bool is_disc_image_path(const std::filesystem::path& path);
// True for the file extension of an official patch archive (.zip, issue #63), any letter case.
[[nodiscard]] bool is_patch_archive_path(const std::filesystem::path& path);

// The folder that directly holds the data files, found from what the user gave: the folder itself, or the shallowest
// sub folder (up to 3 levels) with at least 20 *.LBX files, else the one with the most. Throws ImportError:
// source-not-found (also for a file: disc images go through prepare_source), no-game-data. `on_folder` hears of every
// folder before it is opened and may throw ImportError("cancelled"): a whole disk has tens of thousands (#2527).
[[nodiscard]] std::filesystem::path find_data_root(const std::filesystem::path& given, const FileFn& on_folder = {});

}  // namespace openmoo2::content
