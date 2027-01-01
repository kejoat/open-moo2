// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The names the player gives to playthroughs (#2974, docs/design/load-page.md "Names"): one small file beside the
// saves. Nothing stands in a save, so none is written for it, and every save of the game has the name, later ones too.
// Remake only.
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/own_files.hpp"
#include "openmoo2/core/safe_file.hpp"

namespace openmoo2::app {

inline constexpr std::string_view kNamesFile = "playthroughs.txt";
inline constexpr std::size_t kNameLetters = 40;       // of a name
inline constexpr std::size_t kMostNamedGames = 2000;  // more than anybody plays; then the one named first goes

// Name (UTF-8) by game_mark (kept_games.hpp): no name of the game itself stands in the file. Empty when there is no
// file or it cannot be read now.
using PlaythroughNames = std::map<std::string, std::string>;
[[nodiscard]] PlaythroughNames read_playthrough_names(const std::filesystem::path& dir);

// Gives the game a name for all its saves, also those of other folders; empty = the one it has by itself. The names
// another program has given meanwhile stay. Returns what went wrong; then the file is as it was.
[[nodiscard]] std::optional<FileProblem> name_playthrough(const std::filesystem::path& dir, const GameIdentity& game,
                                                          std::string_view name);

}  // namespace openmoo2::app
