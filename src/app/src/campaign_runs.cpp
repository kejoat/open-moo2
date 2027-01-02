// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The runs through campaigns (campaign_runs.hpp): their files, what is noted when, going on and beginning again.
#include "campaign_runs.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <ranges>
#include <system_error>
#include <tuple>
#include <utility>

#include "campaign_boxes.hpp"
#include "campaign_script.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/campaign_stations_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "save_look.hpp"

namespace openmoo2::app {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t kRaceByte = 0x25, kBannerByte = 0x26;  // of a player's record

// Where the runs lie: beside the saves. Empty = this run of the program saves nothing.
const fs::path& run_folder(const Session& session) {
    return session.save_dir.empty() ? session.auto_save_dir : session.save_dir;
}

// The same run has the same name everywhere, so a save finds its file and nothing has to be looked up.
fs::path file_of(const fs::path& folder, const campaign::Run& run) {
    constexpr std::size_t kDigits = 16;
    const std::string mark = sha256_hex(std::format("{}\n{}\n{}\n{}", run.campaign, run.sha256, run.seed, run.again));
    return folder / std::format("RUN-{}{}", mark.substr(0, kDigits), campaign::kRunSuffix);
}

// The name of a run in the answers of the player: the digits of its file, for the settings take no other signs.
std::string mark_of(const campaign::Run& run) {
    constexpr std::size_t kBefore = 4;  // "RUN-"
    return content::to_utf8(file_of({}, run).stem()).substr(kBefore);
}
// The same for what the run is newer than.
std::string mark_beside(const campaign::Run& run) {
    return mark_of(run) + "-";
}

std::vector<fs::path> run_files(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (folder.empty()) {
        return out;
    }
    const std::string suffix = content::to_upper_ascii(campaign::kRunSuffix);
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (it->is_regular_file(one) && content::to_upper_ascii(content::to_utf8(it->path().extension())) == suffix) {
            out.push_back(it->path());
        }
    }
    return out;
}

bool is_saved(const Session& session, const campaign::Package& package) {
    return session.program_is_remake() && package.campaign.saving != campaign::Saving::never &&
           !run_folder(session).empty();
}

// The latest time a file can have been written: far behind, that is just now (kept-games.md "Which one is newer").
fs::file_time_type latest(const WrittenAt& at) {
    return at.clock == WrittenAt::Clock::behind ? fs::file_time_type::max() : at.time;
}

// The place of a run among those that make room: one that is over, one in which nothing is behind the player, the rest.
int worth(const StoredRun& run) {
    return run.file.finished ? 0 : campaign::has_history(run.file.last()) ? 2 : 1;
}

// Every name of a run whose language its file says, in the signs of the open data (#2149). All that reads a file of a
// run takes it like this, so the names of two states can be joined, shown and given to the next map.
campaign::RunFile in_open_letters(const Session& session, campaign::RunFile file) {
    const auto open = names_shown(session);
    if (!open) {
        return file;
    }
    const auto turn = [&open](std::optional<DataLanguage>& letters, const std::vector<std::string*>& names) {
        if (!letters || *letters == *open) {
            return;
        }
        for (std::string* name : names) {
            *name = render::turned_name(*name, *letters, *open);
        }
        letters = open;
    };
    const auto source = file.letters;
    turn(file.letters, {&file.ruler, &file.race_name});
    for (campaign::Entrance& e : file.entrances) {
        if (source && *source != *open) {
            turn_fleet_names(e.run.bag, *source, *open);
        }
        std::vector<std::string*> names;
        for (campaign::NamesBehind::Empire& m : e.behind.empires) {
            names.push_back(&m.ruler);
            names.push_back(&m.race);
        }
        for (campaign::NamesBehind::Star& s : e.behind.stars) {
            names.push_back(&s.name);
        }
        turn(e.behind.letters, names);
    }
    return file;
}

// `fresh` is there now: with more than kMostRuns the least of the others goes. One that cannot be read never does.
void make_room(const Session& session, const fs::path& fresh) {
    std::vector<StoredRun> runs = stored_runs(session);
    std::erase_if(runs, [&](const StoredRun& r) { return r.path == fresh; });
    while (runs.size() >= kMostRuns) {
        const auto goes = std::ranges::min_element(
            runs, {}, [](const StoredRun& r) { return std::pair{worth(r), latest(r.written)}; });
        std::error_code ec;
        fs::remove(goes->path, ec);
        OPENMOO2_LOG_INFO("app", "campaign: {} runs are kept, {} goes{}", kMostRuns, log::path_str(goes->path),
                          ec ? ": not now" : "");
        runs.erase(goes);
    }
}

// Writes the way. The file of before is replaced whole or stays; one that is no run any more gets a copy beside it.
// What had no room in the file is not in `way` any more either, else it would come back as the newest (#2851).
bool write_way(const Session& session, const fs::path& file, const std::optional<std::vector<std::uint8_t>>& known,
               campaign::RunFile& way) {
    std::error_code ec;
    if (const std::string problem = save_folder_problem(file.parent_path()); !problem.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign: the run is not kept: {}", problem);
        return false;
    }
    fs::create_directories(file.parent_path(), ec);
    const bool fresh = !fs::exists(file, ec);
    const auto [bytes, forgotten] = campaign::write_fitting_run_file(way);
    if (bytes.size() > campaign::kMaxRunFile) {  // nobody could read it: the state of before is worth more
        OPENMOO2_LOG_WARN("app", "campaign: the run is not kept: {} bytes, at most {} can be read", bytes.size(),
                          campaign::kMaxRunFile);
        return false;
    }
    const auto of_before =
        known ? std::optional{std::span<const std::uint8_t>{*known}} : std::optional<std::span<const std::uint8_t>>{};
    if (const auto problem = replace_known_file(file, of_before, bytes, kPatience)) {
        OPENMOO2_LOG_WARN("app", "campaign: the run is not kept in {}: {}", log::path_str(file),
                          file_problem_text(*problem, bytes.size()));
        return false;
    }
    campaign::forget_oldest(way, forgotten);
    if (fresh) {
        make_room(session, file);
    }
    OPENMOO2_LOG_DEBUG("app", "campaign: the run stands at {} in {}, {} stations", way.last().station,
                       log::path_str(file), way.entrances.size());
    return true;
}

// Reads the file of the way again, changes it and writes it: another program may have written there. `there`: whether
// it had one. `renew`: written also when nothing changes, for its time says what was played last.
void change_way(Session& session, campaign::RunFile way, bool write, bool renew,
                const std::function<void(campaign::RunFile&, bool there)>& change) {
    const fs::path file = file_of(run_folder(session), way.entrances.front().run);
    const FolderLock folder(file.parent_path());
    std::optional<std::vector<std::uint8_t>> known;
    bool same = false;
    if (auto bytes = read_file_bytes(file, campaign::kMaxRunFile, kPatience)) {
        if (auto there = campaign::read_run_file(*bytes)) {
            *there = in_open_letters(session, std::move(*there));  // `way` has them already
            const campaign::RunFile before = *there;
            for (campaign::Entrance& e : way.entrances) {
                (void)campaign::take_entrance(*there, std::move(e));
            }
            way = std::move(*there);
            change(way, true);
            same = way == before && !renew;
            known = std::move(*bytes);
            write = true;
        } else {
            OPENMOO2_LOG_WARN("app", "campaign: {} is not read: {}", log::path_str(file), there.error().text);
        }
    }
    if (!known) {
        change(way, false);
    }
    CampaignWay out{.file = std::move(way), .on_disk = same};
    if (write && !same) {
        out.on_disk = write_way(session, file, known, out.file);
    }
    session.campaign_way = std::make_shared<const CampaignWay>(std::move(out));
}

CampaignSeat seat_of_game(const Session& session) {
    if (!session.save || session.save->players.empty()) {
        return {};
    }
    const save::Player& player = session.save->players.front();
    return {.ruler = player.leader,
            .banner = static_cast<int>(player.raw[kBannerByte]),
            .race_name = player.race,
            .names_unknown = session.names_unknown};
}

bool is_remake_save(const fs::path& file) {
    return content::to_upper_ascii(content::to_utf8(file.extension())) == content::to_upper_ascii(save::kRemakeSuffix);
}

// The run of a save, what its map ended with and its date.
struct SavedRun {
    campaign::Run run{};
    std::string result{};
    std::int64_t stardate = 0;  // x 10
    int date_shift = 0;         // what its map adds to it when it is shown
};
std::optional<SavedRun> run_in_save(const fs::path& file, bool patient = false) {
    const auto save = [&file, patient] {
        const log::Quiet quiet;  // a look at it is no loading
        return patient ? save::load_save_patiently(file) : look_into_save(file);
    }();
    if (!save || !save->sidecar || save->sidecar->campaign_run.empty()) {
        return std::nullopt;
    }
    auto run = campaign::parse_run(save->sidecar->campaign_run);
    const auto map = campaign::parse_mission(save->sidecar->campaign_map);
    return run && map ? std::optional{SavedRun{.run = std::move(*run),
                                               .result = map->result,
                                               .stardate = save::full_stardate(save->save),
                                               .date_shift = shift_of_save(&*save->sidecar)}}
                      : std::nullopt;
}

// The saves of campaigns in the folder. Reading them all takes a while, so one look serves every run.
struct SavedFile {
    fs::path file{};
    SavedRun saved{};
};
std::vector<SavedFile> saved_files(const Session& session, bool patient = false) {
    std::vector<SavedFile> out;
    std::error_code ec;
    for (fs::directory_iterator it(run_folder(session), ec), end; !ec && it != end; it.increment(ec)) {
        if (!is_remake_save(it->path())) {
            continue;
        }
        if (auto saved = run_in_save(it->path(), patient)) {
            out.push_back({it->path(), std::move(*saved)});
        }
    }
    return out;
}

// Whether the run stands at the map of this save, in this attempt or an earlier one.
bool is_save_of(const SavedRun& saved, const campaign::Run& run) {
    return campaign::same_visit(saved.run, run) && saved.run.attempts >= run.attempts;
}

// Whether the map of the save has ended, and the run went on behind exactly this end.
bool leads_to(const SavedRun& saved, const campaign::Run& run) {
    const std::size_t maps = saved.run.results.size();
    return !saved.result.empty() && campaign::same_run(saved.run, run) && campaign::on_the_way(saved.run, run) &&
           run.results.size() > maps && run.results[maps].station == saved.run.station &&
           run.results[maps].result == saved.result;
}

// Whether the run has more maps behind it than this save, on the same way.
bool is_behind(const SavedRun& saved, const campaign::Run& run) {
    return campaign::same_run(saved.run, run) && campaign::on_the_way(saved.run, run) &&
           saved.run.results.size() < run.results.size();
}

// Why a run does not go on whose campaign cannot be opened, or that does not fit it.
std::string cannot_play_text(const Session& session) {
    return campaign_words(session,
                          "This version of the game cannot play the campaign of this run any more. The file stays as "
                          "it is.",
                          "Diese Version des Spiels kann die Kampagne dieses Laufs nicht mehr spielen. Die Datei "
                          "bleibt, wie sie ist.");
}

// The station is entered over the main menu, as at the start of a campaign.
ui::Transition enter_stored(const Options& options, Session& session, campaign::RunFile file, bool on_disk) {
    auto package = campaign_of_run(file);
    if (!package) {
        OPENMOO2_LOG_WARN("app", "campaign: a run cannot go on: {}", package.error());
        return stop_campaign_with(session, cannot_play_text(session));
    }
    if (!script_allowed(session, **package)) {
        auto question = ask_for_script(session, **package, [&options, &session, file, on_disk](bool yes) {
            return yes ? enter_stored(options, session, file, on_disk) : ui::Transition::stay();
        });
        return question ? std::move(*question) : stop_campaign_with(session, question.error());
    }
    auto menu = open_main_menu(options, session);  // nobody plays a map now
    if (!menu) {
        return stop_campaign_with(session, menu.error());
    }
    session.editor_test.reset();
    session.campaign.reset();
    session.campaign_start.reset();
    session.new_game_mods = {};
    const campaign::Entrance here = file.entrances.at(file.current);
    const bool unread = file.result_unread;
    // A run whose letters nobody knows gives the next map names whose letters nobody knows, never a wrong language.
    const CampaignSeat seat{
        .ruler = file.ruler, .banner = file.banner, .race_name = file.race_name, .names_unknown = !file.letters};
    session.story_names = names_as_game(**package, file, here.run);
    session.campaign_way = std::make_shared<const CampaignWay>(CampaignWay{std::move(file), on_disk});
    OPENMOO2_LOG_INFO("app", "campaign {}: the run goes on at {}", here.run.campaign, here.run.station);
    const auto enter = [&options, &session, package = *package, run = here.run, seat] {
        return enter_campaign_station(options, session, package, run, seat);
    };
    ui::Transition next = unread && !here.run.results.empty()
                              ? show_result_page(session, last_result_page(session, **package, here.run), {.go = enter})
                              : enter();
    return next.kind == ui::Transition::Kind::push ? ui::Transition::restart(std::move(*menu), std::move(next.next))
                                                   : std::move(next);
}

// Whether the player has said, or shown by playing it, that `run` is newer than this state of another file.
bool goes_before(const Session& session, const StoredRun& run, const fs::path& other) {
    return answered_about(session, {}, mark_beside(run.file.last()), other);
}

// Runs whose clock was wrong stand where the player has put them: behind one he has played since.
void order_by_answers(const Session& session, std::vector<StoredRun>& runs) {
    if (session.options.declined_states.empty()) {
        return;
    }
    std::vector<StoredRun> out;
    while (!runs.empty()) {
        const auto first = std::ranges::find_if(runs, [&](const StoredRun& r) {
            return std::ranges::none_of(
                runs, [&](const StoredRun& o) { return o.path != r.path && goes_before(session, o, r.path); });
        });
        const auto next = first == runs.end() ? runs.begin() : first;
        out.push_back(std::move(*next));
        runs.erase(next);
    }
    runs = std::move(out);
}

// The run is played now, so it is newer than every run whose file has the time of a wrong clock.
void settle_against_others(Session& session, const campaign::Run& run) {
    std::string marks;
    for (const StoredRun& other : stored_runs(session)) {
        if (other.written.clock != WrittenAt::Clock::right && !campaign::same_run(other.file.last(), run) &&
            !answered_about(session, {}, mark_beside(run), other.path)) {
            marks = add_answers(marks, answer_about(mark_beside(run), other.path));
        }
    }
    if (marks.empty()) {
        return;
    }
    session.options.declined_states = with_declined(session.options.declined_states, marks);
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

// What Continue would open or ask about.
std::vector<fs::path> saves_of(const ContinueStep& step) {
    std::vector<fs::path> out{step.opens.file, step.other.file, step.newer ? step.newer->state.file : fs::path{},
                              step.further ? step.further->file : fs::path{}};
    std::erase_if(out, [](const fs::path& file) { return file.empty(); });
    return out;
}

bool stands_at_map(const campaign::Package& package, const campaign::RunFile& run) {
    return package.campaign.station(run.last().station)->kind == campaign::StationKind::map;
}

std::string date_words(const Session& session, const fs::path& file) {
    const auto t = file_time(file);
    return !t ? std::string{}
           : session.language == Language::german
               ? std::format("{}.{}. {}:{:02}", t->day, t->month, t->hour, t->minute)
               : std::format("{}-{:02}-{:02} {}:{:02}", t->year, t->month, t->day, t->hour, t->minute);
}

}  // namespace

std::vector<StoredRun> stored_runs(const Session& session, std::vector<UnreadRun>* unread, bool patient) {
    std::vector<StoredRun> out;
    Patience all{patient ? kPatience : std::chrono::milliseconds{0}};
    if (session.program_is_classic()) {
        return out;
    }
    for (const fs::path& file : run_files(run_folder(session))) {
        const auto bytes =
            patient ? read_file_bytes(file, campaign::kMaxRunFile, all) : read_file_bytes(file, campaign::kMaxRunFile);
        auto run = bytes ? campaign::read_run_file(*bytes)
                         : Expected<campaign::RunFile, campaign::RunFileError>{
                               Unexpected<campaign::RunFileError>{{.text = bytes.error().text()}}};
        if (run) {
            out.push_back(
                {.path = file, .file = in_open_letters(session, std::move(*run)), .written = written_at(file)});
            continue;
        }
        OPENMOO2_LOG_WARN("app", "campaign: {} is not read and stays as it is: {}", log::path_str(file),
                          run.error().text);
        const bool held = !bytes && bytes.error().why == ReadError::Why::unreadable;
        if (held && !patient) {
            HeldLooks::note(file);
        }
        if (unread != nullptr) {
            using Why = UnreadRun::Why;
            unread->push_back({.path = file, .why = held ? Why::held : run.error().newer ? Why::newer : Why::damaged});
        }
    }
    std::ranges::sort(out, std::ranges::greater{},
                      [](const StoredRun& r) { return std::tuple{latest(r.written), r.written.time, r.path}; });
    order_by_answers(session, out);
    return out;
}

RunsFound runs_found(const Session& session) {
    RunsFound out;
    out.runs = stored_runs(session, &out.unread, true);
    return out;
}

// ---- noting ----

campaign::NamesBehind names_of_map(const Session& session, const campaign::Run& run) {
    campaign::NamesBehind out;
    if (!session.campaign || !session.save || !campaign::same_run(session.campaign->run, run) ||
        run.results.size() <= session.campaign->run.results.size()) {
        return out;
    }
    out.letters = names_written(session);
    const save::SaveFile& game = *session.save;
    const campaign::Map& map = session.campaign->station().map;
    const std::size_t empires = std::min({map.empires.size(), game.players.size(), campaign::kMostEmpiresBehind});
    for (std::size_t i = 0; i < empires; ++i) {
        out.empires.push_back({.ruler = game.players[i].leader,
                               .race = game.players[i].race,
                               .race_number = game.players[i].raw[kRaceByte]});
    }
    for (const campaign::Place& place : map.places) {
        const auto star = static_cast<std::size_t>(std::max(place.star, 0));
        if (star < std::min(game.stars.size(), campaign::kMostStarsBehind) &&
            out.stars.size() < campaign::kMostStarsBehind) {
            out.stars.push_back({.number = static_cast<std::uint16_t>(star), .name = game.stars[star].name});
        }
    }
    return out;
}

std::uint32_t date_behind(const campaign::Package& package, const campaign::Run& run) {
    const campaign::Station* station = package.campaign.station(run.station);
    const bool behind = station != nullptr && station->kind != campaign::StationKind::map && !run.results.empty();
    constexpr std::int64_t kMostTurns = 1'000'000'000;  // a file of somebody else's may have any number
    return static_cast<std::uint32_t>(campaign::kUsualDate +
                                      (behind ? std::clamp<std::int64_t>(run.results.back().turns, 0, kMostTurns) : 0));
}

std::shared_ptr<const save::SaveFile> names_as_game(const campaign::Package& package, const campaign::RunFile& file,
                                                    const campaign::Run& run) {
    const campaign::NamesBehind names = campaign::names_behind(file, run);
    auto out = std::make_shared<save::SaveFile>();
    save::set_full_stardate(*out, date_behind(package, run));
    for (const campaign::NamesBehind::Empire& m : names.empires) {
        save::Player& player = out->players.emplace_back();
        player.leader = m.ruler;
        player.race = m.race;
        player.raw[kRaceByte] = m.race_number;
    }
    if (out->players.empty()) {
        save::Player& player = out->players.emplace_back();
        player.leader = file.ruler;
        player.race = file.race_name;
        player.raw[kRaceByte] = static_cast<std::uint8_t>(std::max(package.campaign.race, 0));
    }
    for (const campaign::NamesBehind::Star& s : names.stars) {
        out->stars.resize(std::max<std::size_t>(out->stars.size(), std::size_t{s.number} + 1));
        out->stars[s.number].name = s.name;
    }
    return out;
}

void note_station(Session& session, const campaign::Package& package, const campaign::Run& run,
                  const CampaignSeat& seat, StationNote note) {
    if (!is_saved(session, package)) {
        session.campaign_way.reset();
        return;
    }
    campaign::RunFile way;
    if (session.campaign_way && campaign::same_run(session.campaign_way->file.last(), run)) {
        way = session.campaign_way->file;
    } else {
        way.files = campaign::pack_files(package.files);
        if (session.campaign && campaign::same_run(session.campaign->run, run)) {
            way.entrances.push_back({.run = session.campaign->run});  // a loaded map: the way begins there
        }
    }
    way.ruler = seat.ruler;
    way.banner = seat.banner;
    way.race_name = seat.race_name;
    way.letters = seat.names_unknown ? std::nullopt : names_shown(session);
    const auto change = [&](campaign::RunFile& file, bool there) {
        const std::size_t at = campaign::take_entrance(file, {.run = run, .behind = note.behind});
        if (!note.go && there && at != file.current) {
            return;
        }
        const bool stays = file.current == at && file.entrances[at].run.attempts == run.attempts;
        file.entrances[at].run.attempts = run.attempts;  // he may play an earlier try again
        file.entrances[at].run.tried = run.tried;        // with what was tried before that one
        file.finished = file.finished && file.current == at;
        file.played = note.turn || (file.played && stays && !note.begins);
        file.current = at;
        file.result_unread = note.unread;
    };
    if (way.entrances.empty()) {
        (void)campaign::take_entrance(way, {.run = run, .behind = note.behind});
    }
    // Whoever goes on from the main menu has chosen this run: it is the one played last from now on.
    const bool renew = note.turn || (note.go && !session.in_game);
    if (renew) {
        settle_against_others(session, run);  // first: a crash behind it finds both or the answer alone
    }
    change_way(session, std::move(way), note.turn || campaign::has_history(run), renew, change);
    if (note.turn) {
        auto written = std::make_shared<CampaignWay>(*session.campaign_way);
        written->game = session.own_files;
        session.campaign_way = std::move(written);
    }
}

void note_played_turn(Session& session) {
    if (!session.campaign) {
        return;
    }
    const campaign::Run& run = session.campaign->run;
    const CampaignWay* const way = session.campaign_way.get();
    if (way != nullptr && way->on_disk && way->game == session.own_files &&
        campaign::same_visit(way->file.last(), run) && way->file.last().attempts == run.attempts) {
        return;
    }
    note_station(session, *session.campaign->package, run, seat_of_game(session), {.turn = true});
}

void note_ended_map(Session& session) {
    session.story_names.reset();
    if (!session.campaign || !session.campaign->map_ended() || nothing_played(session)) {
        return;  // whoever only looks at an old save has not come here now
    }
    const CampaignGame& game = *session.campaign;
    const campaign::Run next = after_running_map(session).next;
    if (next.station != game.run.station) {  // else he tries again, and the start of the map is saved
        note_station(session, *game.package, next, seat_of_game(session),
                     {.unread = true, .behind = names_of_map(session, next)});
    }
}

void note_finished(Session& session, const campaign::Run& run) {
    if (run_is_kept(session, run)) {  // he really stands at this ending
        change_way(session, session.campaign_way->file, true, false,
                   [&run](campaign::RunFile& file, bool) {  // another program may have led it elsewhere since
                       file.finished = file.finished || campaign::same_visit(file.last(), run);
                   });
    }
}

bool run_is_kept(const Session& session, const campaign::Run& run) {
    return session.campaign_way && session.campaign_way->on_disk &&
           campaign::same_visit(session.campaign_way->file.last(), run);
}

void forget_way(Session& session) {
    session.campaign_way.reset();
    session.story_names.reset();
}

std::uint32_t free_number(const Session& session, const campaign::Run& run) {
    constexpr std::uint32_t kHighest = 1'000'000'000;  // a file of somebody else's may have any number
    campaign::Run next = run;
    for (const StoredRun& r : stored_runs(session)) {
        campaign::Run first = r.file.last();
        first.again = run.again;
        if (campaign::same_run(first, run) && r.file.last().again < kHighest) {
            next.again = std::max(next.again, r.file.last().again + 1);
        }
    }
    // The saves of a run stay when its file goes.
    for (const SavedFile& one : saved_files(session)) {
        campaign::Run first = one.saved.run;
        first.again = run.again;
        if (campaign::same_run(first, run) && one.saved.run.again < kHighest) {
            next.again = std::max(next.again, one.saved.run.again + 1);
        }
    }
    // A file that cannot be read has the name of its number, too: nothing is written over it.
    const auto taken = [&] {
        std::error_code ec;
        return fs::exists(file_of(run_folder(session), next), ec);
    };
    while (taken()) {
        ++next.again;
    }
    return next.again;
}

// ---- going on ----

Expected<std::shared_ptr<const campaign::Package>, std::string> campaign_of_run(const campaign::RunFile& run) {
    auto files = campaign::unpack_files(run.files);
    if (!files) {
        return Unexpected<std::string>{files.error()};
    }
    auto package = campaign::open_package(std::move(*files), campaign::FilesFrom::save);
    if (!package) {
        return Unexpected<std::string>{campaign::sentences_of(package.error())};
    }
    const campaign::StationsOfStory story = campaign::stations_of_story((*package)->campaign);  // up to 1000 entrances
    for (const campaign::Entrance& e : run.entrances) {
        if (std::string error = campaign::check_run(**package, e.run, story); !error.empty()) {
            return Unexpected<std::string>{std::move(error)};
        }
    }
    return campaign::settled(*package, run.last());
}

bool can_go_on(const StoredRun& run) noexcept {
    return !run.file.finished;
}

const StoredRun* run_to_go_on(const std::vector<StoredRun>& runs) {
    const StoredRun* first = nullptr;
    for (const StoredRun& run : runs) {
        if (can_go_on(run) && campaign_of_run(run.file)) {
            return &run;
        }
        first = first == nullptr && can_go_on(run) ? &run : first;
    }
    return first;
}

std::vector<SaveOfRun> saves_of_run(const Session& session, const campaign::RunFile& run, bool patient) {
    std::vector<SaveOfRun> found;
    for (const auto& [file, saved] : saved_files(session, patient)) {
        if (is_save_of(saved, run.last())) {
            found.push_back({.file = file,
                             .written = written_at(file),
                             .attempt = saved.run.attempts,
                             .stardate = saved.stardate,
                             .date_shift = saved.date_shift});
        }
    }
    // What is surely older than another one goes, but not one that is further on the same way: its clock was wrong by
    // some hours. More than one stays only when a clock was wrong.
    std::vector<SaveOfRun> out;
    std::ranges::copy_if(found, std::back_inserter(out), [&](const SaveOfRun& one) {
        return std::ranges::none_of(found, [&](const SaveOfRun& other) {
            return written_order(one.written, other.written) < 0 &&
                   !(one.attempt == other.attempt && one.stardate > other.stardate &&
                     on_the_way_to(other.file, one.file));
        });
    });
    std::ranges::sort(out, std::ranges::greater{},
                      [](const SaveOfRun& s) { return std::tuple{s.attempt, s.stardate, latest(s.written), s.file}; });
    // Nothing is lost with one that lies on the way to a further one.
    for (std::size_t i = 1; i < out.size();) {
        const bool passed = std::ranges::any_of(out | std::views::take(static_cast<std::ptrdiff_t>(i)),
                                                [&](const SaveOfRun& s) { return on_the_way_to(out[i].file, s.file); });
        if (passed) {
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    return out;
}

fs::path save_of_run(const Session& session, const campaign::RunFile& run, bool patient) {
    const std::vector<SaveOfRun> saves = saves_of_run(session, run, patient);
    return saves.empty() ? fs::path{} : saves.front().file;
}

namespace {

// A question over the list of the campaigns; without its pictures nothing happens.
ui::Transition ask(Session& session, const std::string& text, std::function<ui::Transition(bool)> then) {
    auto art = session.assets ? ui::load_confirm_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!art || !fonts) {
        return ui::Transition::stay();
    }
    auto question = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, render::utf8_to_font_text(text), nullptr,
                                                           ui::box_text_base(ui::kQuestionKindBase, 0));
    question->set_beside_game();
    question->set_follow_up(std::move(then));
    return ui::Transition::push(std::move(question));
}

// After a wrong clock nobody knows which save of the map is the newest: one after the other is offered.
ui::Transition ask_which_save(const Options& options, Session& session, const std::vector<SaveOfRun>& saves,
                              std::size_t at) {
    const bool more = at + 1 < saves.size();
    const std::string name = content::to_utf8(saves[at].file.stem());
    const std::string date = stardate_text(session, saves[at].stardate, saves[at].date_shift);
    const std::string text =
        session.language == Language::german
            ? std::format(
                  "Du hast mehrere Spielstände dieser Karte. Die Uhr ging einmal falsch, darum ist nicht klar, "
                  "welcher der neueste ist. Mit {} weiterspielen, Sternzeit {}?{}",
                  name, date, more ? " NO bietet den nächsten an." : "")
            : std::format(
                  "You have several saves of this map. The clock was wrong once, so it is not clear which is "
                  "the newest. Go on with {}, stardate {}?{}",
                  name, date, more ? " NO offers the next one." : "");
    return ask(session, text, [&options, &session, saves, at, more](bool yes) {
        return yes    ? open_saved_game(options, session, saves[at].file)
               : more ? ask_which_save(options, session, saves, at + 1)
                      : ui::Transition::pop();
    });
}

}  // namespace

ui::Transition go_on_with(const Options& options, Session& session, const StoredRun& run) {
    // A save of the map holds everything the run knows, and more. Two are compared once more, and one that is held then
    // would bring a question which of them it is (#2904).
    bool waited = false;
    const std::vector<SaveOfRun> saves =
        look_patiently(waited, [&](const HeldLooks&) { return saves_of_run(session, run.file, true); });
    if (!saves.empty()) {
        OPENMOO2_LOG_INFO("app", "campaign: the run goes on with {}, one of {} that may be the newest",
                          log::path_str(saves.front().file), saves.size());
        return saves.size() == 1 ? open_saved_game(options, session, saves.front().file)
                                 : ask_which_save(options, session, saves, 0);
    }
    const auto package = campaign_of_run(run.file);
    if (!run.file.played || !package || !stands_at_map(**package, run.file)) {
        return enter_stored(options, session, run.file, true);
    }
    // Turns were played there, and no save of them can be read: the map does not begin anew without a word.
    OPENMOO2_LOG_WARN("app", "campaign: {} stands at a map without a save that can be read", log::path_str(run.path));
    return ask(
        session,
        campaign_words(
            session,
            "You have played this map, but no save of it can be read now. If another program has it open, try again in "
            "a moment. Begin the map again from its start?",
            "Du hast diese Karte schon gespielt, aber gerade lässt sich kein Spielstand davon lesen. Hat ein anderes "
            "Programm ihn geöffnet, versuch es gleich noch einmal. Die Karte von vorn beginnen?"),
        [&options, &session, file = run.file](bool yes) {
            return yes ? enter_stored(options, session, file, true) : ui::Transition::pop();
        });
}

ui::Transition start_again_from(const Options& options, Session& session, const StoredRun& run, std::size_t at) {
    campaign::RunFile again = campaign::begin_again(run.file, at, free_number(session, run.file.last()));
    OPENMOO2_LOG_INFO("app", "campaign: again from the station {}, as run {}", again.last().station,
                      again.last().again);
    return enter_stored(options, session, std::move(again), false);
}

std::optional<RunToContinue> run_to_continue(const Session& session, const ContinueStep& step) {
    return run_to_continue(session, step, stored_runs(session));
}

std::optional<RunToContinue> run_to_continue(const Session& session, const ContinueStep& step,
                                             std::vector<StoredRun> runs) {
    const std::vector<fs::path> saves = saves_of(step);
    if (runs.empty()) {
        return std::nullopt;
    }
    std::optional<std::vector<SavedFile>> files;  // read when somebody asks: most runs do not stand at a map
    const auto has_save = [&](const StoredRun& run) {
        if (!files) {
            files = saved_files(session);
        }
        return std::ranges::any_of(*files, [&](const SavedFile& f) { return is_save_of(f.saved, run.file.last()); });
    };
    // The first map without a save would only begin again: that is no going on, and an older game comes first. So would
    // a played map without its save: only when there is nothing else, and then he is asked. What is passed over hides
    // no older run.
    std::erase_if(runs, [&](const StoredRun& run) {
        if (!can_go_on(run) || !campaign::has_history(run.file.last()) ||
            answered_about(session, step.answers, mark_of(run.file.last()), run.path)) {
            return true;
        }
        const auto package = campaign_of_run(run.file);
        return !package || (run.file.played && !saves.empty() && stands_at_map(**package, run.file) && !has_save(run));
    });
    for (StoredRun& run : runs) {
        bool ask = false, older = false;
        for (const fs::path& save : saves) {
            const std::partial_ordering order = written_order(run.written, written_at(save));
            if (order > 0 || goes_before(session, run, save)) {
                continue;
            }
            const auto saved = run_in_save(save);
            if (saved && (leads_to(*saved, run.file.last()) || (order == 0 && is_behind(*saved, run.file.last())))) {
                continue;  // the ended map he left, or at the same time the further one: a stick counts in two seconds
            }
            older = older || order != std::partial_ordering::unordered;  // the save is what he has played last
            ask = true;
        }
        for (const StoredRun& other : runs) {
            const std::partial_ordering order = written_order(run.written, other.written);
            // A YES to the other one said that it is newer than this state, one to this run the opposite.
            // It beats the time: a wrong one does not look wrong any more once it has passed.
            older =
                older || goes_before(session, other, run.path) || (order < 0 && !goes_before(session, run, other.path));
            ask = ask || (other.path != run.path && order == std::partial_ordering::unordered &&
                          !goes_before(session, run, other.path));
        }
        if (older) {
            continue;
        }
        // At a map the saves tell where he is, when Continue has one of this run before it. A save of his own may be
        // the only one, with another game in slot 10.
        const bool known = std::ranges::any_of(saves, [&](const fs::path& save) {
            const auto saved = run_in_save(save);
            return saved && campaign::same_run(saved->run, run.file.last());
        });
        if (known && has_save(run)) {
            if (!ask) {
                return std::nullopt;
            }
            continue;
        }
        return RunToContinue{.run = std::move(run), .ask = ask};
    }
    return std::nullopt;
}

std::optional<UnreadRun> unread_run_after(const Session& session, const ContinueStep& step) {
    return unread_run_after(step, runs_found(session));
}

std::optional<UnreadRun> unread_run_after(const ContinueStep& step, const RunsFound& found) {
    std::vector<fs::path> others = saves_of(step);
    for (const StoredRun& run : found.runs) {
        others.push_back(run.path);
    }
    if (others.empty()) {
        return std::nullopt;  // Continue has nothing older to open
    }
    for (const UnreadRun& one : found.unread) {
        const WrittenAt written = written_at(one.path);
        if (std::ranges::all_of(others, [&](const fs::path& f) { return written_order(written, written_at(f)) > 0; })) {
            return one;
        }
    }
    return std::nullopt;
}

std::string unread_run_message(const Session& session, const UnreadRun& run) {
    const std::string name = content::to_utf8(run.path.stem());  // the whole name does not fit into a line
    switch (run.why) {
        case UnreadRun::Why::held:
            return campaign_words(
                session,
                std::format("How far you are in a campaign stands in {}. This file cannot be read now, perhaps another "
                            "program has it open. Try again in a moment, or load a save.",
                            name),
                std::format("Wie weit du in einer Kampagne bist, steht in {}. Die Datei lässt sich gerade nicht lesen, "
                            "vielleicht hat ein anderes Programm sie geöffnet. Versuch es gleich noch einmal oder lade "
                            "einen Spielstand.",
                            name));
        case UnreadRun::Why::newer:
            return campaign_words(
                session,
                std::format("How far you are in a campaign stands in {}. A newer OpenMOO2 wrote this file, so this one "
                            "cannot read it. It stays as it is. Go on with your last save?",
                            name),
                std::format("Wie weit du in einer Kampagne bist, steht in {}. Ein neueres OpenMOO2 hat die Datei "
                            "geschrieben, dieses kann sie nicht lesen. Sie bleibt, wie sie ist. Mit dem letzten "
                            "Spielstand weiterspielen?",
                            name));
        case UnreadRun::Why::damaged:
            break;
    }
    return campaign_words(
        session,
        std::format("How far you are in a campaign stands in {}, and this file is damaged. It stays as it is. Go on "
                    "with your last save?",
                    name),
        std::format(
            "Wie weit du in einer Kampagne bist, steht in {}, und die Datei ist beschädigt. Sie bleibt, wie sie "
            "ist. Mit dem letzten Spielstand weiterspielen?",
            name));
}

std::string no_to_run(const StoredRun& run) {
    return answer_about(mark_of(run.file.last()), run.path);
}

void yes_to_run(Session& session, const StoredRun& run, const ContinueStep& step) {
    std::vector<fs::path> beside = saves_of(step);
    for (const StoredRun& other : stored_runs(session)) {
        if (other.path != run.path) {
            beside.push_back(other.path);
        }
    }
    // What he has said on the way to this YES counts, too.
    std::string answers = step.answers;
    for (const fs::path& file : beside) {
        answers = add_answers(answers, answer_about(mark_beside(run.file.last()), file));
    }
    session.options.declined_states = with_declined(session.options.declined_states, answers);
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

std::optional<StoredRun> run_behind(const Session& session, const fs::path& save, std::string_view answers) {
    const auto saved = session.program_is_remake() ? run_in_save(save) : std::nullopt;
    if (!saved || saved->result.empty()) {
        return std::nullopt;
    }
    for (StoredRun& run : stored_runs(session)) {
        if (can_go_on(run) && leads_to(*saved, run.file.last()) &&
            !answered_about(session, answers, mark_of(run.file.last()), run.path) &&
            save_of_run(session, run.file).empty() && campaign_of_run(run.file)) {
            return std::move(run);
        }
    }
    return std::nullopt;
}

constexpr std::size_t kLongestTitle = 80;  // of a campaign or a station in a question

std::string finished_run_question(const Session& session, const fs::path& save) {
    const auto saved = session.program_is_remake() ? run_in_save(save) : std::nullopt;
    if (!saved) {
        return {};
    }
    for (const StoredRun& run : stored_runs(session)) {
        if (!run.file.finished || !is_behind(*saved, run.file.last())) {
            continue;
        }
        const auto package = campaign_of_run(run.file);
        const std::string title =
            quoted_title(package ? campaign_title(session, **package) : run.file.last().campaign, kLongestTitle);
        OPENMOO2_LOG_INFO("app", "continue: {} is of a run that is over, the player is asked", log::path_str(save));
        return session.language == Language::german
                   ? std::format(
                         "Du hast die Kampagne {} zu Ende gespielt. Willst du trotzdem deinen letzten "
                         "Spielstand davon laden?",
                         title)
                   : std::format(
                         "You have played the campaign {} to its end. Do you want to load your last save "
                         "of it all the same?",
                         title);
    }
    return {};
}

std::string run_question(const Session& session, const StoredRun& run) {
    const auto package = campaign_of_run(run.file);
    const std::string where =
        quoted_title(package ? station_words(session, **package, run.file, run.file.current) : run.file.last().station,
                     kLongestTitle);
    const std::string title =
        quoted_title(package ? campaign_title(session, **package) : run.file.last().campaign, kLongestTitle);
    return session.language == Language::german
               ? std::format(
                     "Vielleicht hast du zuletzt die Kampagne {} gespielt: {}. Die Uhr ging einmal falsch. Dort "
                     "weiterspielen?",
                     title, where)
               : std::format("You may have played the campaign {} last: {}. The clock was wrong once. Go on there?",
                             title, where);
}

// ---- the window ----

std::string ruler_before(const Session& session, const std::vector<StoredRun>& runs, const campaign::RunFile& run) {
    const bool several =
        std::ranges::any_of(runs, [&](const StoredRun& other) { return other.file.ruler != run.ruler; });
    return several && !run.ruler.empty() ? data_name(session, run.ruler) + ", " : std::string{};
}

std::vector<StoredRun> runs_like(const Session& session, const campaign::Run& run) {
    std::vector<StoredRun> out = stored_runs(session);
    std::erase_if(out, [&run](const StoredRun& r) { return !campaign::same_run(r.file.last(), run); });
    return out;
}

std::vector<std::string> stations_seen(const Session& session, const campaign::Run& run) {
    std::vector<std::string> out;
    const auto take = [&](const campaign::RunFile& file) {
        if (!file.entrances.empty() && file.last().campaign == run.campaign && file.last().sha256 == run.sha256) {
            for (const campaign::Entrance& e : file.entrances) {
                out.push_back(e.run.station);
            }
        }
    };
    for (const StoredRun& r : stored_runs(session)) {
        take(r.file);
    }
    if (session.campaign_way) {  // it may have no file
        take(session.campaign_way->file);
    }
    return out;
}

ui::Transition open_stations(const Options& options, Session& session, const std::vector<StoredRun>& runs) {
    auto art = session.assets ? ui::load_metal_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::MetalArt>, std::string>{
                                    Unexpected<std::string>{std::string{"no data is open"}}};
    if (!art) {
        return stop_campaign_with(session, art.error());
    }
    struct Place {
        std::size_t run = 0, at = 0;
        bool go_on = false;
    };
    auto places = std::make_shared<std::vector<Place>>();
    auto all = std::make_shared<const std::vector<StoredRun>>(runs);
    std::vector<ui::StationRow> rows;
    std::string title;
    for (std::size_t r = 0; r < all->size(); ++r) {
        const campaign::RunFile& file = (*all)[r].file;
        const auto package = campaign_of_run(file);
        if (!package) {
            OPENMOO2_LOG_WARN("app", "campaign: the stations of {} are not shown: {}", log::path_str((*all)[r].path),
                              package.error());
            continue;
        }
        title = title.empty() ? campaign_title(session, **package) : title;
        const std::string when = date_words(session, (*all)[r].path);
        const auto add = [&](std::size_t at, bool go_on) {
            const campaign::Run& run = file.entrances[at].run;
            std::string about = history_words(session, **package, file, at);
            if (!go_on && !campaign::on_the_way(run, file.last())) {
                about = campaign_words(session, "On another way than the one you play now.\n",
                                       "Auf einem anderen Weg als dem, den du jetzt spielst.\n") +
                        about;
            }
            rows.push_back({.title = ruler_before(session, *all, file) + station_words(session, **package, file, at),
                            .date = go_on ? when : std::string{},
                            .about = std::move(about),
                            .go_on = go_on});
            places->push_back({r, at, go_on});
        };
        if (can_go_on((*all)[r])) {
            add(file.current, true);
        }
        for (std::size_t at = file.entrances.size(); at-- > 0;) {
            add(at, false);
        }
    }
    if (rows.empty()) {  // no run of this campaign can be opened: a box over the list, not an empty window
        return show_campaign_boxes(session,
                                   {{campaign_words(session, "Campaign", "Kampagne"), cannot_play_text(session)}}, {});
    }
    return ui::Transition::push(std::make_unique<ui::CampaignStationsScreen>(
        std::move(*art), std::move(title), std::move(rows), session.language,
        [&options, &session, places, all](std::size_t row) {
            const Place& p = places->at(row);
            const StoredRun& run = all->at(p.run);
            return p.go_on ? go_on_with(options, session, run) : start_again_from(options, session, run, p.at);
        }));
}

}  // namespace openmoo2::app
