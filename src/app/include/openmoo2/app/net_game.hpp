// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A network game in the running program (#2482, docs/design/network-step-5.md): at the computer that decides what
// listens, the table of the game and the host's end of the lines; at the one of a guest the end of his line and the
// door. The session holds it (Session::net_game), and the main loop gives it a moment in every round.
//
// What carries the packets is a net::Connector. Only the start options for headless tests make a network game yet.
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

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
    // The session has another game, just loaded: who sits elsewhere is in it before anything asks for that.
    virtual void game_changed() {}
    // A screen that waits for the others has opened ...
    virtual void begins_waiting() = 0;
    // ... and asks in every tick what comes next: `stay` as long as they play.
    [[nodiscard]] virtual ui::Transition goes_on(const std::string& name) = 0;
    // Whether somebody may sit down at this computer for `empire` now.
    [[nodiscard]] virtual bool may_sit(sim::PlayerId empire) const = 0;
    // This program is no part of it any more.
    [[nodiscard]] virtual bool over() const = 0;
};

// What the main loop does for it in every round.
void look_after_net_game(Session& session);
// The screen of a game whose seats were just given to people elsewhere, in the place of all that is open: that one does
// not know them yet.
void show_net_game(Session& session, ui::ScreenStack& screens, const std::string& name);

using NetClock = std::function<net::Millis()>;
// A clock that only goes forward.
[[nodiscard]] net::Millis steady_millis();
// Sixteen bytes nobody can guess, from the operating system. Throws std::exception when it has none.
[[nodiscard]] SeatSecret random_secret();

// The computer that decides.
class HostedGame final : public NetGame {
public:
    static constexpr net::Millis kTurnAgain = 5000;  // a turn out of a save that waits for a file is tried again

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
    void game_changed() override;
    // Also after a load, which has forgotten who sits elsewhere.
    void begins_waiting() override;
    // When everybody is through, the turn: the last one may have been somebody elsewhere. And another choice when a
    // seat is played here now, or not any more.
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    // By the row, and never while somebody plays.
    [[nodiscard]] bool may_sit(sim::PlayerId empire) const override;
    // After close() it stays: the screens that wait ask it once more.
    [[nodiscard]] bool over() const override { return false; }

private:
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::function<SeatSecret()> secret_;
    NetPatience patience_;
    HostTable table_;
    std::shared_ptr<NetHost> host_{};
    std::set<std::uint16_t> shown_{};  // who sat elsewhere when the screen that waits was made
    net::Millis turn_again_ = 0;
};

// The computer of a guest.
class JoinedGame final : public NetGame {
public:
    static constexpr net::Millis kAgainEvery = 2000;  // a broken line is made anew
    static constexpr net::Millis kStaleFor = 3000;    // goes_on()
    static constexpr net::Millis kShortBreak = 2000;  // so long an order waits for the line, then it is refused

    // `place`: where the other computer is. `meanwhile`: what the program does again and again while an order waits for
    // its answer; it has to let a little time pass. `secret`: that of an earlier run. Only from the main menu of the
    // Remake: with a running game of one's own, or in Classic, it is over at once (fault()). What the session still
    // knows of a game played before goes.
    JoinedGame(Session& session, std::shared_ptr<net::Connector> connector, std::string place,
               std::function<void()> meanwhile, NetClock clock = steady_millis, SeatSecret secret = {},
               std::vector<ListedPart> mods = {}, NetPatience patience = {});
    ~JoinedGame() override;

    [[nodiscard]] NetGuest& guest() noexcept { return *guest_; }
    [[nodiscard]] const std::string& fault() const noexcept { return fault_; }  // why it cannot begin

    void frame() override;
    void begins_waiting() override;
    // His map when it is his turn. The windows of a turn's questions come with piece 3: until then he says "nothing".
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    [[nodiscard]] bool may_sit(sim::PlayerId /*empire*/) const override { return false; }  // he has one seat
    [[nodiscard]] bool over() const override { return over_; }

private:
    [[nodiscard]] std::optional<Answer> ask(const Request& request);
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::unique_ptr<NetGuest> guest_;
    std::string fault_{};
    bool over_ = false;
    std::shared_ptr<const void> game_{};  // Session::own_files: another one, and he has loaded or begun his own game
    std::optional<net::Millis> gone_{};   // since when there is no line
    net::Millis again_at_ = 0;
    std::optional<TurnWord> old_{};  // what he had been told when he began to wait
    net::Millis old_until_ = 0, sit_at_ = 0;
};

}  // namespace openmoo2::app
