// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A network game in the running program (#2482, docs/design/network-step-5.md): at the computer that decides what
// listens, the table of the game and the host's end of the lines; at the one of a guest the end of his line and the
// door. The session holds it (Session::net_game), and the main loop gives it a moment in every round.
//
// What carries the packets is a net::Connector. Only the start options for headless tests make a network game yet.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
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
    // What the console says about the others while somebody waits for them.
    [[nodiscard]] virtual ui::OthersView others() const = 0;
    // What the console says below the list (UTF-8), "" = nothing.
    [[nodiscard]] virtual std::string news() const { return {}; }
    // One sentence (UTF-8) over whatever is open, as long as there is no connection; "" = there is one.
    [[nodiscard]] virtual std::string sign() const { return {}; }
    // What has to be shown now, whatever is open; asked in every round of the main loop.
    [[nodiscard]] virtual std::optional<ui::Transition> calls() { return std::nullopt; }
    // Whether the other computer has loaded or begun another game since the person of this program sat down last.
    [[nodiscard]] virtual bool another_state() const { return false; }
    // The end of the game is shown now; it is still in the session.
    virtual void game_ended() {}
    // This program is no part of it any more.
    [[nodiscard]] virtual bool over() const = 0;
};

// What the main loop does for it in every round. `screens`: those of the program; without them nothing is shown.
void look_after_net_game(Session& session, ui::ScreenStack* screens = nullptr);
// The screen of a game whose seats were just given to people elsewhere, in the place of all that is open: that one does
// not know them yet.
void show_net_game(Session& session, ui::ScreenStack& screens, const std::string& name);

using NetClock = std::function<net::Millis()>;
// A clock that only goes forward.
[[nodiscard]] net::Millis steady_millis();
// From the operating system. Throws std::exception when it has none.
[[nodiscard]] Luck random_luck();

// What this program compares before people play together (S51): its rules, and the mods that are switched on now
// (Session::mods_on, #2878). `hosts`: with the rules of the running game.
[[nodiscard]] GameList list_of_program(const Session& session, bool hosts);

// The addresses of this computer, for a game that is open for other computers (#2595). Unset: for this one alone.
struct HomeWays {
    // The cards at whose address a game may be open, the most likely one first (net::own_cards).
    std::function<std::vector<net::Card>(net::Reach most)> cards{};
    // From now on the game is open there, and others may come from so far (net::LibraryConnector::open_at).
    std::function<Expected<std::string, std::string>(std::uint32_t address, net::Reach most)> open_at{};
};

// The computer that decides.
class HostedGame final : public NetGame {
public:
    static constexpr net::Millis kLookForAddress = 10'000;  // whether this computer has got another one
    static constexpr net::Millis kMovedFor = 600'000;       // so long the room says that it has, or who may not join
    static constexpr net::Millis kLastWords = 1500;         // the lines after the end of the game, at most
    static constexpr net::Millis kTurnAgain = 5000;         // a turn out of a save that waits for a file is tried again
    static constexpr net::Millis kKeepAgain = 5000;         // seats that could not be written

    // `session` has to outlive it; it goes with Session::net_game at the latest.
    HostedGame(Session& session, std::shared_ptr<net::Connector> connector, NetClock clock = steady_millis,
               std::function<Luck()> luck = random_luck, NetPatience patience = {});
    ~HostedGame() override;
    // What the lines of this connector can tell; before open().
    void know_lines(LineWays ways) { ways_ = std::move(ways); }

    // The addresses of this computer; before open(). A game begins with its home network alone, each time.
    void find_addresses(HomeWays ways) { home_ = std::move(ways); }
    struct Where {
        std::vector<std::uint32_t> addresses{};  // to choose from
        std::uint32_t chosen = 0;
        bool others = false;  // people of other homes may come. Never kept for the next game
        bool lost = false;    // the chosen one is gone, and none of its network has come: the person chooses
        bool failed = false;  // it could not be opened at the address it should be; tried again and again
    };
    [[nodiscard]] const Where& where() const noexcept { return where_; }
    // Another address, or other people, as the person here wants it. One that goes with the switch gives way to the
    // last one at home; is that gone, too, then nothing is open until the person has chosen: never into another network
    // by itself. The error is a sentence for the log; the game goes on where it was then. People of other homes are
    // kept out from that moment on all the same.
    [[nodiscard]] Expected<std::string, std::string> open_at(std::uint32_t address, bool others);

    // Where the secrets of the seats wait for the next start; before open(). Without it nothing is kept.
    void keep_seats_in(std::shared_ptr<SeatStore> store) { store_ = std::move(store); }
    // From now on others can join, and the seats of `elsewhere` wait for them. Gives the place where; the error is a
    // sentence for the log, and nothing has changed then. `gathers`: nobody plays before begin().
    [[nodiscard]] Expected<std::string, std::string> open(const std::vector<sim::PlayerId>& elsewhere,
                                                          bool gathers = false);
    // The same for a new game that is made when everybody is there and has chosen a race (#2877). Nothing of a game
    // played before stays in the session. The first seat is played here, all others wait for somebody elsewhere.
    [[nodiscard]] Expected<std::string, std::string> open_for(std::shared_ptr<GameToBe> next);
    // That game; null = the one of the session counts.
    [[nodiscard]] const std::shared_ptr<GameToBe>& next_game() const noexcept { return table_.next_game(); }
    // BEGIN: makes it, and everybody keeps the seat and its secret. Gives its first screen. When it cannot be made,
    // the error says why, and the room is as it was.
    [[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> make();
    // One more seat, and a computer player in the place of one: whoever sits there hears that it is gone.
    void add_seat();
    void remove_seat(sim::PlayerId seat);
    // The people are there: whoever is next may play.
    void begin();
    [[nodiscard]] const std::string& place() const noexcept { return place_; }  // where others join
    [[nodiscard]] net::Millis now() const { return clock_(); }
    // Everybody hears that the game is over here. The session goes on alone.
    void close();
    // The same when the person here leaves the game: over() from then on, so the main loop lets go of it.
    void close_for_good();
    [[nodiscard]] NetHost* host() noexcept { return host_.get(); }  // null before open()
    // NetHost::waiting_room(), and whether the seats are kept for the next start. Empty before open().
    [[nodiscard]] NetRoom waiting_room() const;

    void frame() override;
    void game_changed() override;
    void game_ended() override;  // nobody comes back to it: its secrets go
    // Also after a load, which has forgotten who sits elsewhere.
    void begins_waiting() override;
    // When everybody is through, the turn: the last one may have been somebody elsewhere. And another choice when
    // somebody here is next now, or not any more.
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    // By the row, and never while somebody plays.
    [[nodiscard]] bool may_sit(sim::PlayerId empire) const override;
    [[nodiscard]] ui::OthersView others() const override;
    // Why somebody could not join, for a while after it has happened. The room says it longer.
    static constexpr net::Millis kRefusalFor = 60'000;
    [[nodiscard]] std::string news() const override;
    // After close() it stays: the screens that wait ask it once more.
    [[nodiscard]] bool over() const override { return left_; }

private:
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::function<Luck()> luck_;
    NetPatience patience_;
    LineWays ways_{};
    HostTable table_;
    std::shared_ptr<NetHost> host_{};
    std::string place_{};
    bool left_ = false;  // close_for_good()
    std::shared_ptr<SeatStore> store_{};
    std::pair<std::string, SeatStore::Seats> kept_{};  // what the store has got last: the number of the game, its seats
    bool unkept_ = false;                              // the last try has failed ...
    net::Millis keep_again_ = 0;                       // ... and the next one waits until then
    crash::StacksOnly no_secret_in_a_report_{};
    // Whose seats are at other computers in a game that was just loaded or begun, with their secrets; empty = free. The
    // lines and the seats change with the next frame(): until then the load can still fail, and nothing has happened.
    struct NewSeats {
        std::shared_ptr<const void> game{};  // Session::own_files
        bool same = false;                   // another state of the game that was open: everybody keeps the seat
        SeatStore::Seats seats{};
    };
    std::optional<NewSeats> new_seats_{};
    std::string seats_of_{};  // the number of the game that the seats of host_ belong to
    bool may_return_ = false;
    HomeWays home_{};
    Where where_{};
    net::Millis look_for_address_ = 0;       // at this time again
    std::optional<net::Millis> moved_at_{};  // when the address was changed by the network
    std::optional<net::Millis> shut_at_{};   // when another game has switched other homes off
    // The card the person wants: that of the start, or the one chosen since. The game goes back to it when it is there
    // again, and by itself only to another address of its network.
    std::optional<net::Card> wanted_{};
    std::optional<net::Card> at_home_{};  // the last one of a home network it was open at
    [[nodiscard]] Expected<std::string, std::string> move_to(std::uint32_t address, bool others);
    void look_for_address();
    // No game runs here any more, and none waits to be made: the network game ends with it.
    [[nodiscard]] bool game_is_gone() const;
    std::optional<net::Millis> ends_at_{};  // it has ended; the lines go at this time at the latest
    void ends();
    [[nodiscard]] Expected<std::string, std::string> listen();
    void settle_seats();
    void compare_anew();
    // Takes the lines from now on. `list`: what is compared.
    void listens(GameList list, std::string place, bool gathers);
    void empires_get_numbers();
    // While make() works: the numbers of the seats and, once the session holds the game, their empires.
    struct Making {
        std::shared_ptr<GameToBe> next{};
        bool made = false;
    };
    std::optional<Making> making_{};
    std::vector<std::string> mods_listed_{};  // Session::mods when the list for the comparison was made
    // `now`: also when the last try has just failed.
    void keep_seats(bool now = false);
    [[nodiscard]] SeatStore::Seats stored_seats() const;
    [[nodiscard]] std::optional<sim::PlayerId> next_here() const;
    std::set<std::uint16_t> shown_{};            // who sat elsewhere when the screen that waits was made ...
    std::optional<sim::PlayerId> shown_next_{};  // ... and who could sit down here
    net::Millis turn_again_ = 0;
};

// The computer of a guest.
class JoinedGame final : public NetGame {
public:
    static constexpr net::Millis kAgainEvery = 2000;      // a broken line is made anew
    static constexpr net::Millis kAgainRefused = 10'000;  // and a secret that was refused is proved again
    static constexpr net::Millis kStaleFor = 3000;        // goes_on()
    static constexpr net::Millis kShortBreak = 2000;      // so long an order waits for the line, then it is refused
    static constexpr net::Millis kTriesFor = 60'000;      // then he is asked whether it goes on

    // `place`: where the other computer is. `meanwhile`: what the program does again and again while an order waits for
    // its answer; it has to let a little time pass. `key`, `grow`: as for NetGuest. Only from the main menu of the
    // Remake: with a running game of one's own, or in Classic, it is over at once (fault()). What the session still
    // knows of a game played before goes.
    JoinedGame(Session& session, std::shared_ptr<net::Connector> connector, std::string place,
               std::function<void()> meanwhile, NetClock clock = steady_millis, const SeatKey& key = {},
               NetPatience patience = {}, net::LineGrows grow = {});
    ~JoinedGame() override;

    // Where his secret waits for the next start. `known`: the one given to the constructor comes from there; when this
    // game has no such seat, he tries those of his other games at this address. None of them is ever sent: each try
    // proves one, and one that fails tells the other side nothing.
    void keep_seat_in(std::shared_ptr<SeatStore> store, bool known);
    // The page to join shows what happens until he has a seat (net_join_flow.hpp): one try alone, no box and no sign.
    void wait_at_door() { at_door_ = true; }
    [[nodiscard]] bool turned_away() const noexcept { return at_door_ && turned_away_; }  // guest() knows why
    void come_in() { at_door_ = false; }
    [[nodiscard]] NetGuest& guest() noexcept { return *guest_; }
    [[nodiscard]] const std::string& place() const noexcept { return place_; }
    // The room while the people gather: as it was told last, also while there is no line.
    [[nodiscard]] const std::optional<RoomWord>& room() const noexcept { return room_; }
    // His race, name and banner for a new game, and what he has sent last.
    void choose(const NewGameChoices& choice);
    [[nodiscard]] const NewGameChoices& chosen() const noexcept { return chosen_; }
    [[nodiscard]] const std::string& fault() const noexcept { return fault_; }  // why it cannot begin

    void frame() override;
    void begins_waiting() override;
    // The windows of the turn (net_windows.hpp), then his map when it is his turn.
    [[nodiscard]] ui::Transition goes_on(const std::string& name) override;
    // He has one seat, and that one is there. In a game of his own that he has just loaded everybody may sit here.
    [[nodiscard]] bool may_sit(sim::PlayerId /*empire*/) const override { return session_.own_files != game_; }
    [[nodiscard]] ui::OthersView others() const override;
    [[nodiscard]] std::string sign() const override;
    // A window whose question nobody waits for any more closes. Without a connection for a minute, and at once when the
    // game was closed there or another try would end alike, a box says why and asks how to go on (no_connection_box).
    // The same when the game is over there (game_over_box) and when his empire has fallen (fallen_box). His map closes
    // when it is not his turn there any more, and he sits down anew: another game was loaded there, or somebody was
    // called to play for him while he had no connection. The same after an order that got no answer. When another game
    // is open there, everything closes that belongs to the one before.
    [[nodiscard]] std::optional<ui::Transition> calls() override;
    [[nodiscard]] bool another_state() const override;
    // The answers to that box: a minute more, or the main menu. His seat stays his.
    void try_again();
    // The answer to the boxes about the end of the game or of his empire: the console, until another one runs there.
    [[nodiscard]] ui::Transition waits_for_next_game();
    [[nodiscard]] ui::Transition leave();
    [[nodiscard]] bool over() const override { return over_; }

    // The word of the other computer changes the screen here (a box, the room, the console): so often at once, then one
    // in five seconds. So nobody there can pile box on box or make his screen flicker. True: once more.
    static constexpr int kMostChanges = 6;
    static constexpr net::Millis kChangeEvery = 5000;
    [[nodiscard]] bool may_change() const;
    void note_change();

    // For the screen that opens the windows. The one of question `number` is open; `copy`: the game it shows, which is
    // his until he sits down in a program that has not had his seat yet.
    void shows(std::uint32_t number, const std::shared_ptr<const save::SaveFile>& copy);
    // His answer, or that he has read it.
    void answer(std::uint32_t number, std::pair<int, int> said);
    // The partners of treaties (himself, the other) whom he has agreed to attack in this turn: he is asked once.
    using Attacks = std::set<std::pair<int, int>>;
    [[nodiscard]] const std::shared_ptr<Attacks>& confirmed();

private:
    [[nodiscard]] std::optional<Answer> ask(const Request& request);
    void look_who_plays();
    [[nodiscard]] std::optional<ui::Transition> called_for();
    void keep_seat(net::Millis now);
    [[nodiscard]] bool other_secret();  // whether he has another one to try after "no seat"
    void begin_try();                   // a line to the other computer, with the mods that are switched on now
    void tell_missed();
    Session& session_;
    std::shared_ptr<net::Connector> connector_;
    NetClock clock_;
    std::string place_;
    std::unique_ptr<NetGuest> guest_;
    std::optional<RoomWord> room_{};
    NewGameChoices chosen_{};
    int changes_ = kMostChanges;
    net::Millis changes_since_ = 0;
    bool no_room_told_ = false;  // that the pictures of the room are missing
    std::shared_ptr<SeatStore> store_{};
    SeatStore::Guest kept_{};      // what the store has got last in this run
    std::vector<SeatKey> more_{};  // of his other games at this address, the one used last at the end
    bool at_door_ = false, tried_ = false, turned_away_ = false;  // wait_at_door()
    net::Millis keep_again_ = 0;                                  // the next try after one that failed
    bool told_unkept_ = false;                                    // he has read that his seat is not kept
    bool refused_ = false;           // the last try ended so (NetGuest::refused_at_door), and the pause has begun
    bool secret_of_before_ = false;  // from an earlier run, and nobody has said yet that it counts
    crash::StacksOnly no_secret_in_a_report_{};
    std::string fault_{};
    bool over_ = false;
    std::vector<std::string> mods_listed_{};  // Session::mods when the list for the comparison was made
    std::shared_ptr<const void> game_{};  // Session::own_files: another one, and he has loaded or begun his own game
    bool played_ = false;                 // the game was open here: when it is not any more, he has left it
    std::optional<net::Millis> gone_{};   // since when there is no line
    bool asked_ = false;                  // the box is open: no more tries until he has answered
    bool heard_end_ = false;              // that the game is over, until another one runs
    bool heard_fall_ = false;             // that his empire has fallen, until it exists again (a load there)
    net::Millis again_at_ = 0;
    std::optional<TurnWord> old_{};  // what he had been told when he began to wait
    net::Millis old_until_ = 0, sit_at_ = 0;
    bool plays_ = false;                         // he sits here, and the other computer has said that it is his turn
    bool lost_ = false;                          // he still sits here, but there it is his turn no more
    std::optional<std::uint32_t> sat_in_{};      // the game (TurnWord::game) in which he sat down last
    std::optional<std::uint32_t> copy_of_{};     // the one whose copy the session holds: its names count for no other
    std::optional<std::uint32_t> game_there_{};  // the one that was open there at the last look
    std::string name_ = "network game";          // of the game, for its screens
    std::optional<std::uint32_t> window_{};      // the open window that waits for him
    bool borrowed_ = false;                      // the session's game is only what a window shows
    std::shared_ptr<Attacks> confirmed_ = std::make_shared<Attacks>();
    std::pair<std::uint32_t, std::uint32_t> confirmed_in_{};  // the game and the turn they belong to
};

}  // namespace openmoo2::app
