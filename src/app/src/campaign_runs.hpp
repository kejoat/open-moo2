// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The runs through campaigns in the folder of the saves (#2103, #2017, docs/design/campaign.md section 24; Remake
// only): written at every station, so nothing between two maps is lost; going on where the story stands, and beginning
// again from an earlier station as a new run beside the old one.
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "campaign_start.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/campaign/run_file.hpp"

namespace openmoo2::app {

struct ContinueStep;

// One that is over goes first, then one in which nothing is behind the player, then the one not played for longest.
inline constexpr std::size_t kMostRuns = 20;

// The way of the running campaign as it stands in its file, or would.
struct CampaignWay {
    campaign::RunFile file{};
    bool on_disk = false;
    std::shared_ptr<const OwnFiles> game{};  // of which its file was written after a turn: once for each game loaded
};

// A file of the folder, its names in the signs of the open data where it says their language.
struct StoredRun {
    std::filesystem::path path{};
    campaign::RunFile file{};
    WrittenAt written{};
};
struct UnreadRun {
    std::filesystem::path path{};
    enum class Why : std::uint8_t { damaged, newer, held } why = Why::damaged;
};
// All runs of the player, the one written last first; `unread` gets those that cannot be read. They stay as they are.
// `patient`: waits a moment for those that another program holds, one second for all of them.
[[nodiscard]] std::vector<StoredRun> stored_runs(const Session& session, std::vector<UnreadRun>* unread = nullptr,
                                                 bool patient = false);
// The same, patiently, with those that cannot be read: read once for everything one Continue decides.
struct RunsFound {
    std::vector<StoredRun> runs{};
    std::vector<UnreadRun> unread{};
};
[[nodiscard]] RunsFound runs_found(const Session& session);

// ---- noting ----

// The names of the running map for the story behind it; none when `run` does not come from there.
[[nodiscard]] campaign::NamesBehind names_of_map(const Session& session, const campaign::Run& run);
// The stardate x 10 of the story at a station: the end of the map before it, as the rules count it.
[[nodiscard]] std::uint32_t date_behind(const campaign::Package& package, const campaign::Run& run);
// The names at the place of `run` as a game that holds nothing else but the date, for the words of the story
// (Session::story_names): those of the map before it, else only the player's own.
[[nodiscard]] std::shared_ptr<const save::SaveFile> names_as_game(const campaign::Package& package,
                                                                  const campaign::RunFile& file,
                                                                  const campaign::Run& run);

struct StationNote {
    bool go = true;       // he stands there now; false = a mere look at an old save, which moves nothing
    bool unread = false;  // the result of the map before is still to be read
    bool turn = false;    // he has ended a turn there: written in any case
    bool begins = false;  // the map begins now
    campaign::NamesBehind behind{};
};
// The run stands at this station: remembered, and written as soon as a map or a choice is behind the player.
void note_station(Session& session, const campaign::Package& package, const campaign::Run& run,
                  const CampaignSeat& seat, StationNote note = {});
// A turn of the map has ended: from the first one on the run has its file.
void note_played_turn(Session& session);
// The map has ended, before anything of it is told (#2017): the next station is noted with the result still to read.
void note_ended_map(Session& session);
// The ending `run` stands at was read to its end.
void note_finished(Session& session, const campaign::Run& run);
// Whether the way of this run is safe on the disk.
[[nodiscard]] bool run_is_kept(const Session& session, const campaign::Run& run);
// A new run: nothing of another one is remembered, and it gets a number of its own when the same one is there.
void forget_way(Session& session);
[[nodiscard]] std::uint32_t free_number(const Session& session, const campaign::Run& run);

// ---- going on ----

// The saves with which the run may go on, when it stands at a map that has any, the furthest first: the newest one, and
// after a wrong clock every one that may be it. `patient`: waits a moment for one that another program holds.
struct SaveOfRun {
    std::filesystem::path file{};
    WrittenAt written{};
    std::int64_t attempt = 0;
    std::int64_t stardate = 0;  // x 10
    int date_shift = 0;         // what its map adds to it when it is shown
};
[[nodiscard]] std::vector<SaveOfRun> saves_of_run(const Session& session, const campaign::RunFile& run,
                                                  bool patient = false);
// The first of them, empty = there is none.
[[nodiscard]] std::filesystem::path save_of_run(const Session& session, const campaign::RunFile& run,
                                                bool patient = false);
// The story goes on where the run stands: its map is loaded, or its station is entered.
[[nodiscard]] ui::Transition go_on_with(const Options& options, Session& session, const StoredRun& run);
// The same from the station `at` of the run, as a new run beside it.
[[nodiscard]] ui::Transition start_again_from(const Options& options, Session& session, const StoredRun& run,
                                              std::size_t at);

// What Continue of the main menu does instead of `step`: a run that was written after everything the step names.
// `ask`: nobody can say which one is newer, for a clock was wrong.
struct RunToContinue {
    StoredRun run{};
    bool ask = false;
};
[[nodiscard]] std::optional<RunToContinue> run_to_continue(const Session& session, const ContinueStep& step);
[[nodiscard]] std::optional<RunToContinue> run_to_continue(const Session& session, const ContinueStep& step,
                                                           std::vector<StoredRun> runs);
// A file of a run that cannot be read although it was surely written after every save of the step and every other run:
// Continue says so before it opens an older state. The text is the message; for a held one, else a question.
[[nodiscard]] std::optional<UnreadRun> unread_run_after(const Session& session, const ContinueStep& step);
[[nodiscard]] std::optional<UnreadRun> unread_run_after(const ContinueStep& step, const RunsFound& found);
[[nodiscard]] std::string unread_run_message(const Session& session, const UnreadRun& run);
// The run that goes on behind the ended map of this save; nothing = the save is loaded as ever. `answers`: a run he has
// said NO to is none.
[[nodiscard]] std::optional<StoredRun> run_behind(const Session& session, const std::filesystem::path& save,
                                                  std::string_view answers = {});
// What Continue asks before it opens this save: the player has read its campaign to the end on the way behind it, so
// the save would ask and tell again what he has answered and read (#2445). Empty = it is opened without a word.
[[nodiscard]] std::string finished_run_question(const Session& session, const std::filesystem::path& save);
// His answer about a run (kept_games.hpp, "answers"). A NO counts as every other one, when he has played on. A YES is
// settled at once, with what he has answered before it: the saves and the other runs it was compared with are not asked
// about again beside this run.
[[nodiscard]] std::string no_to_run(const StoredRun& run);
void yes_to_run(Session& session, const StoredRun& run, const ContinueStep& step);
[[nodiscard]] std::string run_question(const Session& session, const StoredRun& run);

// ---- for the list of the campaigns ----

// The campaign of a run as it is played, from the files the run carries. The error is for the log.
[[nodiscard]] Expected<std::shared_ptr<const campaign::Package>, std::string> campaign_of_run(
    const campaign::RunFile& run);
// Whether the button "Go on" has something to do: the run is not at its end.
[[nodiscard]] bool can_go_on(const StoredRun& run) noexcept;
// The run "Go on" takes of these, the last one played first: the first that this program can open, else the first that
// is not at its end, whose answer says why it cannot go on; null = all are at their end.
[[nodiscard]] const StoredRun* run_to_go_on(const std::vector<StoredRun>& runs);
// The name before the place of a run ("Ruler, "), only when these runs of one campaign belong to several people
// (#2367).
[[nodiscard]] std::string ruler_before(const Session& session, const std::vector<StoredRun>& runs,
                                       const campaign::RunFile& run);
// The run as it lies on the disk, for that window; none when it has no file.
[[nodiscard]] std::vector<StoredRun> runs_like(const Session& session, const campaign::Run& run);
// The stations the player has come to in any run of the same campaign: "Another way" begins a run of its own.
[[nodiscard]] std::vector<std::string> stations_seen(const Session& session, const campaign::Run& run);
// The window with all stations of these runs.
[[nodiscard]] ui::Transition open_stations(const Options& options, Session& session,
                                           const std::vector<StoredRun>& runs);

}  // namespace openmoo2::app
