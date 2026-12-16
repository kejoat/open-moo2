// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The per-user comfort settings file (#161, docs/design/settings.md): where it lives, reading and writing it.
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

// $OPENMOO2_CONFIG_DIR/settings.ini if the variable is set, else %APPDATA%\OpenMOO2\settings.ini (Windows),
// ~/Library/Application Support/OpenMOO2/settings.ini (macOS) or $XDG_CONFIG_HOME/OpenMOO2/settings.ini,
// ~/.config/OpenMOO2/settings.ini. Empty when no base folder is known (the program then runs on the defaults).
[[nodiscard]] std::filesystem::path default_settings_file();

// The folder of the auto-save of every turn: next to the imported data folder (`.../OpenMOO2/saves`); empty when it
// cannot be determined.
[[nodiscard]] std::filesystem::path default_saves_dir();

struct LoadedSettings {
    ComfortSettings settings{};
    std::vector<std::string> warnings{};  // problems of the file's lines, or why it could not be read
    bool found = false;                   // the file existed
};

// A missing file is no problem (defaults, found = false); an unreadable one gives defaults and a warning.
[[nodiscard]] LoadedSettings load_settings(const std::filesystem::path& file);

// Writes `settings` to `file` (creating its folder; through a temporary file, so a crash never leaves half a file).
// Returns the error text (file and reason), empty on success.
[[nodiscard]] std::string save_settings(const std::filesystem::path& file, const ComfortSettings& settings);

}  // namespace openmoo2::app
