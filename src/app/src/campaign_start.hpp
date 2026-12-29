// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows of a new game before the first map of a campaign (docs/design/campaign-start.md section 6, #994; Remake
// only): options, rules, race, own race, ruler, banner. What the campaign has set stands there and says so; a window in
// which nothing is open is left out.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Who plays: what the windows ask besides the campaign's choices.
struct CampaignSeat {
    std::string ruler{};  // in the game's characters
    int banner = 0;
    std::string race_name{};     // of an own race
    bool names_unknown = false;  // of a map before (Session::names_unknown)
};

// Called when nothing is left to ask: the campaign as it is played, the run at its first station, and who plays.
using BeginCampaign = std::function<ui::Transition(const std::shared_ptr<const campaign::Package>& package,
                                                   const campaign::Run& run, const CampaignSeat& seat)>;

// Opens the first window that has something to ask, or begins at once.
[[nodiscard]] Expected<ui::Transition, std::string> open_campaign_windows(
    const Options& options, Session& session, std::shared_ptr<const campaign::Package> package, campaign::Level level,
    std::uint32_t seed, BeginCampaign begin);

// The same with answers from the command line: nothing is asked.
[[nodiscard]] Expected<ui::Transition, std::string> begin_campaign_with(
    const Options& options, Session& session, std::shared_ptr<const campaign::Package> package, campaign::Level level,
    std::uint32_t seed, campaign::Choices choices, const BeginCampaign& begin);

// The settings of the generator for a map of a campaign that is settled (campaign_game.cpp).
[[nodiscard]] sim::NewGameSettings campaign_map_settings(const Session& session, const campaign::Package& package,
                                                         const campaign::Map& map, campaign::Level level, int banner);
// A text of the campaign for a field of the game: in its characters, cut to `longest`.
[[nodiscard]] std::string campaign_field_text(const Session& session, const campaign::Package& package,
                                              const std::string& key, std::size_t longest);
// Leaves the campaign that is played or begun.
[[nodiscard]] ui::Transition leave_campaign(Session& session);
// What the running map has ended with, and the run behind it (campaign_game.cpp).
struct MapEnd {
    campaign::MapResult result{};
    campaign::Run next{};
};
[[nodiscard]] MapEnd after_running_map(const Session& session);
// Enters a station; when that does not work the player reads why.
[[nodiscard]] ui::Transition enter_campaign_station(const Options& options, Session& session,
                                                    const std::shared_ptr<const campaign::Package>& package,
                                                    const campaign::Run& run, const CampaignSeat& seat);
// A sentence of the program in a box, then the main menu.
[[nodiscard]] ui::Transition stop_campaign_with(Session& session, const std::string& text);

}  // namespace openmoo2::app
