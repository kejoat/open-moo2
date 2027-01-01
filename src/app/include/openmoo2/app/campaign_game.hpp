// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A game of a campaign in the program (docs/design/campaign.md, issue #620; Remake only): the list of the campaigns,
// the start of a station, the boxes for briefing, goals and result, the evaluation at the end of a turn and the way
// into a save and back. A session without a campaign (Session::campaign is null) never comes here, and Classic refuses
// to start or load one.
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/options.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

struct Session;
struct GameEnd;
class ScriptedTurn;

// The campaign of the running game. It changes only at the end of a turn, as a whole (a new object).
struct CampaignGame {
    std::shared_ptr<const campaign::Package> package{};
    campaign::Run run{};
    sim::Mission mission{};                   // the rules of the map, from the package and the level
    sim::MissionState state{};                // where the goals and events of the map stand
    campaign::ScriptRun script{};             // where the script of the map stands (#159); empty without one
    campaign::Bag along{};                    // what came along out of the bag of the run when the map began (#2488)
    bool chose_leaders = false;               // even a choice of none counts
    std::vector<sim::MissionNews> opening{};  // messages in the order the briefing shows them
    int guide_step = 0;         // where the guide of the map stands (campaign_guide.hpp); saved with the map
    bool guide_to_end = false;  // its last step ended together with the map
    bool answer_later = false;  // the player has put off a question of the story (#2101); TURN asks again
    [[nodiscard]] const campaign::Station& station() const { return *package->campaign.station(run.station); }
    [[nodiscard]] bool map_ended() const noexcept { return !state.result.empty(); }
};

// A campaign whose first map begins with the screens of a new game: what is started, until the map is there.
struct CampaignStart {
    std::shared_ptr<const campaign::Package> package{};
    campaign::Run run{};
};

// ---- starting ----

// The folders the list looks into: --campaign-dir, else `campaigns` in the player's folder; a run by a machine has
// none without the option.
[[nodiscard]] std::filesystem::path campaign_folder(const Options& options);
// The campaigns in it, folders and files `.omcampaign`, and .zip files for a hint, by name (#1044, #2526).
// `unread`: whether the folder is there and cannot be read to its end; `more`: whether it has more campaigns than the
// list shows. The .zip files only take the places that campaigns leave.
[[nodiscard]] std::vector<std::filesystem::path> campaigns_in(const std::filesystem::path& folder,
                                                              bool* unread = nullptr, bool* more = nullptr);
// The list of the campaigns. Error: Classic, or no game data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_campaign_list(const Options& options,
                                                                                    Session& session);
// Starts a campaign at its first station; the transition restarts the screens with it. `answers` = what its windows
// would ask (--campaign-choices); empty = the windows ask.
[[nodiscard]] Expected<ui::Transition, std::string> start_campaign(const Options& options, Session& session,
                                                                   std::shared_ptr<const campaign::Package> package,
                                                                   campaign::Level level,
                                                                   std::string_view answers = {});
// --campaign PATH: reads the folder and starts it; the error names every mistake in the files.
[[nodiscard]] Expected<ui::Transition, std::string> start_campaign_folder(const Options& options, Session& session);
// The folder of the tutorial that comes with the program (or stands in --campaign-dir), empty = there is none; and its
// start from the question of the first start. A fault is told in a box over the main menu.
[[nodiscard]] std::filesystem::path tutorial_folder(const Options& options);
[[nodiscard]] ui::Transition open_tutorial(const Options& options, Session& session);

// Lets the campaigns of this session go from station to station (Session::enter_station); `options` and `session` must
// outlive it.
void install_campaigns(const Options& options, Session& session);

// For start_new_game: looks at the finished new game (galaxy as the author saw it, places inside it), applies what
// happens at the start and gives the campaign of the session. `first` = what was done and is to be told.
[[nodiscard]] Expected<std::shared_ptr<const CampaignGame>, std::string> prepare_campaign_map(
    const Session& session, std::shared_ptr<const campaign::Package> package, campaign::Run run, save::SaveFile& game,
    sim::MissionStep& first, const std::vector<int>* marked = nullptr);

// Makes the first map of a campaign as its start would, shows it to `look`, and forgets it: the running program stays
// as it is. The result says what is wrong, `look`'s own sentence among it; empty = all went well.
[[nodiscard]] std::string look_at_campaign_map(
    const Options& options, Session& session, const campaign::Package& package,
    const std::function<std::string(const save::SaveFile&, const sim::TurnState&)>& look);

// A campaign ends, or its windows are left: to the main menu, from a test to its editor.
[[nodiscard]] ui::Transition leave_running_campaign(Session& session);

// ---- playing ----

// The end of a turn, on the state after it and before anything of it is stored: `end` is what the game's own end check
// found and is taken back, for the campaign decides. Null without a campaign or after the end of the map. `script` =
// the script of the map, which has heard of the battles of this turn (campaign_script.hpp); null without one.
struct CampaignTurn {
    std::shared_ptr<const CampaignGame> after{};
    sim::MissionStep step{};
};
[[nodiscard]] std::optional<CampaignTurn> campaign_turn(const Session& session, sim::TurnState& state, GameEnd& end,
                                                        const sim::TurnRules& rules, ScriptedTurn* script = nullptr);
// Takes over the result once the turn is stored: the news go into the boxes after the turn, the orders into the
// journal.
void store_campaign_turn(Session& session, CampaignTurn turn);

// Whether somebody waits to speak to the player at the screen: an event of the map has shown a scene (#1937). Not
// while the player has put off the question of one.
[[nodiscard]] bool scene_waits(const Session& session) noexcept;
// Whether one of those who wait has a line to say now: a scene whose lines all wait for something else goes by
// silently.
[[nodiscard]] bool somebody_speaks(const Session& session);
// Lets all who wait speak, one after the other, then does what `then` says. A scene is taken away when it is over or
// left, not when it begins: a save made in it brings it again.
// One that asks something waits until it is answered; the player can put that off and look at the map.
[[nodiscard]] ui::Transition show_waiting_scenes(Session& session, std::function<ui::Transition()> then = {});
// The same for those that come before the briefing.
[[nodiscard]] ui::Transition show_scenes_before_briefing(Session& session, std::function<ui::Transition()> then);

// Whether a question waits for the player at the screen, put off or not: the turn does not end before it is answered.
[[nodiscard]] bool question_waits(const Session& session) noexcept;
// A question that was put off comes again with the next window.
void ask_again(Session& session);
// Answers scene `scene` of the campaign for the player: an order like every other one, checked, carried out at once,
// written into the journal, and never taken back by an undo. The result is empty, or says why it was refused.
[[nodiscard]] std::string answer_campaign(Session& session, int scene, int answer);
// Nobody is there to answer (--turns): of every question the first answer counts that can be given and ends it.
void answer_by_itself(Session& session);
// The player has opened a talk with the empire, for the condition "asked_for".
void note_campaign_talk(Session& session, int empire);

// The two saves a change of maps writes by itself (#2002, docs/design/campaign.md section 21): the start of every map
// but the first try at the first one, and the ended map before the box that says why the next one cannot start.
void save_start_of_map(const Session& session);
// The same place for a map that is over or was won: false = not written.
bool save_ended_map(const Session& session);
// The map has ended, before anything of it is told, and after every answer behind its end. As long as something is
// asked the whole game is saved, for it comes again with it; else the run goes on at the next station (#2017).
void keep_end_of_map(Session& session);

// True when the map of the running campaign has a result: the player reads it, then the story goes on.
[[nodiscard]] bool campaign_map_ended(const Session& session) noexcept;
// Puts the result of the map on the galaxy map, before anything else can be done there.
void arm_campaign_end(Session& session, ui::Screen& map);
// After a load at turn 0 of a map: the briefing, the goals and the start's messages again, then the home star's name,
// for the save may be from before they were read. False without a running campaign map.
bool arm_loaded_briefing(Session& session, ui::Screen& map);
// After any other load: three lines on where the player is (#2927), before everything else that waits on the map.
void arm_recap(Session& session, ui::Screen& map);
// The goals and the briefing again (key O on the map); a stay without a campaign. `map` = the map below, on which
// the end comes when the player goes on with the story from here.
[[nodiscard]] ui::Transition open_campaign_goals(Session& session, ui::Screen* map = nullptr);

// ---- saving ----

// The campaign leaves no trace: no save, no auto-save (`"saving": "never"`).
[[nodiscard]] bool campaign_forbids_saving(const Session& session) noexcept;
// That as a sentence for the player.
[[nodiscard]] std::string campaign_saving_text(const Session& session);
// The question before such a campaign is left, in the codes of the game's fonts.
[[nodiscard]] std::string campaign_leave_text(const Session& session, bool to_menu = true);
// The sections of the running campaign for a save of `game`, whose ship groups and locked treaties go with them.
void write_campaign(const Session& session, const save::SaveFile* game, save::Sidecar& sidecar);
// After a load: how long the map of the save has been played so far (Session::play_time).
void restore_play_time(Session& session);
// The campaign of a loaded save; null for a game without one, an error when its parts do not fit together. `game` gets
// the ship groups and locked treaties. `session` gives the language of the ships' names.
[[nodiscard]] Expected<std::shared_ptr<const CampaignGame>, std::string> read_campaign_game(
    const Session& session, const save::Sidecar& sidecar, save::SaveFile& game);

}  // namespace openmoo2::app
