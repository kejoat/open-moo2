// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A network game in the running program (#2482, docs/design/network-step-5.md): at the computer that decides what
// listens, the table of the game and the host's end of the lines; at the one of a guest the end of his line and the
// door. The session holds it (Session::net_game), and the main loop gives it a moment in every round.
//
// What carries the packets is a net::Connector. Nothing in the program makes a network game yet; the tests do.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Everything here is called by the thread of the window.
class NetGame {
public:
    NetGame() = default;
    NetGame(const NetGame&) = delete;
    NetGame& operator=(const NetGame&) = delete;
    virtual ~NetGame() = default;

    // A moment for the lines, in every round of the main loop. It never waits.
    virtual void frame() = 0;
    // A screen that waits for the others has opened ...
    virtual void begins_waiting() = 0;
    // ... and asks in every tick what comes next: `stay` as long as they play.
    [[nodiscard]] virtual ui::Transition goes_on(const std::string& name) = 0;
    // Whether somebody may sit down at this computer for `empire` now.
    [[nodiscard]] virtual bool may_sit(sim::PlayerId empire) const = 0;
};

using NetClock = std::function<net::Millis()>;
// A clock that only goes forward.
[[nodiscard]] net::Millis steady_millis();
// Sixteen bytes nobody can guess, from the operating system. Throws std::exception when it has none.
[[nodiscard]] SeatSecret random_secret();

// The computer that decides.
class HostedGame final : public NetGame {
public:
    // `session` has to outlive it; it goes with Session::net_game at the latest.
    HostedGame(Session& session, std::shared_ptr<net::Connector> connector, NetClock clock = steady_millis,
               std::function<SeatSecret()> secret = random_secret, NetPatience patience = {});
    ~HostedGame() override;

    // From now on others can join, and the seats of `elsewhere` wait for them. Gives the place where; the error is a
    // sentence for the log, and nothing has changed then.
    [[nodiscard]] Expected<std::string, std::string> open(const std::vector<sim::PlayerId>& elsewhere,
                                                          std::vector<ListedPart> mods = {});
    // Everybody hears that the game is over here. The session goes on alone.
    void close();
    [[nodiscard]] NetHost* host() noexcept { return host_.get(); }  // null before open()

    void frame() override;
    void begins_waiting() override {}
    // When everybody is through, the turn: the last one may have been somebody elsewhere.
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    // By the row, and never while somebody plays.
    [[nodiscard]] bool may_sit(sim::PlayerId empire) const override;

private:
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::function<SeatSecret()> secret_;
    NetPatience patience_;
    HostTable table_;
    std::shared_ptr<NetHost> host_{};
};

// The computer of a guest.
class JoinedGame final : public NetGame {
public:
    static constexpr net::Millis kAgainEvery = 2000;  // a broken line is made anew
    static constexpr net::Millis kStaleFor = 3000;    // goes_on()

    // `place`: where the other computer is. `meanwhile`: what the program does again and again while an order waits for
    // its answer; it has to let a little time pass. `secret`: that of an earlier run.
    JoinedGame(Session& session, std::shared_ptr<net::Connector> connector, std::string place,
               std::function<void()> meanwhile, NetClock clock = steady_millis, SeatSecret secret = {},
               std::vector<ListedPart> mods = {}, NetPatience patience = {});
    ~JoinedGame() override;

    [[nodiscard]] NetGuest& guest() noexcept { return *guest_; }

    void frame() override;
    void begins_waiting() override;
    // His map when it is his turn. The windows of a turn's questions come with piece 3: until then he says "nothing".
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    [[nodiscard]] bool may_sit(sim::PlayerId /*empire*/) const override { return false; }  // he has one seat

private:
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::unique_ptr<NetGuest> guest_;
    net::Millis again_at_ = 0;
    std::optional<TurnWord> old_{};  // what he had been told when he began to wait
    net::Millis old_until_ = 0, sit_at_ = 0;
};

}  // namespace openmoo2::app
