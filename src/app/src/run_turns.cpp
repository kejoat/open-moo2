// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/run_turns.hpp"

#include <format>
#include <memory>
#include <utility>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/ui/message_log_screen.hpp"
#include "openmoo2/ui/run_status_screen.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kPlayerEliminatedByte = 0x24, kPlayerControlByte = 0x28;  // 0 = still in; 100 = a human
constexpr std::uint8_t kFilterAll = kAllEventKinds;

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
    constexpr int kMax = 256;
    for (int n = 0; n < kMax; ++n) {
        if (arrival_window(session) || leader_window(session) || spy_window(session) || message_window(session)) {
            continue;
        }
        break;
    }
    if (session.pending_summary) {
        (void)next_turn_summary(session);  // marks the messages as shown, as the window does
    }
    session.turn_box.reset();
    finish_turn_windows(session);
}

ui::Transition status_box(Session& session, ui::GalaxyMapScreen& map);

// The map's turn: the TURN button as the player presses it. A question of the turn warning or a refusal ends the run.
ui::Transition press(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.run.active) {
        return ui::Transition::stay();
    }
    ++session.run.done;
    ui::Transition next = map.press_turn();
    if (next.kind != ui::Transition::Kind::replace) {
        --session.run.done;
        stop_run(session, "Run stopped at a question.", "Durchlauf bei einer Frage angehalten.");
    }
    return next;
}

ui::Transition status_box(Session& session, ui::GalaxyMapScreen& map) {
    std::shared_ptr<const ui::HelpBoxArt> art;
    if (session.assets) {
        if (auto metal = ui::load_metal_art(*session.assets)) {
            art = (*metal)->help;
        } else {
            OPENMOO2_LOG_WARN("app", "run turns: {}", metal.error());
        }
    }
    const std::uint32_t stardate = session.save ? session.save->header.stardate_x10 : 35000;
    const int turn = session.run.done + 1;
    const std::string date = std::format("{}{}{}", stardate / 10, de(session) ? ',' : '.', stardate % 10);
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
    auto stopped = [&session] { stop_run(session, "Run stopped.", "Durchlauf angehalten."); };
    return ui::Transition::push(
        std::make_unique<ui::RunStatusScreen>(std::move(art), title, text, std::move(step), std::move(stopped)));
}

}  // namespace

int human_empires(const Session& session) {
    int humans = 0;
    if (session.save) {
        for (const save::Player& p : session.save->players) {
            humans += p.raw[kPlayerEliminatedByte] == 0 && p.raw[kPlayerControlByte] == 100 ? 1 : 0;
        }
    }
    return humans;
}

void stop_run(Session& session, std::string_view english, std::string_view german) {
    if (!session.run.active) {
        return;
    }
    OPENMOO2_LOG_INFO("app", "run of turns ends after {} turns: {}", session.run.done, english);
    session.run.stop(std::string{english}, std::string{german});
}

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

ui::Transition start_run(Session& session, ui::GalaxyMapScreen& map) {
    const auto refuse = [&](std::string_view english, std::string_view german) {
        session.run.note_english = english;
        session.run.note_german = german;
        return ui::Transition::stay();
    };
    if (!session.comforts.run_turns || !session.save) {
        return ui::Transition::stay();
    }
    if (session.game_end) {
        return refuse("The game is over.", "Das Spiel ist zu Ende.");
    }
    if (human_empires(session) > 1) {
        return refuse("Running turns needs a game with one human player.",
                      "Der Durchlauf braucht ein Spiel mit einem menschlichen Spieler.");
    }
    session.run.active = true;
    session.run.limit = session.comforts.run_limit;
    session.run.done = 0;
    session.run.note_english.clear();
    session.run.note_german.clear();
    OPENMOO2_LOG_INFO("app", "run of turns starts (at most {})", session.run.limit);
    return status_box(session, map);
}

bool run_after_turn(Session& session, bool turn_ok) {
    RunState& run = session.run;
    if (!run.active) {
        return false;
    }
    if (!turn_ok) {
        stop_run(session, "Run stopped: the turn did not finish.",
                 "Durchlauf angehalten: der Spielzug ging nicht zu Ende.");
        return false;
    }
    const std::string count = std::to_string(run.done);
    if (!session.comforts.run_turns) {
        stop_run(session, "Run stopped.", "Durchlauf angehalten.");
        return false;
    }
    if (const PendingStop* stop = main_stop(run.pending, session.comforts)) {
        const bool summary = stop->text.empty() && stop->cause == StopCause::summary;
        const std::string why = !stop->text.empty() ? ": " + stop->text : std::string{};
        const std::string en = summary ? ": the turn summary" : why, ge = summary ? ": die Zugübersicht" : why;
        stop_run(
            session, fmt(run.done == 1 ? "Run stopped after {} turn{}" : "Run stopped after {} turns{}", count, en),
            fmt(run.done == 1 ? "Durchlauf nach {} Spielzug angehalten{}" : "Durchlauf nach {} Spielzügen angehalten{}",
                count, ge));
        return false;
    }
    if (run.done >= run.limit) {
        stop_run(session, fmt(run.done == 1 ? "Run ended after {} turn." : "Run ended after {} turns.", count),
                 fmt(run.done == 1 ? "Durchlauf nach {} Spielzug beendet." : "Durchlauf nach {} Spielzügen beendet.",
                     count));
        return false;
    }
    read_windows(session);
    return true;
}

void arm_run_turns(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy == nullptr || !session.run.active) {
        return;
    }
    galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return status_box(session, self); });
}

ui::Transition open_message_log(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.comforts.message_log || !session.assets) {
        return ui::Transition::stay();
    }
    if (human_empires(session) > 1 && !(session.seats && session.seats->at_computer)) {  // nobody sits at the computer
        session.run.note_english = "The message log needs a game with one human player.";
        session.run.note_german = "Das Meldungsprotokoll braucht ein Spiel mit einem menschlichen Spieler.";
        return ui::Transition::stay();
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "message log: {}", art.error());
        return ui::Transition::stay();
    }
    auto jump = [&session, &map](const TurnEvent& event) -> ui::Transition {
        if (const auto view = session_galaxy_view(session); !view || !event_place_known(session, *view, event)) {
            return ui::Transition::stay();  // also a place stored in a save is checked now
        }
        switch (event.place) {
            case EventPlace::star:
                return static_cast<std::size_t>(event.number) < map.view().stars.size()
                           ? map.open_star(static_cast<std::size_t>(event.number))
                           : ui::Transition::stay();
            case EventPlace::colony: {
                auto screen = open_colony_screen(session, static_cast<std::uint16_t>(event.number));
                if (!screen) {
                    OPENMOO2_LOG_WARN("app", "message log: {}", screen.error());
                    return ui::Transition::stay();
                }
                return ui::Transition::push(std::move(*screen));
            }
            case EventPlace::fleet: {
                const auto icon = session.save ? save::fleet_of_slot(*session.save, map.view(),
                                                                     static_cast<std::uint16_t>(event.number))
                                               : std::nullopt;
                return icon ? map.open_fleet(*icon) : ui::Transition::stay();
            }
            case EventPlace::empire: {
                auto screen = open_diplomacy_screen(session);
                return screen ? ui::Transition::push(std::move(*screen)) : ui::Transition::stay();
            }
            case EventPlace::none:
                break;
        }
        return ui::Transition::stay();
    };
    auto changed = [&session](std::uint8_t mask) { session.log_filter = mask; };
    return ui::Transition::push(
        std::make_unique<ui::MessageLogScreen>(std::move(*art), session.log.newest_first(kFilterAll), session.language,
                                               session.log_filter, std::move(jump), std::move(changed)));
}

}  // namespace openmoo2::app
