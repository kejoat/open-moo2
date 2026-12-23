// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The configuration file openmoo2.ini (#318, docs/configuration.md): every setting that lasts, in sections. One table
// (config_file.cpp) describes every key; the file with its comments, the warnings and the example in the documentation
// come from it. This is the pure part; where the file lies, reading and writing it is app::settings_store.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2 {

enum class GameMode : std::uint8_t { remake, classic };
enum class StartAs : std::uint8_t { automatic, fullscreen, window };      // automatic: as the player left it
enum class PointerChoice : std::uint8_t { automatic, original, system };  // automatic: by the mode

// Section [log]; docs/logging.md. The small log is always written, the detailed one on request.
struct LogSettings {
    int small_size_mb = 1;  // the small log: size of one file and number of files
    int small_files = 3;
    bool detailed = false;
    std::string level = "debug";  // level of the detailed log, in lower case
    std::string modules{};        // levels of single modules: "sim=trace, ui=info"
    int size_mb = 10;             // the detailed log, as above
    int files = 5;
    friend bool operator==(const LogSettings&, const LogSettings&) = default;
};

// What the command line knows too and what lasts.
struct ProgramSettings {
    GameMode mode = GameMode::remake;
    std::string data_dir{};  // UTF-8; empty = the per-user default folder
    int window_width = 0;    // 0 = automatic
    int window_height = 0;
    StartAs start_as = StartAs::automatic;
    bool old_fullscreen = false;  // a line `fullscreen = true` of a file from before start_as (#535)
    bool vsync = true;
    PointerChoice pointer = PointerChoice::automatic;
    LogSettings log{};
    friend bool operator==(const ProgramSettings&, const ProgramSettings&) = default;
};

struct PlayerConfig {
    ComfortSettings comfort{};
    ProgramSettings program{};
    friend bool operator==(const PlayerConfig&, const PlayerConfig&) = default;
};

struct ConfigParse {
    PlayerConfig config{};
    std::vector<std::string> warnings{};  // one sentence per problem line: line number, key, value, allowed values
};

// `key = value` lines; `#` or `;` starts a comment line, `[name]` a section. Key names are unique, so a key counts in
// any section, and the older settings.ini (no sections) reads the same. A bad line leaves its key at the default.
[[nodiscard]] ConfigParse parse_config(std::string_view text);

// A whole new file with every key and its comment.
[[nodiscard]] std::string format_config(const PlayerConfig& config);

// `text` (an existing file) with the values of `config`. Only lines whose value changes are touched: comments, order,
// line ends and unknown lines stay. Missing keys are added to their section with their comment.
[[nodiscard]] std::string update_config(std::string_view text, const PlayerConfig& config);

// "key = value" of every setting that differs from the default, for the log. Texts of the player are only counted.
[[nodiscard]] std::vector<std::string> changed_settings(const PlayerConfig& config);

// "800x600" (1 to 16384 each) -> width and height; false when it is something else.
[[nodiscard]] bool parse_window_size(std::string_view text, int& width, int& height);

// One line of the table, for tests and documentation.
struct ConfigKeyInfo {
    std::string section{};
    std::string key{};
    std::string meaning{};
    std::string values{};    // the allowed values
    std::string standard{};  // the default as it stands in the file; empty = none
    std::string example{};
};
[[nodiscard]] std::vector<ConfigKeyInfo> config_keys();

}  // namespace openmoo2
