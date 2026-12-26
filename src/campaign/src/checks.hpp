// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Checks shared by the readers of a campaign's files (not part of the public interface).
#include <string_view>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"

namespace openmoo2::campaign {

inline constexpr std::size_t kMaxTextFile = std::size_t{1024} * 1024;  // campaign.json and each file of texts

// Whether one more problem of this kind is told: warnings and mistakes have a limit each, so that a file with many
// warnings (a newer format, a language without its texts) never hides a mistake.
[[nodiscard]] bool room_for(const std::vector<Problem>& problems, bool warning) noexcept;

[[nodiscard]] bool is_text_key(std::string_view s) noexcept;
[[nodiscard]] bool is_language(std::string_view s) noexcept;

// The text keys of one station, each once.
[[nodiscard]] std::vector<TextUse> station_texts(const Station& station);

// What needs the whole file: ids that exist once, names that lead somewhere, links without a circle.
void check_campaign(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from);
// What the player may choose at the start: every choice gives a galaxy, and every race has a way to an ending
// (start_checks.cpp). Only for a campaign in which check_campaign() found no mistake.
void check_start(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from);

}  // namespace openmoo2::campaign
