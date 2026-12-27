// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The notice about older English texts when the game starts (#633, content/warnings.hpp).
#include <filesystem>
#include <optional>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

// The notice due now for a game on `data_dir`: Classic with the English texts of the data only (`played`), and only
// while it was never shown; `words` = the language it speaks. Nothing is marked: the caller does that once the box is
// up.
[[nodiscard]] std::optional<std::string> game_start_texts_notice(const std::filesystem::path& data_dir, bool classic,
                                                                 DataLanguage played, Language words);

// Whoever gets other texts than before an update without having chosen any is told once (#1588): which language now,
// why, and where to change it. Nothing for a player who has chosen, and where the language stayed. `words` as above.
[[nodiscard]] std::optional<std::string> changed_texts_notice(const content::DataFiles& files, DataLanguage chosen,
                                                              bool classic, Language words);

}  // namespace openmoo2::app
