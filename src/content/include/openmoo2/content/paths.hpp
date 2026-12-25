// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small path helpers of the content layer: UTF-8 conversion and the default data folder.
#include <filesystem>
#include <string>
#include <string_view>

namespace openmoo2::content {

// Paths to and from UTF-8 text, and ASCII upper case for the game's file names. Neither throws for a name or a text
// that is none (core/utf8.hpp). A list of a folder asks listed_name() of the same file.
[[nodiscard]] std::string to_utf8(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path from_utf8(std::string_view text);
[[nodiscard]] std::string to_upper_ascii(std::string_view text);

// Value of an environment variable ("" if unset); portable replacement for getenv.
[[nodiscard]] std::string environment_variable(const char* name);

// Folder of the running program ("" if the system cannot tell).
[[nodiscard]] std::filesystem::path executable_dir();

// Where the imported data lives: $OPENMOO2_DATA_DIR if set, else %APPDATA%\OpenMOO2\data (Windows),
// ~/Library/Application Support/OpenMOO2/data (macOS) or $XDG_DATA_HOME/OpenMOO2/data, ~/.local/share/OpenMOO2/data.
// Throws ImportError("io-error") if no base folder can be determined.
[[nodiscard]] std::filesystem::path default_data_dir();

}  // namespace openmoo2::content
