// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two ends of a network game over a net::Connection (docs/design/network-messages.md section 6): `NetHost` stands
// between the lines of the guests and the HostTable, `NetGuest` between the Door of one person and his line. Both know
// nothing of what carries the packets, read no clock and start no thread.
//
// A line goes through: hello from both sides, the two lists, the seat, then requests, answers and questions. A line
// that breaks, or that brings anything that is no message of this moment, ends with a reason; the game and the other
// guests do not notice. The guest comes back with his secret and gets the same seat, the answer he missed and the
// question that waits for him.
//
// Nobody in the program makes one yet (step 5); the tests do.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/net/channel.hpp"
#include "openmoo2/net/connection.hpp"

namespace openmoo2::app {

// Lets a little time pass, looks after everything else of the program, and gives the time. Whoever waits calls it
// again and again.
using NetWait = std::function<net::Millis()>;

// How long somebody waits before he goes on without an answer.
struct NetPatience {
    net::Millis answer = 10'000;     // a request
    net::Millis join = 15'000;       // from the connection to the seat
    net::Millis question = 120'000;  // a question of the turn: then it counts as "nothing" (S97 comes with step 7)
    net::Millis council = 900'000;   // that of the council: statements and up to 12 votes are read before he votes
};

// The computer that decides.
class NetHost {
public:
    static constexpr std::size_t kMostAtTheDoor = 8;  // connections without a seat
    static constexpr int kMostRequestsPerSecond = 50;
    static constexpr int kMostMessagesAtOnce = 8;  // of one guest in one pump()

    // `table` has to live as long as something is called here. `secret`: 16 bytes nobody can guess, new ones every
    // time. `wait`: for the questions of a turn; it must call pump().
    NetHost(HostTable& table, GameList list, NetWait wait, std::function<SeatSecret()> secret,
            NetPatience patience = {});
    ~NetHost();
    NetHost(const NetHost&) = delete;
    NetHost& operator=(const NetHost&) = delete;

    // This seat waits for a guest from now on; and it is no longer one for a guest.
    void give_away(sim::PlayerId empire);
    void take_back(sim::PlayerId empire);

    // Somebody has come (net::Connector::accept).
    void arrived(std::unique_ptr<net::Connection> line, net::Millis now);
    // Reads and answers what is there. To be called often.
    void pump(net::Millis now);
    // Tells all guests where the game stands.
    void tell(const TurnWord& turn, net::Millis now);
    // The host stops: every guest hears it.
    void close();

    struct Guest {
        bool here = false;                  // a line stands, and he sits on his seat
        net::Ended ended = net::Ended::no;  // why his last line ended
    };
    [[nodiscard]] std::map<sim::PlayerId, Guest> guests() const;
    // The connections that have ended without a seat, the last ones: why, and what differed.
    struct Refused {
        net::Ended why = net::Ended::no;
        Hello hello{};
        std::vector<ListDifference> differences{};
    };
    [[nodiscard]] const std::vector<Refused>& refused() const noexcept { return refused_; }

private:
    struct Line;
    struct Open;  // the question that waits
    struct Seat {
        SeatSecret secret{};
        // The guest has said something since he got the secret. Before that nobody knows whether it has reached him,
        // and once his line is gone the seat is free again.
        bool taken = false;
        net::Ended ended = net::Ended::no;  // why his last line ended
    };
    void look_after(Line& line, net::Millis now);
    void take(Line& line, const net::Message& message, net::Millis now);
    void take_seat(Line& line, const SeatWord& word, net::Millis now);
    void answer_held(Line& line, net::Millis now);
    void ask_open(net::Millis now);
    [[nodiscard]] std::pair<int, int> ask(sim::PlayerId empire, const TurnQuestion& question);
    void send(Line& line, NetKind kind, NetBytes bytes, net::Millis now);
    void forget_ended();
    [[nodiscard]] Line* line_of(sim::PlayerId empire) const;

    HostTable& table_;
    GameList list_;
    NetWait wait_;
    std::function<SeatSecret()> secret_;
    NetPatience patience_;
    std::vector<std::unique_ptr<Line>> lines_{};
    std::map<sim::PlayerId, Seat> seats_{};
    std::unique_ptr<Open> open_{};
    std::uint32_t questions_ = 0;         // the number of the last question
    std::uint32_t before_questions_ = 0;  // and the one before the first
    std::vector<Refused> refused_{};
    net::Millis now_ = 0;
    std::shared_ptr<NetHost*> self_ = std::make_shared<NetHost*>(this);  // for the table's questions
};

// The program of a guest.
class NetGuest {
public:
    using Connect = std::function<std::unique_ptr<net::Connection>()>;

    // `secret`: that of an earlier run of the program, zeros = he is new.
    NetGuest(Connect connect, GameList list, NetWait wait, SeatSecret secret = {}, NetPatience patience = {});
    ~NetGuest();
    NetGuest(const NetGuest&) = delete;
    NetGuest& operator=(const NetGuest&) = delete;

    // Connects, compares, sits down; at once when that has happened. False: ended() and differences() say why.
    [[nodiscard]] bool join();
    // For the Door: a request there, its answer back. A line that is cut is made anew.
    [[nodiscard]] Line line();
    // Signs of life, questions of the turn, news of the others. To be called often while no request is open, also while
    // a window with a question is.
    void pump(net::Millis now);
    // The question of the turn that waits for the person here; null = none. It stays the same after a cut. A newer one
    // takes its place, and it goes when the turn is over: whoever shows it looks again and again.
    [[nodiscard]] const NetQuestion* question() const noexcept { return question_ ? &*question_ : nullptr; }
    // His answer. False: that question is not open any more. Without a line it is said once he is back.
    bool reply(std::uint32_t number, std::pair<int, int> answer);
    // He goes; he can come back with his secret.
    void leave();

    [[nodiscard]] bool here() const noexcept;
    [[nodiscard]] std::optional<sim::PlayerId> empire() const noexcept { return empire_; }
    [[nodiscard]] const SeatSecret& secret() const noexcept { return secret_; }  // to be kept for the next run
    [[nodiscard]] net::Ended ended() const noexcept { return ended_; }
    // Another try would end alike: other programs, other rules, no seat, or he sits at another computer now.
    [[nodiscard]] bool final() const noexcept;
    [[nodiscard]] const std::optional<Hello>& host() const noexcept { return host_; }  // the program at the other end
    [[nodiscard]] const std::vector<ListDifference>& differences() const noexcept { return differences_; }
    [[nodiscard]] const std::optional<TurnWord>& turn() const noexcept { return turn_; }

private:
    [[nodiscard]] std::optional<Answer> ask_host(const Request& request);
    void take(const net::Message& message, net::Millis now);
    void send(NetKind kind, NetBytes bytes, net::Millis now);

    enum class Stage : std::uint8_t { hello, list, seat, playing };
    Connect connect_;
    GameList list_;
    NetWait wait_;
    SeatSecret secret_;
    NetPatience patience_;
    std::unique_ptr<net::Channel> channel_{};
    Stage stage_ = Stage::hello;
    CopyMemory copies_{};
    std::optional<Answer> answer_{};
    int open_requests_ = 0;  // sent over this line, and their answers not here yet
    std::optional<NetQuestion> question_{};
    std::optional<NetReply> replied_{};  // to the last question
    Sha256Digest mark_{};                // of the last question
    std::optional<sim::PlayerId> empire_{};
    std::optional<Hello> host_{};
    std::optional<TurnWord> turn_{};
    std::vector<ListDifference> differences_{};
    net::Ended ended_ = net::Ended::no;
    net::Millis now_ = 0;
};

// Whether the connection ended for a reason that stays the same at the next try.
[[nodiscard]] bool is_final(net::Ended why) noexcept;

}  // namespace openmoo2::app
