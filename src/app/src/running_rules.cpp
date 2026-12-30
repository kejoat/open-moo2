// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/running_rules.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/rules_change_screen.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

constexpr int kFirstStardate = 35000;

// Several people at this computer, and one of them has ended this turn already.
bool somebody_is_done(const Session& session) {
    return played_by_seats(session) && std::ranges::any_of(save::living_seats(*session.save), &save::Seat::done);
}

// Not what a newer program has written into the list: "fix.of.tomorrow" is on, "-fix.of.tomorrow" left out (#936).
bool is_known(const std::string& id) {
    return sim::find_rule_option(sim::rule_option_registry(), id) != nullptr;
}

// The names of changed switches for the message log, which keeps a long list in several messages (#1843).
std::string names_of(const std::vector<std::string>& ids, bool german) {
    std::string out;
    for (const std::string& id : ids) {
        if (const sim::RuleOptionDef* d = sim::find_rule_option(sim::rule_option_registry(), id); d != nullptr) {
            out += out.empty() ? "" : ", ";
            out += german ? d->name_de : d->name_en;
        }
    }
    return out;
}

// One entry for each of the two lists in the message log of whoever sits at the computer, or of everybody.
void tell_in_log(Session& session, const sim::RuleChanges& changes, const std::string& copy) {
    if (!session.comforts.message_log) {
        return;
    }
    const bool german = session.language == Language::german;
    const auto tell = [&](std::string text) {
        TurnEvent event{.kind = EventKind::event, .text = std::move(text)};
        event.turn = static_cast<int>(save::full_stardate(*session.save)) - kFirstStardate;
        session.log.add(event);
        if (session.seats && played_by_seats(session)) {
            for (std::size_t e = 0; e < session.seats->views.size(); ++e) {
                if (session.seats->at_computer != e) {  // his own log is the session's
                    session.seats->views[e].log.add(event);
                }
            }
        }
    };
    tell(german ? std::format("Regeln geändert. Das Spiel davor ist {}.", copy)
                : std::format("Rules changed. The game before that is {}.", copy));
    if (!changes.on.empty()) {
        tell((german ? "Eingeschaltet: " : "Switched on: ") + names_of(changes.on, german));
    }
    if (!changes.off.empty()) {
        tell((german ? "Ausgeschaltet: " : "Switched off: ") + names_of(changes.off, german));
    }
}

// The journal's line of a change (kRulesOrder).
std::string journal_line(std::uint32_t stardate, const std::vector<std::string>& rules,
                         const sim::RuleChanges& changes) {
    Sha256 sha;
    for (const std::string& id : rules) {
        sha.update(id + "\n");
    }
    constexpr std::size_t kLetters = 8;
    return std::format("{} {} {} +{} -{}", stardate, kRulesOrder, to_hex(sha.finish()).substr(0, kLetters),
                       changes.on.size(), changes.off.size());
}

}  // namespace

std::vector<std::string> known_ones(std::span<const std::string> options) {
    std::vector<std::string> out;
    std::ranges::copy_if(options, std::back_inserter(out), is_known);
    std::ranges::sort(out);
    return out;
}

std::optional<ui::Bilingual> rules_fixed_now(const Session& session, bool from_map) {
    if (session.program_is_classic() || !session.save || !session.rules || !session.sidecar) {
        return ui::Bilingual{"A running game keeps its rules.", "Ein laufendes Spiel behält seine Regeln."};
    }
    if (session.door) {
        return ui::Bilingual{"The person at the computer that runs this game can change them.",
                             "Ändern kann sie, wer an dem Computer sitzt, der dieses Spiel berechnet."};
    }
    if (session.campaign) {
        return ui::Bilingual{"In a campaign its author sets the rules.",
                             "In einer Kampagne legt ihr Autor die Regeln fest."};
    }
    // An answer given after the last turn was taken back (#1229): nothing is open, and yet the game waits for it.
    if (from_map && !session.turn && !session.game_end && !waiting_windows(session)) {
        if (session.undo.research_back() && research_choice_waits(session)) {
            return ui::Bilingual{"First choose your research again: TURN asks you for it.",
                                 "Wähle zuerst deine Forschung neu: Beende den Spielzug, dann wirst du gefragt."};
        }
        if (conquered_answer_taken_back(session)) {
            return ui::Bilingual{
                "First decide about the conquered people again: TURN asks you.",
                "Entscheide zuerst neu über die Besiegten: Beende den Spielzug, dann wirst du gefragt."};
        }
    }
    if (!from_map || session.turn || session.game_end || waiting_windows(session) || turn_windows_wait(session) ||
        unread_window(session) != nullptr || session.windows_held) {
        return ui::Bilingual{"They can be changed on the galaxy map, when nothing else is open.",
                             "Ändern geht auf der Sternenkarte, wenn sonst nichts offen ist."};
    }
    if (somebody_is_done(session)) {
        return ui::Bilingual{"They can be changed as long as nobody has ended this turn.",
                             "Ändern geht, solange noch niemand diesen Spielzug beendet hat."};
    }
    return std::nullopt;
}

std::string change_running_rules(Session& session, const std::vector<std::string>& wanted) {
    const bool german = session.language == Language::german;
    if (const auto fixed = rules_fixed_now(session, true)) {
        return std::string{fixed->in(session.language)};
    }
    // Reasons nobody should meet; they are English.
    const auto not_changed = [german](const std::string& reason) {
        return german ? std::format("Die Regeln bleiben, wie sie sind. Technischer Grund: {}", reason)
                      : std::format("The rules stay as they are. Technical reason: {}", reason);
    };
    const auto registry = sim::rule_option_registry();
    // The game's lines with a minus are no switches of the window: they stay as they are (below).
    std::vector<std::string> asked;
    std::ranges::copy_if(wanted, std::back_inserter(asked), [](const std::string& id) { return !id.starts_with('-'); });
    auto valid = sim::validate_rule_options(registry, sim::RuleMode::remake, asked);
    if (!valid) {
        OPENMOO2_LOG_WARN("app", "rules of the running game: {}", valid.error());
        return not_changed(valid.error());
    }
    const std::vector<std::string> before = known_ones(session.sidecar->options);
    const sim::RuleChanges changes = sim::rule_changes(before, *valid);
    if (changes.empty()) {
        return {};
    }
    // Whoever asks: a locked one never changes.
    for (const std::vector<std::string>* ids : {&changes.on, &changes.off}) {
        for (const std::string& id : *ids) {
            if (sim::running_mark(id) != sim::RunningMark::open) {
                OPENMOO2_LOG_WARN("app", "rules of the running game: {} is locked", id);
                return german ? std::format("\"{}\" kann in einem laufenden Spiel nicht geändert werden.", id)
                              : std::format("\"{}\" cannot be changed in a running game.", id);
            }
        }
    }
    // The game after the change is made first: when that fails there is no copy without a use.
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return not_changed(state.error().message);
    }
    // Fleets under way are counted again, and the nebulae are not in a save (#2261).
    if (const std::string error = fill_nebulae(session, *state); !error.empty()) {
        return not_changed(error);
    }
    const auto rules = rules_of_file(session, *valid, active_rule_changes(session), session.game_is_remake());
    sim::settle_changed_rules(*state, *rules, changes);
    auto next = std::make_shared<save::SaveFile>(*session.save);
    if (const auto error = save::apply_turn_state(*next, *state, session.save_name)) {
        return not_changed(error->message);
    }
    const auto copy = keep_before_rules(session);
    if (!copy) {
        return copy.error();
    }

    session.replay.catch_up(session);  // up to here with the old rules
    std::vector<std::string> options = *valid;
    std::ranges::copy_if(session.sidecar->options, std::back_inserter(options), std::not_fn(is_known));
    session.sidecar->options = std::move(options);
    session.sidecar->newer_options.clear();
    session.save = std::move(next);
    ++session.revision;
    session.journal.push_back(journal_line(save::full_stardate(*session.save), *valid, changes));
    // What the program remembers was made with the old rules.
    session.remembered_jobs = {};
    session.command_count = {};
    session.undo.end_chain(UndoEnd::rules);
    session.replay.rules_changed(session);
    note_known_fleets(session);  // another view of the map: what stands there now is not new
    if (session.seats) {
        for (std::size_t e = 0; e < session.seats->views.size(); ++e) {
            // Whoever has not looked at this turn yet still has to hear of the fleets that came in it.
            const auto empire = static_cast<std::uint16_t>(e);
            if (session.seats->at_computer != e && !first_look_open(*session.save, empire)) {
                session.seats->views[e].log.seen_fleets = known_fleets(session, empire);
            }
        }
    }
    const std::string name = content::to_utf8(copy->stem());
    tell_in_log(session, changes, name);
    for (const std::string& id : changes.on) {
        OPENMOO2_LOG_INFO("app", "rules of the running game: {} is on", id);
    }
    for (const std::string& id : changes.off) {
        OPENMOO2_LOG_INFO("app", "rules of the running game: {} is off", id);
    }
    return {};
}

ui::Transition ask_before_rules_change(Session& session, const std::vector<std::string>& wanted,
                                       std::shared_ptr<bool> changed) {
    const sim::RuleChanges changes = sim::rule_changes(known_ones(active_rule_options(session)), wanted);
    if (changes.empty()) {
        return ui::Transition::stay();
    }
    auto art = session.assets ? ui::load_console_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::ConsoleArt>, std::string>{
                                    Unexpected<std::string>{"no data folder is open"}};
    if (!art) {
        return cannot_open(session, art.error());  // no warning, so the rules stay
    }
    const std::filesystem::path place =
        session.save_dir.empty() ? std::filesystem::path{} : next_kept_file(session.save_dir);
    return ui::Transition::push(std::make_unique<ui::RulesChangeScreen>(
        std::move(*art), sim::rule_option_registry(), changes,
        ui::RulesChangeFacts{.copy = place.empty() ? std::string{kKeptName} : content::to_utf8(place.stem()),
                             .several = hotseat_game(session)},
        [&session, wanted, changed = std::move(changed)] {
            std::string problem = change_running_rules(session, wanted);
            *changed = problem.empty();
            return problem;
        },
        session.language));
}

void rules_seen(Session& session) {
    if (session.sidecar) {
        session.sidecar->newer_options.clear();
    }
}

}  // namespace openmoo2::app
