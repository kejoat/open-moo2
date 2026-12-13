#pragma once
// Finding the player's own installation (issue #30): GOG (registry), Steam (registry or the usual folders,
// libraryfolders.vdf, appmanifest_410980.acf) and a folder given by the user. Disc images are not supported yet.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::content {

inline constexpr std::string_view kGogProductId = "1207661633";
inline constexpr std::string_view kSteamAppId = "410980";

enum class SourceKind { gog, steam, folder };
[[nodiscard]] std::string_view to_string(SourceKind kind) noexcept;

struct Candidate {
    SourceKind kind = SourceKind::folder;
    std::filesystem::path root{};  // the game folder as the store or the user names it (not yet the data folder)
    std::string note{};            // where it came from
};

// Where to look; filled from the machine by system_locations(), by hand in tests.
struct Locations {
    std::vector<std::filesystem::path> gog_game_dirs{};  // GOG: install folders of product 1207661633
    std::vector<std::filesystem::path> steam_roots{};    // Steam installation folders (the one with steamapps/)
};

// Windows: registry (HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1207661633 "path", HKCU\Software\Valve\Steam
// "SteamPath"); Linux: ~/.steam/steam, ~/.local/share/Steam, the Flatpak Steam folder. Missing keys are not errors.
[[nodiscard]] Locations system_locations();

// Existing game folders that hold *.LBX files, without duplicates, GOG first, then Steam.
[[nodiscard]] std::vector<Candidate> discover_sources(const Locations& where);

// Text parsers (public for tests). Both take the file's text, not a path.
// libraryfolders.vdf: the library folders, new format ("path" per entry) and old format (entry value = path).
[[nodiscard]] std::vector<std::filesystem::path> parse_library_folders(std::string_view vdf);
struct SteamAppManifest {
    std::string installdir{};
    std::string buildid{};
    std::string name{};
};
// appmanifest_<id>.acf: nullopt if there is no "installdir".
[[nodiscard]] std::optional<SteamAppManifest> parse_app_manifest(std::string_view acf);

// The folder that directly holds the data files, found from what the user gave: the folder itself, or the shallowest
// sub folder (up to 3 levels) with at least 20 *.LBX files, else the one with the most. Throws ImportError:
// source-not-found, disc-image-unsupported (ISO, BIN/CUE, IMG, CCD, MDF files), no-game-data.
[[nodiscard]] std::filesystem::path find_data_root(const std::filesystem::path& given);

}  // namespace openmoo2::content
