// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words and boxes of a campaign (#620): briefing, goals with their progress, the result of a map, the epilogue.
// Plain boxes with a title, as the original's; campaign_game.cpp decides when they come.
#include <functional>
#include <string>
#include <vector>

#include "campaign_start.hpp"
#include "campaign_story.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"

namespace openmoo2::app {

// One box, UTF-8; a text too long for a box goes on in the next one.
struct CampaignBox {
    std::string title{};
    std::string text{};
    std::string details{};
    std::size_t skip = 0;
    std::string head{};  // who speaks, with which the text begins: on every further page of it, too
};
// Shows the boxes one after the other, then does what `then` says. Without the pictures of the boxes `then` comes at
// once. `place`: over a map, or in the middle of another screen.
[[nodiscard]] ui::Transition show_campaign_boxes(Session& session, const std::vector<CampaignBox>& boxes,
                                                 std::function<ui::Transition()> then,
                                                 ui::BoxPlace place = ui::BoxPlace::map);
// Where the boxes between two maps stand: before the first one, and when the run goes on from its file, the main menu
// lies below them.
[[nodiscard]] ui::BoxPlace story_place(const Session& session, const campaign::Run& run) noexcept;

// Two texts of the program, the one in the session's language.
[[nodiscard]] std::string campaign_words(const Session& session, std::string_view english, std::string_view german);

// A text of the campaign in the session's language, with its placeholders filled in; also before the map is made.
[[nodiscard]] std::string campaign_say(const Session& session, const campaign::Package& package,
                                       const campaign::Run& run, const std::vector<std::int64_t>& variables,
                                       std::string_view key);

// The names of the game's data in the player's language, without a map. Only read while the session lives.
[[nodiscard]] campaign::NameSource data_names_of(const Session& session);

// "map 2, <title>": where a saved campaign stands, UTF-8 in the session's language, for a row of the load list. The
// names in the title are those of the save. Only the number when its files cannot be read; empty = it is no campaign.
// `campaign_title` (when given) gets the title of the campaign, when the save has its files.
[[nodiscard]] std::string saved_map_words(const Session& session, const save::LoadedSave& save,
                                          std::string* campaign_title = nullptr);

// The guide of the map says what is to be done and what was done: it still has steps, or came to the end with the map.
// Without it, or when it only spoke of the first turns, the boxes of the map do (#1087).
[[nodiscard]] bool guide_speaks(const CampaignGame& game);

// Briefing of the map, its goals and the messages of the start.
[[nodiscard]] std::vector<CampaignBox> briefing_boxes(const Session& session, const CampaignGame& game);
// The same as plain boxes: the goals, then the briefing. Where the pictures of the window of the goals are missing.
[[nodiscard]] std::vector<CampaignBox> goal_boxes(const Session& session, const CampaignGame& game);
// The window of the goals (key O, #2927): the counters the author shows, the goals as they stand, what ends in a
// defeat, then the briefing.
[[nodiscard]] ui::ModPage goals_page(const Session& session, const CampaignGame& game);
// Beside the map: the same counters, and of the goals those that are still open.
[[nodiscard]] ui::ModPage goals_beside(const Session& session, const CampaignGame& game);
// After loading: the campaign and its map; the turn and how many goals are open; the first of them.
[[nodiscard]] CampaignBox recap_box(const Session& session, const CampaignGame& game);
// The page after the map that has ended (#2929); `next` = the run behind it. Without a way on from a defeat the page
// asks whether he tries again.
[[nodiscard]] ui::CampaignResultPage result_page(const Session& session, const CampaignGame& game,
                                                 const campaign::MapResult& result, const campaign::Run& next);
// The same for a map whose game is not open any more: the player had not read its result when the program ended
// (#2017). The run stands at the station behind it.
[[nodiscard]] ui::CampaignResultPage last_result_page(const Session& session, const campaign::Package& package,
                                                      const campaign::Run& run);
// Shows it. Without the pictures of the box the story goes on at once.
[[nodiscard]] ui::Transition show_result_page(Session& session, ui::CampaignResultPage page,
                                              ui::CampaignPage::Hooks hooks);
// For the list of the campaigns and the window of the stations (#2103): the title of the campaign; "Map 2: The second
// sun" for a station of a run; what was behind the player there, a line for each map and choice.
[[nodiscard]] std::string campaign_title(const Session& session, const campaign::Package& package);
[[nodiscard]] std::string station_words(const Session& session, const campaign::Package& package,
                                        const campaign::RunFile& file, std::size_t at);
[[nodiscard]] std::string history_words(const Session& session, const campaign::Package& package,
                                        const campaign::RunFile& file, std::size_t at);
// The station `run` stands at is an ending: its epilogue. `seat` names the player here and below as long as no map was
// played.
[[nodiscard]] std::vector<CampaignBox> ending_boxes(const Session& session, const campaign::Package& package,
                                                    const campaign::Run& run, const CampaignSeat& seat = {});
// The card behind the epilogue (#2929); `seen` = the stations the player has come to on any way. `again`: it offers
// another way.
[[nodiscard]] ui::CampaignCardPage card_page(const Session& session, const campaign::Package& package,
                                             const campaign::Run& run, const CampaignSeat& seat,
                                             const std::vector<std::string>& seen, bool again);
[[nodiscard]] ui::Transition show_card_page(Session& session, ui::CampaignCardPage page, ui::CampaignPage::Hooks hooks);
// It is a sequence: what is told there from step `from` on, up to a scene in which the player is asked something. Steps
// in the same room behind each other are one talk.
struct SequencePart {
    std::vector<StoryItem> items{};
    const campaign::Scene* asks = nullptr;  // the scene that ends it; null = it is the last part
    std::size_t next = 0;                   // the step behind it
};
[[nodiscard]] SequencePart sequence_story(const Session& session, const campaign::Package& package,
                                          const campaign::Run& run, const CampaignSeat& seat, std::size_t from = 0);

// Where a talk is held: on the running map, or between two maps with the run as it is there.
struct TalkPlace {
    const campaign::Package& package;
    const campaign::Run& run;
    const std::vector<std::int64_t>& variables;  // as they are now
    const CampaignSeat* seat = nullptr;          // between two maps
};
// The lines that are said now, by whom; none = nothing is for this player.
[[nodiscard]] std::vector<ui::SpokenLine> talk_lines(const Session& session, const TalkPlace& place,
                                                     const std::vector<campaign::TalkLine>& lines);
// The title over a talk: that of the station.
[[nodiscard]] std::string talk_title(const Session& session, const TalkPlace& place);
// What the scene asks; `open` says of each answer whether it can be given. Those in `used` are not offered any more.
// `choose` gets the place of the answer in the scene.
[[nodiscard]] std::shared_ptr<StoryQuestion> talk_question(const Session& session, const TalkPlace& place,
                                                           const campaign::Scene& scene, std::uint32_t used,
                                                           const std::function<bool(std::size_t answer)>& open,
                                                           std::function<ui::Transition(std::size_t answer)> choose);
// Whether O on the map shows the goals: the player may have given the key to something else.
[[nodiscard]] bool goals_key_free(const KeyBindings& keys);
// Which key asks again while he plays on, behind an empty line; empty when the key does something else now.
[[nodiscard]] std::string play_on_key_note(const Session& session);
// The goals the player can still reach after the victory, for the question whether he plays on.
[[nodiscard]] std::string open_goals_text(const Session& session, const CampaignGame& game);
// It is a choice: the box with its options (ui/choice_box.hpp). Without the pictures of the box the first option that
// is open is taken.
[[nodiscard]] ui::Transition show_campaign_fork(Session& session, const campaign::Package& package,
                                                const campaign::Run& run, const CampaignSeat& seat,
                                                ui::ChoiceBoxScreen::Hooks hooks);
// What the end of a turn told, as boxes in the codes of the game's fonts (Session::pending_reports). Goals are left out
// when the map has ended: its result names them. Where the player is asked whether he stays only those of the victory
// are.
[[nodiscard]] std::vector<std::string> news_reports(const Session& session, const CampaignGame& game,
                                                    const std::vector<sim::MissionNews>& news);

}  // namespace openmoo2::app
