// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The person at another computer (door.hpp): every change of his game is a request to the computer that decides, and
// his session takes over the copy that comes back.
#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "battle_questions.hpp"
#include "door_seat.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/empire_records.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/order_numbers.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

using Code = Answer::Code;

sim::CommandResult no_answer() {
    return {.refusal = sim::CommandRefusal::unsupported, .message = "the computer that decides did not answer"};
}

// The result of an order; a refusal without a reason gets one, so that nobody takes it for a yes.
sim::CommandResult result_of(Answer&& answer) {
    sim::CommandResult r = std::move(answer.result);
    if (answer.code != Code::ok && r.ok()) {
        r.refusal = sim::CommandRefusal::unsupported;
        r.message = answer.code == Code::not_now ? "it is not your turn" : "the order was not understood";
    }
    return r;
}

// The first number of a copy that leads nowhere; the goal of a ship whose order is hidden is the one odd number a copy
// has (player-copy.md). The screens use these numbers as places in tables.
std::optional<save::BrokenLink> broken_copy(const save::SaveFile& copy) {
    constexpr std::uint16_t kHiddenGoal = 1500, kModeStep = 500;
    save::SaveFile shown = copy;
    for (save::Ship& ship : shown.ships) {
        if (ship.star_or_trip == kHiddenGoal && ship.mode <= 2) {
            ship.star_or_trip = static_cast<std::uint16_t>(ship.mode * kModeStep);
        }
    }
    return save::broken_link(shown);
}

// The exploring ships as lines, for `game` with its names in the signs of `to` instead of `from`.
std::vector<std::string> scouts_in_letters(const std::vector<std::string>& lines, const save::SaveFile& game,
                                           DataLanguage from, DataLanguage to) {
    std::vector<std::string> out;
    for (const std::string& line : lines) {
        if (auto scout = parse_scout(line)) {
            turn_scouts({&*scout, 1}, game, from, to);
            out.push_back(format_scout(*scout));
        }
    }
    return out;
}

// An order with its names in the signs of `to` instead of `from`.
sim::Command order_in_letters(sim::Command command, DataLanguage from, DataLanguage to) {
    const save::NameChange change = [from, to](std::string_view name) { return render::turned_name(name, from, to); };
    if (auto* star = std::get_if<sim::NameStar>(&command.order)) {
        star->name = change(star->name);
    } else if (auto* ship = std::get_if<sim::RenameShip>(&command.order)) {
        ship->name = change(ship->name);
    } else if (auto* store = std::get_if<sim::StoreDesign>(&command.order)) {
        store->design.name = change(store->design.name);
    } else if (auto* queue = std::get_if<sim::SetBuildQueue>(&command.order)) {
        for (sim::RefitOrder& refit : queue->refits) {
            if (refit.design) {
                refit.design->name = change(refit.design->name);
            }
            if (refit.kept) {
                save::change_design_name(*refit.kept, change);
            }
        }
        for (sim::KeptDesign& kept : queue->kept) {
            save::change_design_name(kept.design, change);
        }
    }
    return command;
}

// The news of the computer that decides with their names in the signs of `to` instead of `from`.
void turn_news(SeatNews& news, DataLanguage from, DataLanguage to) {
    for (NewsTold& told : news.news.items) {
        NewsNames& n = told.names;
        for (auto* name :
             {&n.subject_race, &n.second_race, &n.leader_of_empire, &n.leader_record, &n.star, &n.colony_star}) {
            if (*name) {
                **name = render::turned_name(**name, from, to);
            }
        }
        for (std::string& race : told.ranking) {
            race = render::turned_name(race, from, to);
        }
    }
    for (std::string& report : news.reports) {
        report = turned_report(report, from, to);
    }
}

// Whether a copy can take the place of the one the open screens were made of: the same empires, stars and tables. The
// tables of stars and planets may grow (save::give_planets_room).
bool same_tables(const save::SaveFile& now, const save::SaveFile& next) {
    return next.player_count == now.player_count && next.star_count == now.star_count &&
           next.players.size() == now.players.size() && next.colonies.size() == now.colonies.size() &&
           next.ships.size() == now.ships.size() && next.stars.size() >= now.stars.size() &&
           next.planets.size() >= now.planets.size();
}

// The game an answer brings; null when it has none that this person can go on with.
std::shared_ptr<const save::SaveFile> game_of(const Session& session, const Answer& answer) {
    auto copy = copy_from_bytes(answer.copy, names_language(session));
    if (!copy || (session.save && !same_tables(*session.save, copy->game))) {
        OPENMOO2_LOG_ERROR("app", "the copy of the game is not taken: {}",
                           copy ? "its tables are not those of the game" : log::untrusted(copy.error()));
        return nullptr;
    }
    return std::make_shared<const save::SaveFile>(std::move(copy->game));
}

// His session holds the new copy, when there is one. False: it cannot be taken, and nobody here knows the game any
// more.
bool take_copy(Session& session, const Answer& answer) {
    if (answer.copy.empty()) {
        return true;
    }
    auto game = game_of(session, answer);
    if (!game) {
        return false;
    }
    session.save = std::move(game);
    ++session.revision;
    return true;
}

}  // namespace

Expected<ReceivedCopy, std::string> copy_from_bytes(std::span<const std::uint8_t> bytes,
                                                    std::optional<DataLanguage> letters) {
    const auto save = save::parse_remake_save(bytes, "copy");
    if (!save) {
        return Unexpected<std::string>{save.error().message};
    }
    auto game = save::to_game_save(*save, "copy");
    if (!game) {
        return Unexpected<std::string>{game.error().message};
    }
    if (const auto broken = broken_copy(*game)) {
        return Unexpected<std::string>{std::format("record {} of kind {} names number {}, there are {}", broken->record,
                                                   static_cast<int>(broken->kind), broken->number, broken->count)};
    }
    ReceivedCopy out{.game = std::move(*game), .beside = save::remake_settings_sidecar(*save)};
    if (letters && save->names_language && *letters != *save->names_language) {
        out.beside.scouts = scouts_in_letters(out.beside.scouts, out.game, *save->names_language, *letters);
        turn_names(out.game, *save->names_language, *letters);
    }
    return out;
}

std::optional<Answer> Door::ask(decltype(Request::what) what) {
    // The same request goes out again with the same number: the other side carries a number out once.
    constexpr int kTries = 5;
    if (lost_ && !std::holds_alternative<Request::Sit>(what)) {
        return std::nullopt;
    }
    number_ = lost_ ? 0 : number_;  // counted from the beginning again: the other side then knows what this is
    Request request{.number = number_ + 1, .what = std::move(what)};
    for (int n = 0; n < kTries; ++n) {
        auto answer = line_ ? line_(request) : std::nullopt;
        if (answer && answer->number == request.number && answer->code == Code::out_of_step) {
            // The other computer was started anew, or has forgotten him: only sitting down with number 1 helps.
            lost_ = true;
            OPENMOO2_LOG_INFO("app", "request {} does not follow at the other computer", request.number);
            if (!std::holds_alternative<Request::Sit>(request.what) || request.number == 1) {
                return std::nullopt;
            }
            number_ = 0;
            request.number = 1;
            continue;
        }
        if (answer && answer->number == request.number) {
            number_ = request.number;
            lost_ = false;
            return answer;
        }
        OPENMOO2_LOG_DEBUG("app", "request {} got no answer, try {}", request.number, n + 1);
    }
    lost_ = true;
    OPENMOO2_LOG_WARN("app", "request {} got no answer", request.number);
    return std::nullopt;
}

sim::CommandResult Door::order(Session& session, const sim::Command& command) {
    if (!session.save) {
        return no_answer();
    }
    const auto before = session.save;
    auto answer = ask(Request::Order{.text = sim::to_text(order_in_letters(command, here_, there_))});
    if (!answer) {
        return no_answer();
    }
    if (answer->code != Code::ok) {
        OPENMOO2_LOG_WARN("app", "command '{}' refused by the computer that decides ({})",
                          sim::command_log_text(command), sim::to_string(answer->result.refusal));
        return result_of(std::move(*answer));
    }
    if (!take_copy(session, *answer)) {
        lost_ = true;  // sitting down brings the game as it is
        return no_answer();
    }
    if (session.save != before) {
        count_new_ships(session, *before, *session.save);
    }
    if (!given_by_screen(command)) {
        session.undo.ordered(command, answer->drew);
    }
    if (const auto* move = std::get_if<sim::MoveShips>(&command.order)) {
        session.last_destination = move->star;
    }
    scouts_ordered(session, command);
    OPENMOO2_LOG_INFO("app", "command '{}' applied by the computer that decides", sim::command_log_text(command));
    return std::move(answer->result);
}

sim::CommandResult Door::preview(const Session& /*session*/, const sim::Command& command) {
    auto answer = ask(Request::Preview{.text = sim::to_text(command)});
    return answer ? result_of(std::move(*answer)) : no_answer();
}

std::optional<TalkOffer> Door::talk(std::uint8_t other) {
    auto answer = ask(Request::Talk{.other = other});
    // The game was loaded anew there, or his chair was taken back: only sitting down helps, and TURN does that.
    lost_ = lost_ || (answer && answer->code == Code::not_now);
    return answer && answer->code == Code::ok ? std::move(answer->talk) : std::nullopt;
}

void Door::mark(Session& session, const ScreenMark& mark) {
    ScreenMark sent = mark;
    sent.name = render::turned_name(mark.name, here_, there_);
    const auto answer = ask(Request::Mark{.mark = std::move(sent)});
    if (answer && answer->code == Code::ok && !take_copy(session, *answer)) {
        lost_ = true;
    }
}

std::shared_ptr<const save::SaveFile> Door::back(const Session& session, std::uint32_t number) {
    const auto answer = ask(Request::Back{.to = number});
    if (!answer || answer->code != Code::ok) {
        return nullptr;
    }
    if (answer->copy.empty()) {
        return session.save;  // nothing had changed since
    }
    auto game = game_of(session, *answer);
    lost_ = lost_ || !game;
    return game;
}

namespace {

// What is his alone, as lines, with the ships' names in the signs of `there`.
OwnLines own_lines(const Session& session, sim::PlayerId person, DataLanguage here, DataLanguage there) {
    const std::string mine = std::format("@{}", person);
    // The lines of all people begin with a mark; only his go.
    const auto own = [&mine](const std::vector<std::string>& lines) {
        std::vector<std::string> out;
        bool his = true;
        for (const std::string& line : lines) {
            if (line.starts_with('@')) {
                his = line == mine;
            } else if (his) {
                out.push_back(line);
            }
        }
        return out;
    };
    return {.log = session.log.to_lines(true),
            .notes = own(note_lines(session)),
            .waits = build_wait_lines(session),
            .scouts = session.save ? scouts_in_letters(scout_lines(session), *session.save, here, there)
                                   : scout_lines(session)};
}

}  // namespace

void Door::keep(const Session& session) {
    (void)ask(Request::Keep{.own = own_lines(session, person_, here_, there_)});
}

std::optional<bool> Door::done(const Session& session) {
    const auto answer = ask(Request::Done{.own = own_lines(session, person_, here_, there_)});
    return answer && answer->code == Code::ok ? std::optional{answer->all_done} : std::nullopt;
}

Expected<Answer, std::string> Door::sit() {
    auto answer = ask(Request::Sit{});
    if (!answer) {
        return Unexpected<std::string>{"the computer that decides did not answer"};
    }
    away_ = answer->code == Code::not_now;
    if (answer->code != Code::ok || answer->copy.empty()) {
        return Unexpected<std::string>{"it is not your turn"};
    }
    return std::move(*answer);
}

namespace {

// A new chair imports the host's history. A returning chair keeps its own. In either case the guest's
// wording wins for a window already opened, and a missing window still has the line from the host.
MessageLog returned_log(const Session& session, const MessageLog& local, bool new_here) {
    const auto& lines = session.sidecar->message_log;
    const auto saved = MessageLog::from_lines(lines, kLogLimitMax, nullptr, true);
    MessageLog out = new_here ? MessageLog(message_limit(session, saved.size())) : local;
    std::map<std::uint64_t, std::vector<TurnEvent>> translated;
    for (const auto& e : local.events()) {
        if (e.report) {
            translated[e.report].push_back(e);
        }
    }
    std::set<std::uint64_t> used;
    if (new_here) {
        for (const auto& e : saved.events()) {
            const auto found = translated.find(e.report);
            if (found == translated.end()) {
                out.add(e);
            } else if (used.insert(e.report).second) {
                for (const auto& part : found->second) {
                    out.add(part);
                }
            }
        }
    } else {
        for (const auto& e : saved.events()) {
            if (e.report && !translated.contains(e.report)) {
                out.add(e);
            }
        }
    }
    return out;
}

// What the computer that decides has noted as new for him while his program stood: the colonies that joined him.
void take_new_colonies(Session& session, sim::PlayerId person) {
    for (const std::string& line : session.sidecar->build_waits) {
        const auto wait = parse_build_wait(line);
        if (wait && wait->new_colony && wait->empire == person &&
            std::ranges::none_of(session.build_waits,
                                 [&](const BuildWait& w) { return w.empire == person && w.colony == wait->colony; })) {
            session.build_waits.push_back(*wait);
        }
    }
}

}  // namespace

std::string sit_down_far(Session& session) {
    if (!session.door) {
        return "this computer decides itself: there is no other one to ask";
    }
    const bool unheard = session.net_game && session.door->lost();  // something he did got no answer
    auto answer = session.door->sit();
    if (!answer) {
        return answer.error();
    }
    // What the player reads are words of this program; what came from the other computer stands in the log.
    const auto refuse = [](std::string_view words, std::string_view why) {
        OPENMOO2_LOG_ERROR("app", "{}: {}", words, log::untrusted(why));
        return std::string{words};
    };
    auto copy = copy_from_bytes(answer->copy, names_language(session));
    if (!copy) {
        return refuse("the copy of the game cannot be read", copy.error());
    }
    // The numbers of mods have to fit the tables of this program before a game goes by them.
    if (const std::string fault = session.rules ? session.rules.fault(copy->beside.rule_changes) : std::string{};
        !fault.empty()) {
        return refuse("the rules of the game do not fit this program", fault);
    }
    const sim::PlayerId person = session.door->person();
    if (std::ranges::none_of(save::living_seats(copy->game),
                             [person](const save::Seat& seat) { return seat.empire == person; })) {
        return refuse("the game has no such seat", std::format("empire {}", person));
    }
    // A program that has just joined or comes back after an end; or the other computer was started anew and may have an
    // older state of the game, in which his numbers mean something else.
    const bool new_here = !session.save || answer->first_time;
    const auto previous = session.save;
    const bool another_state = session.net_game && session.net_game->another_state();
    const auto letters_there = copy->beside.names_language;
    session.names_unknown = !letters_there;
    session.door->set_letters(letters_there, names_language(session));
    session.save = std::make_shared<const save::SaveFile>(std::move(copy->game));
    session.viewer = person;
    session.game_mode = save::SidecarMode::modern;
    session.in_game = true;  // the menus and the settings speak of this game
    session.sidecar = std::move(copy->beside);
    session.sidecar->mode = save::SidecarMode::modern;
    restore_empire_records(session);  // the computer that decides notes them
    ++session.revision;
    if (!session.seats) {
        session.seats = std::make_shared<SeatMemory>();
    }
    if (!new_here) {
        sit_down_at_map(session);  // his view of the turn before: the map, the filters, his message log
    }
    const auto& local =
        new_here && session.seats->at_computer != person ? session.seats->views[person].log : session.log;
    session.seats->at_computer = person;
    session.seats->window_for.reset();
    if (new_here) {
        restore_build_waits(session);
        restore_scouts(session);
        restore_map_notes(session);
        session.log = returned_log(session, local, true);
        note_known_fleets(session);
    } else {
        session.log = returned_log(session, local, false);
        forget_lost_waits(session, previous.get());
        take_new_colonies(session, person);
    }

    // What waits for him, in his language.
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return state.error().message;
    }
    SeatNews news = answer->news.value_or(SeatNews{});
    if (letters_there) {
        turn_news(news, *letters_there, names_language(session));
    }
    tell_turn_news(session, *state, news.news);
    session.pending_reports.clear();
    for (const std::string& report : news.reports) {
        if (is_lost_planet_box(report)) {
            session.pending_reports.push_back(lost_planet_words(session, report));
        }
    }
    // The turn he sees now is not the one that follows his last one.
    if (another_state) {
        const std::string date = stardate_text(session, save::full_stardate(*session.save));
        session.pending_reports.push_back(render::utf8_to_font_text(
            session.language == Language::german
                ? std::format("Am anderen Computer wurde ein anderer Spielstand geöffnet: Sternzeit {}.", date)
                : std::format("Another state of the game was opened at the other computer: stardate {}.", date)));
    } else if (unheard) {
        session.pending_reports.push_back(render::utf8_to_font_text(
            session.language == Language::german
                ? "Die Verbindung war unterbrochen. Was du in dieser Zeit getan hast, zählt vielleicht nicht: So steht "
                  "das Spiel am anderen Computer."
                : "The connection was broken. What you did meanwhile may not count: this is how the game stands at the "
                  "other computer."));
    }
    session.pending_summary =
        news.reports_open && !save::messages_shown(*session.save, person) && summary_opens(session, *session.save);
    session.new_ships_unread = news.new_ships;
    session.windows_held = false;  // whatever a window waited for is asked anew, from this copy
    if (news.first_look) {
        // His program's own orders at the start of a turn, before the reports as at one computer.
        bring_in_waiting(session);
        tell_scouts(session, run_scouts(session));
        record_seat_events(session);
        session.door->keep(session);  // the log has lines now that nobody can write again
    } else {
        // The turn has begun for him already: a note the other computer still has (after an undo) is used up (#2085).
        drop_new_colony_notes(session);
    }
    session.undo.end_chain(UndoEnd::turn);
    OPENMOO2_LOG_INFO("app", "empire {} sits down at another computer: {} news, {} reports", person,
                      session.pending_news.size(), session.pending_reports.size());
    return {};
}

}  // namespace openmoo2::app
