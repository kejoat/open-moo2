// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two ends of a network game (net_play.hpp).
#include "openmoo2/app/net_play.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/save.hpp"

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

// Compares every byte, so that the time tells nothing about how many were right.
bool same_secret(const SeatSecret& a, const SeatSecret& b) noexcept {
    unsigned other = 0;
    for (std::size_t n = 0; n < a.size(); ++n) {
        other |= static_cast<unsigned>(a[n] ^ b[n]);
    }
    return other == 0;
}

std::optional<std::size_t> room_for(std::uint8_t kind, std::initializer_list<NetKind> allowed) {
    const auto wanted = static_cast<NetKind>(kind);
    return std::ranges::find(allowed, wanted) != allowed.end() ? std::optional{largest_message(wanted)} : std::nullopt;
}

}  // namespace

bool is_final(Ended why) noexcept {
    return why == Ended::other_version || why == Ended::other_parts || why == Ended::no_seat || why == Ended::replaced;
}

// ---- the computer that decides ----

struct NetHost::Line {
    enum class Stage : std::uint8_t { hello, list, seat, playing };
    Stage stage = Stage::hello;
    std::unique_ptr<net::Channel> channel{};
    Millis since = 0;
    std::optional<sim::PlayerId> empire{};
    Hello hello{};
    std::vector<ListDifference> differences{};
    CopyMemory copies{};
    std::optional<Request> held{};  // it waits for its answer; his program asks one after the other
    Millis second = 0;              // the second that is counted, and the requests answered in it
    int in_second = 0;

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
        return room_for(kind, {NetKind::request, NetKind::own_lines, NetKind::reply});
    }
};

struct NetHost::Open {
    sim::PlayerId empire = 0;
    NetQuestion question{};
    std::optional<std::pair<int, int>> reply{};
};

NetHost::NetHost(HostTable& table, GameList list, NetWait wait, std::function<SeatSecret()> secret,
                 NetPatience patience)
    : table_(table), list_(std::move(list)), wait_(std::move(wait)), secret_(std::move(secret)), patience_(patience) {
    // Questions count from another number at every start of the program: a guest whose program stayed open would take
    // a question for the one he has answered to the program before, and say the same again unasked (#2377).
    const SeatSecret start = secret_();
    for (std::size_t n = 0; n < 4; ++n) {
        questions_ = questions_ << 8U | start[n];
    }
    questions_ &= 0x7FFFFFFFU;  // room to count
    before_questions_ = questions_;
}

NetHost::~NetHost() {
    close();
}

void NetHost::give_away(sim::PlayerId empire) {
    seats_[empire] = {};
    // The table may live longer than this host.
    table_.give_away(empire, [host = std::weak_ptr<NetHost*>(self_), empire](const TurnQuestion& question) {
        const auto alive = host.lock();
        return alive ? (*alive)->ask(empire, question) : kNoBattleAnswer;
    });
}

void NetHost::take_back(sim::PlayerId empire) {
    if (Line* line = line_of(empire)) {
        line->channel->end(Ended::no_seat);
    }
    seats_.erase(empire);
    table_.take_back(empire);
}

NetHost::Line* NetHost::line_of(sim::PlayerId empire) const {
    for (const auto& line : lines_) {
        if (line->empire == empire && line->channel->ended() == Ended::no && !line->channel->finishing()) {
            return line.get();
        }
    }
    return nullptr;
}

std::map<sim::PlayerId, NetHost::Guest> NetHost::guests() const {
    std::map<sim::PlayerId, Guest> out;
    for (const auto& [empire, seat] : seats_) {
        out[empire] = {.here = line_of(empire) != nullptr, .ended = seat.ended};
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
    const auto at_the_door = static_cast<std::size_t>(
        std::ranges::count_if(lines_, [](const auto& line) { return line->stage != Line::Stage::playing; }));
    auto line = std::make_unique<Line>();
    line->since = line->second = now_;
    line->channel = std::make_unique<net::Channel>(
        std::move(connection), [self = line.get()](std::uint8_t kind) { return self->room(kind); }, now_);
    if (at_the_door >= kMostAtTheDoor) {
        OPENMOO2_LOG_WARN("app", "{} connections wait already: one more is refused", at_the_door);
        line->channel->end(Ended::full);
        return;
    }
    send(*line, NetKind::hello, write_hello(own_hello(list_)), now_);
    lines_.push_back(std::move(line));
}

void NetHost::pump(Millis now) {
    now_ = std::max(now_, now);
    for (std::size_t n = 0; n < lines_.size(); ++n) {
        look_after(*lines_[n], now_);
    }
    forget_ended();
}

// Lines that have ended go; what is known of their end stays with the seat or the list of those who got none.
void NetHost::forget_ended() {
    constexpr std::size_t kMostKept = 16;
    std::erase_if(lines_, [this](const std::unique_ptr<Line>& line) {
        const Ended why = line->channel->ended();
        if (why == Ended::no) {
            return false;
        }
        OPENMOO2_LOG_INFO("app", "the line of {} has ended: {}{}{}",
                          line->empire ? std::format("empire {}", *line->empire) : std::string{"somebody at the door"},
                          net::to_string(why), line->channel->told() ? ", said by the other side" : "",
                          line->channel->detail().empty() ? "" : ", " + line->channel->detail());
        if (line->empire) {
            if (const auto seat = seats_.find(*line->empire); seat != seats_.end() && !line_of(*line->empire)) {
                seat->second.ended = why;
            }
        } else {
            refused_.push_back({.why = why, .hello = line->hello, .differences = std::move(line->differences)});
            if (refused_.size() > kMostKept) {
                refused_.erase(refused_.begin());
            }
        }
        return true;
    });
}

void NetHost::look_after(Line& line, Millis now) {
    for (int n = 0; n < kMostMessagesAtOnce; ++n) {
        const auto message = line.channel->poll(now);
        if (!message) {
            break;
        }
        take(line, *message, now);
    }
    if (line.stage != Line::Stage::playing && now - line.since >= patience_.join) {
        line.channel->end(Ended::silent, "no seat within the time");
    }
    answer_held(line, now);
}

void NetHost::take(Line& line, const net::Message& message, Millis now) {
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
            return take_seat(line, *word, now);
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
            if (reply->number <= before_questions_ || reply->number > questions_) {
                return broken(std::format("an answer to question {}, there were {}", reply->number,
                                          questions_ - before_questions_));
            }
            if (open_ && open_->empire == line.empire && open_->question.number == reply->number) {
                open_->reply = reply->answer;
            }
            break;
        }
        default:
            return broken("a message only the host sends");
    }
    if (line.empire) {
        seats_[*line.empire].taken = true;
    }
}

void NetHost::take_seat(Line& line, const SeatWord& word, Millis now) {
    const bool is_new = same_secret(word.secret, SeatSecret{});
    const auto it = std::ranges::find_if(seats_, [&](const auto& entry) {
        const auto& [empire, seat] = entry;
        return is_new ? !seat.taken && line_of(empire) == nullptr
                      : !same_secret(seat.secret, SeatSecret{}) && same_secret(seat.secret, word.secret);
    });
    if (it == seats_.end()) {
        line.channel->finish(Ended::no_seat, now);
        return;
    }
    auto& [empire, seat] = *it;
    if (Line* old = line_of(empire)) {
        old->channel->end(Ended::replaced);  // his program has noticed the cut before this one did
    }
    if (is_new) {
        seat.secret = secret_();
    }
    seat.ended = Ended::no;
    line.empire = empire;
    line.stage = Line::Stage::playing;
    OPENMOO2_LOG_INFO("app", "a guest sits down as empire {}{}", empire, is_new ? "" : " again");
    send(line, NetKind::seat, write_seat({.empire = empire, .secret = seat.secret}), now);
    if (open_ && open_->empire == empire) {
        send(line, NetKind::question, write_question(open_->question, line.copies), now);
    }
}

// The answer to what he has asked, unless a turn waits for somebody's answer or he asks too often.
void NetHost::answer_held(Line& line, Millis now) {
    if (!line.held || !line.empire || open_ || line.channel->ended() != Ended::no || line.channel->finishing()) {
        return;
    }
    if (now - line.second >= 1000) {
        line.second = now;
        line.in_second = 0;
    }
    if (line.in_second >= kMostRequestsPerSecond) {
        return;  // it waits for the next second
    }
    // The lines of his own are up to 2 MiB, and an honest program sends them twice in a turn.
    constexpr int kCostOfLines = 10;
    line.in_second += kind_of(*line.held) == NetKind::own_lines ? kCostOfLines : 1;
    const Request request = std::move(*line.held);
    line.held.reset();
    const Answer answer = table_.answer(*line.empire, request);
    send(line, NetKind::answer, write_answer(answer, line.copies), now);
}

void NetHost::tell(const TurnWord& turn, Millis now) {
    for (const auto& line : lines_) {
        if (line->stage == Line::Stage::playing && line->channel->ended() == Ended::no) {
            send(*line, NetKind::turn, write_turn(turn), now);
        }
    }
}

void NetHost::close() {
    for (const auto& line : lines_) {
        line->channel->end(Ended::left);
    }
    forget_ended();
}

// The turn waits here until he has answered, his time is over or his seat is taken back. Meanwhile his line may break
// and come back.
std::pair<int, int> NetHost::ask(sim::PlayerId empire, const TurnQuestion& question) {
    if (open_ || !wait_ || !seats_.contains(empire)) {
        return kNoBattleAnswer;
    }
    open_ = std::make_unique<Open>(Open{.empire = empire, .question = {.number = ++questions_, .asked = question}});
    if (Line* line = line_of(empire)) {
        send(*line, NetKind::question, write_question(open_->question, line->copies), now_);
    }
    const bool council = question.question && question.question->kind == BattleQuestion::Kind::council;
    const Millis until = now_ + (council ? patience_.council : patience_.question);
    while (!open_->reply && now_ < until && seats_.contains(empire)) {
        now_ = std::max(now_, wait_());
    }
    if (!open_->reply) {
        OPENMOO2_LOG_INFO("app", "empire {} has not answered question {}: nothing", empire, open_->question.number);
    }
    const std::pair<int, int> reply = open_->reply.value_or(kNoBattleAnswer);
    open_.reset();
    return reply;
}

// ---- the program of a guest ----

NetGuest::NetGuest(Connect connect, GameList list, NetWait wait, SeatSecret secret, NetPatience patience)
    : connect_(std::move(connect)),
      list_(std::move(list)),
      wait_(std::move(wait)),
      secret_(secret),
      patience_(patience) {}

NetGuest::~NetGuest() {
    leave();
}

bool NetGuest::here() const noexcept {
    return channel_ && channel_->ended() == Ended::no && !channel_->finishing() && stage_ == Stage::playing;
}

bool NetGuest::final() const noexcept {
    return is_final(ended_);
}

void NetGuest::leave() {
    if (channel_ && channel_->ended() == Ended::no) {
        channel_->end(Ended::left);
        ended_ = Ended::left;
    }
}

void NetGuest::send(NetKind kind, NetBytes bytes, Millis now) {
    if (!bytes) {
        OPENMOO2_LOG_ERROR("app", "a message of kind {} cannot be sent: {}", static_cast<int>(kind), bytes.error());
        channel_->end(Ended::too_much, bytes.error());
        return;
    }
    channel_->send(static_cast<std::uint8_t>(kind), std::move(*bytes), now);
}

bool NetGuest::join() {
    if (here()) {
        return true;
    }
    leave();
    now_ = std::max(now_, wait_());
    auto line = connect_ ? connect_() : nullptr;
    if (!line) {
        ended_ = Ended::cut;
        return false;
    }
    stage_ = Stage::hello;
    copies_ = {};
    answer_.reset();
    open_requests_ = 0;
    differences_.clear();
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
            // An answer only to somebody who has asked. A request can be sent twice, so they are counted.
            return open_requests_ > 0 ? room_for(kind, {NetKind::answer, NetKind::question, NetKind::turn})
                                      : room_for(kind, {NetKind::question, NetKind::turn});
        },
        now_);
    send(NetKind::hello, write_hello(own_hello(list_)), now_);
    const Millis until = now_ + patience_.join;
    while (!here() && channel_->ended() == Ended::no) {
        const Millis now = wait_();
        pump(now);
        if (now_ >= until && !here()) {
            channel_->end(Ended::silent, "no seat within the time");
        }
    }
    if (!here()) {
        ended_ = channel_->ended();
        OPENMOO2_LOG_INFO("app", "not in the game of the other computer: {}{}{}", net::to_string(ended_),
                          channel_->detail().empty() ? "" : ", ", channel_->detail());
    }
    return here();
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
    if (channel_->ended() != Ended::no) {
        ended_ = channel_->ended();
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
            stage_ = Stage::seat;
            return send(NetKind::seat, write_seat({.secret = secret_}), now);
        }
        case NetKind::seat: {
            const auto word = read_seat(message.bytes);
            if (!word || !word->empire) {
                return broken(word ? "a seat without an empire" : word.error());
            }
            if (empire_ && *empire_ != *word->empire) {
                return broken(std::format("the seat of empire {} instead of {}", *word->empire, *empire_));
            }
            empire_ = word->empire;
            secret_ = word->secret;
            stage_ = Stage::playing;
            return;
        }
        case NetKind::answer: {
            auto answer = read_answer(message.bytes, copies_);
            if (!answer) {
                return broken(answer.error());
            }
            open_requests_ -= open_requests_ > 0 ? 1 : 0;
            if (answer->code == Answer::Code::ok) {
                question_.reset();  // the turn that asked is over
            }
            answer_ = std::move(*answer);
            return;
        }
        case NetKind::question: {
            auto question = read_question(message.bytes, copies_);
            if (!question) {
                return broken(question.error());
            }
            // The host asks again after a cut: the window stays open, or he hears once more what was answered.
            const Sha256Digest mark = mark_of(*question);
            if (mark == mark_ && question_) {
                return;
            }
            if (mark == mark_ && replied_) {
                return send(NetKind::reply, write_reply(*replied_), now);
            }
            if (const std::string why = unfit(question->asked); !why.empty()) {
                return broken(why);
            }
            mark_ = mark;
            replied_.reset();
            question_ = std::move(*question);  // in the place of an older one, which nobody waits for any more
            return;
        }
        case NetKind::turn: {
            auto turn = read_turn(message.bytes);
            if (!turn) {
                return broken(turn.error());
            }
            turn_ = std::move(*turn);
            return;
        }
        default:
            return broken("a message only a guest sends");
    }
}

bool NetGuest::reply(std::uint32_t number, std::pair<int, int> answer) {
    if (!question_ || question_->number != number) {
        return false;
    }
    question_.reset();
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
    answer_.reset();
    ++open_requests_;
    send(kind_of(request), write_request(request), now_);
    const Millis until = now_ + patience_.answer;
    while (here() && now_ < until) {
        pump(wait_());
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
