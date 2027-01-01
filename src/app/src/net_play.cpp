// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two ends of a network game (net_play.hpp).
#include "openmoo2/app/net_play.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <utility>
#include <variant>

#include "battle_questions.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::app {
namespace {

using net::Ended;
using net::Millis;

bool same_program(const Hello& a, const Hello& b) {
    return a.form == b.form && a.version == b.version && a.build == b.build;
}

ListDifference other_program(const Hello& host, const Hello& guest) {
    return program_difference(program_words(host.version, host.build), program_words(guest.version, guest.build));
}

// Why a question cannot be shown to the person here, "" = it can: its copy has to be readable, and what it names has to
// be in the copy. The number behind the last star is the invaders' home.
std::string unfit(const TurnQuestion& asked) {
    const auto copy = copy_from_bytes(asked.copy);
    if (!copy) {
        return "a question without a copy that can be read: " + log::untrusted(copy.error());
    }
    const save::SaveFile& game = copy->game;
    const BattleQuestion& q = *asked.question;
    const auto within = [](int number, std::size_t count) {
        return number < 0 || static_cast<std::size_t>(number) < count;
    };
    const bool good = within(q.star, std::size_t{game.star_count} + 1) &&
                      within(q.summary.star, std::size_t{game.star_count} + 1) &&
                      within(q.colony, game.colonies.size()) && within(q.summary.colony, game.colonies.size()) &&
                      within(q.choice.colony, game.colonies.size()) && within(q.replay.planet, game.planets.size()) &&
                      within(q.summary.planet, game.planets.size()) && within(q.human, game.player_count) &&
                      within(q.film.empire, game.player_count) &&
                      std::ranges::all_of(q.council.candidate, [&](int e) { return within(e, game.player_count); }) &&
                      std::ranges::all_of(q.council.voters,
                                          [&](const auto& voter) { return within(voter.empire, game.player_count); });
    return good ? std::string{} : "a question about something its copy does not have";
}

// The same question again has the same mark: number, fields and copy.
Sha256Digest mark_of(const NetQuestion& question) {
    CopyMemory none;
    const auto bytes = write_question(question, none);
    Sha256 sha;
    if (bytes) {
        sha.update(*bytes);
    }
    return sha.finish();
}

std::optional<std::size_t> room_for(std::uint8_t kind, std::initializer_list<NetKind> allowed) {
    const auto wanted = static_cast<NetKind>(kind);
    return std::ranges::find(allowed, wanted) != allowed.end() ? std::optional{largest_message(wanted)} : std::nullopt;
}

}  // namespace

bool is_final(Ended why) noexcept {
    return why == Ended::other_version || why == Ended::other_parts || why == Ended::no_seat ||
           why == Ended::other_game || why == Ended::replaced || why == Ended::wrong_code;
}

// ---- the computer that decides ----

struct NetHost::Line {
    enum class Stage : std::uint8_t { hello, list, seat, playing };
    Stage stage = Stage::hello;
    std::unique_ptr<net::Channel> channel{};
    Millis since = 0;
    int door = 0;                           // the seat it has proved (Seat::door)
    std::optional<sim::PlayerId> empire{};  // once he sits there
    Hello hello{};
    std::vector<ListDifference> differences{};
    CopyMemory copies{};
    std::uint32_t last_sent = 0;     // the number of the window or question sent last
    std::optional<TurnWord> told{};  // where the game stands, as he has heard it last over this line
    std::uint32_t seat_word = 0;     // the number of the message that gave him the seat, 0 = none yet
    std::optional<Request> held{};   // it waits for its answer; his program asks one after the other
    Millis second = 0;               // the second that is counted, and the requests answered in it
    int in_second = 0;
    std::optional<ChoiceWord> choice{};  // it waits until it is looked at; a newer one takes its place
    std::uint32_t chosen = 0;            // the number of the last one that was, and what came of it
    GameToBe::Verdict verdict = GameToBe::Verdict::taken;
    std::optional<RoomWord> room_told{};  // as he has heard it last over this line

    // What may come now: nothing large before the lists are compared, no request without a seat.
    [[nodiscard]] std::optional<std::size_t> room(std::uint8_t kind) const {
        switch (stage) {
            case Stage::hello:
                return room_for(kind, {NetKind::hello});
            case Stage::list:
                return room_for(kind, {NetKind::list});
            case Stage::seat:
                return room_for(kind, {NetKind::seat});
            case Stage::playing:
                break;
        }
        return room_for(kind, {NetKind::request, NetKind::own_lines, NetKind::reply, NetKind::choice});
    }
    // Whether this second has room for something he has asked for.
    [[nodiscard]] bool may_ask(Millis now) {
        if (now - second >= 1000) {
            second = now;
            in_second = 0;
        }
        return in_second < kMostRequestsPerSecond;
    }
};

struct NetHost::Open {
    sim::PlayerId empire = 0;
    NetQuestion question{};
    Millis since = 0, until = 0;
    std::optional<Millis> gone{};  // since when he has no line
    bool council = false;
    std::optional<std::pair<int, int>> reply{};
    BattleQuestion of{};  // as the turn has it (takes)
};

NetHost::NetHost(HostTable& table, GameList list, NetWait wait, std::function<Millis()> clock, const Luck& start,
                 NetPatience patience)
    : table_(table),
      list_(std::move(list)),
      wait_(std::move(wait)),
      clock_(std::move(clock)),
      patience_(patience),
      words_(
          door_, [this] { return now_; },
          [this](const net::Connection& line) { return ways_.address ? ways_.address(line) : net::Origin{}; },
          [this](net::Connection& line) {
              if (ways_.grow) {
                  ways_.grow(line);
              }
          }),
      games_(table.games()) {
    // Questions count from another number at every start of the program: a guest whose program stayed open would take
    // a question for the one he has answered to the program before, and say the same again unasked (#2377).
    for (std::size_t n = 0; n < 4; ++n) {
        questions_ = questions_ << 8U | start[n];
    }
    questions_ &= 0x7FFFFFFFU;  // room to count
    // So do the games: what a guest has not read yet of the program before is of another state of the game.
    for (std::size_t n = 4; n < 8; ++n) {
        first_game_ = first_game_ << 8U | start[n];
    }
}

NetHost::~NetHost() {
    close();
}

// The seat waits for whoever has the secret, or for somebody new with the code it gets now.
void NetHost::offer(Seat& seat, const SeatKey& kept) {
    words_.take_back(seat.door);
    seat.door = ++doors_;
    seat.confirmed = words_.keep(seat.door, kept);
    if (!seat.confirmed && words_.offer(seat.door).empty()) {
        OPENMOO2_LOG_ERROR("app", "a seat has no code: libsodium does not start");
    }
}

bool NetHost::has_person(const Seat& seat) const {
    return words_.offer_of(seat.door) == net::WordHost::Offer::used;
}

std::optional<std::string> NetHost::code(sim::PlayerId empire) const {
    const auto it = seats_.find(empire);
    return it != seats_.end() ? words_.word(it->second.door) : std::nullopt;
}

void NetHost::give_away(sim::PlayerId empire, const SeatKey& kept) {
    Seat& seat = seats_[empire];
    seat = {.door = seat.door};
    offer(seat, kept);
    give_to_line(empire);
}

bool NetHost::offer_anew(sim::PlayerId empire) {
    const auto it = seats_.find(empire);
    if (it == seats_.end() || (line_of(empire) != nullptr && it->second.confirmed)) {
        return false;
    }
    Seat& seat = it->second;
    OPENMOO2_LOG_INFO("app", "the seat of empire {} is offered anew: the old code and secret do not count any more",
                      empire);
    for (const auto& line : lines_) {
        if (line->door == seat.door) {
            line->channel->end(Ended::no_seat);  // somebody on the way to it
        }
    }
    const bool nobody_yet = !has_person(seat);
    // Somebody here goes on playing the empire, and the computer as well: that is no matter of the guest.
    seat = {.door = seat.door, .stand_in = seat.stand_in, .person = seat.person};
    offer(seat);
    if (!nobody_yet) {
        table_.forget_choice(empire);
    }
    return true;
}

std::map<sim::PlayerId, SeatKey> NetHost::secrets() const {
    std::map<sim::PlayerId, SeatKey> out;
    for (const auto& [empire, seat] : seats_) {
        if (const auto secret = has_person(seat) ? words_.secret(seat.door) : std::nullopt) {
            out[empire] = *secret;
        }
    }
    return out;
}

void NetHost::chairs_again() {
    for (const auto& [empire, seat] : seats_) {
        if (!seat.stand_in && table_.has_person(empire) && !table_.far(empire)) {
            give_to_line(empire);
        }
    }
}

// The table asks this host for him from now on.
void NetHost::give_to_line(sim::PlayerId empire) {
    // The table may live longer than this host.
    table_.give_away(empire, [host = std::weak_ptr<NetHost*>(self_), empire](const TurnQuestion& question) {
        const auto alive = host.lock();
        return alive ? (*alive)->ask(empire, question) : kNoBattleAnswer;
    });
}

void NetHost::take_back(sim::PlayerId empire, Ended why) {
    if (const auto it = seats_.find(empire); it != seats_.end()) {
        for (const auto& line : lines_) {
            if (line->door == it->second.door) {
                line->channel->end(why);  // one that has ended keeps its reason
            }
        }
        words_.take_back(it->second.door);
        seats_.erase(it);
    }
    windows_.erase(empire);
    in_turn_.erase(empire);
    if (open_ && open_->empire == empire) {
        open_.reset();  // the turn puts the question anew, here
    }
    table_.take_back(empire);
    table_.no_seat(empire);
    table_.forget_choice(empire);
}

bool NetHost::play_here(sim::PlayerId empire, bool free) {
    const auto it = seats_.find(empire);
    if (it == seats_.end() || (!has_person(it->second) && !free) || line_of(empire) != nullptr || !it->second.person) {
        return false;
    }
    if (it->second.stand_in) {
        return true;
    }
    OPENMOO2_LOG_INFO("app", "empire {} is gone: somebody here plays for them", empire);
    it->second.stand_in = true;
    in_turn_.erase(empire);
    if (open_ && open_->empire == empire) {
        open_.reset();  // the turn puts the question anew, here
    }
    table_.take_back(empire);  // his numbers, notes and log stay with the game
    if (running_) {
        note_stand_in(it->second, word_.stardate);
    }
    return true;
}

void NetHost::note_stand_in(Seat& seat, std::uint32_t stardate) {
    if (seat.played.empty() || seat.played.back() != stardate) {
        seat.played.push_back(stardate);
    }
    if (seat.played.size() > kMostPlayedTurns) {
        seat.played.erase(seat.played.begin());
    }
}

void NetHost::gather(bool on, bool only_here) {
    gathers_ = on;
    look_anew(only_here);
}

void NetHost::renumber(const std::map<sim::PlayerId, sim::PlayerId>& to) {
    std::map<sim::PlayerId, Seat> seats;
    for (auto& [number, seat] : seats_) {
        seats[to.at(number)] = std::move(seat);
    }
    seats_ = std::move(seats);
    for (const auto& line : lines_) {
        if (const auto now = line->empire ? to.find(*line->empire) : to.end(); now != to.end()) {
            line->empire = now->second;
        } else {
            line->empire.reset();  // it has ended, and its seat is gone
        }
    }
    in_turn_.clear();
    rooms_.clear();
    for (const auto& [empire, seat] : seats_) {
        give_to_line(empire);
    }
}

void NetHost::tell_empires() {
    tell_stand(now_, true);
    for (const auto& line : lines_) {
        if (line->stage == Line::Stage::playing && line->empire && line->channel->ended() == Ended::no &&
            !line->channel->finishing()) {
            send_seat(*line, now_);
        }
    }
}

NetHost::Line* NetHost::line_of(sim::PlayerId empire) const {
    for (const auto& line : lines_) {
        if (line->empire == empire && line->channel->ended() == Ended::no && !line->channel->finishing()) {
            return line.get();
        }
    }
    return nullptr;
}

bool NetHost::comes(const Seat& seat) const {
    return std::ranges::any_of(lines_, [&seat](const auto& line) {
        return line->door == seat.door && line->channel->ended() == Ended::no && !line->channel->finishing();
    });
}

std::map<sim::PlayerId, NetHost::Guest> NetHost::guests() const {
    std::map<sim::PlayerId, Guest> out;
    for (const auto& [empire, seat] : seats_) {
        out[empire] = {.here = line_of(empire) != nullptr, .stand_in = seat.stand_in, .ended = seat.ended};
    }
    return out;
}

void NetHost::send(Line& line, NetKind kind, NetBytes bytes, Millis now) {
    if (!bytes) {
        // Nobody else can say what this program could not write: the guest would wait for ever.
        OPENMOO2_LOG_ERROR("app", "a message of kind {} cannot be sent: {}", static_cast<int>(kind), bytes.error());
        line.channel->end(Ended::too_much, bytes.error());
        return;
    }
    line.channel->send(static_cast<std::uint8_t>(kind), std::move(*bytes), now);
}

void NetHost::arrived(std::unique_ptr<net::Connection> connection, Millis now) {
    now_ = std::max(now_, now);
    auto line = std::make_unique<Line>();
    line->door = net::WordHost::seat_of(*connection).value_or(0);  // 0 is no seat
    line->since = line->second = now_;
    line->channel = std::make_unique<net::Channel>(
        std::move(connection), [self = line.get()](std::uint8_t kind) { return self->room(kind); }, now_);
    if (closed_) {
        line->channel->end(Ended::left);  // he hears at once that there is no game any more
        return;
    }
    // For each seat one line is on its way at most, and the newest one counts. So nobody with a seat can keep the
    // others out, and there are never more lines than seats, and as many again.
    for (const auto& other : lines_) {
        if (other->door == line->door && other->stage != Line::Stage::playing) {
            other->channel->end(Ended::replaced);
        }
    }
    send(*line, NetKind::hello, write_hello(own_hello(list_)), now_);
    lines_.push_back(std::move(line));
}

void NetHost::pump(Millis now) {
    // Not the time this computer has slept.
    constexpr Millis kLongestRound = 1000;
    const Millis passed = std::clamp<Millis>(now - now_, 0, kLongestRound);
    if (here_.open && std::ranges::any_of(seats_, [&](const auto& seat) { return line_of(seat.first) != nullptr; })) {
        here_.window += passed;
        here_.turn += here_.council ? 0 : passed;
    }
    now_ = std::max(now_, now);
    while (auto line = words_.accept()) {
        arrived(std::move(line), now_);
    }
    if (games_ != table_.games()) {
        look_anew();  // another game is named before anybody sits down in it
    }
    for (std::size_t n = 0; n < lines_.size(); ++n) {
        look_after(*lines_[n], now_);
    }
    forget_ended();
    tell_stand(now_);
    for (const auto& line : lines_) {
        send_waiting(*line, now_);
        tell(*line, now_);
    }
    if (gathers_ && !lines_.empty()) {
        const NetRoom room = waiting_room();
        for (const auto& line : lines_) {
            tell_room(*line, room, now_);
        }
    }
}

bool NetHost::all_said() const {
    return std::ranges::all_of(
        lines_, [](const auto& line) { return line->channel->ended() != Ended::no || line->channel->all_arrived(); });
}

void NetHost::look_anew(bool only_here) {
    if (!running_) {
        tell_stand(now_, only_here);
    }
}

void NetHost::remember_refusal(Refused refusal) {
    constexpr std::size_t kMostKept = 16;
    refusal.at = now_;
    refused_.push_back(std::move(refusal));
    if (refused_.size() > kMostKept) {
        refused_.erase(refused_.begin());
    }
}

// Lines that have ended go; what is known of their end stays with the seat or the list of those who got none.
void NetHost::forget_ended() {
    for (const auto& line : lines_) {  // all of them stay in place meanwhile: line_of() looks through them
        const Ended why = line->channel->ended();
        if (why == Ended::no) {
            continue;
        }
        OPENMOO2_LOG_INFO("app", "the line of {} has ended: {}{}{}",
                          line->empire ? std::format("empire {}", *line->empire) : std::string{"somebody at the door"},
                          net::to_string(why), line->channel->told() ? ", said by the other side" : "",
                          line->channel->detail().empty() ? "" : ", " + line->channel->detail());
        note_seat(*line);
        // Also when he never sat down, such as with other mods: the seat is his since he has proved its code.
        const auto seat = std::ranges::find_if(seats_, [&line](const auto& s) { return s.second.door == line->door; });
        if (seat != seats_.end() && !line_of(seat->first)) {
            seat->second.ended = why;
            if (!seat->second.gone_since) {
                seat->second.gone_since = now_;
            }
        }
        if (!line->empire) {
            remember_refusal({.why = why, .hello = line->hello, .differences = std::move(line->differences)});
        }
    }
    std::erase_if(lines_, [](const std::unique_ptr<Line>& line) { return line->channel->ended() != Ended::no; });
}

void NetHost::look_after(Line& line, Millis now) {
    for (int n = 0; n < kMostMessagesAtOnce; ++n) {
        const auto message = line.channel->poll(now);
        if (!message) {
            break;
        }
        take(line, *message, now);
    }
    note_seat(line);
    if (line.stage == Line::Stage::hello && now - line.since >= patience_.hello) {
        line.channel->end(Ended::silent, "no first word within the time");
    } else if (now - line.since >= patience_.join && !has_seat(line)) {
        line.channel->end(Ended::silent, "no seat within the time");
    }
    look_at_choice(line, now);
    answer_held(line, now);
}

// Whether this line has come to its end at the door: somebody sits there, and has shown that the seat has arrived.
bool NetHost::has_seat(const Line& line) const {
    const auto seat = line.empire ? seats_.find(*line.empire) : seats_.end();
    return line.stage == Line::Stage::playing && seat != seats_.end() && seat->second.door == line.door &&
           seat->second.confirmed;
}

// He sits there as soon as the word about it has arrived, also when he has not asked for anything yet, and when his
// line has ended in the same moment.
void NetHost::note_seat(const Line& line) {
    if (const auto seat = line.empire ? seats_.find(*line.empire) : seats_.end();
        seat != seats_.end() && seat->second.door == line.door && line.seat_word != 0 &&
        line.channel->arrived(line.seat_word)) {
        seat->second.confirmed = true;
    }
}

// Whether the seat of this line has room for so many bytes more, and takes them off.
bool NetHost::may_say(const Line& line, std::size_t bytes, Millis now) {
    const auto it = std::ranges::find_if(seats_, [&line](const auto& s) { return s.second.door == line.door; });
    if (it == seats_.end()) {
        return true;  // the line ends by itself
    }
    Seat& seat = it->second;
    const Millis passed = std::min<Millis>(now - seat.may_say_at, kMostSaid * 1000 / kSaidPerSecond);
    seat.may_say = std::min(kMostSaid, seat.may_say + passed * kSaidPerSecond / 1000);
    seat.may_say_at = now;
    seat.may_say -= static_cast<std::int64_t>(bytes);
    return seat.may_say >= 0;
}

void NetHost::take(Line& line, const net::Message& message, Millis now) {
    if (!may_say(line, message.bytes.size(), now)) {
        return line.channel->end(Ended::too_much, "more than one person can say");
    }
    // What cannot be read ends this line and nothing else.
    const auto broken = [&line](const std::string& why) { line.channel->end(Ended::broken_message, why); };
    switch (static_cast<NetKind>(message.kind)) {
        case NetKind::hello: {
            auto hello = read_hello(message.bytes);
            if (!hello) {
                return broken(hello.error());
            }
            line.hello = std::move(*hello);
            if (!same_program(line.hello, own_hello(list_))) {
                line.differences = {other_program(own_hello(list_), line.hello)};
                line.channel->finish(Ended::other_version, now);
                return;
            }
            line.stage = Line::Stage::list;
            return send(line, NetKind::list, write_list(list_), now);
        }
        case NetKind::list: {
            const auto list = read_list(message.bytes);
            if (!list) {
                return broken(list.error());
            }
            line.differences = compare_lists(list_, *list);
            if (!can_play_together(line.differences)) {
                line.channel->finish(Ended::other_parts, now);
                return;
            }
            line.stage = Line::Stage::seat;
            return;
        }
        case NetKind::seat: {
            const auto word = read_seat(message.bytes);
            if (!word || word->empire) {
                return broken(word ? "a guest does not say which empire he plays" : word.error());
            }
            return take_seat(line, now);
        }
        case NetKind::request:
        case NetKind::own_lines: {
            auto request = read_request(message.bytes, static_cast<NetKind>(message.kind));
            if (!request) {
                return broken(request.error());
            }
            line.held = std::move(*request);  // one he has asked before has no meaning any more
            break;
        }
        case NetKind::reply: {
            const auto reply = read_reply(message.bytes);
            if (!reply) {
                return broken(reply.error());
            }
            // Any other number: the turn has gone on, or this computer was started anew meanwhile.
            if (open_ && open_->empire == line.empire && open_->question.number == reply->number && !open_->reply) {
                open_->reply = reply->answer;
            }
            break;
        }
        case NetKind::choice: {
            auto choice = read_choice(message.bytes);
            if (!choice) {
                return broken(choice.error());
            }
            line.choice = std::move(*choice);
            break;
        }
        default:
            return broken("a message only the host sends");
    }
    if (const auto seat = line.empire ? seats_.find(*line.empire) : seats_.end();
        seat != seats_.end() && seat->second.door == line.door) {
        seat->second.confirmed = true;
    }
}

// The seat is the one that the line has proved, never another one that is free.
void NetHost::take_seat(Line& line, Millis now) {
    const auto it = std::ranges::find_if(seats_, [&](const auto& entry) {
        const auto& [empire, seat] = entry;
        return seat.door == line.door && seat.person &&
               (seat.confirmed || std::ranges::find(word_.fallen, empire) == word_.fallen.end());
    });
    if (it == seats_.end()) {
        line.channel->finish(Ended::no_seat, now);
        return;
    }
    auto& [empire, seat] = *it;
    const bool is_new = !seat.confirmed;
    if (Line* old = line_of(empire)) {
        old->channel->end(Ended::replaced);  // his program has noticed the cut before this one did
    }
    if (is_new) {
        seat.played.clear();  // of nobody, or of whoever had the seat before
    }
    seat.ended = Ended::no;
    seat.gone_since.reset();
    seat.other_data = !line.differences.empty();  // only different data let him in
    line.empire = empire;
    line.stage = Line::Stage::playing;
    in_turn_[empire].silent = false;  // he is back
    OPENMOO2_LOG_INFO("app", "a guest sits down as empire {}{}", empire, is_new ? "" : " again");
    send_seat(line, now);
}

// Which empire they play, as long as the game is not made only that they have a seat; and where the game stands.
void NetHost::send_seat(Line& line, Millis now) {
    const Seat& seat = seats_.at(*line.empire);
    line.told = word_for(*line.empire);
    send(line, NetKind::seat,
         write_seat(
             {.empire = table_.next_game() ? std::nullopt : line.empire, .played = seat.played, .turn = line.told}),
         now);
    line.seat_word = line.channel->last_sent();
}

// His choice of race, name and banner, as long as the game is not made; afterwards it came too late, and "seat" has
// told him which empire he plays. What came of it goes out with the room.
void NetHost::look_at_choice(Line& line, Millis now) {
    if (!line.choice || !line.empire || line.channel->ended() != Ended::no || line.channel->finishing()) {
        return;
    }
    if (!table_.next_game()) {
        line.choice.reset();
        return;
    }
    if (!line.may_ask(now)) {
        return;
    }
    constexpr int kCostOfChoice = 10;  // everybody in the room hears of it
    line.in_second += kCostOfChoice;
    const ChoiceWord word = std::move(*line.choice);
    line.choice.reset();
    NewGameChoices choice = word.chosen;
    choice.ruler_name = render::turned_name(choice.ruler_name, word.letters, table_.letters());
    choice.custom_name = render::turned_name(choice.custom_name, word.letters, table_.letters());
    line.verdict = table_.next_game()->choose(*line.empire, choice);
    line.chosen = word.number;
}

// The room as this guest may see it: names, races and banners of all, never anybody's picks.
RoomWord NetHost::room_for_guest(const Line& line, const NetRoom& room) const {
    RoomWord out{.you = static_cast<std::uint8_t>(*line.empire),
                 // Of a game that is made nobody knows any more whether the number was to stay a secret (#705).
                 .computers = static_cast<std::uint8_t>(room.to_be && !room.random ? room.computers : 0),
                 .letters = table_.letters(),
                 .heard = line.chosen,
                 .verdict = line.verdict};
    if (const auto& next = table_.next_game()) {
        out.game = RoomWord::Game{.settings = next->settings(), .race_changes = next->measure().race_changes};
    }
    using Who = NetRoom::Who;
    for (const NetRoom::Seat& seat : room.seats) {
        const auto who = seat.who == Who::free      ? RoomWord::Who::free
                         : seat.who == Who::joining ? RoomWord::Who::joining
                         : seat.who == Who::here    ? RoomWord::Who::here
                         : seat.who == Who::gone    ? RoomWord::Who::gone
                                                    : RoomWord::Who::host;
        auto& his =
            out.seats.emplace_back(RoomWord::Seat{.number = static_cast<std::uint8_t>(seat.person.empire), .who = who});
        if (seat.person.chosen) {
            his.chosen = true;
            his.name = seat.person.name;
            his.race = seat.person.own_race ? seat.person.race : std::string{};
            // Raw bytes of the save, when the game is made: a wrong one must not keep the guests out.
            his.race_picture = std::min<std::uint8_t>(seat.person.race_picture, sim::kRaceCount - 1);
            his.banner = std::min<std::uint8_t>(seat.person.banner, sim::kMostEmpires - 1);
        }
    }
    return out;
}

void NetHost::tell_room(Line& line, const NetRoom& room, Millis now) {
    if (line.stage != Line::Stage::playing || !line.empire || line.channel->ended() != Ended::no ||
        line.channel->finishing() || !line.channel->all_arrived()) {
        return;  // one at a time: behind a line that is slow only the newest room waits
    }
    RoomWord word = room_for_guest(line, room);
    if (line.room_told != word) {
        send(line, NetKind::room, write_room(word), now);
        line.room_told = std::move(word);
    }
}

// The answer to what he has asked, unless a turn waits for somebody's answer or he asks too often.
void NetHost::answer_held(Line& line, Millis now) {
    if (!line.held || !line.empire || line.channel->ended() != Ended::no || line.channel->finishing()) {
        return;
    }
    // The turn runs, for him until he has its last window: only what needs no look into the game is answered.
    std::optional<Answer> in_turn;
    if (gathers_ || running_ || open_ || is_behind(*line.empire)) {
        in_turn = table_.answer_in_turn(*line.empire, *line.held);
        if (!in_turn) {
            return;
        }
    } else if (const auto* sit = std::get_if<Request::Sit>(&line.held->what); sit != nullptr && !means_now(*sit)) {
        in_turn = table_.answer_in_turn(*line.empire, *line.held);  // the turn he means is over
    }
    if (!line.may_ask(now)) {
        return;  // it waits for the next second
    }
    // What a request costs this computer, measured against an order. An honest program sends its lines twice in a turn.
    constexpr int kCostOfLines = 25, kCostOfSitting = 10;
    line.in_second += kind_of(*line.held) == NetKind::own_lines               ? kCostOfLines
                      : std::holds_alternative<Request::Sit>(line.held->what) ? kCostOfSitting
                                                                              : 1;
    const Request request = std::move(*line.held);
    line.held.reset();
    if (in_turn) {
        return send(line, NetKind::answer, write_answer(*in_turn, line.copies), now);
    }
    in_turn_.clear();  // somebody plays, so no turn runs
    const Answer answer = table_.answer(*line.empire, request);
    if (Seat& seat = seats_[*line.empire]; !seat.stand_in && answer.code == Answer::Code::ok) {
        seat.played.clear();  // he sits at the game again, and has heard of them
    }
    send(line, NetKind::answer, write_answer(answer, line.copies), now);
}

bool NetHost::means_now(const Request::Sit& sit) {
    const HostTable::Stand stand = table_.stand();
    return sit.game == number_of_game() && sit.stardate == stand.stardate;
}

// After a look at the table, which may have noticed another game.
std::uint32_t NetHost::number_of_game() const {
    return first_game_ + static_cast<std::uint32_t>(table_.games());
}

// Where the game stands goes to all who sit there as soon as it is another than before. During a turn it is the state
// from before: the game is the turn's then.
// `only_here`: the lines hear nothing yet and nobody's seat changes, because a load may still fail.
void NetHost::tell_stand(Millis now, bool only_here) {
    TurnWord word = word_;
    if (!running_) {
        HostTable::Stand stand = table_.stand();
        for (auto& [empire, seat] : seats_) {
            seat.person = table_.has_person(empire);  // while a turn runs nobody may look into the game
        }
        if (!only_here && games_ != table_.games()) {
            games_ = table_.games();  // what waits to be read belongs to the game before
            windows_.clear();
            in_turn_.clear();
            for (auto& [empire, seat] : seats_) {
                seat.played.clear();
                seat.heard = 0;
                // The computer plays his empire in this game. The seat stays, for a game with a person on it.
                if (Line* line = seat.person ? nullptr : line_of(empire)) {
                    line->channel->finish(Ended::no_seat, now);
                }
            }
        }
        word.stardate = stand.stardate;
        word.missing = std::move(stand.missing);
        word.fallen = std::move(stand.fallen);
        word.playing = gathers_ ? std::nullopt : stand.playing;  // the last person of a game always plays
        word.over = stand.over;
        for (auto& [empire, seat] : seats_) {
            if (!seat.stand_in || only_here) {
                continue;
            }
            // Whoever plays for him finishes that turn; the last person of a game gets his seat when it runs.
            if (stand.playing && *stand.playing == empire) {
                note_stand_in(seat, word.stardate);
            } else if (line_of(empire) != nullptr && !open_) {
                OPENMOO2_LOG_INFO("app", "empire {} is back and plays again", empire);
                seat.stand_in = false;
                give_to_line(empire);
            }
        }
    }
    word.game = number_of_game();
    word.gathers = gathers_;
    word.running = running_ || open_ != nullptr;
    const auto asked = open_ && open_->question.number != 0 ? std::optional{open_->empire} : waits_here_;
    word.asked = asked ? std::optional{static_cast<std::uint8_t>(*asked)} : std::nullopt;
    word.gone.clear();
    word.stand_in.clear();
    for (const auto& [empire, seat] : seats_) {
        if (table_.next_game()) {
            break;  // these are numbers of seats, and nobody knows yet which empires they will be
        }
        if (seat.stand_in) {
            word.stand_in.push_back(static_cast<std::uint8_t>(empire));
        } else if (line_of(empire) == nullptr) {
            word.gone.push_back(static_cast<std::uint8_t>(empire));
        }
    }
    word_ = std::move(word);
    for (const auto& line : lines_) {
        if (!only_here) {
            tell(*line, now);
        }
    }
}

// Whoever still has windows of the last turn on their way hears behind them that it is over: else his next map would
// open before them.
bool NetHost::is_behind(sim::PlayerId empire) const {
    return !word_.running && windows_.contains(empire);
}

// The same for one person.
TurnWord NetHost::word_for(sim::PlayerId empire) const {
    TurnWord word = word_;
    if (is_behind(empire)) {
        word.running = true;
        word.over = false;
        word.playing.reset();
        word.asked.reset();
        word.fallen.clear();
    }
    const auto seat = seats_.find(empire);
    word.heard = seat != seats_.end() ? seat->second.heard : 0;
    return word;
}

void NetHost::tell(Line& line, Millis now) {
    if (line.stage != Line::Stage::playing || line.channel->ended() != Ended::no || line.channel->finishing() ||
        is_behind(*line.empire)) {
        return;  // for him the turn still runs
    }
    TurnWord word = word_for(*line.empire);
    if (line.told != word) {
        send(line, NetKind::turn, write_turn(word), now);
        line.told = std::move(word);
    }
}

// One after the other, each when the one before has arrived: a turn can have more of them than a line keeps. What has
// not arrived when the line breaks goes over the next one. Never more than a guest takes.
void NetHost::send_waiting(Line& line, Millis now) {
    if (!line.empire || line.channel->ended() != Ended::no || line.channel->finishing() ||
        !line.channel->all_arrived()) {
        return;
    }
    Room& room = rooms_[*line.empire];
    const Millis passed = (now - room.since) / kWindowEvery;
    room.left = static_cast<int>(std::min<Millis>(kMostAtOnce, room.left + passed));
    room.since += passed * kWindowEvery;
    if (room.left <= 0) {
        return;
    }
    if (const auto row = windows_.find(*line.empire); row != windows_.end()) {
        while (!row->second.empty() && row->second.front().number <= line.last_sent) {
            row->second.pop_front();
        }
        while (!row->second.empty()) {
            line.last_sent = row->second.front().number;
            NetBytes bytes = write_question(row->second.front(), line.copies);
            if (bytes) {
                --room.left;
                return send(line, NetKind::question, std::move(bytes), now);
            }
            OPENMOO2_LOG_ERROR("app", "a window for empire {} is left out: {}", *line.empire, bytes.error());
            row->second.pop_front();  // it would end every line anew
        }
        windows_.erase(row);
    }
    if (open_ && open_->empire == *line.empire && !open_->reply && open_->question.number > line.last_sent) {
        line.last_sent = open_->question.number;
        NetBytes bytes = write_question(open_->question, line.copies);
        if (bytes) {
            --room.left;
            return send(line, NetKind::question, std::move(bytes), now);
        }
        OPENMOO2_LOG_ERROR("app", "empire {} cannot be asked: {}", *line.empire, bytes.error());
        open_->reply = kNoBattleAnswer;
    }
}

void NetHost::close() {
    closed_ = true;
    do_not_wait();
    for (const auto& line : lines_) {
        line->channel->end(Ended::left);
    }
    forget_ended();
}

// ---- the questions of a turn ----

void NetHost::turn_comes() {
    for (auto& [empire, seat] : seats_) {
        if (!running_ && seat.stand_in && line_of(empire) != nullptr) {
            OPENMOO2_LOG_INFO("app", "empire {} is back: the turn that somebody has played for them runs", empire);
            note_stand_in(seat, word_.stardate);
            seat.stand_in = false;
            give_to_line(empire);
        }
    }
}

int NetHost::turn_begins() {
    if (!running_) {
        before_turn_ = table_.roster();
    }
    tell_stand(now_);  // the last look at the game
    running_ = true;
    in_turn_.clear();
    here_ = {};
    for (auto& [empire, seat] : seats_) {
        if (seat.stand_in) {
            note_stand_in(seat, word_.stardate);
        }
    }
    tell_stand(now_);
    return ++turns_;
}

void NetHost::turn_over(int turn) {
    if (turn != turns_) {
        return;
    }
    running_ = false;
    open_.reset();
    told_.reset();
    waits_here_.reset();
}

void NetHost::opens_here(bool council) {
    here_.open = true;
    here_.council = council;
    here_.window = 0;
}

void NetHost::closes_here() {
    here_.open = false;
}

bool NetHost::here_is_over() const {
    return here_.open && (here_.council ? here_.window >= patience_.council
                                        : here_.window >= patience_.question || here_.turn >= patience_.person);
}

void NetHost::waits_here(std::optional<sim::PlayerId> person) {
    waits_here_ = person;
}

void NetHost::look_after() noexcept {
    waits_here_.reset();  // the turn's thread works again
    try {
        pump(clock_());
    } catch (const std::exception& e) {  // the turn's thread is writing the game: no error may leave from here
        OPENMOO2_LOG_ERROR("app", "the lines of the guests: {}", e.what());
    }
}

bool NetHost::takes(const BattleQuestion& q) {
    report_numbers_.clear();
    const HostTable::Goes goes = table_.goes_to(q);
    fault_.clear();
    waits_here_ = goes.here ? goes.person : std::nullopt;
    if (goes.to.empty()) {
        return false;
    }
    if (only_tells(q.kind)) {
        const auto then = table_.after_telling(q);
        if (!then) {
            // As a window here whose texts are missing: it is left out, or the turn is given up.
            fault_ = then.error();
            told_ = kNoBattleAnswer;
            return true;
        }
        for (const sim::PlayerId empire : goes.to) {
            if (auto question = table_.question_for(empire, q)) {
                show(empire, std::move(*question));
            }
        }
        if (!goes.here) {
            table_.keep_report(q);  // numbered, but nothing has gone out over the line yet
            told_ = *then;
        }
        return !goes.here;
    }
    const BattleQuestion asked = q.kind == BattleQuestion::Kind::bombing ? all_bombs_fall(q) : q;
    const sim::PlayerId empire = goes.to.front();
    begin(empire, table_.question_for(empire, asked), q.kind == BattleQuestion::Kind::council);
    open_->of = asked;
    return true;
}

std::optional<std::pair<int, int>> NetHost::said() {
    if (told_) {
        return std::exchange(told_, std::nullopt);
    }
    if (!open_) {
        return std::nullopt;
    }
    pump(clock_());  // an answer that has arrived counts, also when this program has stood still
    if (!open_) {
        return std::nullopt;
    }
    const auto reply = look();
    if (!reply) {
        return std::nullopt;
    }
    const std::unique_ptr<Open> over = std::move(open_);
    return table_.answer_in_game(over->empire, over->of, *reply);
}

bool NetHost::waits() const {
    return open_ != nullptr || told_.has_value();
}

std::optional<NetHost::Asked> NetHost::asked() const {
    return open_ ? std::optional{Asked{
                       .empire = open_->empire, .since = open_->since, .question = open_->question.number}}
                 : std::nullopt;
}

void NetHost::do_not_wait() {
    if (open_) {
        open_->until = now_;
    }
}

std::uint64_t NetHost::take_report_number(sim::PlayerId empire) {
    const auto it = report_numbers_.find(empire);
    if (it == report_numbers_.end()) {
        return 0;
    }
    const auto number = it->second;
    report_numbers_.erase(it);
    return number;
}

// A window that only tells something: it is sent and nobody waits for it.
void NetHost::show(sim::PlayerId empire, TurnQuestion question) {
    if (!seats_.contains(empire)) {
        return;
    }
    std::deque<NetQuestion>& row = windows_[empire];
    row.push_back({.number = ++questions_, .asked = std::move(question)});
    if (row.back().asked.question->kind == BattleQuestion::Kind::report && !row.back().asked.question->told) {
        report_numbers_[empire] = row.back().report_number(number_of_game());
    }
    ++in_turn_[empire].unread;
    std::size_t bytes = 0;
    for (const NetQuestion& window : row) {
        bytes += window.asked.copy.size();
    }
    while (row.size() > kMostWindows || (bytes > kMostWindowBytes && row.size() > 1)) {
        OPENMOO2_LOG_WARN("app", "empire {} has {} windows of {} bytes waiting: the oldest goes", empire, row.size(),
                          bytes);
        bytes -= row.front().asked.copy.size();
        row.pop_front();
    }
}

// The turn waits for him from now on. Without a question, or without time left, "nothing" is said at once.
void NetHost::begin(sim::PlayerId empire, std::optional<TurnQuestion> question, bool council) {
    InTurn& his = in_turn_[empire];
    const Millis windows = std::min(patience_.window * his.unread, patience_.windows);
    const Millis room =
        council ? patience_.council : std::min(patience_.question + windows, patience_.person - his.used);
    open_ = std::make_unique<Open>(Open{.empire = empire, .since = now_, .until = now_ + room, .council = council});
    if (closed_ || !question || his.silent || room <= 0 || !seats_.contains(empire)) {
        OPENMOO2_LOG_INFO("app", "empire {} is not asked{}: nothing", empire,
                          his.silent  ? ", he let a question run out"
                          : room <= 0 ? ", his time of this turn is over"
                                      : "");
        open_->until = now_;
        return;
    }
    open_->question = {.number = ++questions_, .asked = std::move(*question)};
    tell_stand(now_);  // before the question, which send_waiting() sends behind his windows
    if (Line* line = line_of(empire)) {
        send_waiting(*line, now_);
    }
}

// His answer by his own numbers, or "nothing" when his time is over: whoever gets it closes the question. Nothing yet
// = the turn waits on.
std::optional<std::pair<int, int>> NetHost::look() {
    Open& open = *open_;
    InTurn& his = in_turn_[open.empire];
    if (line_of(open.empire) != nullptr) {
        open.gone.reset();
    } else if (!open.gone) {
        open.gone = now_;
    }
    if (!open.reply) {
        // Whoever has no line is not waited for longer than for any other question, not even by the council.
        const bool gone = open.gone && now_ - *open.gone >= patience_.question;
        if (now_ < open.until && !gone) {
            return std::nullopt;
        }
        if (open.question.number != 0) {
            OPENMOO2_LOG_INFO("app", "empire {} has not answered question {}: nothing", open.empire,
                              open.question.number);
            his.silent = true;
        }
    } else {
        his.unread = 0;
        if (const auto seat = seats_.find(open.empire); seat != seats_.end()) {
            seat->second.heard = open.question.number;
        }
    }
    // Not the time this computer has slept behind the end of the question.
    his.used += open.council ? 0 : std::min(now_, open.until) - open.since;
    return open.reply.value_or(kNoBattleAnswer);
}

// A turn without windows (HostTable::hooks) waits here. Meanwhile his line may break and come back.
std::pair<int, int> NetHost::ask(sim::PlayerId empire, const TurnQuestion& question) {
    if (open_ || !wait_ || !question.question || !seats_.contains(empire)) {
        return kNoBattleAnswer;
    }
    if (only_tells(question.question->kind)) {
        show(empire, question);
        return kNoBattleAnswer;
    }
    begin(empire, question, question.question->kind == BattleQuestion::Kind::council);
    while (open_) {  // it goes with his answer, his time or his seat
        if (const auto reply = look()) {
            open_.reset();
            return *reply;
        }
        now_ = std::max(now_, wait_());
    }
    return kNoBattleAnswer;
}

// ---- the program of a guest ----

NetGuest::NetGuest(Connect connect, GameList list, NetWait wait, const SeatKey& key, NetPatience patience,
                   net::LineGrows grow)
    : door_(std::move(connect)),
      list_(std::move(list)),
      wait_(std::move(wait)),
      patience_(patience),
      words_(door_, [this] { return now_; }, std::move(grow)) {
    use(key);
}

// One that can be none changes nothing: then nobody is called.
void NetGuest::use(const SeatKey& key) {
    if (!words_.use(key)) {
        const auto letters = key.data();
        (void)words_.use(std::string_view{reinterpret_cast<const char*>(letters.data()), letters.size()});
    }
}

// What the line said, or why it did not come to a first message. After his proof of a code every end is a wrong code:
// then the person types again, and no program tries by itself.
Ended NetGuest::why_ended(Ended seen) const {
    switch (words_.why()) {
        case net::WordEnd::wrong_word:
            return words_.secret() ? Ended::no_seat : Ended::wrong_code;
        case net::WordEnd::other_version:
            return Ended::other_version;
        case net::WordEnd::busy:
            return Ended::locked_out;
        case net::WordEnd::crowd:
            return Ended::full;
        default:
            return seen;
    }
}

NetGuest::~NetGuest() {
    leave();
}

bool NetGuest::here() const noexcept {
    return channel_ && channel_->ended() == Ended::no && !channel_->finishing() && stage_ == Stage::playing;
}

bool NetGuest::refused_at_door() const {
    return ended_ == Ended::no_seat && words_.why() == net::WordEnd::wrong_word;
}

bool NetGuest::final() const noexcept {
    return is_final(ended_) && !refused_at_door();
}

void NetGuest::leave() {
    if (channel_ && channel_->ended() == Ended::no) {
        channel_->end(Ended::left);
        ended_ = Ended::left;
    }
}

void NetGuest::begin_anew(const SeatKey& key) {
    leave();
    use(key);
    ended_ = Ended::no;
}

void NetGuest::send(NetKind kind, NetBytes bytes, Millis now) {
    if (!bytes) {
        OPENMOO2_LOG_ERROR("app", "a message of kind {} cannot be sent: {}", static_cast<int>(kind), bytes.error());
        channel_->end(Ended::too_much, bytes.error());
        return;
    }
    channel_->send(static_cast<std::uint8_t>(kind), std::move(*bytes), now);
}

bool NetGuest::joining() const noexcept {
    return channel_ && channel_->ended() == Ended::no && stage_ != Stage::playing;
}

bool NetGuest::join() {
    if (here()) {
        return true;
    }
    if (!joining()) {
        now_ = std::max(now_, wait_());
        if (!start()) {
            return false;
        }
    }
    while (joining()) {
        pump(wait_());
    }
    return here();
}

bool NetGuest::start() {
    if (here() || joining()) {
        return true;
    }
    leave();
    closed_ = false;
    (void)words_.try_again();  // a secret that was refused before; a code is typed again
    auto line = words_.connect({});
    if (!line) {
        ended_ = why_ended(Ended::cut);
        return false;
    }
    stage_ = Stage::hello;
    copies_ = {};
    answer_.reset();
    open_requests_ = 0;
    differences_.clear();
    host_.reset();
    gathering_.reset();
    ended_ = Ended::no;
    channel_ = std::make_unique<net::Channel>(
        std::move(line),
        [this](std::uint8_t kind) {
            switch (stage_) {
                case Stage::hello:
                    return room_for(kind, {NetKind::hello});
                case Stage::list:
                    return room_for(kind, {NetKind::list});
                case Stage::seat:
                    return room_for(kind, {NetKind::seat});
                case Stage::playing:
                    break;
            }
            if (!empire_) {  // the people gather: which empire he plays he hears when the game is made
                return room_for(kind, {NetKind::seat, NetKind::turn, NetKind::room});
            }
            if (turn_ && turn_->gathers && static_cast<NetKind>(kind) == NetKind::room) {
                return std::optional{largest_message(NetKind::room)};
            }
            // An answer only to somebody who has asked. A request can be sent twice, so they are counted.
            return open_requests_ > 0 ? room_for(kind, {NetKind::answer, NetKind::question, NetKind::turn})
                                      : room_for(kind, {NetKind::question, NetKind::turn});
        },
        now_);
    send(NetKind::hello, write_hello(own_hello(list_)), now_);
    join_until_ = now_ + patience_.join;
    return true;
}

bool NetGuest::asked() const noexcept {
    return !row_.empty() && !only_tells(row_.back().asked.question->kind);
}

void NetGuest::forget_question() {
    if (asked()) {
        row_.pop_back();
    }
}

// Nobody waits for the answer to the last question any more: it has counted, or it was lost on the way or too late.
void NetGuest::forget_reply() {
    if (replied_ && turn_ && replied_->number != turn_->heard) {
        missed_ = true;
    }
    replied_.reset();
}

void NetGuest::pump(Millis now) {
    now_ = std::max(now_, now);
    if (!channel_ || channel_->ended() != Ended::no) {
        return;
    }
    constexpr int kMostAtOnce = 64;
    for (int n = 0; n < kMostAtOnce; ++n) {
        const auto message = channel_->poll(now_);
        if (!message) {
            break;
        }
        take(*message, now_);
        if (answer_ || message->kind == static_cast<std::uint8_t>(NetKind::question)) {
            break;  // whoever asked for it, or is asked, looks at it before the next one comes
        }
    }
    if (stage_ != Stage::playing && channel_->ended() == Ended::no && now_ >= join_until_) {
        channel_->end(Ended::silent, "no seat within the time");
    }
    if (channel_->ended() != Ended::no) {
        ended_ = why_ended(channel_->ended());
        closed_ = ended_ == Ended::left;  // his own goodbye does not come this way
        OPENMOO2_LOG_INFO("app", "the line to the other computer has ended: {}{}{}", net::to_string(ended_),
                          channel_->detail().empty() ? "" : ", ", channel_->detail());
    }
}

void NetGuest::take(const net::Message& message, Millis now) {
    const auto broken = [this](const std::string& why) { channel_->end(Ended::broken_message, why); };
    switch (static_cast<NetKind>(message.kind)) {
        case NetKind::hello: {
            auto hello = read_hello(message.bytes);
            if (!hello) {
                return broken(hello.error());
            }
            host_ = std::move(*hello);
            if (!same_program(*host_, own_hello(list_))) {
                differences_ = {other_program(*host_, own_hello(list_))};
                channel_->finish(Ended::other_version, now);
                return;
            }
            stage_ = Stage::list;
            return send(NetKind::list, write_list(list_), now);
        }
        case NetKind::list: {
            const auto list = read_list(message.bytes);
            if (!list) {
                return broken(list.error());
            }
            differences_ = compare_lists(*list, list_);
            if (!can_play_together(differences_)) {
                channel_->finish(Ended::other_parts, now);
                return;
            }
            switches_ = list->options;
            stage_ = Stage::seat;
            return send(NetKind::seat, write_seat({}), now);
        }
        case NetKind::seat: {
            auto word = read_seat(message.bytes);
            if (!word || !word->turn || (!word->empire && !word->turn->gathers)) {
                return broken(word ? "a seat without an empire or without a game" : word.error());
            }
            if (empire_ && empire_ != word->empire) {
                return broken(word->empire
                                  ? std::format("the seat of empire {} instead of {}", *word->empire, *empire_)
                                  : std::format("a seat for a game to come instead of that of empire {}", *empire_));
            }
            empire_ = word->empire;
            std::ranges::for_each(word->played, [this](std::uint32_t date) { note_played(date); });
            stage_ = Stage::playing;
            seated_ = true;
            take_turn(std::move(*word->turn));
            if (choice_ && !empire_) {
                send(NetKind::choice, write_choice(*choice_), now);
            }
            return;
        }
        case NetKind::room: {
            auto room = read_room(message.bytes);
            if (!room) {
                return broken(room.error());
            }
            gathering_ = std::move(*room);
            if (choice_ && gathering_->heard == choice_->number) {
                choice_.reset();
                verdict_ = gathering_->verdict;
            }
            return;
        }
        case NetKind::answer: {
            auto answer = read_answer(message.bytes, copies_);
            if (!answer) {
                return broken(answer.error());
            }
            open_requests_ -= open_requests_ > 0 ? 1 : 0;
            if (answer->code == Answer::Code::ok) {
                forget_question();  // the turn that asked is over
            }
            answer_ = std::move(*answer);
            return;
        }
        case NetKind::question: {
            auto question = read_question(message.bytes, copies_);
            if (!question) {
                return broken(question.error());
            }
            return take_question(std::move(*question), now);
        }
        case NetKind::turn: {
            auto turn = read_turn(message.bytes);
            if (!turn) {
                return broken(turn.error());
            }
            return take_turn(std::move(*turn));
        }
        default:
            return broken("a message only a guest sends");
    }
}

// Where the game stands now.
void NetGuest::take_turn(TurnWord turn) {
    if (turn_ && turn_->game != turn.game) {
        // Another game: nothing of the one before is read, asked or answered any more.
        row_.clear();
        known_.clear();
        mark_ = {};
        replied_.reset();
        missed_ = false;
    }
    turn_ = std::move(turn);
    if (!turn_->gathers) {
        gathering_.reset();  // the game runs: what he has not said yet about his race comes too late
        choice_.reset();
        verdict_.reset();
    }
    if (!turn_->running || turn_->asked != empire_) {
        forget_question();  // the turn does not wait for him any more
        forget_reply();
    }
    // Only a turn that somebody plays for him or that is calculated meanwhile, not one he is just in time for.
    if (empire_ && (turn_->running || turn_->playing == empire_) &&
        std::ranges::find(turn_->stand_in, *empire_) != turn_->stand_in.end()) {
        note_played(turn_->stardate);
    }
}

void NetGuest::choose(const NewGameChoices& choice, DataLanguage letters) {
    verdict_.reset();
    choice_ = ChoiceWord{.number = ++choices_, .chosen = choice, .letters = letters};
    if (here() && !empire_) {
        send(NetKind::choice, write_choice(*choice_), now_);
    }
}

bool NetGuest::may_sit() const {
    if (!here() || !turn_ || !empire_ || turn_->running || turn_->over || !row_.empty() ||
        std::ranges::find(turn_->stand_in, *empire_) != turn_->stand_in.end()) {
        return false;
    }
    // He plays already when his program has come back in the middle of his turn.
    const std::optional<std::uint8_t> next = turn_->playing ? turn_->playing : next_in_row(*turn_);
    return next && *next == *empire_;
}

void NetGuest::note_played(std::uint32_t stardate) {
    if (std::ranges::find(played_, stardate) == played_.end()) {
        played_.push_back(stardate);
    }
    if (played_.size() > kMostPlayedTurns) {
        played_.erase(played_.begin());
    }
}

// A window of the turn: into the row, unless he knows it.
void NetGuest::take_question(NetQuestion question, Millis now) {
    const auto broken = [this](const std::string& why) { channel_->end(Ended::broken_message, why); };
    if (const Millis passed = (now - room_since_) / kQuestionEvery; passed > 0) {
        room_ = static_cast<int>(std::min<Millis>(kMostQuestions, room_ + passed));
        room_since_ += passed * kQuestionEvery;
    }
    if (--room_ < 0) {
        room_ = 0;
        return channel_->end(Ended::too_much, "questions without end");
    }
    const bool tells = only_tells(question.asked.question->kind);
    if (tells && std::ranges::find(known_, question.number) != known_.end()) {
        return;  // it came over the line before, and the host has not heard of that
    }
    // The host asks again after a cut: the window stays open, or he hears once more what was answered.
    const Sha256Digest mark = tells ? Sha256Digest{} : mark_of(question);
    if (!tells && mark == mark_ && asked()) {
        return;
    }
    if (!tells && mark == mark_ && replied_) {
        return send(NetKind::reply, write_reply(*replied_), now);
    }
    if (const std::string why = unfit(question.asked); !why.empty()) {
        return broken(why);
    }
    forget_question();  // an older one, which nobody waits for any more
    if (tells) {
        known_.push_back(question.number);
        if (known_.size() > 2 * kMostRow) {
            known_.pop_front();
        }
    } else {
        forget_reply();
        mark_ = mark;
    }
    row_.push_back(std::move(question));
    std::size_t bytes = 0;
    for (const NetQuestion& window : row_) {
        bytes += window.asked.copy.size();
    }
    while (row_.size() > kMostRow + 1 || (bytes > kMostRowBytes && row_.size() > 1)) {
        bytes -= row_.front().asked.copy.size();
        row_.pop_front();
    }
}

bool NetGuest::reply(std::uint32_t number, std::pair<int, int> answer) {
    if (row_.empty() || row_.front().number != number) {
        return false;
    }
    const bool tells = only_tells(row_.front().asked.question->kind);
    row_.pop_front();
    if (tells) {
        return true;  // read: nobody waits for it
    }
    replied_ = {.number = number, .answer = answer};
    if (here()) {
        send(NetKind::reply, write_reply(*replied_), now_);
    }
    return true;
}

Line NetGuest::line() {
    return [this](const Request& request) { return ask_host(request); };
}

std::optional<Answer> NetGuest::ask_host(const Request& request) {
    if (!here() && (final() || !join())) {
        return std::nullopt;
    }
    Request sent = request;
    if (auto* sit = std::get_if<Request::Sit>(&sent.what)) {
        // Looked at each time it goes out: when the line has broken meanwhile, another turn can be over, and he has to
        // read its windows first.
        if (!may_sit()) {
            return Answer{.number = request.number, .code = Answer::Code::not_now};
        }
        *sit = {.game = turn_->game, .stardate = turn_->stardate};
    }
    answer_.reset();
    ++open_requests_;
    send(kind_of(sent), write_request(sent), now_);
    Millis until = now_ + patience_.answer;
    while (here() && now_ < until) {
        pump(wait_());
        if (asked()) {
            break;  // the turn waits for him, and the host answers nothing before that
        }
        if (turn_ && turn_->running) {
            until = now_ + patience_.answer;  // it answers after the turn; as long as the line lives he may leave
        }
        // An answer to an earlier request comes late when that one was sent twice.
        if (answer_ && answer_->number == request.number) {
            return std::exchange(answer_, std::nullopt);
        }
        answer_.reset();
    }
    OPENMOO2_LOG_DEBUG("app", "request {} has no answer: {}", request.number, net::to_string(ended_));
    return std::nullopt;
}

}  // namespace openmoo2::app
