// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A file dropped on the Remake window (#2526). Checking and answering are separate so nothing is written on sight.
#include <filesystem>
#include <functional>
#include <string>

#include "openmoo2/app/campaign_game.hpp"

namespace openmoo2::app {

// What the player sees, in UTF-8. Only a checked file offers an answer. Its result is empty on success.
struct CampaignDrop {
    std::string text{};
    bool conflict = false;
    std::function<std::string(bool replace)> install{};
};

// The same checks and hint as in the list.
[[nodiscard]] std::string without_room(const Session& session, const campaign::Package& package);
[[nodiscard]] std::string campaign_zip_hint(const Session& session);
[[nodiscard]] std::string campaign_ending(const std::filesystem::path& file);
inline constexpr std::size_t kMostListed = 200;  // entries the list and the check for duplicates look at

// Empty for Classic and unrelated files. The answer belongs to this session.
[[nodiscard]] CampaignDrop review_campaign_drop(const Options& options, Session& session,
                                                const std::filesystem::path& file);
[[nodiscard]] ui::Transition drop_campaign(const Options& options, Session& session, const std::filesystem::path& file);

}  // namespace openmoo2::app
