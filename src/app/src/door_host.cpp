// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The computer that decides (door.hpp): it answers what the programs of people at other computers ask, and asks them
// the questions of a turn. Whatever comes from there is checked here: who asks is known from the connection, every
// order is tried on his copy first, and what goes back holds nothing his copy does not hold.
#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "battle_questions.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "home_star.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "settings_effects.hpp"

namespace openmoo2::app {
namespace {

using Code = Answer::Code;

// The talk with a computer player weighs what it thinks and what lies on its side: his copy cannot say whether such an
// order is possible, and the lists he chose from came from here (Request::Talk). So these are not tried on the copy;
// their refusal goes without its sentence.
bool only_the_game_knows(const sim::Command& command) {
    return std::visit(
        [](const auto& order) {
            using T = std::decay_t<decltype(order)>;
            return std::is_same_v<T, sim::Demand> || std::is_same_v<T, sim::OfferGift> ||
                   std::is_same_v<T, sim::ExchangeTech> || std::is_same_v<T, sim::AnswerEmpire>;
        },
        command.order);
}

// A number for show instead of the state of the luck: the scenes only pick a wording with it. Another one for every
// request, so that the words change.
std::uint32_t show_number(const save::SaveFile& game, sim::PlayerId person, std::uint32_t request) {
    return save::luck_for_show(save::full_stardate(game) ^ (request << 16U), person);
}

// The order as the game would take it, on his copy. Nothing is changed.
Expected<sim::CommandResult, std::string> try_on_copy(const Session& session, const save::SaveFile& copy,
                                                      const sim::Command& command) {
    auto state = save::to_turn_state(copy, "copy");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    for (auto* fill : {&fill_nebulae, &fill_ship_texts, &fill_ship_names}) {
        if (std::string error = fill(session, *state); !error.empty()) {
            return Unexpected<std::string>{std::move(error)};
        }
    }
    const log::Mark mark{"[tried on a copy, nothing is changed] "};
    return sim::apply_command(*state, *play_rules(session), command);
}

// The entries of one empire in a list that all people share, replaced by those of his program.
template <class T>
void replace_own(std::vector<T>& all, sim::PlayerId empire, std::vector<T> own) {
    std::erase_if(all, [empire](const T& entry) { return entry.empire == empire; });
    std::ranges::move(own, std::back_inserter(all));
}

// The two sides that a window of the turn is about when everybody at one computer may see it; -1 = none.
std::array<int, 2> both_sides(const BattleQuestion& q) {
    using Kind = BattleQuestion::Kind;
    switch (q.kind) {
        case Kind::attacked:
            return {q.attacker, q.defender};
        case Kind::report:
            return {q.summary.attacker, q.summary.defender};
        case Kind::invasion:
            return {q.attacker, sim::ground::word(q.replay.defender, 0)};
        case Kind::film:
            return {q.film.empire, -1};
        case Kind::bombed:
            return {q.attacker,
                    q.colony >= 0 && q.colony < q.tables->colonies.count() ? q.tables->colonies.i8(q.colony, 0) : -1};
        default:
            return {-1, -1};
    }
}

// Whether the answer is one that his window offers: the turn itself takes every number.
BattleAnswer allowed(const BattleQuestion& q, BattleAnswer answer) {
    using Kind = BattleQuestion::Kind;
    const sim::EconomyState& st = *q.tables;
    const auto star_of = [&st](int colony) {
        const int planet = colony >= 0 && colony < st.colonies.count() ? st.colonies.i16(colony, 2) : -1;
        return planet >= 0 && planet < st.planets.count() ? int{st.planets.u8(planet, 2)} : -1;
    };
    if (q.kind == Kind::target) {
        const auto [side, colony] = answer;
        if (colony >= 0) {
            return star_of(colony) == q.star && st.colonies.i8(colony, 0) != q.human ? BattleAnswer{-1, colony}
                                                                                     : kNoBattleAnswer;
        }
        constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65;
        for (int s = 0; side >= 0 && side != q.human && s < st.num_ships; ++s) {
            if (st.ships.u8(s, kOwner) == side && st.ships.u8(s, kMode) == 0 && st.ships.u16(s, kStar) == q.star) {
                return {side, -1};
            }
        }
        return kNoBattleAnswer;
    }
    if (q.kind == Kind::choice) {
        const sim::ColonyChoice& c = q.choice;
        const bool people = c.colony >= 0 && c.colony < st.colonies.count() && st.colonies.u8(c.colony, 0x0A) > 0;
        const bool good = (answer.first == 1 && c.converter) || (answer.first == 2 && people && c.stage == 1) ||
                          (answer.first == 3 && c.troops > 0) ||
                          (answer.first == 4 && c.mind_control == sim::MindControlRefusal::none);
        return {good ? answer.first : -1, -1};
    }
    if (q.kind == Kind::monster) {
        return {answer.first >= 0 && answer.first < q.turn->num_stars && answer.first != q.star ? answer.first : -1,
                -1};
    }
    return kNoBattleAnswer;
}

}  // namespace

Expected<std::vector<std::uint8_t>, std::string> copy_to_bytes(const save::SaveFile& copy,
                                                               const std::optional<save::Sidecar>& beside) {
    const auto save = save::from_original_save(copy, beside, save::kOriginNewGame, "", "copy");
    if (!save) {
        return Unexpected<std::string>{save.error().message};
    }
    auto bytes = save::serialize_remake_save(*save, "copy");
    if (!bytes) {
        return Unexpected<std::string>{bytes.error().message};
    }
    return std::move(*bytes);
}

std::vector<std::string> person_number_lines(const Session& session) {
    std::vector<std::string> lines;
    for (const auto& [person, numbers] : session.person_numbers) {
        std::ranges::move(save::number_lines(person, numbers), std::back_inserter(lines));
    }
    return lines;
}

void restore_person_numbers(Session& session) {
    session.person_numbers.clear();
    if (!session.sidecar || !session.save || session.sidecar->person_numbers.empty()) {
        return;
    }
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        auto numbers = save::parse_number_lines(session.sidecar->person_numbers,
                                                static_cast<sim::PlayerId>(seat.empire), *session.save);
        if (!numbers.empty()) {
            session.person_numbers[seat.empire] = std::move(numbers);
        }
    }
}

void HostTable::give_away(sim::PlayerId empire, AskPerson ask) {
    chairs_[empire].ask = std::move(ask);
    session_.far_people.insert(empire);
    OPENMOO2_LOG_INFO("app", "empire {} sits at another computer", empire);
}

void HostTable::take_back(sim::PlayerId empire) {
    chairs_.erase(empire);
    session_.far_people.erase(empire);
    OPENMOO2_LOG_INFO("app", "empire {} sits at this computer again", empire);
}

bool HostTable::far(int empire) const noexcept {
    return empire >= 0 && chairs_.contains(static_cast<sim::PlayerId>(empire));
}

Answer HostTable::answer(sim::PlayerId empire, const Request& request) {
    const auto it = chairs_.find(empire);
    if (it == chairs_.end() || !session_.save || !session_.rules) {
        return {.number = request.number, .code = Code::not_now};
    }
    Chair& chair = it->second;
    // A program that starts anew counts from 1 again: only sitting down may do that.
    const bool begins = std::holds_alternative<Request::Sit>(request.what) && request.number == 1 && chair.last != 1;
    if (!begins && request.number == chair.last && chair.last != 0) {
        OPENMOO2_LOG_DEBUG("app", "request {} of empire {} came twice: the same answer again", request.number, empire);
        return chair.last_answer;
    }
    if (!begins && request.number != chair.last + 1) {
        OPENMOO2_LOG_WARN("app", "request {} of empire {} after number {}: not carried out", request.number, empire,
                          chair.last);
        return {.number = request.number, .code = Code::not_understood};
    }
    Answer out = dispatch(chair, empire, request);
    out.number = request.number;
    chair.last = request.number;
    chair.last_answer = out;
    return out;
}

Answer HostTable::dispatch(Chair& chair, sim::PlayerId empire, const Request& request) {
    if (std::holds_alternative<Request::Sit>(request.what)) {
        chair.points.clear();
        Answer out = sit(chair, empire);
        if (out.code == Code::ok) {
            chair.points[request.number] = UndoHistory::point_of(session_);
        }
        return out;
    }
    if (human_at_computer(session_) != empire || session_.turn) {
        return {.code = Code::not_now};
    }
    if (const auto* o = std::get_if<Request::Talk>(&request.what)) {
        return talk(empire, o->other);
    }
    if (const auto* o = std::get_if<Request::Preview>(&request.what)) {
        return order(chair, empire, o->text, true);
    }
    if (const auto* o = std::get_if<Request::Keep>(&request.what)) {
        keep(empire, o->own);
        return {};
    }
    if (const auto* o = std::get_if<Request::Done>(&request.what)) {
        chair.points.clear();
        return done(empire, o->own);
    }
    // The others change the game.
    Answer out;
    const auto before = session_.save;
    if (const auto* given = std::get_if<Request::Order>(&request.what)) {
        out = order(chair, empire, given->text, false);
        const auto command = sim::parse_command(given->text);
        if (out.code == Code::ok && command && (out.drew || undo_end_of(*command) != UndoEnd::nothing)) {
            chair.points.clear();  // what is told or drawn stays: he goes back to here at most
        }
    } else if (const auto* noted = std::get_if<Request::Mark>(&request.what)) {
        out = mark(empire, noted->mark);
    } else if (const auto* back = std::get_if<Request::Back>(&request.what)) {
        // The game after the last change up to that number.
        const auto after = chair.points.upper_bound(back->to);
        if (after == chair.points.begin()) {
            return {.code = Code::refused};
        }
        UndoHistory::go_to(session_, std::prev(after)->second);
        chair.points.erase(after, chair.points.end());
    }
    if (session_.save != before) {
        send_copy(chair, empire, out);
    }
    if (out.code == Code::ok) {
        chair.points[request.number] = UndoHistory::point_of(session_);
    }
    return out;
}

void HostTable::send_copy(Chair& chair, sim::PlayerId empire, Answer& answer, bool beside) {
    save::PersonNumbers& numbers = session_.person_numbers[empire];
    auto copy =
        save::numbered_copy_for(*session_.save, empire, session_view_options(session_), session_.journal, numbers);
    std::string error;
    if (copy) {
        std::optional<save::Sidecar> sidecar;
        if (beside) {
            sidecar = save::with_other_numbers(save::copy_sidecar_for(make_sidecar(session_), *session_.save, empire),
                                               numbers, *session_.save, false);
        }
        auto bytes = copy_to_bytes(*copy, sidecar);
        if (bytes) {
            answer.copy = std::move(*bytes);
            chair.copy = std::move(*copy);
            return;
        }
        error = bytes.error();
    } else {
        error = copy.error().message;
    }
    OPENMOO2_LOG_ERROR("app", "no copy for empire {}: {}", empire, error);
    answer.code = Code::not_now;
}

Answer HostTable::sit(Chair& chair, sim::PlayerId empire) {
    const auto seats = save::living_seats(*session_.save);
    const auto seat = std::ranges::find(seats, std::uint16_t{empire}, &save::Seat::empire);
    const auto here = human_at_computer(session_);
    if (seat == seats.end() || seat->done || session_.turn || (here && *here != empire)) {
        return {.code = Code::not_now};
    }
    Answer out;
    if (!here) {
        auto news = sit_for_far_person(session_, empire);
        if (!news) {
            OPENMOO2_LOG_ERROR("app", "{}", news.error());
            return {.code = Code::not_now};
        }
        chair.news = std::move(*news);
    }
    send_copy(chair, empire, out, true);  // also gives numbers to what is new
    if (out.code == Code::ok && chair.news) {
        // His numbers in the news. A colony he does not know is told by the names alone, its place by the star.
        out.news = chair.news;
        const save::PersonNumbers& numbers = session_.person_numbers[empire];
        for (NewsTold& told : out.news->news.items) {
            sim::StoryArgs& args = told.item.args;
            if (!args.colony) {
                continue;
            }
            const auto colony = static_cast<std::uint16_t>(*args.colony);
            if (const auto his = save::his_colony(numbers, *session_.save, colony)) {
                args.colony = *his;
                continue;
            }
            args.colony.reset();
            if (!args.star && colony < session_.save->colonies.size()) {
                const std::uint16_t planet = session_.save->colonies[colony].planet;
                if (planet < session_.save->planets.size()) {
                    args.star = session_.save->planets[planet].star;
                }
            }
        }
        std::erase_if(out.news->new_ships.leaving, [&](Session::NewShipsCount::Leaving& l) {
            const auto his = save::his_ship(numbers, l.ship);
            l.ship = his.value_or(l.ship);
            return !his;
        });
    }
    return out;
}

Answer HostTable::order(Chair& chair, sim::PlayerId empire, const std::string& text, bool preview) {
    auto command = sim::parse_command(text);
    if (!command) {
        OPENMOO2_LOG_WARN("app", "an order of empire {} is none: {}", empire, log::untrusted(command.error()));
        return {.code = Code::not_understood};
    }
    command->player = empire;
    const auto refuse = [](sim::CommandRefusal why, std::string message = {}) {
        return Answer{.code = Code::refused, .result = {.refusal = why, .message = std::move(message)}};
    };
    if (command->consent) {  // only the other one can say what he answers, from his own computer (step 8 of the plan)
        return refuse(sim::CommandRefusal::not_possible, "the answer of another person does not come with an order");
    }
    // Only the counter-offer to a treaty is asked for beforehand, as in the scene at one computer: what another order
    // would bring tells the luck.
    if (preview && !std::holds_alternative<sim::ProposeTreaty>(command->order)) {
        return refuse(sim::CommandRefusal::not_possible, "only a treaty has an answer before it is proposed");
    }
    // First on his copy: "that belongs to somebody else" tells that there is something. What the copy refuses is
    // refused with the copy's answer.
    std::string told;
    if (!only_the_game_knows(*command)) {
        auto tried = try_on_copy(session_, chair.copy, *command);
        if (!tried) {  // a file of this computer is missing: which one is no business of his
            OPENMOO2_LOG_ERROR("app", "an order of empire {} is not tried: {}", empire, tried.error());
            return refuse(sim::CommandRefusal::unsupported);
        }
        if (!tried->ok()) {
            OPENMOO2_LOG_DEBUG("app", "an order of empire {} is refused by his copy: {}", empire,
                               sim::to_string(tried->refusal));
            return {.code = Code::refused, .result = std::move(*tried)};
        }
        told = std::move(tried->message);
    }
    // How many wordings a message has is drawn from: the number of this computer's data counts, never a guest's.
    if (auto* read = std::get_if<sim::ReadReport>(&command->order);
        read != nullptr && read->kind == sim::ReadReport::Kind::message) {
        constexpr std::size_t kMessage = 0x657;
        const bool there = session_.assets && read->number < session_.save->players.size();
        read->wordings =
            there ? ui::audience_wordings(*session_.assets,
                                          sim::empire_u8(session_.save->players[read->number].raw, kMessage, empire))
                  : std::uint8_t{0};
    }
    const save::PersonNumbers numbers = session_.person_numbers[empire];  // as they are before the order
    const auto of_game = sim::with_numbers(*command, save::to_game_numbers(numbers, *session_.save));
    if (!of_game) {
        return refuse(sim::CommandRefusal::unsupported, "the order names something that is not known");
    }
    const std::uint32_t luck = session_.save->header.rng_seed;
    sim::CommandResult result;
    if (preview) {
        auto would = save::preview_command(*session_.save, *play_rules(session_), *of_game, session_.save_name);
        result = would ? std::move(*would) : sim::CommandResult{.refusal = sim::CommandRefusal::unsupported};
    } else {
        result = issue_command(session_, *of_game);
    }
    if (!result.ok()) {
        return refuse(result.refusal);  // the sentence and its values stay here
    }
    Answer out{.result = std::move(result), .drew = session_.save->header.rng_seed != luck};
    sim::CommandResult& r = out.result;
    r.message = std::move(told);
    const std::uint32_t show = show_number(*session_.save, empire, chair.last + 1);
    r.reply_wording = r.reply_wording != 0 ? show : 0;
    r.offer_wording = r.offer_wording != 0 ? show ^ 0x5555U : 0;
    r.farewell_wording = r.farewell_wording ? std::optional{show ^ 0xAAAAU} : std::nullopt;
    for (sim::CommandResult::Learned& learned : r.technologies) {
        learned.ship = save::his_ship(numbers, learned.ship).value_or(save::kNoRecord);
    }
    return out;
}

Answer HostTable::talk(sim::PlayerId empire, std::uint8_t other) {
    // Nobody hears what an empire thinks that he has not met.
    if (other >= session_.save->player_count || other == empire ||
        sim::empire_u8(session_.save->players[empire].raw, save::kPlayerContactOffset, other) == 0) {
        return {.code = Code::not_understood};
    }
    const auto rules = play_rules(session_);
    auto view = save::to_audience_view(*session_.save, empire, other, rules->diplomacy, rules->research,
                                       session_.save_name, session_view_options(session_));
    if (!view ||
        save::add_system_offers(*view, *session_.save, *rules, session_.save_name, session_view_options(session_))) {
        return {.code = Code::not_understood};
    }
    limit_talk(session_, other, *view);
    return {.talk = TalkOffer{.talks = view->talks,
                              .dislikes = view->dislikes,
                              .refusal_message = view->refusal_message,
                              .entry_count = view->entry_count,
                              .messages = view->messages,
                              .enabled = view->enabled,
                              .treaty_enabled = view->treaty_enabled,
                              .break_enabled = view->break_enabled,
                              .offers = std::move(view->offers)}};
}

Answer HostTable::mark(sim::PlayerId empire, const ScreenMark& mark) {
    using Kind = ScreenMark::Kind;
    // A colony has to be his own.
    std::uint16_t colony = 0;
    if (mark.kind == Kind::colony_opened || mark.kind == Kind::colonists_back || mark.kind == Kind::colony_calculated ||
        mark.kind == Kind::notice_read) {
        const auto of_game = save::colony_of_game(session_.person_numbers[empire], *session_.save, mark.number);
        if (!of_game || session_.save->colonies[*of_game].owner != empire) {
            return {.code = Code::not_understood};
        }
        colony = *of_game;
    }
    switch (mark.kind) {
        case Kind::star_opened:
            (void)colony_of_star(session_, mark.number);
            break;
        case Kind::colony_opened:
            note_colony_opened(session_, colony);
            break;
        case Kind::colonists_back:
            leave_colonists_in_hand(session_, colony, mark.value);
            break;
        case Kind::colony_calculated:
            calculate_colony(session_, colony);
            break;
        case Kind::notice_read:
            clear_colony_notice(session_, colony);
            break;
        case Kind::info_graphs: {
            std::array<bool, sim::kHistoryGraphs> graphs{};
            for (std::size_t g = 0; g < graphs.size(); ++g) {
                graphs[g] = ((mark.value >> g) & 1U) != 0;
            }
            keep_info_screen(session_).graphs(graphs, true);
            break;
        }
        case Kind::info_page:
            keep_info_screen(session_).page(static_cast<ui::InfoPage>(mark.value & 7U));
            break;
        case Kind::summary_shown:
            note_summary_shown(session_);
            break;
        case Kind::home_star:
            if (!name_home_star(session_, mark.name)) {
                return {.code = Code::not_understood};
            }
            break;
        default:  // a number that is none of these came over the line
            return {.code = Code::not_understood};
    }
    return {};
}

void HostTable::keep(sim::PlayerId empire, const OwnLines& own) {
    // His own lines go into the save of the game, with its numbers.
    save::Sidecar beside;
    beside.message_log = own.log;
    beside.map_notes = own.notes;
    beside.build_waits = own.waits;
    beside.scouts = own.scouts;
    beside = save::with_other_numbers(std::move(beside), session_.person_numbers[empire], *session_.save, true);
    std::vector<BuildWait> waits;
    for (const std::string& line : beside.build_waits) {
        if (const auto wait = parse_build_wait(line); wait && wait->empire == empire) {
            waits.push_back(*wait);
        }
    }
    std::vector<Scout> scouts;
    for (const std::string& line : beside.scouts) {
        if (const auto scout = parse_scout(line); scout && scout->empire == empire) {
            scouts.push_back(*scout);
        }
    }
    replace_own(session_.build_waits, empire, std::move(waits));
    replace_own(session_.scouts, empire, std::move(scouts));
    MapNotes notes;
    for (const std::string& line : beside.map_notes) {
        (void)notes.add_line(line);  // a mark `@<empire>` is none: they are his
    }
    session_.notes[empire] = std::move(notes);
    std::erase_if(beside.message_log, [](const std::string& line) { return line.starts_with('@'); });
    session_.log = MessageLog::from_lines(beside.message_log, message_limit(session_, beside.message_log.size()));
}

Answer HostTable::done(sim::PlayerId empire, const OwnLines& own) {
    keep(empire, own);
    Answer out;
    out.all_done = finish_seat(session_);
    leave_computer(session_);
    chairs_[empire].news.reset();
    return out;
}

// ---- the questions of a turn ----

std::pair<int, int> HostTable::ask(int empire, BattleQuestion q) {
    const auto chair = chairs_.find(static_cast<sim::PlayerId>(empire));
    if (chair == chairs_.end() || !chair->second.ask) {
        return kNoBattleAnswer;
    }
    const auto person = static_cast<sim::PlayerId>(empire);
    const auto game = battle_snapshot(session_, q, empire);
    if (!game) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, game.error());
        return kNoBattleAnswer;
    }
    save::PersonNumbers& numbers = session_.person_numbers[person];
    const auto copy =
        save::numbered_copy_for(**game, person, session_view_options(session_), session_.journal, numbers);
    if (!copy) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, copy.error().message);
        return kNoBattleAnswer;
    }
    auto bytes = copy_to_bytes(*copy);
    if (!bytes) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, bytes.error());
        return kNoBattleAnswer;
    }
    const auto colony = [&](int n) {
        const auto his = n >= 0 ? save::his_colony(numbers, **game, static_cast<std::uint16_t>(n)) : std::nullopt;
        return his ? int{*his} : -1;
    };
    const auto planet = [&](int n) {
        const auto his = n >= 0 ? save::his_planet(numbers, static_cast<std::uint16_t>(n)) : std::nullopt;
        return his ? int{*his} : -1;
    };
    auto sent = std::make_shared<BattleQuestion>(q);
    sent->turn = nullptr;
    sent->tables = nullptr;
    sent->bombing = {};
    sent->panel_style = {};
    sent->colony = colony(q.colony);
    sent->choice.colony = colony(q.choice.colony);
    sent->summary.colony = colony(q.summary.colony);
    sent->summary.planet = planet(q.summary.planet);
    sent->replay.planet = planet(q.replay.planet);
    sent->replay.seed = sent->replay.screen_seed = 0;  // the luck of the game: whoever has it knows every later roll
    if (q.kind == BattleQuestion::Kind::bombed) {
        sim::set_bombed_colony(sent->record, colony(sim::bombed_colony(q.record)));
    }
    OPENMOO2_LOG_DEBUG("app", "question {} of the turn goes to empire {}", static_cast<int>(q.kind), empire);
    BattleAnswer reply = chair->second.ask({.question = std::move(sent), .copy = std::move(*bytes)});
    if (reply.second >= 0) {
        reply.second = reply.second <= save::kNoRecord
                           ? int{save::colony_of_game(numbers, **game, static_cast<std::uint16_t>(reply.second))
                                     .value_or(save::kNoRecord)}
                           : -1;
    }
    return allowed(q, reply);
}

sim::TurnHooks HostTable::hooks(const sim::TurnHooks& here) {
    using Kind = BattleQuestion::Kind;
    if (chairs_.empty()) {
        return here;
    }
    sim::TurnHooks out = here;
    // Windows that only tell something: each side of it that sits at another computer sees them there.
    const auto tell = [this](const BattleQuestion& q) {
        const auto sides = both_sides(q);
        for (std::size_t s = 0; s < sides.size(); ++s) {
            if (far(sides[s]) && (s == 0 || sides[0] != sides[s])) {
                (void)ask(sides[s], q);
            }
        }
    };
    out.battle_target = [this, inner = here.battle_target](sim::TurnState& ts, sim::EconomyState& st, int star,
                                                           int human) {
        return far(human) ? ask(human, {.kind = Kind::target, .turn = &ts, .tables = &st, .star = star, .human = human})
               : inner    ? inner(ts, st, star, human)
                          : kNoBattleAnswer;
    };
    out.colony_choice = [this, inner = here.colony_choice](sim::TurnState& ts, sim::EconomyState& st,
                                                           const sim::ColonyChoice& choice) {
        return far(choice.attacker)
                   ? ask(choice.attacker, {.kind = Kind::choice, .turn = &ts, .tables = &st, .choice = choice}).first
               : inner ? inner(ts, st, choice)
                       : -1;
    };
    if (here.colony_bombing) {
        out.colony_bombing = [this, inner = here.colony_bombing](sim::TurnState& ts, sim::EconomyState& st,
                                                                 const sim::ColonyChoice& choice,
                                                                 const sim::ColonyBombing& bombing) {
            if (!far(choice.attacker)) {
                return inner(ts, st, choice, bombing);
            }
            // He cannot stop the bombs one by one yet: all fall, then he is asked what comes next.
            while (bombing.drop() > 0) {
            }
            sim::ColonyChoice after = choice;
            after.stage = 2;
            after.bombs = 0;
            return ask(choice.attacker, {.kind = Kind::choice, .turn = &ts, .tables = &st, .choice = after}).first;
        };
    }
    out.monster_demand = [this, inner = here.monster_demand](sim::TurnState& ts, sim::EconomyState& st, int star,
                                                             int human) {
        return far(human)
                   ? ask(human, {.kind = Kind::monster, .turn = &ts, .tables = &st, .star = star, .human = human}).first
               : inner ? inner(ts, st, star, human)
                       : -1;
    };
    out.battle_attacked = [tell, inner = here.battle_attacked](sim::TurnState& ts, sim::EconomyState& st, int attacker,
                                                               int defender, int colony, int star) {
        tell({.kind = Kind::attacked,
              .turn = &ts,
              .tables = &st,
              .star = star,
              .colony = colony,
              .attacker = attacker,
              .defender = defender});
        if (inner) {
            inner(ts, st, attacker, defender, colony, star);
        }
    };
    out.battle_speech = [this, inner = here.battle_speech](sim::TurnState& ts, sim::EconomyState& st, int attacker,
                                                           int defender, int message) {
        if (!far(defender)) {
            return inner ? inner(ts, st, attacker, defender, message) : 0;
        }
        if (!session_.assets) {
            return 0;
        }
        (void)ask(defender, {.kind = Kind::speech,
                             .turn = &ts,
                             .tables = &st,
                             .attacker = attacker,
                             .defender = defender,
                             .message = message});
        // How many wordings there are is drawn from: the number of this computer's data counts, never a guest's.
        return int{ui::audience_wordings(*session_.assets, static_cast<std::size_t>(message))};
    };
    out.noncombat_lost = [this, inner = here.noncombat_lost](sim::TurnState& ts, sim::EconomyState& st, int defender) {
        if (far(defender)) {
            (void)ask(defender, {.kind = Kind::noncombat, .turn = &ts, .tables = &st, .human = defender});
        } else if (inner) {
            inner(ts, st, defender);
        }
    };
    out.battle_summary = [tell, inner = here.battle_summary](sim::TurnState& ts, sim::EconomyState& st,
                                                             const sim::CombatSummary& summary) {
        tell({.kind = Kind::report,
              .turn = &ts,
              .tables = &st,
              .star = summary.star,
              .colony = summary.colony,
              .summary = summary});
        if (inner) {
            inner(ts, st, summary);
        }
    };
    out.battle_film = [tell, inner = here.battle_film](sim::TurnState& ts, sim::EconomyState& st,
                                                       const sim::BattleFilm& film) {
        tell({.kind = Kind::film, .turn = &ts, .tables = &st, .film = film});
        if (inner) {
            inner(ts, st, film);
        }
    };
    out.colony_bombed = [tell, inner = here.colony_bombed](sim::TurnState& ts, sim::EconomyState& st, int colony,
                                                           int attacker, const sim::BombRecord& record) {
        tell({.kind = Kind::bombed,
              .turn = &ts,
              .tables = &st,
              .colony = colony,
              .attacker = attacker,
              .record = record});
        if (inner) {
            inner(ts, st, colony, attacker, record);
        }
    };
    out.invasion_shown = [tell, inner = here.invasion_shown](sim::TurnState& ts, sim::EconomyState& st, int colony,
                                                             int attacker, bool won,
                                                             const sim::InvasionResult& replay) {
        tell({.kind = Kind::invasion,
              .turn = &ts,
              .tables = &st,
              .colony = colony,
              .attacker = attacker,
              .won = won,
              .replay = replay});
        if (inner) {
            inner(ts, st, colony, attacker, won, replay);
        }
    };
    out.techs_captured = [this, inner = here.techs_captured](sim::TurnState& ts, sim::EconomyState& st, int colony,
                                                             int attacker, const std::vector<int>& techs) {
        if (far(attacker)) {
            (void)ask(attacker, {.kind = Kind::captured,
                                 .turn = &ts,
                                 .tables = &st,
                                 .colony = colony,
                                 .attacker = attacker,
                                 .techs = techs});
        } else if (inner) {
            inner(ts, st, colony, attacker, techs);
        }
    };
    return out;
}

}  // namespace openmoo2::app
