// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A network game in the running program (net_game.hpp).
#include "openmoo2/app/net_game.hpp"

#include <algorithm>
#include <chrono>
#include <random>
#include <thread>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/seats.hpp"

namespace openmoo2::app {

net::Millis steady_millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

SeatSecret random_secret() {
    std::random_device source;  // the operating system's on every platform we build for
    SeatSecret out{};
    for (std::size_t n = 0; n < out.size(); n += 4) {
        const std::uint32_t four = source();
        for (std::size_t k = 0; k < 4; ++k) {
            out[n + k] = static_cast<std::uint8_t>(four >> (8 * k));
        }
    }
    return out;
}

// ---- the computer that decides ----

HostedGame::HostedGame(Session& session, std::shared_ptr<net::Connector> connector, NetClock clock,
                       std::function<SeatSecret()> secret, NetPatience patience)
    : session_(session),
      connector_(std::move(connector)),
      clock_(std::move(clock)),
      secret_(std::move(secret)),
      patience_(patience),
      table_(session) {}

HostedGame::~HostedGame() {
    close();
}

Expected<std::string, std::string> HostedGame::open(const std::vector<sim::PlayerId>& elsewhere,
                                                    std::vector<ListedPart> mods) {
    if (host_) {
        return Unexpected<std::string>{"this network game is open already"};
    }
    if (!session_.save || !session_.program_is_remake()) {
        return Unexpected<std::string>{"a network game needs a game of the Remake"};
    }
    auto place = connector_->listen();
    if (!place) {
        return place;
    }
    // A turn without windows (--turns) waits for its questions here.
    const NetWait wait = [this] {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const net::Millis now = clock_();
        host_->pump(now);
        return now;
    };
    host_ = std::make_shared<NetHost>(table_, make_game_list(session_, std::move(mods), true), wait, clock_, secret_,
                                      patience_);
    host_->listen([connector = connector_] { return connector->accept(); });
    for (const sim::PlayerId empire : elsewhere) {
        host_->give_away(empire);
    }
    session_.guests = host_;
    OPENMOO2_LOG_INFO("app", "the game is open for {} people at other computers", elsewhere.size());
    return place;
}

void HostedGame::close() {
    if (!host_) {
        return;
    }
    OPENMOO2_LOG_INFO("app", "the network game is closed");
    host_->close();
    connector_->stop_listening();
    for (const auto& [empire, guest] : host_->guests()) {
        host_->take_back(empire);
    }
    if (session_.guests == host_) {
        session_.guests.reset();
    }
    host_.reset();
}

void HostedGame::frame() {
    if (host_) {
        host_->pump(clock_());
    }
}

ui::Transition HostedGame::goes_on(const std::string& name) {
    if (!host_ || !session_.save || human_at_computer(session_)) {
        return ui::Transition::stay();
    }
    if (!std::ranges::all_of(save::living_seats(*session_.save), &save::Seat::done)) {
        return ui::Transition::stay();
    }
    auto turn = open_next_player(session_, name);
    if (!turn) {
        OPENMOO2_LOG_ERROR("app", "the turn cannot begin: {}", turn.error());
        return ui::Transition::stay();
    }
    return ui::Transition::replace(std::move(*turn)).fading(true, false);
}

bool HostedGame::may_sit(sim::PlayerId empire) const {
    if (!host_) {
        return true;
    }
    return !table_.far(empire) && !human_at_computer(session_) && next_in_row(host_->told()) == empire;
}

// ---- the computer of a guest ----

JoinedGame::JoinedGame(Session& session, std::shared_ptr<net::Connector> connector, std::string place,
                       std::function<void()> meanwhile, NetClock clock, SeatSecret secret, std::vector<ListedPart> mods,
                       NetPatience patience)
    : session_(session), connector_(std::move(connector)), clock_(std::move(clock)) {
    guest_ = std::make_unique<NetGuest>([line = connector_, place = std::move(place)] { return line->connect(place); },
                                        make_game_list(session, std::move(mods), false),
                                        [this, meanwhile = std::move(meanwhile)] {
                                            meanwhile();
                                            return clock_();
                                        },
                                        secret, patience);
}

JoinedGame::~JoinedGame() {
    session_.door.reset();  // it speaks through this line
}

void JoinedGame::frame() {
    const net::Millis now = clock_();
    guest_->pump(now);
    if (guest_->here()) {
        if (!session_.door && guest_->empire()) {
            session_.door = std::make_shared<Door>(guest_->line(), *guest_->empire());
        }
        return;
    }
    if (!guest_->joining() && !guest_->final() && now >= again_at_) {
        again_at_ = now + kAgainEvery;
        guest_->start();
    }
}

// Until the next word comes he only knows the state from before he ended his turn: by that it is still his.
void JoinedGame::begins_waiting() {
    old_ = guest_->turn();
    old_until_ = clock_() + kStaleFor;
}

ui::Transition JoinedGame::goes_on(const std::string& name) {
    if (const NetQuestion* question = guest_->question()) {
        (void)guest_->reply(question->number, kNoBattleAnswer);
        return ui::Transition::stay();
    }
    const net::Millis now = clock_();
    const auto& turn = guest_->turn();
    if (!guest_->here() || !session_.door || !turn || turn->running || now < sit_at_ ||
        (turn == old_ && now < old_until_)) {
        return ui::Transition::stay();
    }
    // He plays already when his program has come back in the middle of his turn.
    const std::optional<std::uint8_t> next = turn->playing ? turn->playing : next_in_row(*turn);
    if (!next || *next != guest_->empire()) {
        return ui::Transition::stay();
    }
    auto map = take_far_seat(session_, name);
    if (!map) {
        constexpr net::Millis kAgain = 500;
        OPENMOO2_LOG_DEBUG("app", "he does not sit down yet: {}", map.error());
        sit_at_ = now + kAgain;
        return ui::Transition::stay();
    }
    return ui::Transition::replace(std::move(*map)).fading(true, true);
}

}  // namespace openmoo2::app
