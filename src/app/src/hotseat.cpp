// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several humans at one computer (hotseat.hpp): whose turn it is, each one's view and log, and the screens between.
#include "openmoo2/app/hotseat.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "alone_question.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "net_room_flow.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/saved_seats.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/score_view.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "shown_names.hpp"
#include "turn_box.hpp"
#include "turn_run.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

// H string of a player's line; offsets in a player record; the first stardate x 10.
constexpr std::size_t kHSeatLine = 0xFC;  // ruler, race, score
constexpr std::size_t kRaceByte = 0x25, kBannerByte = 0x26;
constexpr std::uint32_t kFirstStardate = 35000;

SeatMemory& seats_of(Session& session) {
    if (!session.seats) {
        session.seats = std::make_shared<SeatMemory>();
    }
    return *session.seats;
}

// 1234567 -> "1,234,567", as the original prints scores.
std::string with_commas(int value) {
    std::string digits = std::to_string(value < 0 ? -value : value);
    for (std::size_t at = digits.size(); at > 3; at -= 3) {
        digits.insert(at - 3, 1, ',');
    }
    return value < 0 ? "-" + digits : digits;
}

// The view of the human at the computer goes into his own drawer.
void store_view(Session& session) {
    SeatMemory& seats = seats_of(session);
    if (!seats.at_computer || *seats.at_computer >= seats.views.size()) {
        return;
    }
    SeatView& view = seats.views[*seats.at_computer];
    view.map_camera = session.map_camera;
    view.map_light = session.map_light;
    view.map_zoom = session.map_zoom;
    view.turn_box = session.turn_box;
    view.report_tab = session.report_tab;
    view.colony_scroll = session.colony_scroll;
    view.fleet_filters = session.fleet_filters;
    view.last_destination = session.last_destination;
    view.shown_star = session.shown_star;
    view.log_filter = session.log_filter;
    view.design_memory = session.design_memory;
    view.log = session.log;
}

// Nothing of the human before stays in the session, not even while nobody has sat down yet. In Classic the original's
// way: tabs, scroll places, filters and the star shown last belong to the program (docs/re/hotseat.md).
void show_view(Session& session, const SeatView& view) {
    session.map_camera = view.map_camera;
    session.map_light = view.map_light;
    session.map_zoom = view.map_zoom;
    session.turn_box = view.turn_box;
    if (session.program_is_remake()) {
        session.report_tab = view.report_tab;
        session.colony_scroll = view.colony_scroll;
        session.fleet_filters = view.fleet_filters;
        session.design_memory = view.design_memory;
        session.shown_star = view.shown_star;
        session.log_filter = view.log_filter;
    }
    session.last_destination = view.last_destination;
    session.log = view.log;  // his own log; nothing of the human before stays
    session.log.set_limit(message_limit(session, session.log.size()));
    session.idle_colony_shown.reset();
    session.idle_left_out.clear();
    session.command_count = {};  // the recount of the box belongs to the human who opened it
    session.pending_landing.reset();
    session.pending_news.clear();
    session.pending_reports.clear();
    session.pending_summary = false;
    session.new_ships_unread = {};
    session.pending_invaders.reset();
    session.news_events.clear();
    session.open_window.reset();
    session.lost_told.clear();
    session.settlers_wait.clear();
}

// The map of the human who has sat down, with the windows of the turn. `first_look`: his first one at this turn.
Expected<std::unique_ptr<ui::Screen>, std::string> map_of_seat(Session& session, const std::string& name,
                                                               bool first_look) {
    auto map = build_galaxy_map(session, name);
    if (map) {
        arm_loaded_reports(session, **map);
        if (first_look) {
            hide_lines_behind_windows(session, **map);
        }
        arm_turn_box(session, **map);
        if (auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(map->get()); galaxy != nullptr && hotseat_game(session)) {
            show_done_banners(session, *galaxy);
        }
    }
    return map;
}

// Nobody sits at the computer any more: the last one's view goes into his drawer.
void leave_seat(Session& session) {
    store_view(session);
    SeatMemory& seats = seats_of(session);
    seats.at_computer.reset();
    seats.window_for.reset();
    show_view(session, {});
}

// The rows of the "next player" screen.
Expected<std::vector<ui::SeatRow>, std::string> seat_rows(Session& session, const std::vector<save::Seat>& seats) {
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    std::array<std::uint8_t, 64> costs{};
    if (session.files) {
        if (auto entry = session.files->entry("RACESTUF.LBX", 6)) {
            std::copy_n(entry->begin(), std::min<std::size_t>(entry->size(), costs.size()), costs.begin());
        } else {
            OPENMOO2_LOG_WARN("app", "next player: race cost record not read: {}", entry.error());
        }
    }
    // As the final score (app.cpp, prepare_end_of_game).
    if (session.game_is_remake()) {
        costs = sim::race_cost_record(play_rules(session)->picks_again.race);
    }
    std::string format;
    if (auto h = session.assets->h_strings()) {
        if (auto s = (*h)->at(kHSeatLine)) {
            format = std::string{*s};
        }
    }
    // The score tells something about the others, so the Remake leaves it out.
    const bool scores = session.program_is_classic();
    std::vector<ui::SeatRow> rows;
    for (const save::Seat& seat : seats) {
        const save::Player& player = session.save->players[seat.empire];
        // A 16-bit word of the original: early deaths of colonies make it negative.
        const auto score = static_cast<std::int16_t>(
            sim::make_score_view(*state, play_rules(session)->endgame, costs, seat.empire).parts.score);
        const std::string points = with_commas(score);
        const std::string race = shown_race(session, player);
        const std::array<FormatArg, 3> args{std::string_view{player.leader}, std::string_view{race},
                                            std::string_view{points}};
        rows.push_back({.empire = seat.empire,
                        .race = player.raw[kRaceByte],
                        .banner = player.raw[kBannerByte],
                        .done = seat.done,
                        .text = scores ? format_game_text(format, args) : std::format("{}, {}", player.leader, race)});
    }
    return rows;
}

// What the game does when a human sits down: the stars show what he knows, the news, the wave and the summary of the
// turn wait for him, his new ships leave. The news draw from the game's generator here, when he looks, as in the
// original.
// `told`: the news as numbers, for a person at another computer.
std::optional<std::string> begin_seat(Session& session, save::SaveFile& next, SeatNews* told = nullptr) {
    auto state = save::to_turn_state(next, session.save_name);
    if (!state) {
        return state.error().message;
    }
    // His new ships leave below, through the nebulae as well (#1432).
    if (std::string error = fill_nebulae(session, *state); !error.empty()) {
        return error;
    }
    const bool first_turn = save::full_stardate(next) == kFirstStardate;
    const bool waiting = !first_turn && !save::reports_done(next, session.viewer);
    const bool news = waiting && !save::news_shown(next, session.viewer);
    const auto events = state->events;
    const bool remake = session.game_is_remake();
    if (news) {
        // How often the news draw depends on who looks and on the luck he finds. With the repair the game keeps its
        // luck, so it does not matter who sits down first (#1460).
        const sim::Rng luck = state->rng;
        const auto own = std::ranges::find(session.loaded_windows, session.viewer, &WaitingWindows::empire);
        const auto ended = own != session.loaded_windows.end() ? own->ended : std::vector<sim::EmpireEnd>{};
        const auto gone = own != session.loaded_windows.end() ? own->gone : std::vector<sim::GoneColony>{};
        TurnNews of_turn = gather_turn_news(session, *state, ended, gone);
        session.pending_reports.clear();
        tell_turn_news(session, *state, of_turn);
        if (told != nullptr) {
            told->news = only_what_is_told(session, std::move(of_turn));
        }
        if (rule_option_on(session, "fix.turn.order_of_people")) {
            state->rng = luck;
        }
    }
    const auto rules = play_rules(session);
    const sim::RecordTable before = state->players;
    const sim::RecordTable ships_before = state->ships;
    // New ships let all his colonies be calculated: with the job values remembered so far, as in an order (#1440).
    const sim::JobMemory jobs = jobs_remembered(session, *state, *rules);
    state->economy_shell.job_memory = jobs;
    sim::take_seat(*state, *rules, static_cast<sim::PlayerId>(session.viewer));
    // The original marks only a story as heard. In the Remake the notice about a wave of the invaders counts as well: a
    // save made after it would bring it once more (#1171).
    if (news && (!session.pending_news.empty() || (remake && session.pending_invaders))) {
        save::set_news_shown(next, session.viewer);
        // Telling a story clears its monster's target, so in the original the next human does not hear it. The Remake
        // keeps it until the last human has heard it.
        const auto seats = save::living_seats(next);
        const bool last = std::ranges::all_of(seats, [&](const auto& s) { return save::news_shown(next, s.empire); });
        if (remake && !last) {
            state->events = events;
        }
    }
    if (auto err = save::apply_turn_state(next, *state, session.save_name)) {
        return err->message;
    }
    if (state->economy_shell.job_memory != jobs) {
        remember_jobs(session, session.save,
                      state->economy_shell.job_memory);  // take_seat() gives them to the new save
    }
    session.pending_summary = waiting && !save::messages_shown(next, session.viewer) && summary_opens(session, next);
    if (told != nullptr) {
        told->reports_open = waiting;
    }
    if (waiting && (waiting_windows(session) || !save::reports_done(next, session.viewer))) {
        hold_new_ships(session, {before, ships_before}, {state->players, state->ships});
    }
    return std::nullopt;
}

}  // namespace

bool first_look_open(const save::SaveFile& game, std::uint16_t empire) {
    return save::full_stardate(game) != kFirstStardate && !save::reports_done(game, empire) &&
           !save::news_shown(game, empire);
}

// Whether the game is a hot seat.
bool hotseat_game(const Session& session) {
    return session.save && save::game_mode(*session.save) == save::GameMode::hotseat;
}

bool person_elsewhere(const Session& session) {
    return session.save && !session.far_people.empty() &&
           std::ranges::any_of(save::living_seats(*session.save),
                               [&](const save::Seat& seat) { return session.far_people.contains(seat.empire); });
}

bool sits_elsewhere(const Session& session, std::size_t empire) {
    if (!session.save || (!session.door && !session.far_people.contains(static_cast<std::uint16_t>(empire)))) {
        return false;
    }
    const auto seats = save::living_seats(*session.save);
    return std::ranges::find(seats, empire, &save::Seat::empire) != seats.end() &&
           (!session.door || empire != session.viewer);
}

bool all_elsewhere(const Session& session) {
    return person_elsewhere(session) &&
           std::ranges::all_of(save::living_seats(*session.save),
                               [&](const save::Seat& seat) { return session.far_people.contains(seat.empire); });
}

bool played_by_seats(const Session& session) {
    return hotseat_game(session) || person_elsewhere(session) ||
           (session.save && session.seats && session.seats->vacant);
}

void send_elsewhere(Session& session, std::uint16_t empire) {
    const bool sat_here = !played_by_seats(session);
    session.far_people.insert(empire);
    if (!sat_here || !person_elsewhere(session)) {
        return;
    }
    // The game was his alone, and the session held his view: into his drawer with it.
    stop_run(session, "somebody plays at another computer", "Run stopped: another computer plays on.",
             "Durchlauf angehalten: Ein anderer Computer spielt weiter.");
    SeatMemory& seats = seats_of(session);
    seats.at_computer = session.viewer;
    leave_seat(session);
    seats.vacant = true;
}

void bring_back(Session& session, std::uint16_t empire) {
    session.far_people.erase(empire);
}

void call_him_first(Session& session) {
    seats_of(session).vacant = true;
}

bool news_wait(const Session& session) {
    return session.seats && session.seats->news_wait;
}

void note_news(Session& session, bool wait) {
    if (wait || session.seats) {
        seats_of(session).news_wait = wait;
    }
}

// See hotseat.hpp.
std::uint8_t spies_before_orders(const Session& session, std::size_t empire, std::uint8_t now) {
    if (session.program_is_classic() || !hotseat_game(session) || empire == session.viewer) {
        return now;
    }
    return save::spies_before_orders(session.journal, save::full_stardate(*session.save), empire, session.viewer, now);
}

// The other human answers now; the last screen that says so gives the computer back.
AnswersInTalk::AnswersInTalk(Session& session, std::size_t empire) {
    (void)seats_of(session);  // makes the memory of a game that has none yet
    seats_ = session.seats;
    seats_->answering = static_cast<std::uint16_t>(empire);
    ++seats_->answer_screens;
    OPENMOO2_LOG_DEBUG("app", "talk of two humans: empire {} sits at the computer to answer", empire);
}

AnswersInTalk::~AnswersInTalk() {
    if (--seats_->answer_screens == 0) {
        seats_->answering.reset();
    }
}

// See hotseat.hpp.
std::optional<std::uint16_t> human_at_computer(const Session& session) {
    if (!session.save) {
        return std::nullopt;
    }
    if (!played_by_seats(session) && human_empires(session) <= 1) {
        if (others_missing(session)) {
            return std::nullopt;  // the only person sits at another computer, and the game is not open yet
        }
        return session.viewer;
    }
    const SeatMemory* seats = session.seats.get();
    if (seats == nullptr) {
        return std::nullopt;
    }
    if (seats->answering) {
        return seats->answering;
    }
    if (seats->window_for) {
        return *seats->window_for < 0 ? std::nullopt : std::optional{static_cast<std::uint16_t>(*seats->window_for)};
    }
    return seats->at_computer;
}

// After a turn that did not end: his map is built already, his drawer is opened unless it is open.
void sit_down_at_map(Session& session) {
    SeatMemory& seats = seats_of(session);
    seats.window_for.reset();
    if (seats.at_computer != session.viewer) {
        store_view(session);
        show_view(session, seats.views[session.viewer % seats.views.size()]);
        seats.at_computer = session.viewer;
    }
    seats.vacant = false;
    OPENMOO2_LOG_DEBUG("app", "hot seat: player {} sits at the computer", session.viewer);
}

// The list for open_next_player().
void note_humans(Session& session) {
    if (!played_by_seats(session)) {
        return;
    }
    std::vector<std::uint16_t>& living = seats_of(session).before_turn;
    living.clear();
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        living.push_back(seat.empire);
    }
}

namespace {

// Why the map of `next`, in which `empire` is the current player, cannot be shown now; empty = it can. The session
// stays as it is.
std::string map_fault(Session& session, const std::shared_ptr<const save::SaveFile>& next, const std::string& name) {
    const auto own = std::exchange(session.save, next);
    const std::uint16_t viewer = session.viewer;
    const auto map = build_galaxy_map(session, name);
    session.save = own;
    session.viewer = viewer;
    return map ? std::string{} : map.error();
}

// What the program does by itself with a game that was only loaded, until somebody plays: to sit down and to be the
// last one are no moves, and the file brings the news again. So leaving still writes nothing (#1451). Whoever has
// closed one of the windows with the news has played.
class MereLook {
public:
    explicit MereLook(Session& session) : session_(session), untouched_(nothing_played(session)) {}
    // The state now counts as the loaded one, if nothing had been played before.
    void goes_on() const {
        if (untouched_) {
            const std::filesystem::path file = session_.own_files->loaded_from;
            remember_loaded_state(session_, file);
        }
    }

private:
    Session& session_;
    bool untouched_;
};

}  // namespace

// See door_seat.hpp. As take_seat(), but his map stands at the other computer, and so do his log and his ships that
// explore. What the program itself has to say (SeatMemory::notices) stays for whoever sits here.
Expected<SeatNews, std::string> sit_for_far_person(Session& session, std::uint16_t empire) {
    OPENMOO2_LOG_SCOPE("app::sit_for_far_person", "empire={}", empire);
    const auto failed = [empire](const std::string& why) {
        return Unexpected<std::string>{std::format("player {}: {}", empire, why)};
    };
    if (!session.save || empire >= session.save->players.size()) {
        return failed("not in the game");
    }
    look_again_without_click(session);
    if (const std::string error = check_report_data(session); !error.empty()) {
        return failed(error);
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    save::set_current_player(*next, empire);
    SeatMemory& seats = seats_of(session);
    store_view(session);
    session.viewer = empire;
    seats.at_computer = empire;
    seats.window_for.reset();
    show_view(session, seats.views[empire % seats.views.size()]);
    SeatNews out{.first_look = first_look_open(*next, empire)};
    if (auto error = begin_seat(session, *next, &out)) {
        leave_seat(session);
        return failed(*error);
    }
    const auto own = std::ranges::find(session.loaded_windows, empire, &WaitingWindows::empire);
    if (own != session.loaded_windows.end()) {
        out.reports = std::move(own->reports);
        session.loaded_windows.erase(own);
    }
    out.new_ships = std::exchange(session.new_ships_unread, {});
    session.pending_news.clear();
    session.pending_invaders.reset();
    session.pending_summary = false;
    session.news_events.clear();
    const auto before_mark = session.save;
    session.save = std::move(next);
    keep_jobs(session, before_mark);
    ++session.revision;
    session.undo.end_chain(UndoEnd::turn);
    seats.news_wait = false;  // of the only person; with several the mode says it
    return out;
}

void leave_computer(Session& session) {
    leave_seat(session);
}

// A human sits down: stores the last one's view, shows this one's, runs what the turn kept for him, opens the map.
Expected<std::unique_ptr<ui::Screen>, std::string> take_seat(Session& session, std::uint16_t empire,
                                                             const std::string& name) {
    OPENMOO2_LOG_SCOPE("app::take_seat", "empire={}", empire);
    if (!session.save || empire >= session.save->players.size()) {
        return Unexpected<std::string>{std::format("player {} is not in the game", empire)};
    }
    if (session.seats_elsewhere.contains(empire) && others_missing(session)) {
        // Whoever comes here has forgotten the question (S204): never the map of somebody at another computer.
        return Unexpected<std::string>{std::format("player {} plays at another computer", empire)};
    }
    const MereLook look(session);
    if (session.net_game) {
        look_again_without_click(session);
    } else {
        look_for_missing_file(session);
    }
    // The news of the turn are told, and marked as told, below: not without their texts (#541).
    if (const std::string error = check_report_data(session); !error.empty()) {
        tell_data_stop(session, DataStop::start, error);
        return Unexpected<std::string>{std::format("player {}: {}", empire, error)};
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    save::set_current_player(*next, empire);
    // Nor without the pictures of his map (#602): he stays where he is, and the next click tries again.
    if (const std::string error = map_fault(session, next, name); !error.empty()) {
        tell_data_stop(session, DataStop::start, error);
        return Unexpected<std::string>{std::format("player {}: {}", empire, error)};
    }
    // Nor without the nebulae his new ships fly through: asked before anything of the session changes (#1432).
    const auto probe = std::make_unique<sim::TurnState>();
    if (const std::string error = fill_nebulae(session, *probe); !error.empty()) {
        tell_data_stop(session, DataStop::start, error);
        return Unexpected<std::string>{std::format("player {}: {}", empire, error)};
    }
    SeatMemory& seats = seats_of(session);
    store_view(session);
    session.viewer = empire;
    seats.at_computer = empire;
    seats.window_for.reset();
    SeatView& drawer = seats.views[empire % seats.views.size()];
    show_view(session, drawer);
    // His first look at the reports of this turn: what they tell goes into his log, once.
    const auto kept = session.far_news.find(empire);  // somebody at another computer had got them and not read them
    const bool first_look =
        first_look_open(*next, empire) || (kept != session.far_news.end() && kept->second->first_look);
    if (auto err = begin_seat(session, *next)) {
        leave_seat(session);  // nobody sits there who did not get his turn, as at another computer
        return Unexpected<std::string>{std::format("player {}: {}", empire, *err)};
    }
    restore_waiting_windows(session);
    tell_kept_news(session, empire);
    for (std::string& notice : seats.notices) {
        OPENMOO2_LOG_DEBUG("app", "a report box with a notice of the hot seat is queued");
        session.pending_reports.push_back(std::move(notice));
    }
    seats.notices.clear();
    const auto before_mark = session.save;
    session.save = std::move(next);
    keep_jobs(session, before_mark);
    ++session.revision;
    if (first_look) {
        bring_in_waiting(session);  // before the reports, so no colony with something to come asks for orders
        tell_scouts(session, run_scouts(session));
        record_seat_events(session);
        drawer.fleets_noted = true;
        session.undo.end_chain(UndoEnd::turn);  // the program's own orders of this turn are not taken back
    } else {
        drop_new_colony_notes(session);  // as at another computer: a game saved there after an undo (#2085)
        if (!drawer.fleets_noted) {
            note_known_fleets(session);  // a game was loaded: what stands there now is not new
            drawer.fleets_noted = true;
        }
    }
    auto map = map_of_seat(session, name, first_look);
    if (map) {
        look.goes_on();
        seats.vacant = seats.news_wait = false;  // of the only person; with several the mode says it
    }
    return map;
}

// The same at another computer.
Expected<std::unique_ptr<ui::Screen>, std::string> take_far_seat(Session& session, const std::string& name) {
    look_again_without_click(session);
    if (const std::string error = check_report_data(session); !error.empty()) {
        tell_data_stop(session, DataStop::start, error);
        return Unexpected<std::string>{error};
    }
    if (std::string error = sit_down_far(session); !error.empty()) {
        return Unexpected<std::string>{std::move(error)};
    }
    return map_of_seat(session, name, false);  // the lines are hidden in Classic only, which has no other computer
}

namespace {

// One person is left, at another computer: for the rules a game of one from here on, as go_on_alone() makes it here.
void one_person_left(Session& session) {
    if (!hotseat_game(session)) {
        return;
    }
    const MereLook look(session);
    auto next = std::make_shared<save::SaveFile>(*session.save);
    save::set_game_mode(*next, save::GameMode::single);
    const auto before = std::exchange(session.save, std::move(next));
    keep_jobs(session, before);  // the same game (#1440)
    look.goes_on();
    seats_of(session).vacant = true;  // he has never sat here as the only one
    OPENMOO2_LOG_INFO("app", "one person is left, at another computer: the game goes on with one player");
}

// One human left: a game of one from here on, with the council and everything else of it.
Expected<std::unique_ptr<ui::Screen>, std::string> go_on_alone(Session& session, std::uint16_t empire,
                                                               const std::string& name) {
    const MereLook look(session);
    auto next = std::make_shared<save::SaveFile>(*session.save);
    if (!hotseat_game(session) && !news_wait(session)) {
        // A loaded game that was one person's already: the turn has collected its news, only sitting down marks it.
        save::set_news_shown(*next, empire);
    }
    save::set_game_mode(*next, save::GameMode::single);
    const auto before = std::exchange(session.save, std::move(next));
    keep_jobs(session, before);  // the same game (#1440)
    auto map = take_seat(session, empire, name);
    if (!map) {
        // Still a game for several: the call to him can be tried again.
        const auto alone = std::exchange(session.save, before);
        keep_jobs(session, alone);
        return map;
    }
    look.goes_on();
    OPENMOO2_LOG_INFO("app", "one human is left: the game goes on with one player");
    return map;
}

// A screen that follows a click; a failure stays where it is, the log and the player are told.
ui::Transition follow_to(Session& session, Expected<std::unique_ptr<ui::Screen>, std::string> screen, bool fade_in) {
    if (!screen) {
        return cannot_open(session, screen.error());
    }
    return ui::Transition::replace(std::move(*screen)).fading(true, fade_in);
}

// Remake: the word to a human whose empire the turn has ended, one after the other; null when nobody is left to tell.
// He is on the list, and so in every save (#599), until he has clicked.
std::unique_ptr<ui::Screen> tell_fallen(Session& session, const std::string& name) {
    std::vector<std::uint16_t>& fallen = seats_of(session).fallen;
    // Whoever sits at another computer is not told here.
    std::erase_if(fallen, [&session](std::uint16_t empire) { return session.far_people.contains(empire); });
    if (fallen.empty()) {
        return nullptr;
    }
    if (all_elsewhere(session)) {
        // Nobody plays here any more, so nobody waits for a click here either: the others go on.
        std::vector<std::string> words;
        for (const std::uint16_t empire : std::exchange(fallen, {})) {
            OPENMOO2_LOG_INFO("app", "player {} is out of the game and is told so; the others play elsewhere", empire);
            words.push_back(session.save->players[empire].leader +
                            render::utf8_to_font_text(session.language == Language::german
                                                          ? ": Dein Reich ist untergegangen."
                                                          : ": Your empire has fallen."));
        }
        keep_notices(session, std::move(words));
        return nullptr;
    }
    const std::uint16_t empire = fallen.front();
    leave_seat(session);
    OPENMOO2_LOG_INFO("app", "hot seat: player {} is out of the game and is told so", empire);
    const auto told = [&session, empire] { std::erase(seats_of(session).fallen, empire); };
    return hand_over_screen(session, empire, "Your empire has fallen.", "Dein Reich ist untergegangen.",
                            [&session, name, told] {
                                told();
                                return follow_to(session, open_next_player(session, name), false);
                            });
}

// Those a loaded save says were not told yet, and what the program still has to say to the next one.
void take_loaded_calls(Session& session) {
    for (WaitingWindows& waiting : session.loaded_windows) {
        keep_notices(session, std::move(waiting.notices));
        waiting.notices.clear();
        for (const std::uint16_t empire : std::exchange(waiting.fallen, {})) {
            if (empire < session.save->players.size()) {
                seats_of(session).fallen.push_back(empire);
            }
        }
    }
    std::erase_if(session.loaded_windows, [](const WaitingWindows& w) { return w.empty(); });
}

}  // namespace

namespace {

// What the others do, and at the computer that decides the buttons for its person.
void show_others(Session& session, const std::string& name, ui::HandOverScreen& console) {
    console.notice([&session] {
        const std::string news = session.net_game ? session.net_game->news() : std::string{};
        std::string out = console_notice(session);
        return news.empty() ? out : out + (out.empty() ? "" : " ") + render::utf8_to_font_text(news);
    });
    console.tell([&session] { return session.net_game ? session.net_game->others() : ui::OthersView{}; });
    offer_console_buttons(session, name, console);
}

// A screen that waits for people at other computers asks again and again what comes next.
std::unique_ptr<ui::Screen> watched(Session& session, const std::string& name, std::unique_ptr<ui::Screen> screen) {
    if (session.net_game) {
        session.net_game->begins_waiting();
        const auto watch = [&session, name] {
            return session.net_game ? session.net_game->goes_on(name) : ui::Transition::stay();
        };
        if (auto* console = dynamic_cast<ui::HandOverScreen*>(screen.get())) {
            console->watch(watch);
        } else if (auto* choice = dynamic_cast<ui::NextPlayerScreen*>(screen.get())) {
            choice->watch(watch);
        }
        if (auto* console = dynamic_cast<ui::HandOverScreen*>(screen.get())) {
            show_others(session, name, *console);
        }
    }
    return screen;
}

// Whether somebody may sit down here for `empire` now: with people at other computers it goes by the row.
bool may_sit(const Session& session, std::uint16_t empire) {
    return !session.net_game || session.net_game->may_sit(static_cast<sim::PlayerId>(empire));
}

}  // namespace

std::unique_ptr<ui::Screen> others_play_screen(Session& session, const std::string& name) {
    return watched(session, name, hand_over_screen(session, -1));
}

std::unique_ptr<ui::Screen> asking_screen(Session& session, const std::string& name) {
    auto screen = hand_over_screen(session, -1);
    if (auto* console = dynamic_cast<ui::HandOverScreen*>(screen.get()); console != nullptr && session.net_game) {
        console->watch([] { return ui::Transition::stay(); });  // a click closes nothing
        show_others(session, name, *console);
    }
    return screen;
}

std::unique_ptr<ui::Screen> call_to_seat(Session& session, const std::string& name, std::uint16_t empire,
                                         std::function<ui::Transition()> follow) {
    return watched(session, name,
                   hand_over_screen(session, empire, "It is your turn.", "Du bist am Zug.",
                                    [&session, empire, follow = std::move(follow)] {
                                        // Back at his own computer: what comes next opens by itself.
                                        return session.far_people.contains(empire) ? ui::Transition::stay() : follow();
                                    }));
}

// The screen that asks for the next player; with one human left a single game, with all done the turn.
Expected<std::unique_ptr<ui::Screen>, std::string> open_next_player(Session& session, const std::string& name) {
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"next player: no save, data or rule tables are loaded"};
    }
    if (session.net_game) {
        session.net_game->begins_waiting();  // a game that was just loaded: who sits elsewhere is known again
    }
    if (others_missing(session)) {
        // The network game was closed, or a loaded one goes on without it: nothing of the others is shown unasked.
        leave_seat(session);
        if (session.before_load) {
            session.before_load();  // as before another game is loaded: what was played is saved first
        }
        return alone_console(session, [&session, name] {
            auto next = open_next_player(session, name);
            return next ? ui::Transition::restart(std::move(*next)) : cannot_open(session, next.error());
        });
    }
    const std::vector<save::Seat> seats = save::living_seats(*session.save);
    const bool remake = session.program_is_remake();
    SeatMemory& memory = seats_of(session);
    // Only the Remake has a word for them. Classic keeps the list of a Remake game for its next save.
    const bool listed = session.game_is_remake();
    if (listed && !session.loaded_windows.empty()) {
        const MereLook look(session);
        take_loaded_calls(session);
        look.goes_on();
    }
    for (const std::uint16_t empire : std::exchange(memory.before_turn, {})) {
        if (listed && std::ranges::find(seats, empire, &save::Seat::empire) == seats.end()) {
            memory.fallen.push_back(empire);
        }
    }
    if (remake && seats.size() == 1 && all_elsewhere(session)) {
        one_person_left(session);  // before anything is told: what the rules see waits for nobody's click
    }
    if (auto word = remake ? tell_fallen(session, name) : nullptr) {
        return word;
    }
    const auto elsewhere = [&session](const save::Seat& seat) { return session.far_people.contains(seat.empire); };
    if (seats.size() <= 1 && !std::ranges::any_of(seats, elsewhere)) {
        const std::uint16_t last = seats.empty() ? session.viewer : seats.front().empire;
        const auto call = [&session, last, name] {
            leave_seat(session);
            return call_to_seat(session, name, last, [&session, last, name] {
                return follow_to(session, go_on_alone(session, last, name), true);
            });
        };
        if (remake && !seats.empty() && human_at_computer(session) != last) {
            return call();  // somebody else sits there, or a game was loaded: the last human is called first (#569)
        }
        auto map = go_on_alone(session, last, name);
        if (!map && !seats.empty()) {  // a file is missing: a click tries again (#602)
            OPENMOO2_LOG_ERROR("app", "{}", map.error());
            return call();
        }
        return map;
    }
    // One person alone who saved in a battle has not ended the turn by the marks of the save: the turn that waits says
    // it.
    if (std::ranges::all_of(seats, &save::Seat::done) || (session.turn && person_elsewhere(session))) {
        OPENMOO2_LOG_DEBUG("app", "hot seat: all {} humans are done, the turn runs", seats.size());
        return turn_screen(session, name);
    }
    leave_seat(session);
    if (session.net_game) {
        session.net_game->begins_waiting();  // nobody sits here any more: who is next goes by that
    }
    const auto may_choose = [&](const save::Seat& seat) {
        return !seat.done && !elsewhere(seat) && may_sit(session, seat.empire);
    };
    if (std::ranges::none_of(seats, may_choose)) {
        return others_play_screen(session, name);  // nobody at this computer has a line to click now
    }
    auto rows = seat_rows(session, seats);
    for (std::size_t n = 0; rows && n < rows->size(); ++n) {
        (*rows)[n].done = !may_choose(seats[n]);  // nobody here chooses for the others, and nobody before his turn
    }
    Expected<std::shared_ptr<const ui::NextPlayerArt>, std::string> art = Unexpected<std::string>{"no rows"};
    if (rows) {
        art = ui::load_next_player_art(*session.assets, *rows);
    }
    if (!art) {
        // Nobody can choose himself without the pictures: the first who is not done is called. Never a map.
        const std::string why = rows ? art.error() : rows.error();
        const auto open = std::ranges::find_if(seats, may_choose);
        const std::uint16_t next = open->empire;  // there is one, see above
        OPENMOO2_LOG_WARN("app", "{}; player {} is called instead", why, next);
        session.data_missing = data_file_of(why);  // looked for again when he sits down
        return watched(session, name,
                       hand_over_screen(session, next, "It is your turn.", "Du bist am Zug.", [&session, next, name] {
                           return may_sit(session, next) ? follow_to(session, take_seat(session, next, name), true)
                                                         : ui::Transition::stay();
                       }));
    }
    return watched(session, name,
                   std::make_unique<ui::NextPlayerScreen>(
                       std::move(*art), std::move(*rows), [&session, name](std::uint16_t empire) -> ui::Transition {
                           if (!may_sit(session, empire)) {
                               return ui::Transition::stay();
                           }
                           auto map = take_seat(session, empire, name);
                           if (!map) {
                               return cannot_open(session, map.error());
                           }
                           return ui::Transition::replace(std::move(*map)).fading(true, true);
                       }));
}

// "Give the computer to player N" in the middle of a turn (-1: back to the turn).
std::unique_ptr<ui::Screen> hand_over_screen(Session& session, int empire, std::string_view english,
                                             std::string_view german, std::function<ui::Transition()> follow) {
    const std::uint8_t banner = empire >= 0 && static_cast<std::size_t>(empire) < session.save->players.size()
                                    ? session.save->players[static_cast<std::size_t>(empire)].raw[kBannerByte]
                                    : std::uint8_t{0};
    ui::MultiplayerArt art = ui::load_hand_over_art(*session.assets, banner);
    if (empire < 0 || static_cast<std::size_t>(empire) >= session.save->players.size()) {
        return std::make_unique<ui::HandOverScreen>(std::move(art), std::string{}, std::uint8_t{0}, std::string{});
    }
    const save::Player& player = session.save->players[static_cast<std::size_t>(empire)];
    return std::make_unique<ui::HandOverScreen>(
        std::move(art), player.leader, banner,
        render::utf8_to_font_text(session.language == Language::german ? german : english), std::move(follow));
}

// The banners of the players whose turn is done, on the map.
void show_done_banners(Session& session, ui::GalaxyMapScreen& map) {
    constexpr std::size_t kFirstBanner = 265;  // BUFFER0.LBX, one picture per banner colour
    const auto seats = save::living_seats(*session.save);
    const auto colours = ui::map_empire_palette(*session.assets);
    if (!colours) {
        OPENMOO2_LOG_WARN("app", "banners of the finished turns: {}", colours.error());
        return;
    }
    ui::GalaxyMapScreen::DoneBanners shown;
    for (const save::Seat& seat : seats) {
        if (!seat.done) {
            continue;
        }
        auto& frames = shown.banners.emplace_back();
        for (std::size_t f = 0; f < frames.size(); ++f) {
            auto sprite =
                ui::empire_sprite(*session.assets, "BUFFER0.LBX", kFirstBanner, 1,
                                  session.save->players[seat.empire].raw[kBannerByte], f, *colours, ui::kMapEmpires);
            if (!sprite) {
                OPENMOO2_LOG_WARN("app", "banners of the finished turns: {}", sprite.error());
                return;
            }
            frames[f] = *sprite;
        }
    }
    shown.flying = shown.banners.size() + 1 >= seats.size();
    map.set_done_banners(std::move(shown));
}

// Marks the viewer's turn as done; true when all are.
bool finish_seat(Session& session) {
    if (session.door) {
        session.undo.end_chain(UndoEnd::turn);
        return session.door->done(session).value_or(false);
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    save::set_turn_done(*next, session.viewer, true);
    session.undo.end_chain(UndoEnd::turn);
    const auto seats = save::living_seats(*next);
    const auto before_mark = session.save;
    session.save = std::move(next);
    keep_jobs(session, before_mark);
    ++session.revision;
    OPENMOO2_LOG_DEBUG("app", "hot seat: player {} ended the turn", session.viewer);
    return std::ranges::all_of(seats, &save::Seat::done);
}

// TURN at another computer after the line broke or his chair was taken back: a new map, or the console when it is
// somebody else's turn.
ui::Transition sit_down_again(Session& session, const std::string& name) {
    session.data_notice.clear();
    auto map = take_far_seat(session, name);
    if (map) {
        return ui::Transition::replace(std::move(*map));
    }
    OPENMOO2_LOG_WARN("app", "he cannot sit down again: {}", map.error());
    if (session.door->away()) {
        session.windows_held = false;
        leave_seat(session);
        return ui::Transition::replace(others_play_screen(session, name)).fading(true, false);
    }
    if (session.data_notice.empty()) {  // a file that is missing has been named
        tell_no_answer(session);
    }
    return ui::Transition::stay();
}

// The TURN button in a hot seat.
ui::Transition end_seat(Session& session, const std::string& name) {
    if (session.door) {  // the turn runs at the other computer: here the console stands until he sits down again
        (void)finish_seat(session);
        leave_seat(session);
        return ui::Transition::replace(others_play_screen(session, name)).fading(true, false);
    }
    if (finish_seat(session)) {
        store_view(session);
        ui::Transition turn = turn_button(session, name);
        // Classic: the map of the one who ended the turn fades out before anything of the turn is shown.
        if (session.program_is_classic() && turn.kind == ui::Transition::Kind::replace) {
            turn.fade_out = true;
        }
        return turn;
    }
    auto screen = open_next_player(session, name);
    if (!screen) {
        return cannot_open(session, screen.error());
    }
    return ui::Transition::replace(std::move(*screen)).fading(true, false);
}

// Behind those that wait already.
void keep_notices(Session& session, std::vector<std::string> notices) {
    std::vector<std::string>& kept = seats_of(session).notices;
    const bool once = session.guests != nullptr;  // for many turns perhaps, each with the same notice
    for (std::string& notice : notices) {
        if (!once || std::ranges::find(kept, notice) == kept.end()) {
            kept.push_back(std::move(notice));
        }
    }
}

// What the console says to whoever comes by: a file that is missing, and at the computer that decides also
// what waits for the next one who sits down (keep_notices), the newest first. Session::data_notice is more than a text:
// the windows wait as long as it is there.
std::string console_notice(const Session& session) {
    std::string out = session.data_notice;
    if (session.seats && session.guests) {
        for (const std::string& notice : std::views::reverse(session.seats->notices)) {
            out += (out.empty() ? "" : " ") + notice;
        }
    }
    return out;
}

void nobody_clicks(Session& session, ui::ScreenStack& screens) {
    if (!session.guests || !session.in_game || session.game_end || screens.empty() || screens.fading()) {
        return;
    }
    const bool nobody = all_elsewhere(session);
    // The program can have more than one thing to say in a round: then the boxes lie on each other.
    const std::vector<std::string_view> names = screens.names();
    const auto under =
        std::ranges::find_if(names.rbegin(), names.rend(), [](std::string_view name) { return name != "notice-box"; });
    const auto boxes = static_cast<std::size_t>(under - names.rbegin());
    if (boxes != 0 && under != names.rend()) {
        const auto* const console = dynamic_cast<const ui::HandOverScreen*>(screens.find(*under));
        const bool over_console = console != nullptr && console->waits_for_others();
        // The list of the players waits for somebody here, until everybody is through or plays elsewhere: whoever was
        // played for can come back while a box lies over it.
        const bool list_is_over = *under == "next-player" &&
                                  std::ranges::all_of(save::living_seats(*session.save), [&](const save::Seat& seat) {
                                      return seat.done || session.far_people.contains(seat.empire);
                                  });
        if (!over_console && !list_is_over && !(nobody && boxes + 1 == names.size())) {
            return;  // for somebody who sits here: a window of the turn, or what he has opened by hand
        }
        std::vector<std::string> words;
        for (std::size_t n = 0; n < boxes; ++n) {
            if (const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(screens.top())) {
                words.insert(words.begin(), box->text());
            }
            ui::InputEvent press;
            press.type = ui::InputEvent::Type::key_down;
            screens.request(screens.top()->handle(press));  // it closes as if somebody had read it
        }
        OPENMOO2_LOG_INFO("app", "the words of {} boxes go onto the console: others play on", boxes);
        keep_notices(session, std::move(words));
    }
    const std::string_view top = screens.top()->name();
    if (nobody && screens.names().size() == 1 && !screens.top()->waits_for_others() &&
        (top == "galaxy-map" || top == "turn-battles")) {
        OPENMOO2_LOG_WARN("app", "'{}' would wait for a click, but nobody plays here: the console takes its place",
                          top);
        screens.request(ui::Transition::replace(others_play_screen(session, session.save_name)));
    }
}

// The message logs of all humans as sidecar lines: "@empire" then its lines.
std::vector<std::string> seat_log_lines(const Session& session) {
    const SeatMemory* seats = session.seats.get();
    if (seats == nullptr || !played_by_seats(session)) {
        return session.log.to_lines();
    }
    std::vector<std::string> lines;
    for (std::size_t e = 0; e < seats->views.size(); ++e) {
        const bool here = seats->at_computer && *seats->at_computer == e;
        const std::vector<std::string> own = (here ? session.log : seats->views[e].log).to_lines();
        if (!own.empty()) {
            lines.push_back(std::format("@{}", e));
            lines.insert(lines.end(), own.begin(), own.end());
        }
    }
    return lines;
}

// Their counterpart after a load.
void restore_seat_logs(Session& session) {
    if (!session.sidecar || !session.save) {
        return;
    }
    sim::PerEmpire<std::vector<std::string>> groups;
    std::vector<std::string> unmarked;  // the lines before any marker
    std::vector<std::string>* current = &unmarked;
    bool marked = false;
    for (const std::string& line : session.sidecar->message_log) {
        if (line.size() >= 2 && line[0] == '@') {
            std::size_t empire = groups.size();
            const char* const last = line.data() + line.size();
            const auto [end, ec] = std::from_chars(line.data() + 1, last, empire);
            current = ec == std::errc{} && end == last && empire < groups.size() ? &groups[empire] : nullptr;
            marked = true;
            continue;
        }
        if (current != nullptr) {
            current->push_back(line);
        }
    }
    if (!played_by_seats(session)) {
        if (marked && session.viewer < groups.size()) {  // the log of the human that is left
            session.log =
                MessageLog::from_lines(groups[session.viewer], message_limit(session, groups[session.viewer].size()));
        }
        return;
    }
    SeatMemory& seats = seats_of(session);
    for (std::size_t e = 0; e < seats.views.size(); ++e) {
        // A save with one log gives it to the human of the game.
        const bool legacy = !marked && e == session.viewer;
        const std::vector<std::string>& lines = legacy ? unmarked : groups[e];
        seats.views[e].log = MessageLog::from_lines(lines, message_limit(session, lines.size()));
        seats.views[e].fleets_noted = false;
    }
    // Who has looked at this turn knows the fleets at his colonies, so the next turn does not tell them as new (#1170).
    // Who has not keeps an empty list: one of them may have come in this very turn.
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        // The Remake takes them with the log off, too (#2234): switched on later, it must not tell them as new.
        if (session.program_is_remake() && seat.empire < seats.views.size() &&
            (seat.done || !first_look_open(*session.save, seat.empire))) {
            seats.views[seat.empire].log.seen_fleets = known_fleets(session, seat.empire);
            seats.views[seat.empire].fleets_noted = true;
        }
    }
}

// A new turn: nobody is done, nobody has seen the news.
void begin_seats(save::SaveFile& next) {
    save::clear_turn_done(next);
    save::clear_news_shown(next);
}

}  // namespace openmoo2::app
