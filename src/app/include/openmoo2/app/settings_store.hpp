// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The configuration file openmoo2.ini on the disk (#318, docs/configuration.md): where it lies, the first start with
// its take-over of an older settings.ini, reading and saving. Its text is core/config_file.hpp.
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/config_file.hpp"

namespace openmoo2::app {

inline constexpr std::string_view kConfigFileName = "openmoo2.ini";
inline constexpr std::string_view kOldSettingsName = "settings.ini";  // before #318

// What decides where the file lies; tests give their own values.
struct ConfigPlaces {
    std::filesystem::path env_dir{};      // $OPENMOO2_CONFIG_DIR
    std::filesystem::path portable{};     // the folder `userdata` of portable mode
    std::filesystem::path program_dir{};  // the program's folder; empty where nothing belongs (AppImage, macOS bundle)
    std::filesystem::path user_dir{};     // %APPDATA%\OpenMOO2, ~/.config/OpenMOO2, ~/Library/.../OpenMOO2
};
[[nodiscard]] ConfigPlaces config_places();  // of this program run

// Where the configuration file of a run was found.
enum class ConfigPlace : std::uint8_t { none, command_line, environment, portable, program, user };

// The file of this run and what it takes over from.
struct ConfigLocation {
    ConfigPlace place = ConfigPlace::none;
    std::filesystem::path file{};                // empty = this run has no configuration file
    std::vector<std::filesystem::path> older{};  // files to take over when `file` does not exist, best first
    // The place beside the program when this run cannot write there: a file in it is nobody's own and does not count
    // (S149, #1345), so it is none of `older`.
    std::filesystem::path beside{};
    std::filesystem::path keep_dir{};  // where the hall of fame lies (the user's folder, not the program's)
    std::string why{};                 // for the log: why this place
};

// Order: --settings, OPENMOO2_CONFIG_DIR, portable mode, next to the program if that folder can be written to, else the
// user's folder. A run by a machine (run_by_machine) has a file only with one of the first two.
[[nodiscard]] ConfigLocation locate_config(const Options& options, const ConfigPlaces& places);

// The sentence for the log about a file at `at.beside`, with the number of its settings that are not the default; empty
// when there is none.
[[nodiscard]] std::string file_beside(const ConfigLocation& at);

// The file's settings and its problems.
struct LoadedConfig {
    PlayerConfig config{};
    std::vector<std::string> warnings{};    // problems of the file's lines, or why it could not be read
    std::vector<ConfigMistake> mistakes{};  // the lines that are not understood
    bool found = false;                     // the file existed
    std::filesystem::path unread{};         // the file, when it is there and cannot be read now
    std::filesystem::path refused{};        // the file, when nothing in it can be used: empty, no text, far too large
};

// A missing file is no problem (defaults, found = false); an unreadable one gives defaults and a warning, after
// `patience` (core/read_file.hpp).
[[nodiscard]] LoadedConfig load_config(const std::filesystem::path& file, std::chrono::milliseconds patience = {});
// A larger one is no configuration file.
inline constexpr std::uint64_t kMostSettingsBytes = 16ULL * 1024 * 1024;

// The first start: when `at.file` is missing, writes it from the best older file, or with the defaults. The older file
// stays as it is. Does nothing when the file exists. Sentences for the log; `problems` are warnings.
struct ConfigCreation {
    std::vector<std::string> done{};
    std::vector<std::string> problems{};
    std::filesystem::path unread{};   // the older file that cannot be read now, so nothing is written yet
    std::filesystem::path refused{};  // the older file in which nothing can be used; it stays as it is
    // The older file whose settings could not be written to the new place (no room): it counts until that works
    // (#1528).
    std::filesystem::path waiting{};
};
[[nodiscard]] ConfigCreation create_config(const ConfigLocation& at);

// load_config of the file that counts for this run: `at.file` or, while that is missing, creation.waiting.
[[nodiscard]] LoadedConfig load_config_in_use(const ConfigLocation& at, const ConfigCreation& creation);

// The start of the program: writes the file anew when its explanations or defaults are not those of this version (core
// refresh_config, #1060). A file of an older version stays as a copy beside it: openmoo2-old.ini, then
// openmoo2-old-2.ini and so on, never over one that is there. Whatever fails, the file stays as it is and a sentence
// says why. Does nothing with a file that is up to date.
[[nodiscard]] ConfigCreation refresh_file(const std::filesystem::path& file);

// The rule options for the comment in the file.
[[nodiscard]] RuleNames rule_names();

// Changes settings of the program in `file`, as SettingsFile::save. An empty path or a missing file: nothing happens.
[[nodiscard]] std::string change_program_settings(const std::filesystem::path& file,
                                                  const std::function<void(ProgramSettings&)>& change);

// The configuration file of one run of the program and what this run knows of it (#1113, docs/design/held-files.md).
// Only what this run has changed is written: a file that could not be read at the start keeps the player's settings,
// and what an editor or a second program has written meanwhile stays.
class SettingsFile {
public:
    SettingsFile() = default;  // none: nothing is read and nothing is written
    // `older`: a file that is still to be taken over when `file` is missing (ConfigCreation::unread or, with
    // `older_counts`, ConfigCreation::waiting: this run uses its settings).
    explicit SettingsFile(std::filesystem::path file, std::filesystem::path older = {}, bool older_counts = false)
        : file_(std::move(file)), older_(std::move(older)), older_counts_(older_counts) {}
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return file_; }

    // load_config; what it says is known from now on.
    [[nodiscard]] LoadedConfig load();
    // Puts what differs in `settings` from what is known into the file (creating it when missing). Everything else the
    // player has in it stays (core write_config). Goes through a temporary file, so a crash never leaves half a file.
    // `released`: keys that "Default" has put back. Returns the error text (file and reason), empty on success; after
    // an error the next call tries it again.
    [[nodiscard]] std::string save(const ComfortSettings& settings, std::chrono::milliseconds patience = {},
                                   std::span<const std::string> released = {});
    // Settings whose default stands in the file now as the player's own line (core typed_defaults).
    [[nodiscard]] std::vector<std::string> typed_defaults() const;
    // change_program_settings for this file.
    [[nodiscard]] std::string change_program(const std::function<void(ProgramSettings&)>& change);
    // Whether something of `settings` has not got into the file yet.
    [[nodiscard]] bool misses(const ComfortSettings& settings) const {
        return !file_.empty() && !(settings == known_.comfort);
    }

private:
    std::filesystem::path file_{};
    std::filesystem::path older_{};
    bool older_counts_ = false;
    PlayerConfig known_{};
};

// Writes `text` to `file` through a temporary file; the error text, empty on success.
[[nodiscard]] std::string replace_file(const std::filesystem::path& file, const std::string& text);

// The file's values for what the command line and the environment (OPENMOO2_DATA_DIR) left open.
void apply_program_settings(Options& options, const ProgramSettings& settings, bool data_dir_in_env);

// The folder of the game data: options.data_dir, else the default one. Throws content::ImportError when the system
// names none, or when a run by a machine (run_by_machine) names none with --data or OPENMOO2_DATA_DIR.
[[nodiscard]] std::filesystem::path data_folder(const Options& options);

// The default folder of the saved games: next to the imported data folder (`.../OpenMOO2/saves`); empty when it cannot
// be determined.
[[nodiscard]] std::filesystem::path default_saves_dir();

}  // namespace openmoo2::app
