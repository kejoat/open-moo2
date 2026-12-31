// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/run_turns.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game_inputs.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/message_log_screen.hpp"
#include "openmoo2/ui/run_status_screen.hpp"
#include "shown_names.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kPlayerEliminatedByte = 0x24, kPlayerControlByte = 0x28;  // 0 = still in; 100 = a human

bool de(const Session& s) {
    return s.language == Language::german;
}

template <class... A>
std::string fmt(std::string_view format, const A&... args) {
    return std::vformat(format, std::make_format_args(args...));
}

// The windows of the turn read as a click on each one would do (they only tell; the turn's questions stopped the run
// before), in the order of the original (turn_prompt).
void read_windows(Session& session) {
    session.pending_invaders.reset();
    session.pending_news.clear();
    // Nobody looks at these windows: a missing picture is no news either.
    const std::vector<std::string> reports = session.pending_reports;
    const std::set<std::string> told = session.lost_told;
    // At most one window per star, leader, spy record and empire: no game reaches this, so only a report that cannot
    // be read away ends the loop (#2073).
    const std::size_t stars_and_empires = session.save ? session.save->stars.size() + session.save->players.size() : 0;
    const std::size_t most = stars_and_empires + sim::kLeaderSlotCount + sim::kWideSpyReportSlots;
    for (std::size_t n = 0; n < most; ++n) {
        if (arrival_window(session) || leader_window(session) || spy_window(session) || message_window(session)) {
            continue;
        }
        break;
    }
    if (session.pending_summary) {
        (void)next_turn_summary(session);  // marks the messages as shown, as the window does
    }
    session.pending_reports = reports;
    session.lost_told = told;
    session.turn_box.reset();
    finish_turn_windows(session);
}

// The box shown while a run of turns goes on.
ui::Transition status_box(Session& session, ui::GalaxyMapScreen& map);

// The map's turn: the TURN button as the player presses it. A question or a refusal ends the run.
ui::Transition press(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.run.active) {
        return ui::Transition::stay();
    }
    ++session.run.done;
    session.turn_confirmed = true;  // start_run asked before the first turn; what comes up later stops the run itself
    const bool owed = session.map_owed;  // TURN then only brings the map of the last turn (#1534)
    ui::Transition next = map.press_turn();
    session.turn_confirmed = false;
    if (owed || next.kind != ui::Transition::Kind::replace) {
        --session.run.done;
        stop_run(session, "a question came up", "Run stopped at a question.", "Durchlauf bei einer Frage angehalten.");
    }
    return next;
}

ui::Transition status_box(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.run.active) {
        return ui::Transition::stay();  // stopped after the map of the next turn had asked for the box
    }
    std::shared_ptr<const ui::HelpBoxArt> art;
    if (session.assets) {
        if (auto metal = ui::load_metal_art(*session.assets)) {
            art = (*metal)->help;
        } else {
            OPENMOO2_LOG_WARN("app", "run turns: {}", metal.error());
        }
    }
    const std::uint32_t stardate = session.save ? save::full_stardate(*session.save) : 35000;
    const int turn = session.run.done + 1;
    const std::string date = stardate_text(session, stardate);
    const std::string title = de(session) ? "Spielzüge laufen" : "Running turns";
    const std::string text =
        de(session)
            ? fmt("Sternzeit {}. Spielzug {} von höchstens {}. Jede Taste oder ein Klick hält den Durchlauf an.", date,
                  turn, session.run.limit)
            : fmt("Stardate {}. Turn {} of at most {}. Press any key or click to stop.", date, turn, session.run.limit);
    auto step = [&session, &map]() -> ui::Transition {
        if (session.run.active) {
            map.set_start_prompt([&session](ui::GalaxyMapScreen& self) { return press(session, self); });
        }
        return ui::Transition::pop();
    };
    auto stopped = [&session] { stop_run(session, "a key or a click", "Run stopped.", "Durchlauf angehalten."); };
    return ui::Transition::push(
        std::make_unique<ui::RunStatusScreen>(std::move(art), title, text, std::move(step), std::move(stopped)));
}

// Starts the run itself: nothing refuses it any more.
ui::Transition begin_run(Session& session, ui::GalaxyMapScreen& map, int turns_of_test = 0) {
    session.run.active = true;
    session.run.test = turns_of_test > 0;
    session.run.limit = session.run.test ? turns_of_test : session.comforts.run_limit;
    session.run.done = 0;
    session.run.call_owed = false;
    session.run.note_english.clear();
    session.run.note_german.clear();
    OPENMOO2_LOG_INFO("app", "run of turns starts (at most {})", session.run.limit);
    return status_box(session, map);
}

}  // namespace

// Empires still in the game that a human plays.
int human_empires(const Session& session) {
    int humans = 0;
    if (session.save) {
        for (const save::Player& p : session.save->players) {
            humans += p.raw[kPlayerEliminatedByte] == 0 && p.raw[kPlayerControlByte] == 100 ? 1 : 0;
        }
    }
    return humans;
}

// The log's word for a reason to stop.
std::string_view stop_words(StopCause cause) noexcept {
    static constexpr std::array<std::string_view, 12> kWords{"nothing",
                                                             "a question",
                                                             "a notice of the program",
                                                             "the end of the game",
                                                             "an arrival",
                                                             "a fleet",
                                                             "a battle",
                                                             "diplomacy",
                                                             "a leader",
                                                             "spies",
                                                             "an event",
                                                             "the turn summary"};
    const auto at = static_cast<std::size_t>(cause);
    return at < kWords.size() ? kWords[at] : "something";
}

// Ends a run and notes why.
void stop_run(Session& session, std::string_view what, std::string_view english, std::string_view german) {
    if (!session.run.active) {
        return;
    }
    // The texts may name a star or a leader: the log gets the reason in our own words only (#517).
    OPENMOO2_LOG_INFO("app", "run of turns ends after {} turns: {}", session.run.done, what);
    session.run.stop(std::string{english}, std::string{german});
}

ui::Transition start_test_run(Session& session, ui::GalaxyMapScreen& map, int turns) {
    if (!session.save || map.has_start_prompt() || session.game_end || campaign_map_ended(session)) {
        return ui::Transition::stay();
    }
    return begin_run(session, map, turns);
}

// Which of a turn's events is named as the reason to stop.
const PendingStop* main_stop(const std::vector<PendingStop>& pending, const ComfortFeatures& settings) {
    const PendingStop* first_text = nullptr;
    const PendingStop* first = nullptr;
    for (const PendingStop& stop : pending) {
        if (!stop_wanted(stop.cause, settings)) {
            continue;
        }
        if (stop.cause == StopCause::question && !stop.text.empty()) {
            return &stop;  // a question before everything else
        }
        first = first != nullptr ? first : &stop;
        first_text = first_text != nullptr || stop.text.empty() ? first_text : &stop;
    }
    return first_text != nullptr ? first_text : first;
}

// Starts a run of turns from the map.
// After each turn of a run: true = the next one follows.
ui::Transition start_run(Session& session, ui::GalaxyMapScreen& map) {
    const auto refuse = [&](std::string_view english, std::string_view german) {
        session.run.note_english = english;
        session.run.note_german = german;
        return ui::Transition::stay();
    };
    if (!session.comforts.run_turns || !session.save || map.has_start_prompt()) {  // a window opens in a moment
        return ui::Transition::stay();
    }
    if (session.game_end || campaign_map_ended(session)) {
        return refuse("The game is over.", "Das Spiel ist zu Ende.");
    }
    if (human_empires(session) > 1) {
        return refuse("Running turns needs a game with one human player.",
                      "Der Durchlauf braucht ein Spiel mit einem menschlichen Spieler.");
    }
    // The question of the turn warning comes once, before the run (comfort `turn_warning`); YES starts the run.
    if (auto question =
            ask_before_turn(session, map, [&session](ui::GalaxyMapScreen& self) { return begin_run(session, self); })) {
        return std::move(*question);
    }
    return begin_run(session, map);
}

bool run_after_turn(Session& session, bool turn_ok) {
    RunState& run = session.run;
    if (turn_ok) {
        run.call_owed = false;  // this turn has brought its own
    }
    if (!run.active) {
        return false;
    }
    if (!turn_ok) {
        stop_run(session, "the turn did not finish", "Run stopped: the turn did not finish.",
                 "Durchlauf angehalten: Der Spielzug ging nicht zu Ende.");
        return false;
    }
    const std::string count = std::to_string(run.done);
    if (!session.comforts.run_turns && !run.test) {
        stop_run(session, "running turns is switched off", "Run stopped.", "Durchlauf angehalten.");
        return false;
    }
    // A test goes on over everything that only tells something.
    const auto waits = [](const PendingStop& s) {
        return s.cause == StopCause::question || s.cause == StopCause::game_end;
    };
    const bool stops = !run.test || std::ranges::any_of(run.pending, waits);
    if (const PendingStop* stop = stops ? main_stop(run.pending, session.comforts) : nullptr) {
        const bool summary = stop->text.empty() && stop->cause == StopCause::summary;
        const std::string why =
            !stop->text.empty() ? ": " + ShownTexts{session}.text(stop->text, stop->typed) : std::string{};
        const std::string en = summary ? ": the turn summary" : why,
                          ge = summary ? ": die Übersicht des Spielzugs" : why;
        const std::string what = std::format("{} (a text of {} bytes)", stop_words(stop->cause), stop->text.size());
        stop_run(
            session, what,
            fmt(run.done == 1 ? "Run stopped after {} turn{}" : "Run stopped after {} turns{}", count, en),
            fmt(run.done == 1 ? "Durchlauf nach {} Spielzug angehalten{}" : "Durchlauf nach {} Spielzügen angehalten{}",
                count, ge));
        return false;
    }
    if (run.done >= run.limit) {
        stop_run(session, "the limit is reached",
                 fmt(run.done == 1 ? "Run ended after {} turn." : "Run ended after {} turns.", count),
                 fmt(run.done == 1 ? "Durchlauf nach {} Spielzug beendet." : "Durchlauf nach {} Spielzügen beendet.",
                     count));
        return false;
    }
    // The next turn follows at once. The call of this one is only heard when the run is stopped before that.
    const auto held = std::erase_if(session.pending_effects, [](const audio::EffectOrder& order) {
        return order.effect == audio::Effect::new_turn && order.kind == audio::EffectOrder::Kind::play;
    });
    run.call_owed = held > 0;
    read_windows(session);
    return true;
}

// Puts the run's box up on the new map.
void arm_run_turns(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy == nullptr || !session.run.active) {
        return;
    }
    galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return status_box(session, self); });
}

// The next tick of the map ends the turn or puts the box up again.
bool between_run_turns(const Session& session, const ui::Screen* top) {
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(top);
    return session.run.active && map != nullptr && map->has_start_prompt();
}

std::vector<TurnEvent> listed_messages(Session& session) {
    std::vector<TurnEvent> events = logged_messages(session);
    const auto view = session_galaxy_view(session);
    const ShownTexts shown(session);  // the log keeps the names of the data
    for (TurnEvent& event : events) {
        if (view) {
            event = reachable_place(session, *view, event);
        }
        if (session.assets) {
            event.text = session.assets->closed_gaps(event.text);
        }
        event.text = shown.text(event.text, event.typed);
    }
    return events;
}

// The message log window.
ui::Transition open_message_log(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.comforts.message_log || !session.assets) {
        return ui::Transition::stay();
    }
    if (!human_at_computer(session)) {  // nobody sits at the computer
        session.run.note_english = "The message log needs a game with one human player.";
        session.run.note_german = "Das Meldungsprotokoll braucht ein Spiel mit einem menschlichen Spieler.";
        return ui::Transition::stay();
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return cannot_open(session, art.error());
    }
    auto jump = [&session, &map](const TurnEvent& event) { return jump_to_place(session, map, event); };
    auto changed = [&session](std::uint8_t mask) { session.log_filter = mask; };
    return ui::Transition::push(std::make_unique<ui::MessageLogScreen>(std::move(*art), listed_messages(session),
                                                                       session.language, session.log_filter,
                                                                       std::move(jump), std::move(changed)));
}

}  // namespace openmoo2::app
