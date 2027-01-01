// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The computer that decides (door.hpp): it answers what the programs of people at other computers ask, and asks them
// the questions of a turn. Whatever comes from there is checked here: who asks is known from the connection, every
// order is tried on his copy first, and what goes back holds nothing his copy does not hold.
#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "battle_log.hpp"
#include "battle_questions.hpp"
#include "door_check.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "home_star.hpp"
#include "net_luck.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "settings_effects.hpp"
#include "turn_windows.hpp"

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
    state->largest_design = largest_design_of(session);
    const log::Mark mark{"[tried on a copy, nothing is changed] "};
    return sim::apply_command(*state, *play_rules(session), command);
}

// The entries of one empire in a list that all people share, replaced by those of his program.
template <class T>
void replace_own(std::vector<T>& all, sim::PlayerId empire, std::vector<T> own) {
    std::erase_if(all, [empire](const T& entry) { return entry.empire == empire; });
    std::ranges::move(own, std::back_inserter(all));
}

// Whose turn it is. While the person at this computer lets another one answer in a talk (AnswersInTalk), that one sits
// here for a moment and not at his own computer, and the turn is still the viewer's.
std::optional<std::uint16_t> whose_turn(const Session& session) {
    return session.seats && session.seats->answering ? std::optional<std::uint16_t>{session.viewer}
                                                     : human_at_computer(session);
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

// What the window of a question names, whatever else he knows: at one computer everybody reads it (#2292).
save::ToldNow told_by(const BattleQuestion& q, int empires) {
    using Kind = BattleQuestion::Kind;
    save::ToldNow told;
    const auto names = [&](int side) {
        if (side >= 0 && side < empires) {
            told.empires |= 1U << static_cast<unsigned>(side);
        }
    };
    std::ranges::for_each(both_sides(q), names);
    names(q.kind == Kind::speech ? q.attacker : -1);
    if (q.kind == Kind::council) {  // everybody in the chamber
        std::ranges::for_each(q.council.candidate, names);
        std::ranges::for_each(q.council.voters, names, &CouncilTold::Voter::empire);
    }
    if (q.kind == Kind::speech && q.attacker >= 0 && q.attacker < empires) {
        told.speaker = static_cast<std::size_t>(q.attacker);
        told.message = q.message;
    }
    return told;
}

// The number that a button of the colony's window answers with; -1 = it leaves the colony, or refuses.
int answer_of(sim::ColonyPopupButton button, const sim::ColonyChoice& choice) {
    using Button = sim::ColonyPopupButton;
    switch (button) {
        case Button::destroy:
            return 1;
        case Button::bomb:
            return 2;
        case Button::invade:
            return 3;
        case Button::mind_control:
            return choice.mind_control == sim::MindControlRefusal::none ? 4 : -1;
        default:
            return -1;
    }
}

// Whether the answer is one that his window offers: the turn itself takes every number.
BattleAnswer allowed(const BattleQuestion& q, BattleAnswer answer) {
    using Kind = BattleQuestion::Kind;
    if (q.kind == Kind::council) {
        const auto [vote, reaction] = answer;
        return vote >= 0 && vote <= 2 && (reaction == 0 || reaction == 1) ? answer : kNoBattleAnswer;
    }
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
        // A fleet at a colony of its owner: the window sends him to the colony, and the turn has no such
        // target (#2379).
        for (int c = 0; side >= 0 && c < st.num_colonies; ++c) {
            if (st.colonies.i8(c, 0) == side && star_of(c) == q.star) {
                return kNoBattleAnswer;
            }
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
        if (star_of(q.choice.colony) < 0) {
            return kNoBattleAnswer;
        }
        // The buttons come from the function that his window has them from.
        const auto shown = sim::colony_popup_buttons(sim::colony_popup_view(st, q.choice), nullptr);
        for (int k = 0; k < shown.count; ++k) {
            if (answer_of(shown.list.at(static_cast<std::size_t>(k)), q.choice) == answer.first) {
                return {answer.first, -1};
            }
        }
        return kNoBattleAnswer;
    }
    if (q.kind == Kind::monster) {
        return {answer.first >= 0 && answer.first < q.turn->num_stars && answer.first != q.star ? answer.first : -1,
                -1};
    }
    return kNoBattleAnswer;
}

}  // namespace

Expected<std::vector<std::uint8_t>, std::string> copy_to_bytes(const save::SaveFile& copy,
                                                               const std::optional<save::Sidecar>& beside,
                                                               std::optional<DataLanguage> letters) {
    auto save = save::from_original_save(copy, beside, save::kOriginNewGame, "", "copy");
    if (!save) {
        return Unexpected<std::string>{save.error().message};
    }
    save->names_language = letters ? letters : save->names_language;
    save->names_unknown = !save->names_language;  // his program must not take it for its own language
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

// The session forgets who sits elsewhere when another game is loaded or begun (Session::forget_game). What a chair
// remembers is of the game before then: its person counts from 1 again and sits down as for the first time (#2380).
void HostTable::look_for_other_game() {
    if (game_ != session_.own_files) {  // also when nobody sits elsewhere at the moment (NetHost::play_here)
        games_ += game_ ? 1 : 0;
        game_ = session_.own_files;
    }
    for (auto& [empire, chair] : chairs_) {
        const bool person = has_person(empire);
        if (person && session_.far_people.contains(empire)) {
            continue;
        }
        chair = Chair{.ask = std::move(chair.ask)};
        if (person) {
            session_.seats_elsewhere.insert(empire);
            send_elsewhere(session_, empire);
            OPENMOO2_LOG_INFO("app", "another game: empire {} at another computer sits down anew", empire);
        } else {
            bring_back(session_, empire);  // the computer plays it in this game
        }
    }
}

void HostTable::game_made() {
    next_.reset();
    chairs_.clear();
    ++games_;
    game_ = session_.own_files;
}

void HostTable::game_not_made(std::shared_ptr<GameToBe> next) {
    next_ = std::move(next);
    chairs_.clear();
    --games_;  // nobody has heard of it
    game_.reset();
}

void HostTable::forget_choice(sim::PlayerId seat) {
    if (next_) {
        next_->forget(seat);
    }
}

void HostTable::no_seat(sim::PlayerId empire) {
    if (!next_) {
        session_.seats_elsewhere.erase(empire);
    }
}

DataLanguage HostTable::letters() const {
    return names_language(session_);
}

// What the people have chosen for a game that is not made yet.
HostTable::Roster HostTable::roster_to_be() const {
    Roster out{.computers = next_->computers(), .random = next_->settings().random_players};
    for (const sim::PlayerId seat : next_->seats()) {
        Person& person = out.people.emplace_back(Person{.empire = seat, .chosen = false});
        if (const NewGameChoices* const his = next_->choice(seat)) {
            person = {.empire = seat,
                      .name = his->ruler_name,
                      .race = his->custom_name.empty() ? people_name(session_, his->race) : his->custom_name,
                      .race_picture = his->race,
                      .banner = his->banner,
                      .own_race = !his->custom_name.empty()};
        }
    }
    return out;
}

bool HostTable::has_person(int empire) const {
    if (next_) {
        return next_->has(empire);
    }
    if (!session_.save) {
        return true;  // the main menu: nobody knows yet
    }
    return std::ranges::any_of(save::living_seats(*session_.save),
                               [empire](const save::Seat& seat) { return int{seat.empire} == empire; }) ||
           std::ranges::any_of(save::fallen_people(*session_.save),
                               [empire](std::uint16_t person) { return int{person} == empire; });
}

HostTable::Roster HostTable::roster() const {
    if (next_) {
        return roster_to_be();
    }
    if (!game_runs() || !session_.program_is_remake()) {
        return {};
    }
    constexpr std::size_t kRaceByte = 0x25, kBannerByte = 0x26;
    const save::SaveFile& game = *session_.save;
    Roster out;
    for (const save::Seat& seat : save::living_seats(game)) {
        const save::Player& player = game.players[seat.empire];
        out.people.push_back({.empire = seat.empire,
                              .name = player.leader,
                              .race = player.race,
                              .race_picture = player.raw[kRaceByte],
                              .banner = player.raw[kBannerByte],
                              .own_race = player.race != people_name(session_, player.raw[kRaceByte])});
    }
    const auto count = std::min<std::size_t>(game.player_count, game.players.size());
    for (std::size_t e = 0; e < count; ++e) {
        const auto& raw = game.players[e].raw;
        if (raw[save::kSeatControlOffset] != save::kHumanControl && raw[save::kSeatEliminatedOffset] == 0) {
            ++out.computers;
        }
    }
    return out;
}

void HostTable::give_away(sim::PlayerId empire, AskPerson ask) {
    if (next_) {
        chairs_[empire].ask = std::move(ask);
        return;
    }
    look_for_other_game();
    chairs_[empire].ask = std::move(ask);
    session_.seats_elsewhere.insert(empire);
    send_elsewhere(session_, empire);
    OPENMOO2_LOG_INFO("app", "empire {} sits at another computer", empire);
}

void HostTable::take_back(sim::PlayerId empire) {
    if (next_) {
        chairs_.erase(empire);
        return;
    }
    if (const auto chair = chairs_.find(empire);
        chair != chairs_.end() && !session_.turn && whose_turn(session_) == std::uint16_t{empire}) {
        (void)close_question(chair->second, empire, nullptr);
        leave_computer(session_);  // his line broke in the middle of his turn: nobody sits there now
    }
    chairs_.erase(empire);
    bring_back(session_, empire);
    OPENMOO2_LOG_INFO("app", "empire {} sits at this computer again", empire);
}

bool HostTable::far(int empire) const noexcept {
    return empire >= 0 && chairs_.contains(static_cast<sim::PlayerId>(empire)) &&
           session_.far_people.contains(static_cast<std::uint16_t>(empire));
}

Answer HostTable::answer(sim::PlayerId empire, const Request& request) {
    look_for_other_game();
    const auto it = chairs_.find(empire);
    if (it == chairs_.end() || !session_.rules || !game_runs()) {
        return {.number = request.number, .code = Code::not_now};
    }
    Chair& chair = it->second;
    // A program that starts anew counts from 1 again: only sitting down may do that. Whoever was told that it is not
    // his turn asks once more; he does not get the old answer.
    const bool begins = std::holds_alternative<Request::Sit>(request.what) && request.number == 1 &&
                        (chair.last != 1 || chair.last_answer.code != Code::ok);
    if (!begins && request.number == chair.last && chair.last != 0) {
        OPENMOO2_LOG_DEBUG("app", "request {} of empire {} came twice: the same answer again", request.number, empire);
        return chair.last_answer;
    }
    if (!begins && request.number != chair.last + 1) {
        OPENMOO2_LOG_WARN("app", "request {} of empire {} after number {}: not carried out", request.number, empire,
                          chair.last);
        return {.number = request.number, .code = Code::out_of_step};
    }
    const auto asked = chair.told.asked;
    const bool closed = close_question(chair, empire, &request);
    Answer out = dispatch(chair, empire, request);
    if (asked && !closed && out.code != Code::ok) {
        chair.told.asked = asked;  // a refused answer is none
    }
    if (closed && out.code == Code::ok && out.copy.empty() && !std::holds_alternative<Request::Done>(request.what)) {
        send_copy(chair, empire, out);
    }
    out.number = request.number;
    chair.last = request.number;
    chair.last_answer = out;
    return out;
}

std::optional<Answer> HostTable::answer_in_turn(sim::PlayerId empire, const Request& request) {
    Answer out{.number = request.number, .code = Code::not_now};
    const auto it = chairs_.find(empire);
    if (it == chairs_.end()) {
        return out;  // somebody here plays for him
    }
    Chair& chair = it->second;
    const bool again = request.number == chair.last && chair.last != 0;
    if (!std::holds_alternative<Request::Sit>(request.what)) {
        return again ? std::optional{chair.last_answer} : std::nullopt;
    }
    // By an old word he thinks that it is his turn. Held until the turn is over, his map would open before the windows
    // of that turn; so he asks once more when "turn" says so.
    if (!again && request.number != 1 && request.number != chair.last + 1) {
        out.code = Code::out_of_step;
        return out;
    }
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
            out.first_time = !std::exchange(chair.seen, true);
        }
        return out;
    }
    if (whose_turn(session_) != empire || session_.turn) {
        return {.code = Code::not_now};
    }
    if (const auto* o = std::get_if<Request::Done>(&request.what)) {
        return done(chair, empire, o->own);
    }
    // Every other request costs time and most cost memory, so a program that never ends its turn meets a limit.
    const auto* given = std::get_if<Request::Order>(&request.what);
    const auto command = sim::parse_command(given != nullptr ? given->text : std::string{});
    const bool by_screen = command && given_by_screen(*command);
    if (command && std::holds_alternative<sim::LeaveGame>(command->order)) {
        OPENMOO2_LOG_WARN("app", "empire {} asks to leave the game: only this computer decides that", empire);
        return {.code = Code::refused,
                .result = {.refusal = sim::CommandRefusal::unsupported, .message = "only the host decides that"}};
    }
    const bool orders = given != nullptr && !by_screen;
    if (chair.requests >= kMostRequests || (orders && chair.orders >= kMostOrders)) {
        OPENMOO2_LOG_WARN("app", "empire {} has asked {} times in this turn, {} of them orders: no more", empire,
                          chair.requests, chair.orders);
        return {.code = Code::refused,
                .result = {.refusal = sim::CommandRefusal::unsupported, .message = "too many orders in one turn"}};
    }
    ++chair.requests;
    // Each stays in the journal and in the recording, so a long one counts once more for every KiB.
    constexpr std::size_t kKiB = 1024;
    chair.orders += orders ? 1 + static_cast<int>(given->text.size() / kKiB) : 0;
    if (const auto* o = std::get_if<Request::Talk>(&request.what)) {
        return talk(chair, empire, o->other);
    }
    if (const auto* o = std::get_if<Request::Preview>(&request.what)) {
        return order(chair, empire, o->text, true);
    }
    if (const auto* o = std::get_if<Request::Keep>(&request.what)) {
        if (!keep(empire, o->own)) {
            return {.code = Code::not_understood};
        }
        // His program has given the orders of the new turn: never twice (#1722).
        if (const auto news = session_.far_news.find(empire); news != session_.far_news.end()) {
            auto heard = std::make_shared<SeatNews>(*news->second);
            heard->first_look = false;
            news->second = std::move(heard);
        }
        // These lines join the state before them, as a mark of a screen does: whoever goes back to it keeps
        // them (#2376).
        if (!chair.points.empty()) {
            std::prev(chair.points.end())->second = UndoHistory::point_of(session_);
        }
        return {};
    }
    // The others change the game.
    Answer out;
    const auto before = session_.save;
    if (given != nullptr) {
        out = order(chair, empire, given->text, false);
        if (out.code == Code::ok && command && !by_screen && (out.drew || undo_end_of(*command) != UndoEnd::nothing)) {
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
        // A mark of a screen and its own order are nothing to take back: they join the state before them. And as at one
        // computer, only so many states are kept: each holds a whole game.
        if ((by_screen || std::holds_alternative<Request::Mark>(request.what)) && !chair.points.empty()) {
            std::prev(chair.points.end())->second = UndoHistory::point_of(session_);
        } else {
            chair.points[request.number] = UndoHistory::point_of(session_);
        }
        while (chair.points.size() > 2 * kUndoSteps) {
            chair.points.erase(chair.points.begin());
        }
    }
    return out;
}

void HostTable::send_copy(Chair& chair, sim::PlayerId empire, Answer& answer, bool beside) {
    note_designs(chair.told, *session_.save, empire);
    const auto shown = with_settled_terms(session_);
    save::PersonNumbers& numbers = session_.person_numbers[empire];
    auto copy = save::numbered_copy_for(*shown, empire, session_view_options(session_), session_.journal, numbers);
    std::string error;
    if (copy) {
        std::optional<save::Sidecar> sidecar;
        if (beside) {
            // The recording is nothing for his eyes, so it is not put together either.
            auto own = save::copy_sidecar_for(make_sidecar(session_, nullptr, false), *session_.save, empire);
            if (session_.seats && session_.seats->at_computer == empire) {
                own.message_log = session_.log.to_lines(true);
            }
            sidecar = save::with_other_numbers(std::move(own), numbers, *session_.save, false);
        }
        auto bytes = copy_to_bytes(*copy, sidecar, names_written(session_));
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
    const auto here = whose_turn(session_);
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
        // What he had got and not read when the line broke or the game was saved: the game itself says only that he has
        // been told.
        if (const auto kept = session_.far_news.find(empire); kept != session_.far_news.end()) {
            const SeatNews& before = *kept->second;
            if (news->news.items.empty() && !news->news.invaders) {
                news->news = before.news;
            }
            news->first_look = before.first_look;
            news->reports.insert(news->reports.begin(), before.reports.begin(), before.reports.end());
            if (news->new_ships.leaving.empty()) {
                news->new_ships = before.new_ships;
            }
        }
        session_.far_news[empire] = std::make_shared<const SeatNews>(std::move(*news));
        chair.requests = chair.orders = 0;
        chair.told = {};
    } else if (save::reports_done(*session_.save, empire)) {
        session_.far_news.erase(empire);  // he is through with the windows of this turn
    }
    send_copy(chair, empire, out, true);  // also gives numbers to what is new
    if (const auto news = session_.far_news.find(empire); out.code == Code::ok && news != session_.far_news.end()) {
        // His numbers in the news. A colony he does not know is told by the names alone, its place by the star.
        out.news = *news->second;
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
        // Only boxes of numbers and names. A sentence would be in the language of this computer, and it may be about
        // it.
        if (const auto stay =
                std::erase_if(out.news->reports, [](const std::string& report) { return !is_lost_planet_box(report); });
            stay != 0) {
            OPENMOO2_LOG_INFO("app", "{} boxes for empire {} are sentences of this computer and stay here", stay,
                              empire);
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
    if (auto fault = check_what_came(chair.told, chair.copy, *command)) {
        OPENMOO2_LOG_WARN("app", "an order of empire {} brings what this computer does not know: {}", empire,
                          fault->message);
        return refuse(fault->refusal);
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
    // How many wordings a message has is drawn from: the number of this computer's data counts, never a guest's. Which
    // message it is by now stands in his copy, where its terms are settled.
    if (auto* read = std::get_if<sim::ReadReport>(&command->order);
        read != nullptr && read->kind == sim::ReadReport::Kind::message) {
        constexpr std::size_t kMessage = 0x657;
        const bool there = session_.assets && read->number < chair.copy.players.size();
        read->wordings =
            there ? ui::audience_wordings(*session_.assets,
                                          sim::empire_u8(chair.copy.players[read->number].raw, kMessage, empire))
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
        // The sentence and its values stay here. Of an order that his copy could not judge not even the kind is told:
        // it could be another one for a system or technology the other side has and for one that it has not.
        return refuse(only_the_game_knows(*command) ? sim::CommandRefusal::not_possible : result.refusal);
    }
    if (preview) {
        chair.told.asked = std::get<sim::ProposeTreaty>(command->order);
        // The counter-offer and nothing else: whether a plain proposal would be accepted he hears when he makes it.
        sim::CommandResult offer;
        if (result.offer_kind != 0) {
            offer.offer_kind = result.offer_kind;
            offer.offer_bc = result.offer_bc;
            offer.offer_tech = result.offer_tech;
            offer.offer_star = result.offer_star;
            offer.offer_tribute = result.offer_tribute;
            offer.offer_heading = result.offer_heading;
            offer.offer_wording = show_number(*session_.save, empire, chair.last + 1) ^ 0x5555U;
        }
        return {.result = std::move(offer)};
    }
    note_exchange(chair.told, *command, result);
    Answer out{.result = std::move(result), .drew = session_.save->header.rng_seed != luck};
    if (out.drew) {
        take_fresh_luck(session_, "after an order");  // what he has seen of it tells nothing about the next one
    }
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

bool HostTable::close_question(Chair& chair, sim::PlayerId empire, const Request* next) {
    if (!chair.told.asked || session_.turn || whose_turn(session_) != std::uint16_t{empire}) {
        return false;
    }
    // What the screens note by themselves says nothing about the question.
    if (next != nullptr &&
        (std::holds_alternative<Request::Keep>(next->what) || std::holds_alternative<Request::Mark>(next->what))) {
        return false;
    }
    const sim::ProposeTreaty asked = *std::exchange(chair.told.asked, std::nullopt);
    if (const auto* given = next != nullptr ? std::get_if<Request::Order>(&next->what) : nullptr) {
        const auto command = sim::parse_command(given->text);
        const auto* same = command ? std::get_if<sim::ProposeTreaty>(&command->order) : nullptr;
        if (same != nullptr && same->other == asked.other && same->kind == asked.kind &&
            same->pay_kind == asked.pay_kind && same->pay_value == asked.pay_value) {
            return false;  // his answer
        }
    }
    sim::ProposeTreaty no = asked;
    no.accept_counter = false;
    const auto before = session_.save;
    const Answer said = order(chair, empire, sim::to_text({.player = empire, .order = no}), false);
    OPENMOO2_LOG_INFO("app", "empire {} does not answer the counter-offer of empire {}: that is a no ({})", empire,
                      no.other, sim::to_string(said.result.refusal));
    if (session_.save == before) {
        return false;
    }
    // It was told and drawn, so he goes back to here at most.
    chair.points.clear();
    chair.points[chair.last] = UndoHistory::point_of(session_);
    return true;
}

Answer HostTable::talk(Chair& chair, sim::PlayerId empire, std::uint8_t other) {
    constexpr std::size_t kMessage = 0x657;
    if (other >= session_.save->player_count || other == empire) {
        return {.code = Code::not_understood};
    }
    const auto rules = play_rules(session_);
    std::vector<std::uint16_t> request_techs;  // of the exchange it asks him for by itself (#2292)
    const bool asks = sim::empire_u8(session_.save->players[other].raw, kMessage, empire) == kExchangeRequest;
    if (asks) {
        auto state = save::to_turn_state(*session_.save, session_.save_name);
        if (!state) {
            return {.code = Code::not_understood};
        }
        request_techs = sim::empire_request_techs(*state, rules->diplomacy, rules->research, empire, other);
    }
    // Nobody hears what an empire thinks that he has not met: then only what he is asked.
    if (sim::empire_u8(session_.save->players[empire].raw, save::kPlayerContactOffset, other) == 0) {
        return asks ? Answer{.talk = TalkOffer{.request_techs = std::move(request_techs)}}
                    : Answer{.code = Code::not_understood};
    }
    auto view = save::to_audience_view(*session_.save, empire, other, *rules, session_.save_name,
                                       session_view_options(session_));
    if (!view ||
        save::add_system_offers(*view, *session_.save, *rules, session_.save_name, session_view_options(session_))) {
        return {.code = Code::not_understood};
    }
    limit_talk(session_, other, *view);
    chair.told.exchange[other].insert(view->offers.exchange.begin(), view->offers.exchange.end());
    return {.talk = TalkOffer{.talks = view->talks,
                              .dislikes = view->dislikes,
                              .refusal_message = view->refusal_message,
                              .entry_count = view->entry_count,
                              .messages = view->messages,
                              .enabled = view->enabled,
                              .treaty_enabled = view->treaty_enabled,
                              .break_enabled = view->break_enabled,
                              .offers = std::move(view->offers),
                              .request_techs = std::move(request_techs)}};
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

bool HostTable::keep(sim::PlayerId empire, const OwnLines& own) {
    for (const auto* lines : {&own.log, &own.notes, &own.waits, &own.scouts}) {
        if (lines->size() > kMostOwnLines) {
            OPENMOO2_LOG_WARN("app", "{} lines of empire {}, at most {}: not taken", lines->size(), empire,
                              kMostOwnLines);
            return false;
        }
    }
    // His own lines go into the save of the game, with its numbers.
    save::Sidecar beside;
    beside.message_log = own.log;
    beside.map_notes = own.notes;
    beside.build_waits = own.waits;
    beside.scouts = own.scouts;
    beside = save::with_other_numbers(std::move(beside), session_.person_numbers[empire], *session_.save, true);
    std::vector<BuildWait> waits;
    for (const std::string& line : beside.build_waits) {
        // One entry for a colony of his, the last one, as after loading (restore_build_waits).
        const auto wait = parse_build_wait(line);
        if (!wait || wait->empire != empire || session_.save->colonies[wait->colony].owner != empire) {
            continue;
        }
        const auto known = std::ranges::find(waits, wait->colony, &BuildWait::colony);
        if (known != waits.end()) {
            *known = *wait;
        } else {
            waits.push_back(*wait);
        }
    }
    std::vector<Scout> scouts;
    for (const std::string& line : beside.scouts) {
        const auto scout = parse_scout(line);
        if (!scout || scout->empire != empire || session_.save->ships[scout->ship].owner != empire) {
            continue;
        }
        const auto known = std::ranges::find(scouts, scout->ship, &Scout::ship);
        if (known != scouts.end()) {
            *known = *scout;
        } else {
            scouts.push_back(*scout);
        }
    }
    replace_own(session_.build_waits, empire, std::move(waits));
    replace_own(session_.scouts, empire, std::move(scouts));
    MapNotes notes;
    for (const std::string& line : beside.map_notes) {
        (void)notes.add_line(line);  // a mark `@<empire>` is none: they are his
    }
    for (std::uint16_t star = session_.save->star_count; star <= kNoteStarMax; ++star) {
        notes.erase(star);  // no such star
    }
    session_.notes[empire] = std::move(notes);
    std::erase_if(beside.message_log, [](const std::string& line) { return line.starts_with('@'); });
    // How many messages he keeps is his own setting, so only the largest one counts here.
    const auto incoming = MessageLog::from_lines(beside.message_log, kLogLimitMax, nullptr, true);
    // A window can have fallen out of either queue. Only a returned log line retires the host's copy.
    MessageLog kept(kLogLimitMax);
    std::set<std::uint64_t> returned;
    for (TurnEvent e : incoming.events()) {
        if (e.report) {
            returned.insert(e.report);
        }
        e.report = 0;  // the guest cannot assign numbers in the host's log
        kept.add(std::move(e));
    }
    for (const TurnEvent& e : session_.log.events()) {
        if (e.report && !returned.contains(e.report)) {
            kept.add(e);
        }
    }
    session_.log = std::move(kept);
    return true;
}

Answer HostTable::done(Chair& chair, sim::PlayerId empire, const OwnLines& own) {
    if (!keep(empire, own)) {
        return {.code = Code::not_understood};
    }
    Answer out;
    out.all_done = finish_seat(session_);
    leave_computer(session_);
    chair.points.clear();
    session_.far_news.erase(empire);
    return out;
}

// ---- the questions of a turn ----

namespace {

// The question as his window has it, which also says what he may answer: after the bombs it has no button for more of
// them; with 0 left there would be one (#2379).
BattleQuestion as_shown(BattleQuestion q) {
    if (q.kind == BattleQuestion::Kind::choice && q.choice.stage == 2) {
        q.choice.bombs = -1;
    }
    return q;
}

}  // namespace

BattleQuestion all_bombs_fall(const BattleQuestion& q) {
    while (q.bombing.drop && q.bombing.drop() > 0) {
    }
    BattleQuestion after{.kind = BattleQuestion::Kind::choice, .turn = q.turn, .tables = q.tables, .choice = q.choice};
    after.choice.stage = 2;
    after.choice.bombs = 0;
    return after;
}

HostTable::Goes HostTable::goes_to(const BattleQuestion& q) const {
    using Kind = BattleQuestion::Kind;
    const auto one = [this](int empire) {
        if (far(empire)) {
            return Goes{.to = {static_cast<sim::PlayerId>(empire)}, .here = false};
        }
        return Goes{.person = empire >= 0 ? std::optional{static_cast<sim::PlayerId>(empire)} : std::nullopt};
    };
    switch (q.kind) {
        case Kind::target:
        case Kind::monster:
        case Kind::noncombat:
        case Kind::council:
            return one(q.human);
        case Kind::choice:
        case Kind::bombing:
            return one(q.choice.attacker);
        case Kind::speech:
            return one(q.defender);
        case Kind::captured:
            return one(q.attacker);
        case Kind::film:
            return one(q.film.empire);  // the box after it names what this one has gained (#2378)
        case Kind::attacked:
        case Kind::report:
        case Kind::invasion:
        case Kind::bombed:
            break;
    }
    // Windows about two sides: each of them sees it where it sits, and nobody else does.
    const auto sides = both_sides(q);
    const auto seats = session_.save ? save::living_seats(*session_.save) : std::vector<save::Seat>{};
    Goes out;
    for (std::size_t s = 0; s < sides.size(); ++s) {
        if (far(sides[s])) {
            if (s == 0 || sides[0] != sides[s]) {
                out.to.push_back(static_cast<sim::PlayerId>(sides[s]));
            }
        } else if (!out.person && std::ranges::any_of(seats, [side = sides[s]](const save::Seat& seat) {
                       return int{seat.empire} == side;
                   })) {
            out.person = static_cast<sim::PlayerId>(sides[s]);
        }
    }
    out.here = out.to.empty() || out.person.has_value();
    return out;
}

void HostTable::keep_report(const BattleQuestion& q) {
    if (q.kind != BattleQuestion::Kind::report || q.told || !q.tables || !session_.program_is_remake()) {
        return;
    }
    if (!session_.seats) {
        session_.seats = std::make_shared<SeatMemory>();
    }
    log_computed_battle(session_, *q.tables, q.summary);
    if (session_.turn) {
        session_.turn->told = true;
    }
}

Expected<std::pair<int, int>, std::string> HostTable::after_telling(const BattleQuestion& q) const {
    if (q.kind != BattleQuestion::Kind::speech || !session_.assets) {
        return kNoBattleAnswer;
    }
    // How many wordings there are is drawn from: the number of this computer's data counts, never a guest's.
    const auto text = ui::load_diplomacy_message(*session_.assets, q.message);
    if (!text) {
        return Unexpected<std::string>{text.error()};
    }
    return std::pair{int{text->used_slots}, -1};
}

// Not in the main menu, and not behind the screens that end a game.
bool HostTable::game_runs() const {
    return !next_ && session_.save && session_.in_game && !session_.game_end;
}

HostTable::Stand HostTable::stand() {
    if (next_) {
        return {};  // nobody plays yet, and it is not over either
    }
    look_for_other_game();
    Stand out;
    out.over = !game_runs();
    if (out.over) {
        return out;
    }
    out.stardate = static_cast<std::uint32_t>(save::full_stardate(*session_.save));
    const auto seats = save::living_seats(*session_.save);
    for (const save::Seat& seat : seats) {
        if (!seat.done) {
            out.missing.push_back(static_cast<std::uint8_t>(seat.empire));
        }
    }
    for (const std::uint16_t empire : save::fallen_people(*session_.save)) {
        out.fallen.push_back(static_cast<std::uint8_t>(empire));
    }
    if (const auto here = whose_turn(session_)) {
        out.playing = static_cast<std::uint8_t>(*here);
    }
    return out;
}

std::pair<int, int> HostTable::ask(int empire, const BattleQuestion& q) {
    const auto person = static_cast<sim::PlayerId>(empire);
    const auto chair = chairs_.find(person);
    if (chair == chairs_.end() || !chair->second.ask) {
        return kNoBattleAnswer;
    }
    auto question = question_for(person, q);
    if (!question) {
        return kNoBattleAnswer;
    }
    const AskPerson asks = chair->second.ask;  // his seat may be taken back while he thinks
    return answer_in_game(person, q, asks(*question));
}

std::optional<TurnQuestion> HostTable::question_for(sim::PlayerId person, const BattleQuestion& asked) {
    const BattleQuestion q = as_shown(asked);
    const int empire = person;
    // The council names nothing of the game but empires, so it goes with the game as it was before the turn; and the
    // numbers that the questions before have given stay as they are.
    const bool council = q.kind == BattleQuestion::Kind::council;
    const auto game = council ? Expected<std::shared_ptr<const save::SaveFile>, std::string>{session_.save}
                              : battle_snapshot(session_, q, empire);
    if (!game) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, game.error());
        return std::nullopt;
    }
    save::PersonNumbers unused = council ? session_.person_numbers[person] : save::PersonNumbers{};
    save::PersonNumbers& numbers = council ? unused : session_.person_numbers[person];
    const auto copy =
        save::numbered_copy_for(**game, person, session_view_options(session_), session_.journal, numbers, "<copy>",
                                told_by(q, sim::layout_for_slots((*game)->players.size()).slots));
    if (!copy) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, copy.error().message);
        return std::nullopt;
    }
    auto bytes = copy_to_bytes(*copy, std::nullopt, names_written(session_));
    if (!bytes) {
        OPENMOO2_LOG_ERROR("app", "a question for empire {} is not asked: {}", empire, bytes.error());
        return std::nullopt;
    }
    const auto colony = [&](int n) {
        const auto his = n >= 0 ? save::his_colony(numbers, **game, static_cast<std::uint16_t>(n)) : std::nullopt;
        return his ? int{*his} : -1;
    };
    const auto planet = [&](int n) {
        const auto his = n >= 0 ? save::his_planet(numbers, static_cast<std::uint16_t>(n)) : std::nullopt;
        return his ? int{*his} : -1;
    };
    // Only what his window shows, field by field: whatever a question gets later stays here until somebody has thought
    // about it.
    auto sent = std::make_shared<BattleQuestion>();
    using Kind = BattleQuestion::Kind;
    sent->kind = q.kind;
    sent->told = q.told;
    switch (q.kind) {
        case Kind::target:
        case Kind::monster:
            sent->star = q.star;
            sent->human = q.human;
            break;
        case Kind::noncombat:
            sent->human = q.human;
            break;
        case Kind::choice:
        case Kind::bombing:
            sent->choice = q.choice;
            sent->choice.colony = colony(q.choice.colony);
            sent->colony_told = colony_told(*q.tables, q.choice);  // how many buildings, not which
            break;
        case Kind::invasion:
            // Not the technologies: the conqueror hears of them in a question of his own. Nor the state of the luck
            // before the fight: whoever has it knows every later roll of the game.
            sent->colony = colony(q.colony);
            sent->attacker = q.attacker;
            sent->won = q.won;
            sent->replay.attacker = q.replay.attacker;
            sent->replay.defender = q.replay.defender;
            sent->replay.planet = planet(q.replay.planet);
            sent->ground_told = ground_told(session_, q);
            break;
        case Kind::attacked:
            sent->star = q.star;
            sent->colony = colony(q.colony);
            sent->attacker = q.attacker;
            sent->defender = q.defender;
            break;
        case Kind::report:
            sent->star = q.star;
            sent->summary = q.summary;
            sent->colony = sent->summary.colony = colony(q.summary.colony);
            sent->summary.planet = planet(q.summary.planet);
            sent->after_notice = q.after_notice;
            break;
        case Kind::film:
            sent->film = q.film;
            break;
        case Kind::bombed: {
            // What the box lists (bombing_report_lines), not how many hits the fleet had.
            constexpr std::array<std::size_t, 3> kWords{8, 0xA, 0xC};
            constexpr std::size_t kBiological = 5, kKilled = 0x3F, kBuildings = 0xE, kGone = 0x42;
            sent->colony = colony(q.colony);
            sent->attacker = q.attacker;
            sent->record[0] = q.record[0];
            for (const std::size_t at : kWords) {
                sent->record[at] = q.record[at];
                sent->record[at + 1] = q.record[at + 1];
            }
            for (std::size_t at = kBuildings; at < kKilled; ++at) {
                sent->record[at] = q.record[at];
            }
            if (q.record[kBiological] != 0) {
                sent->record[kBiological] = 1;
                sent->record[kKilled] = q.record[kKilled];
                sent->record[kKilled + 1] = q.record[kKilled + 1];
            }
            sent->record[kGone] = q.record[kGone];
            sim::set_bombed_colony(sent->record, sent->colony);
            break;
        }
        case Kind::speech:
            sent->attacker = q.attacker;
            sent->defender = q.defender;
            sent->message = q.message;
            break;
        case Kind::captured:
            sent->colony = colony(q.colony);
            sent->attacker = q.attacker;
            sent->techs = q.techs;
            break;
        case Kind::council:
            sent->human = q.human;
            sent->council = q.council;
            break;
    }
    OPENMOO2_LOG_DEBUG("app", "question {} of the turn goes to empire {}", static_cast<int>(q.kind), empire);
    return TurnQuestion{.question = std::move(sent), .copy = std::move(*bytes)};
}

std::pair<int, int> HostTable::answer_in_game(sim::PlayerId empire, const BattleQuestion& q,
                                              std::pair<int, int> answer) const {
    if (q.kind == BattleQuestion::Kind::target && answer.second >= 0) {  // a colony, by his number
        const auto game = battle_snapshot(session_, q, empire);
        const auto numbers = session_.person_numbers.find(empire);
        const auto colony =
            answer.second <= save::kNoRecord && game && numbers != session_.person_numbers.end()
                ? save::colony_of_game(numbers->second, **game, static_cast<std::uint16_t>(answer.second))
                : std::nullopt;
        answer.second = answer.second > save::kNoRecord ? -1 : int{colony.value_or(save::kNoRecord)};
    }
    return allowed(as_shown(q), answer);
}

sim::TurnHooks HostTable::hooks(const sim::TurnHooks& here) {
    using Kind = BattleQuestion::Kind;
    look_for_other_game();
    if (chairs_.empty()) {
        return here;
    }
    sim::TurnHooks out = here;
    // Windows that only tell something go to whoever they are for. True: they open here, too.
    const auto tell = [this, window = bool(here.battle_summary)](const BattleQuestion& q) {
        const Goes goes = goes_to(q);
        for (const sim::PlayerId empire : goes.to) {
            (void)ask(empire, q);
        }
        if (!goes.here || (!window && !goes.to.empty())) {
            keep_report(q);
        }
        return goes.here;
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
            return ask(choice.attacker,
                       all_bombs_fall(
                           {.kind = Kind::bombing, .turn = &ts, .tables = &st, .choice = choice, .bombing = bombing}))
                .first;
        };
    }
    out.monster_demand = [this, inner = here.monster_demand](sim::TurnState& ts, sim::EconomyState& st, int star,
                                                             int human) {
        return far(human)
                   ? ask(human, {.kind = Kind::monster, .turn = &ts, .tables = &st, .star = star, .human = human}).first
               : inner ? inner(ts, st, star, human)
                       : -1;
    };
    // The notice of the attack came before: the title of the report has another colour then (#272, #2381).
    const auto noticed = std::make_shared<bool>(false);
    out.battle_begins = [noticed, inner = here.battle_begins](const sim::TurnState& ts, const sim::BattleFight& f) {
        *noticed = false;
        if (inner) {
            inner(ts, f);
        }
    };
    out.battle_attacked = [tell, noticed, inner = here.battle_attacked](sim::TurnState& ts, sim::EconomyState& st,
                                                                        int attacker, int defender, int colony,
                                                                        int star) {
        *noticed = true;
        if (tell({.kind = Kind::attacked,
                  .turn = &ts,
                  .tables = &st,
                  .star = star,
                  .colony = colony,
                  .attacker = attacker,
                  .defender = defender}) &&
            inner) {
            inner(ts, st, attacker, defender, colony, star);
        }
    };
    out.battle_speech = [this, tell, inner = here.battle_speech](sim::TurnState& ts, sim::EconomyState& st,
                                                                 int attacker, int defender, int message) {
        if (!far(defender)) {
            return inner ? inner(ts, st, attacker, defender, message) : 0;
        }
        const BattleQuestion q{.kind = Kind::speech,
                               .turn = &ts,
                               .tables = &st,
                               .attacker = attacker,
                               .defender = defender,
                               .message = message};
        (void)tell(q);
        const auto then = after_telling(q);
        return then ? std::max(0, then->first) : 0;
    };
    out.noncombat_lost = [this, inner = here.noncombat_lost](sim::TurnState& ts, sim::EconomyState& st, int defender) {
        if (far(defender)) {
            (void)ask(defender, {.kind = Kind::noncombat, .turn = &ts, .tables = &st, .human = defender});
        } else if (inner) {
            inner(ts, st, defender);
        }
    };
    out.battle_summary = [tell, noticed, inner = here.battle_summary](sim::TurnState& ts, sim::EconomyState& st,
                                                                      const sim::CombatSummary& summary) {
        if (tell({.kind = Kind::report,
                  .turn = &ts,
                  .tables = &st,
                  .star = summary.star,
                  .colony = summary.colony,
                  .summary = summary,
                  .after_notice = std::exchange(*noticed, false)}) &&
            inner) {
            inner(ts, st, summary);
        }
    };
    out.battle_film = [tell, inner = here.battle_film](sim::TurnState& ts, sim::EconomyState& st,
                                                       const sim::BattleFilm& film) {
        if (tell({.kind = Kind::film, .turn = &ts, .tables = &st, .film = film}) && inner) {
            inner(ts, st, film);
        }
    };
    out.colony_bombed = [tell, inner = here.colony_bombed](sim::TurnState& ts, sim::EconomyState& st, int colony,
                                                           int attacker, const sim::BombRecord& record) {
        if (tell({.kind = Kind::bombed,
                  .turn = &ts,
                  .tables = &st,
                  .colony = colony,
                  .attacker = attacker,
                  .record = record}) &&
            inner) {
            inner(ts, st, colony, attacker, record);
        }
    };
    out.invasion_shown = [tell, inner = here.invasion_shown](sim::TurnState& ts, sim::EconomyState& st, int colony,
                                                             int attacker, bool won,
                                                             const sim::InvasionResult& replay) {
        if (tell({.kind = Kind::invasion,
                  .turn = &ts,
                  .tables = &st,
                  .colony = colony,
                  .attacker = attacker,
                  .won = won,
                  .replay = replay}) &&
            inner) {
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
    // The council meets when one person is left, who may sit at another computer (#2388).
    const auto far_seat = [this](const save::Seat& seat) { return far(seat.empire); };
    if (here.council_vote || (session_.save && std::ranges::any_of(save::living_seats(*session_.save), far_seat))) {
        out.council_vote = [this, inner = here.council_vote](const sim::CouncilState& meeting,
                                                             const sim::CouncilRules& rules) {
            constexpr int kEliminated = 0x24;
            const int person = meeting.current;
            if (!far(person)) {
                return inner ? inner(meeting, rules) : sim::kCouncilNobody;
            }
            if (meeting.players.u8(person, kEliminated) != 0) {
                return sim::kCouncilNobody;  // his last colony fell in this turn: he has no vote
            }
            const auto [vote, answer] =
                ask(person, {.kind = Kind::council, .human = person, .council = council_told(meeting, rules)});
            return vote < 0 ? sim::kCouncilNobody : sim::CouncilPlan{.vote = vote, .answer = answer};
        };
    }
    return out;
}

}  // namespace openmoo2::app
