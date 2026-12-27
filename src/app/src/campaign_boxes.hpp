// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words and boxes of a campaign (#620): briefing, goals with their progress, the result of a map, the epilogue.
// Plain boxes with a title, as the original's; campaign_game.cpp decides when they come.
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

// One box, UTF-8; a text too long for a box goes on in the next one.
struct CampaignBox {
    std::string title{};
    std::string text{};
};
// Shows the boxes one after the other, then does what `then` says. Without the pictures of the boxes `then` comes at
// once.
[[nodiscard]] ui::Transition show_campaign_boxes(Session& session, const std::vector<CampaignBox>& boxes,
                                                 std::function<ui::Transition()> then);

// Two texts of the program, the one in the session's language.
[[nodiscard]] std::string campaign_words(const Session& session, std::string_view english, std::string_view german);

// A text of the campaign in the session's language, with its placeholders filled in; also before the map is made.
[[nodiscard]] std::string campaign_say(const Session& session, const campaign::Package& package,
                                       const campaign::Run& run, const std::vector<std::int64_t>& variables,
                                       std::string_view key);

// "map 2, <title>": where a saved campaign stands, UTF-8 in the session's language, for a row of the load list. The
// names in the title are those of the save. Only the number when its files cannot be read; empty = it is no campaign.
// `campaign_title` (when given) gets the title of the campaign, when the save has its files.
[[nodiscard]] std::string saved_map_words(const Session& session, const save::LoadedSave& save,
                                          std::string* campaign_title = nullptr);

// The guide of the map says what is to be done and what was done: it still has steps, or came to the end with the map.
// Without it, or when it only spoke of the first turns, the boxes of the map do (#1087).
[[nodiscard]] bool guide_speaks(const CampaignGame& game);

// Briefing of the map and its goals; `news` = what the map told at its start, shown behind them.
[[nodiscard]] std::vector<CampaignBox> briefing_boxes(const Session& session, const CampaignGame& game,
                                                      const std::vector<sim::MissionNews>& news = {});
// The goals as they stand, then the briefing.
[[nodiscard]] std::vector<CampaignBox> goal_boxes(const Session& session, const CampaignGame& game);
// The map has ended.
[[nodiscard]] std::vector<CampaignBox> result_boxes(const Session& session, const CampaignGame& game,
                                                    const campaign::MapResult& result);
// The station `run` stands at is an ending: its epilogue and the sum of the run.
[[nodiscard]] std::vector<CampaignBox> ending_boxes(const Session& session, const campaign::Package& package,
                                                    const campaign::Run& run);
// What the end of a turn told, as boxes in the codes of the game's fonts (Session::pending_reports). Goals are left out
// when the map has ended: its result names them.
[[nodiscard]] std::vector<std::string> news_reports(const Session& session, const CampaignGame& game,
                                                    const std::vector<sim::MissionNews>& news);

}  // namespace openmoo2::app
