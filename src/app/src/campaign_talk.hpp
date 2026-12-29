// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Talks of a campaign that ask the player something (#2101, docs/design/campaign.md section 25): on a map
// (campaign_game.hpp, show_waiting_scenes) and in a sequence between two maps.
#include <functional>
#include <memory>
#include <string_view>

#include "campaign_start.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Tells the sequence the run stands at. An answer changes the run on the spot, so what is told behind it may hang on
// it. `then` gets the run at its end and whether the player has answered something; `leave` = he wants to leave at a
// question.
[[nodiscard]] ui::Transition tell_sequence(Session& session, std::shared_ptr<const campaign::Package> package,
                                           campaign::Run run, CampaignSeat seat,
                                           std::function<ui::Transition(const campaign::Run&, bool)> then,
                                           std::function<ui::Transition()> leave);

// Puts a changed copy in the place of the session's campaign, which is never changed itself.
void change_campaign(Session& session, const std::function<void(CampaignGame&)>& change);
// A line of the campaign in the journal of the game, beside the player's orders.
void note_campaign(Session& session, std::string_view text);

}  // namespace openmoo2::app
