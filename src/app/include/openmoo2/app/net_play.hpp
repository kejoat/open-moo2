// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two ends of a network game over a net::Connection (docs/design/network-messages.md section 6): `NetHost` stands
// between the lines of the guests and the HostTable, `NetGuest` between the Door of one person and his line. Both know
// nothing of what carries the packets, read no clock and start no thread.
//
// Before the first message both sides prove to each other that they know the same: the code of a seat, or later the
// secret that took its place (net/word_door.hpp). There is no way around that, and a line belongs to the seat it has
// proved. Then it goes through: hello from both sides, the two lists, the seat, then requests, answers and questions. A
// line that breaks, or that brings anything that is no message of this moment, ends with a reason; the game and the
// other guests do not notice. The guest comes back with his secret and gets the same seat, the answer he missed and the
// question that waits for him.
//
// The host looks after its lines at every moment (docs/design/network-step-5.md section 2): between two turns out of
// pump(), during one as the turn's TurnGuests. Only one thread calls it, that of the window.
//
// HostedGame and JoinedGame in net_game.hpp use these ends.
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/app/net_room.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/net/channel.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/net/word_door.hpp"

namespace openmoo2::app {

// What opens a seat: the eight letters of its code, or the secret of 32 bytes that takes their place once its person is
// in. Empty = nothing. Never into a log, a save or a message.
using SeatKey = net::Known;

// Sixteen bytes of chance, such as for the number of a game. They open nothing.
using Luck = std::array<std::uint8_t, 16>;

// What a line can tell and do besides carrying packets. Without `address` all lines count as coming from one place.
struct LineWays {
    net::WordHost::Address address{};
    net::LineGrows grow{};  // the proof is there: from now on large packets may come
};

// Lets a little time pass, looks after everything else of the program, and gives the time. Whoever waits calls it
// again and again.
using NetWait = std::function<net::Millis()>;

// How long somebody waits before he goes on without an answer. S97, the time a group sets, comes with step 7.
struct NetPatience {
    net::Millis answer = 10'000;     // a request
    net::Millis hello = 3'000;       // from the connection to the first word
    net::Millis join = 15'000;       // from the connection to the seat, and to the sign that it has arrived
    net::Millis question = 120'000;  // a question of the turn: then it counts as "nothing"
    net::Millis window = 15'000;     // more for each window he may still have to read before it ...
    net::Millis windows = 120'000;   // ... and at most so much for all of them
    net::Millis person = 300'000;    // all questions of one person in one turn; then each counts as "nothing" at once
    net::Millis council = 900'000;   // that of the council, for itself: statements and up to 12 votes are read before
};

// The computer that decides.
class NetHost final : public TurnGuests {
public:
    static constexpr int kMostRequestsPerSecond = 50;
    static constexpr int kMostMessagesAtOnce = 8;  // of one guest in one pump()
    // Bytes that one seat may say at once, and in a second after that, over all its lines. In a turn an honest program
    // says at most twice 2 MiB, its own notes and log; each message costs this computer the reading.
    static constexpr std::int64_t kMostSaid = std::int64_t{8} << 20U, kSaidPerSecond = std::int64_t{256} << 10U;
    // What waits for one person of the windows that only tell something; beyond it the oldest go.
    static constexpr std::size_t kMostWindows = 64, kMostWindowBytes = std::size_t{32} << 20U;
    // What is sent to one person of windows and questions: so many at once, then one for each time. Less than a guest
    // takes (NetGuest::kMostQuestions), so that an honest host never breaks a line.
    static constexpr int kMostAtOnce = 100;
    static constexpr net::Millis kWindowEvery = 600;

    // `table` has to live as long as something is called here. `clock` gives the time and does nothing else. `luck`:
    // where the numbers of the questions and games begin. `wait`: for the questions of a turn that runs without windows
    // (HostTable::hooks); it must call pump().
    NetHost(HostTable& table, GameList list, NetWait wait, std::function<net::Millis()> clock, const Luck& luck,
            NetPatience patience = {});
    ~NetHost() override;
    NetHost(const NetHost&) = delete;
    NetHost& operator=(const NetHost&) = delete;

    // This seat waits for a guest from now on; and it is no longer one for a guest.
    // `kept`: the secret of whoever had it before this program was started (SeatStore): he is gone and may come back;
    // empty, or one that can be none = the seat is free and has a code.
    void give_away(sim::PlayerId empire, const SeatKey& kept = {});
    // `why`: what the guest there hears.
    void take_back(sim::PlayerId empire, net::Ended why = net::Ended::no_seat);
    // In a game whose load is not over yet, or that could not be loaded: whoever sits elsewhere by this host's seats,
    // or will in the new game, sits there for the table, too. No seat and no line changes.
    void sits_elsewhere(sim::PlayerId empire) { give_to_line(empire); }
    void chairs_again();
    // The list from now on: another game, other mods. Whoever sits there stays.
    void compare_with(GameList list) { list_ = std::move(list); }
    // NEW CODE: whoever had the seat or its code has it no more, and it is free for somebody new. False: he sits there
    // now, or it is no seat of a guest.
    bool offer_anew(sim::PlayerId empire);
    // The code of a free seat, to be read out to one person; nothing = somebody has the seat, or the offer is closed
    // after too many wrong codes.
    [[nodiscard]] std::optional<std::string> code(sim::PlayerId empire) const;
    // The secrets of the seats that somebody has, for the next start. Never into a log or a save.
    [[nodiscard]] std::map<sim::PlayerId, SeatKey> secrets() const;
    // Somebody here plays for a person who is gone (S186). The seat stays theirs: they come back with their secret, get
    // it as soon as nobody sits at the game for them and no turn runs, and hear in which turns somebody played. `free`:
    // also when nobody has the seat, which waits for somebody new meanwhile (S206). False: somebody is on the line, or
    // it is no seat of a guest. Never while the turn's thread works: it reads who sits where.
    bool play_here(sim::PlayerId empire, bool free = false);

    // While the people gather in the room (`on`) nobody sits down at the game, also not whoever comes back; everybody
    // hears that it has not begun. Between two turns only.
    // `only_here`: nobody hears of it yet.
    void gather(bool on, bool only_here = false);
    [[nodiscard]] bool gathers() const noexcept { return gathers_; }

    // The people gathered for a game that is made now (HostTable::next_game): every seat gets the number of its empire.
    // The lines hear of it with tell_empires(), or never, when the game could not be opened and the numbers go back.
    void renumber(const std::map<sim::PlayerId, sim::PlayerId>& to);
    // Everybody on a seat hears which empire they play, and where the game stands.
    void tell_empires();

    // Who has come is asked for in every pump(), so also while a turn is calculated (net::Connector::accept).
    void listen(std::function<std::unique_ptr<net::Connection>()> next, LineWays ways = {}) {
        door_.next = std::move(next);
        ways_ = std::move(ways);
    }
    // Everything that was told to somebody has arrived.
    [[nodiscard]] bool all_said() const;
    // Whoever comes from farther away and has not shown a code or a secret yet goes. Nobody loses a seat.
    void only(net::Reach most) { words_.only(most); }
    // Reads and answers what is there, and tells everybody where the game stands when that has changed. To be called
    // often. Nothing of the game is touched while a turn runs.
    void pump(net::Millis now);
    // Where the game stands now, for whoever asks told() before the next pump(). `only_here`: nobody else hears of it
    // yet.
    void look_anew(bool only_here = false);

    // A turn with windows. Requests wait until it is over.
    void turn_comes() override;
    [[nodiscard]] int turn_begins() override;
    void turn_over(int turn) override;
    void look_after() noexcept override;
    [[nodiscard]] bool takes(const BattleQuestion& q) override;
    [[nodiscard]] std::uint64_t take_report_number(sim::PlayerId empire) override;
    [[nodiscard]] const std::string& fault() const override { return fault_; }
    void waits_here(std::optional<sim::PlayerId> person) override;
    void opens_here(bool council) override;
    void closes_here() override;
    [[nodiscard]] bool here_is_over() const override;
    [[nodiscard]] std::optional<std::pair<int, int>> said() override;
    [[nodiscard]] bool waits() const override;
    // Who is asked now and since when, for the console; and the end of that wait: he counts as gone for this turn.
    struct Asked {
        sim::PlayerId empire = 0;
        net::Millis since = 0;
        std::uint32_t question = 0;  // its number, 0 = he is not asked any more in this turn
    };
    [[nodiscard]] std::optional<Asked> asked() const;
    void do_not_wait();
    // The host stops: every guest hears it, and no question waits any more. pump() goes on looking who has come,
    // because a library may need that for its last words, and sends everybody away.
    void close();

    struct Guest {
        bool here = false;                  // a line stands, and he sits on his seat
        bool stand_in = false;              // somebody at this computer plays for him
        net::Ended ended = net::Ended::no;  // why his last line ended
    };
    [[nodiscard]] std::map<sim::PlayerId, Guest> guests() const;
    [[nodiscard]] const TurnWord& told() const noexcept { return word_; }  // what everybody has heard last
    // The connections that have proved a seat and ended before they sat there, the last ones: why, and what differed.
    struct Refused {
        net::Ended why = net::Ended::no;
        Hello hello{};
        std::vector<ListDifference> differences{};
        net::Millis at = 0;
    };
    [[nodiscard]] const std::vector<Refused>& refused() const noexcept { return refused_; }
    // The host's room now. During a turn only the lines change, the players come from before the turn.
    [[nodiscard]] NetRoom waiting_room() const;

private:
    struct Line;
    struct Open;  // the question that waits
    void arrived(std::unique_ptr<net::Connection> line, net::Millis now);
    // What WordHost asks for the next line. A host calls nobody.
    struct Below final : net::Connector {
        Expected<std::string, std::string> listen() override { return std::string{}; }
        void stop_listening() override {}
        std::unique_ptr<net::Connection> accept() override { return next ? next() : nullptr; }
        std::unique_ptr<net::Connection> connect(const std::string& /*place*/) override { return nullptr; }
        std::function<std::unique_ptr<net::Connection>()> next{};
    };
    struct Seat {
        // Its number at the door. Whoever the seat is offered to next gets another one, so a line of before never
        // counts for it. What is known of its code and its secret stands in `words_` alone.
        int door = 0;
        // Somebody has sat there: he has heard that the seat is his.
        bool confirmed = false;
        std::optional<net::Millis> gone_since{};
        bool other_data = false;
        net::Ended ended = net::Ended::no;    // why his last line ended
        bool stand_in = false;                // play_here()
        std::vector<std::uint32_t> played{};  // the turns in which somebody played for him, until he has heard of them
        std::uint32_t heard = 0;              // the last question for which his answer counted
        std::int64_t may_say = kMostSaid;     // kMostSaid, as it was ...
        net::Millis may_say_at = 0;           // ... at this time
        bool person = true;                   // in this game a person plays the empire (HostTable::has_person)
    };
    void look_after(Line& line, net::Millis now);
    void give_to_line(sim::PlayerId empire);
    static void note_stand_in(Seat& seat, std::uint32_t stardate);
    void take(Line& line, const net::Message& message, net::Millis now);
    void take_seat(Line& line, net::Millis now);
    [[nodiscard]] bool may_say(const Line& line, std::size_t bytes, net::Millis now);
    void send_seat(Line& line, net::Millis now);
    void answer_held(Line& line, net::Millis now);
    void look_at_choice(Line& line, net::Millis now);
    [[nodiscard]] RoomWord room_for_guest(const Line& line, const NetRoom& room) const;
    void tell_room(Line& line, const NetRoom& room, net::Millis now);
    // The windows and the question that wait for the guest of this line, one after the other.
    void send_waiting(Line& line, net::Millis now);
    void tell_stand(net::Millis now, bool only_here = false);
    [[nodiscard]] bool has_seat(const Line& line) const;
    void offer(Seat& seat, const SeatKey& kept = {});
    [[nodiscard]] bool has_person(const Seat& seat) const;  // its code was used, or its secret was kept
    void tell(Line& line, net::Millis now);
    [[nodiscard]] bool is_behind(sim::PlayerId empire) const;
    [[nodiscard]] TurnWord word_for(sim::PlayerId empire) const;
    void note_seat(const Line& line);
    [[nodiscard]] bool means_now(const Request::Sit& sit);  // the turn he means is the one that is played now
    [[nodiscard]] std::uint32_t number_of_game() const;     // TurnWord::game
    void show(sim::PlayerId empire, TurnQuestion question);
    void begin(sim::PlayerId empire, std::optional<TurnQuestion> question, bool council);
    [[nodiscard]] std::optional<std::pair<int, int>> look();
    [[nodiscard]] std::pair<int, int> ask(sim::PlayerId empire, const TurnQuestion& question);
    void send(Line& line, NetKind kind, NetBytes bytes, net::Millis now);
    void forget_ended();
    void remember_refusal(Refused refusal);
    [[nodiscard]] Line* line_of(sim::PlayerId empire) const;
    [[nodiscard]] bool comes(const Seat& seat) const;  // a line that has proved it stands, seated or not

    HostTable& table_;
    GameList list_;
    NetWait wait_;
    std::function<net::Millis()> clock_;
    NetPatience patience_;
    Below door_{};
    LineWays ways_{};
    net::WordHost words_;
    int doors_ = 0;  // Seat::door of the last one
    std::vector<std::unique_ptr<Line>> lines_{};
    std::map<sim::PlayerId, Seat> seats_{};
    std::unique_ptr<Open> open_{};
    std::map<sim::PlayerId, std::deque<NetQuestion>> windows_{};  // that only tell something and have not arrived yet
    std::map<sim::PlayerId, std::uint64_t> report_numbers_{};
    std::uint32_t questions_ = 0;  // the number of the last question or window
    // What one person has used of his time in this turn.
    struct InTurn {
        net::Millis used = 0;
        int unread = 0;       // windows sent since his last answer
        bool silent = false;  // he let a question run out: not asked again before he has come back
    };
    std::map<sim::PlayerId, InTurn> in_turn_{};
    // The same for the person at this computer; it counts only while a guest is on the line.
    struct Here {
        bool open = false, council = false;
        net::Millis window = 0, turn = 0;  // used by the open window, and by all of the turn
    };
    Here here_{};
    // What may be sent to one person now.
    struct Room {
        int left = kMostAtOnce;
        net::Millis since = 0;
    };
    std::map<sim::PlayerId, Room> rooms_{};
    bool closed_ = false;                        // close()
    bool gathers_ = false;                       // gather()
    bool running_ = false;                       // a turn with windows
    HostTable::Roster before_turn_{};            // for the room while the turn owns the game
    int turns_ = 0;                              // their number
    std::optional<sim::PlayerId> waits_here_{};  // the turn waits for this person at this computer
    std::string fault_{};
    std::optional<std::pair<int, int>> told_{};  // the turn goes on: what it asked only told something
    TurnWord word_{};                            // what everybody has been told last
    int games_ = 0;                              // HostTable::games()
    std::uint32_t first_game_ = 0;               // where the numbers of the games begin
    std::vector<Refused> refused_{};
    net::Millis now_ = 0;
    std::shared_ptr<NetHost*> self_ = std::make_shared<NetHost*>(this);  // for the table's questions
};

// The program of a guest.
class NetGuest {
public:
    using Connect = std::function<std::unique_ptr<net::Connection>()>;

    // `key`: the code somebody has read out to him, or the secret of his seat from an earlier run. Without one nobody
    // is called. `grow`: LineWays::grow.
    NetGuest(Connect connect, GameList list, NetWait wait, const SeatKey& key, NetPatience patience = {},
             net::LineGrows grow = {});
    ~NetGuest();
    NetGuest(const NetGuest&) = delete;
    NetGuest& operator=(const NetGuest&) = delete;

    // Connects, compares, sits down; at once when that has happened. False: ended() and differences() say why.
    [[nodiscard]] bool join();
    // The same without waiting: it only begins, and pump() goes on with it. False: there is no line at all.
    bool start();
    [[nodiscard]] bool joining() const noexcept;
    // The list for the next start().
    void compare_with(GameList list) { list_ = std::move(list); }
    // For the Door: a request there, its answer back. A line that is cut is made anew.
    [[nodiscard]] Line line();
    // Signs of life, questions of the turn, news of the others. To be called often while no request is open, also while
    // a window with a question is.
    void pump(net::Millis now);
    // The next window of the turn for the person here; null = none. Those that only tell something come in their order
    // and wait until he has read them. The question the turn waits with comes behind them and stays the same after a
    // cut; a newer one takes its place, and it goes when the turn does not wait for it any more: whoever shows it looks
    // again and again.
    [[nodiscard]] const NetQuestion* question() const noexcept { return row_.empty() ? nullptr : &row_.front(); }
    // Lets the time pass that a request lets pass while it waits.
    [[nodiscard]] net::Millis wait() { return wait_(); }
    // His answer; any number for a window that only tells something. False: that one is not the next any more. Without
    // a line it is said once he is back.
    bool reply(std::uint32_t number, std::pair<int, int> answer);
    // He goes; he can come back with his secret.
    void leave();
    // The seat of an earlier run is none of this game, or the code was wrong: with another key.
    void begin_anew(const SeatKey& key);

    [[nodiscard]] bool here() const noexcept;
    [[nodiscard]] std::optional<sim::PlayerId> empire() const noexcept { return empire_; }
    // Whether he has had a seat since his program was started, also in a game that was not made yet.
    [[nodiscard]] bool seated() const noexcept { return seated_; }
    // To be kept for the next run; empty = his code has not been accepted yet.
    [[nodiscard]] SeatKey secret() const { return words_.secret().value_or(SeatKey{}); }
    [[nodiscard]] net::Ended ended() const noexcept { return ended_; }
    // His secret was refused before any message. Nobody has proved that it was the host who said so: it can as well be
    // somebody in between. So the secret stays, and his program goes on trying, seldom.
    [[nodiscard]] bool refused_at_door() const;
    // Another try would end alike: other programs, other rules, no seat, or he sits at another computer now.
    [[nodiscard]] bool final() const noexcept;
    // The other side has said goodbye: the game was closed there. Until the next start().
    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] const std::optional<Hello>& host() const noexcept { return host_; }  // the program at the other end
    [[nodiscard]] const std::vector<ListDifference>& differences() const noexcept { return differences_; }
    [[nodiscard]] const std::optional<TurnWord>& turn() const noexcept { return turn_; }
    // The turns (stardate x 10) in which somebody at the host played for him while he was gone, until he has read them.
    [[nodiscard]] const std::vector<std::uint32_t>& played() const noexcept { return played_; }
    void forget_played() noexcept { played_.clear(); }
    // The room as the other computer has told it last over this line, while the people gather there; else nothing.
    [[nodiscard]] const std::optional<RoomWord>& room() const noexcept { return gathering_; }
    // His choice of race, name and banner. It goes again over a new line until the other computer has looked at it.
    void choose(const NewGameChoices& choice, DataLanguage letters);
    [[nodiscard]] bool choice_waits() const noexcept { return choice_.has_value(); }
    // The switches of the game at the other computer, out of its list: the sheet of a race goes by them.
    [[nodiscard]] const std::vector<std::string>& switches() const noexcept { return switches_; }
    // What came of it. Once.
    [[nodiscard]] std::optional<GameToBe::Verdict> take_verdict() noexcept {
        return std::exchange(verdict_, std::nullopt);
    }
    // Whether he may sit down now: it is his turn, nobody plays for him, and he has read all windows of the last one.
    [[nodiscard]] bool may_sit() const;
    // Whether an answer of his came too late. True once.
    [[nodiscard]] bool take_missed() noexcept { return std::exchange(missed_, false); }

private:
    [[nodiscard]] std::optional<Answer> ask_host(const Request& request);
    void take(const net::Message& message, net::Millis now);
    void take_question(NetQuestion question, net::Millis now);
    void take_turn(TurnWord turn);
    void note_played(std::uint32_t stardate);
    [[nodiscard]] bool asked() const noexcept;  // the turn waits for the person here
    void forget_question();
    void forget_reply();
    void send(NetKind kind, NetBytes bytes, net::Millis now);
    [[nodiscard]] net::Ended why_ended(net::Ended seen) const;
    void use(const SeatKey& key);
    // What WordGuest asks for a line. A guest listens to nobody.
    struct Below final : net::Connector {
        explicit Below(Connect c) : connect_(std::move(c)) {}
        Expected<std::string, std::string> listen() override { return Unexpected<std::string>{"a guest"}; }
        void stop_listening() override {}
        std::unique_ptr<net::Connection> accept() override { return nullptr; }
        std::unique_ptr<net::Connection> connect(const std::string& /*place*/) override {
            return connect_ ? connect_() : nullptr;
        }
        Connect connect_;
    };

    // Windows a host may send: so many at once, then one for each time. Each costs the reading of a copy.
    static constexpr int kMostQuestions = 128;
    static constexpr net::Millis kQuestionEvery = 500;
    static constexpr std::size_t kMostRow = NetHost::kMostWindows, kMostRowBytes = 2 * NetHost::kMostWindowBytes;

    enum class Stage : std::uint8_t { hello, list, seat, playing };
    net::Millis join_until_ = 0;
    Below door_;
    GameList list_;
    NetWait wait_;
    NetPatience patience_;
    net::WordGuest words_;
    std::unique_ptr<net::Channel> channel_{};
    Stage stage_ = Stage::hello;
    CopyMemory copies_{};
    std::optional<Answer> answer_{};
    int open_requests_ = 0;              // sent over this line, and their answers not here yet
    std::deque<NetQuestion> row_{};      // the windows of the turn; the one it waits with is the last
    std::deque<std::uint32_t> known_{};  // numbers of the last windows that only told something
    int room_ = kMostQuestions;          // questions that may come now
    net::Millis room_since_ = 0;
    std::optional<NetReply> replied_{};  // to the last question
    bool missed_ = false;                // take_missed()
    Sha256Digest mark_{};                // of the last question
    std::optional<sim::PlayerId> empire_{};
    bool seated_ = false;
    std::optional<Hello> host_{};
    std::optional<TurnWord> turn_{};
    std::vector<std::uint32_t> played_{};
    std::optional<RoomWord> gathering_{};
    std::optional<ChoiceWord> choice_{};  // that nobody there has looked at yet
    std::uint32_t choices_ = 0;
    std::vector<std::string> switches_{};
    std::optional<GameToBe::Verdict> verdict_{};
    std::vector<ListDifference> differences_{};
    net::Ended ended_ = net::Ended::no;
    bool closed_ = false;
    net::Millis now_ = 0;
};

// Whether the connection ended for a reason that stays the same at the next try.
[[nodiscard]] bool is_final(net::Ended why) noexcept;

}  // namespace openmoo2::app
