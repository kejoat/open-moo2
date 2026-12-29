// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A whole game in which everything the people at other computers say and hear goes as bytes over a bad line (#1971,
// docs/design/network-messages.md): the same game as at one computer, byte for byte. And what strangers can do to the
// computer that decides: nothing but lose their own line. One program, no network, made-up data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../net/bad_line.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "two_tables.hpp"

using namespace two_tables;
using net::Bytes;
using net::Ended;
using net::Millis;

namespace {

// The computers of a network game with a clock of their own: time passes only when somebody waits.
class Net {
public:
    // What the person says to a question; nothing = he is still thinking.
    using Thinks = std::function<std::optional<std::pair<int, int>>(const app::TurnQuestion&)>;

    explicit Net(bad_line::Weather weather, std::uint32_t seed = 1) : connector(now, weather, seed) {
        place = connector.listen().value();
    }

    // Nobody listens while the guests say goodbye: what a test watches is gone by then.
    ~Net() { connector.listener() = {}; }
    Net(const Net&) = delete;
    Net& operator=(const Net&) = delete;

    // The host's end; `list` = nothing: that of his game.
    void open(TwoTables& t, app::NetPatience patience = {}) {
        list = app::make_game_list(*t.host, {}, true);
        host = std::make_unique<app::NetHost>(
            t.table, list,
            [this] {
                step();
                return now;
            },
            [this] {
                app::SeatSecret out{};
                out[0] = ++secrets;
                out[15] = 7;
                return out;
            },
            patience);
    }
    // A new program of empire `e`, which may bring the secret of the one before.
    void join(TwoTables& t, std::uint16_t e, app::Session& session, const app::AskPerson& ask) {
        if (!host) {
            open(t);
        }
        const auto before = guests.find(e);
        const app::SeatSecret secret = before != guests.end() ? before->second->secret() : app::SeatSecret{};
        if (before == guests.end()) {
            host->give_away(static_cast<sim::PlayerId>(e));
        }
        app::GameList own = app::make_game_list(session, {}, false);
        guests[e] = make_guest(e, std::move(own), ask, secret);
        for (int n = 0; n < 20 && !guests[e]->join(); ++n) {
        }
        INFO(net::to_string(guests[e]->ended()));
        REQUIRE(guests[e]->here());
        REQUIRE(guests[e]->empire() == static_cast<sim::PlayerId>(e));
        session.door = std::make_shared<app::Door>(guests[e]->line(), static_cast<sim::PlayerId>(e));
    }
    std::unique_ptr<app::NetGuest> make_guest(std::uint16_t e, app::GameList own, Thinks ask = {},
                                              app::SeatSecret secret = {}) {
        asks[e] = std::move(ask);
        return std::make_unique<app::NetGuest>(
            [this] {
                ++connections;
                return connector.connect(place);
            },
            std::move(own),
            [this, e] {
                const auto [it, first] = busy.insert(e);
                step();
                if (first) {
                    busy.erase(it);
                }
                return now;
            },
            secret);
    }
    // Ten milliseconds in which everybody looks after his line, but who waits himself.
    void step() {
        now += 10;
        while (auto line = connector.accept()) {
            host->arrived(std::move(line), now);
        }
        host->pump(now);
        for (auto& [e, guest] : guests) {
            if (!guest || busy.contains(e)) {
                continue;
            }
            guest->pump(now);
            if (const app::NetQuestion* q = guest->question()) {
                const auto& ask = asks[e];
                const auto said = ask ? ask(q->asked) : std::optional{app::kNoBattleAnswer};
                if (said) {
                    REQUIRE(guest->reply(q->number, *said));
                }
            }
            if (comes_back && !guest->here() && !guest->final()) {
                (void)guest->join();
            }
        }
    }
    void steps(Millis time) {
        for (const Millis until = now + time; now < until;) {
            step();
        }
    }
    [[nodiscard]] TwoTables::Wiring wiring() {
        return [this](TwoTables& t, std::uint16_t e, app::Session& session, const app::AskPerson& ask) {
            join(t, e, session, ask);
        };
    }

    Millis now = 0;
    bad_line::Connector connector;
    std::string place{};
    app::GameList list{};
    std::unique_ptr<app::NetHost> host{};
    std::map<std::uint16_t, std::unique_ptr<app::NetGuest>> guests{};
    std::map<std::uint16_t, Thinks> asks{};
    std::set<std::uint16_t> busy{};
    bool comes_back = true;
    int connections = 0;
    std::uint8_t secrets = 0;
};

// Loses, doubles and mixes packets, shortens some and cuts the line now and then.
constexpr bad_line::Weather kStorm{
    .lost = 700, .twice = 700, .shortened = 6, .cut = 6, .least = 5, .most = 60, .largest = 1200};

// The game of `same_game` over this line.
void same_game_over(const std::string& folder, std::size_t humans, const std::set<std::uint16_t>& elsewhere, int turns,
                    bool every_order, bad_line::Weather weather) {
    Net net(weather, 41);
    same_game(folder, humans, elsewhere, turns, every_order, net.wiring());
    const bad_line::Counts& c = net.connector.counts();
    INFO(c.sent << " packets, " << c.lost << " lost, " << c.twice << " twice, " << c.overtaken << " overtaken, "
                << c.shortened << " shortened, " << c.cut << " cuts, " << net.connections << " connections, "
                << net.now / 1000 << " s");
    CHECK(c.sent > 1000);
    if (weather.lost > 0) {
        CHECK(c.lost > 50);
        CHECK(c.twice > 50);
        CHECK(c.overtaken > 50);
        CHECK(c.shortened > 0);
        CHECK(c.cut > 0);
        CHECK(net.connections > static_cast<int>(elsewhere.size()));  // he has come back
    }
    // Nothing of it was a message that cannot be read: only the line was bad.
    for (const auto& refused : net.host->refused()) {
        CHECK(refused.why != Ended::broken_message);
        CHECK(refused.why != Ended::other_parts);
    }
}

// The first person is through, so that the second may sit down.
void first_is_done_at(app::Session& host) {
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
}

}  // namespace

TEST_CASE("network game: over a good line the same game as at one computer, byte for byte (#1971)",
          "[app][net][hotseat]") {
    same_game_over("openmoo2-net-good", 2, {1}, 12, true, {.largest = 1200});
}

TEST_CASE("network game: the same over a line that loses, doubles, mixes, shortens and cuts (#1971)",
          "[app][net][hotseat]") {
    same_game_over("openmoo2-net-storm", 2, {1}, 12, true, kStorm);
}

TEST_CASE("network game: the same with three people who all sit elsewhere (#1971)", "[app][net][hotseat]") {
    same_game_over("openmoo2-net-three", 3, {0, 1, 2}, 7, false, kStorm);
}

TEST_CASE("network game: a program that was closed comes back with its secret (#1971)", "[app][net][hotseat]") {
    Net net({.least = 1, .most = 20});
    TwoTables t(data_with_stories("openmoo2-net-back"), 2, {1}, {}, net.wiring());
    t.sit(0);
    t.play_seat(0, 3);
    t.end_seat(0);
    t.sit(1);
    t.play_seat(1, 6);
    const app::SeatSecret secret = net.guests.at(1)->secret();
    // Another program with a wrong secret, or as somebody new, gets no seat.
    for (const app::SeatSecret& wrong : {app::SeatSecret{9, 9, 9}, app::SeatSecret{}}) {
        const auto thief = net.make_guest(
            77, net.guests.at(1)->host() ? app::make_game_list(t.player(1), {}, false) : app::GameList{}, {}, wrong);
        CHECK_FALSE(thief->join());
        CHECK(thief->ended() == Ended::no_seat);
        CHECK(thief->final());
    }
    CHECK(net.guests.at(1)->here());
    t.join(1);  // his program begins anew, with the secret
    CHECK(net.guests.at(1)->secret() == secret);
    REQUIRE(app::sit_down_far(t.player(1)).empty());
    t.same("after he came back");
    (void)t.give(1, {.player = 1, .order = sim::SetTaxRate{.percent = 20}});
    t.end_seat(1);
    t.end_turn();
    CHECK(net.host->guests().at(1).here);
}

TEST_CASE("network game: another version or other mods are refused at both ends, with the reason (#1971)",
          "[app][net]") {
    Net net({.lost = 500, .least = 1, .most = 20});
    TwoTables t(test::make_galaxy_data("openmoo2-net-parts"), 2, {});
    net.open(t);
    net.host->give_away(1);
    const auto before = t.host->save;
    app::GameList other = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    const app::GameList good = other;
    other.build = "ffffffffff";
    const auto stranger = net.make_guest(5, other);
    CHECK_FALSE(stranger->join());
    CHECK(stranger->ended() == Ended::other_version);
    CHECK(stranger->final());
    REQUIRE(stranger->host().has_value());
    CHECK(stranger->host()->build == good.build);
    REQUIRE(stranger->differences().size() == 1);
    CHECK(stranger->differences()[0].what == app::ListDifference::What::program);

    other = good;
    other.mods = {{.id = "example.mod", .version = "1.0.0", .sha256 = std::string(64, 'a')}};
    const auto modder = net.make_guest(6, other);
    CHECK_FALSE(modder->join());
    CHECK(modder->ended() == Ended::other_parts);
    REQUIRE_FALSE(modder->differences().empty());
    CHECK(modder->differences()[0].what == app::ListDifference::What::mod_extra);
    net.steps(5000);
    REQUIRE(net.host->refused().size() >= 2);
    CHECK(net.host->refused().front().differences == stranger->differences());
    CHECK(net.host->refused().back().differences == modder->differences());

    const auto friend_ = net.make_guest(1, good);
    CHECK(friend_->join());
    CHECK(t.host->save == before);
}

// ---- strangers ----

namespace {

// Somebody who speaks the form of the packets, but says what he likes.
struct Rogue {
    Rogue(Net& n, bool sits) : net(n) {
        channel = std::make_unique<net::Channel>(
            net.connector.connect(net.place), [](std::uint8_t) { return std::optional{net::Channel::kMostBytes}; },
            net.now);
        if (!sits) {
            return;
        }
        say(app::NetKind::hello, app::write_hello(app::own_hello(net.list)).value());
        app::GameList list = net.list;
        list.options.clear();
        say(app::NetKind::list, app::write_list(list).value());
        say(app::NetKind::seat, app::write_seat({}).value());
    }
    // Sends it and gives the last answer that came within a while.
    std::optional<app::Answer> say(app::NetKind kind, Bytes bytes, Millis time = 100) {
        channel->send(static_cast<std::uint8_t>(kind), std::move(bytes), net.now);
        std::optional<app::Answer> got;
        for (const Millis until = net.now + time; net.now < until;) {
            while (const auto m = channel->poll(net.now)) {
                if (m->kind == static_cast<std::uint8_t>(app::NetKind::answer)) {
                    auto answer = app::read_answer(m->bytes, copies);
                    REQUIRE(answer.has_value());
                    got = std::move(*answer);
                    ++answers;
                }
            }
            net.step();
        }
        return got;
    }
    std::optional<app::Answer> ask(decltype(app::Request::what) what) {
        const app::Request r{.number = ++number, .what = std::move(what)};
        return say(app::kind_of(r), app::write_request(r).value());
    }
    Net& net;
    std::unique_ptr<net::Channel> channel{};
    app::CopyMemory copies{};
    std::uint32_t number = 0;
    int answers = 0;
};

}  // namespace

TEST_CASE("network game: a broken message ends one line and nothing else (#1971)", "[app][net]") {
    Net net({});
    TwoTables t(test::make_galaxy_data("openmoo2-net-rogue"), 3, {1}, {}, net.wiring());
    net.host->give_away(2);
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    const auto game = t.host->save;
    using Kind = app::NetKind;
    const auto ended = [&](bool sits, Kind kind, Bytes bytes) {
        Rogue rogue(net, sits);
        INFO("kind " << static_cast<int>(kind) << ", " << bytes.size() << " bytes, sits " << sits);
        CHECK(rogue.channel->ended() == Ended::no);
        (void)rogue.say(kind, std::move(bytes), 400);
        CHECK(rogue.channel->told());
        CHECK(net.guests.at(1)->here());  // the other one plays on
        CHECK(t.host->save == game);
        return rogue.channel->ended();
    };
    // Before the seat: nothing but the next step is taken, and nothing large.
    CHECK(ended(false, Kind::hello, Bytes(20, 1)) == Ended::broken_message);
    CHECK(ended(false, Kind::hello, Bytes(1025, 1)) == Ended::too_large);
    CHECK(ended(false, Kind::list, app::write_list(net.list).value()) == Ended::unexpected);
    CHECK(ended(false, Kind::request, app::write_request({.number = 1}).value()) == Ended::unexpected);
    CHECK(ended(false, Kind::own_lines, Bytes(1000000)) == Ended::unexpected);
    CHECK(ended(false, static_cast<Kind>(99), {}) == Ended::unexpected);
    // On a seat: what is no request, too large, or only the host says.
    CHECK(ended(true, Kind::request, Bytes(9, 0xFF)) == Ended::broken_message);
    CHECK(ended(true, Kind::request, {}) == Ended::broken_message);
    CHECK(ended(true, Kind::request, Bytes(40000)) == Ended::too_large);
    CHECK(ended(true, Kind::own_lines, Bytes(3000000)) == Ended::too_large);
    CHECK(ended(true, Kind::own_lines, app::write_request({.number = 1}).value()) == Ended::broken_message);
    CHECK(ended(true, Kind::answer, {}) == Ended::unexpected);
    CHECK(ended(true, Kind::seat, app::write_seat({}).value()) == Ended::unexpected);
    CHECK(ended(true, Kind::reply, app::write_reply({.number = 5}).value()) == Ended::broken_message);
    CHECK(ended(true, Kind::reply, Bytes(3)) == Ended::broken_message);
    // The one who plays has noticed nothing.
    CHECK(app::issue_command(t.player(1), {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
}

TEST_CASE("network game: random bytes and packets do nothing to the game (#1971)", "[app][net]") {
    Net net({});
    TwoTables t(test::make_galaxy_data("openmoo2-net-noise"), 3, {1}, {}, net.wiring());
    net.host->give_away(2);
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    const auto game = t.host->save;
    std::uint32_t luck = 3;
    const auto roll = [&luck](std::uint32_t below) {
        luck = luck * 1664525U + 1013904223U;
        return (luck >> 8U) % below;
    };
    const auto noise = [&roll](std::size_t size) {
        Bytes out(size);
        for (auto& b : out) {
            b = static_cast<std::uint8_t>(roll(256));
        }
        return out;
    };
    for (int n = 0; n < 300; ++n) {
        // Packets that are none.
        const auto line = net.connector.connect(net.place);
        for (int k = 0; k < 5; ++k) {
            Bytes packet = noise(roll(200));
            if (!packet.empty()) {
                packet[0] = static_cast<std::uint8_t>(roll(5));
            }
            line->send(packet);
        }
        net.step();
    }
    std::set<Ended> ends;
    for (int n = 0; n < 60; ++n) {
        // Whole messages with noise in them.
        Rogue rogue(net, true);
        const std::size_t size = 6 + roll(60);
        Bytes bytes =
            app::write_request({.number = 1, .what = app::Request::Order{.text = std::string(size, 'x')}}).value();
        bytes[roll(static_cast<std::uint32_t>(bytes.size()))] = static_cast<std::uint8_t>(roll(256));
        (void)rogue.say(app::NetKind::request, n % 2 == 0 ? noise(size) : bytes, 200);
        ends.insert(rogue.channel->ended());
        net.host->take_back(2);  // an empty seat for the next one
        net.host->give_away(2);
    }
    CHECK(ends.contains(Ended::broken_message));
    CHECK(t.host->save == game);
    CHECK(net.guests.at(1)->here());
    CHECK(app::issue_command(t.player(1), {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
}

TEST_CASE("network game: whoever asks without end waits, and has the limits of a turn (#1971)", "[app][net]") {
    Net net({});
    TwoTables t(test::make_galaxy_data("openmoo2-net-hurry"), 2, {});
    net.open(t);
    net.host->give_away(1);
    first_is_done_at(*t.host);
    Rogue rogue(net, true);
    const auto sat = rogue.ask(app::Request::Sit{});
    REQUIRE(sat.has_value());
    REQUIRE(sat->code == app::Answer::Code::ok);
    // He sends orders as fast as the line takes them: fifty in a second are answered.
    const Millis begin = net.now;
    rogue.answers = 0;
    int sent = 0;
    while (net.now < begin + 5000 && rogue.channel->ended() == Ended::no) {
        if (rogue.channel->all_arrived()) {
            const app::Request r{.number = ++rogue.number, .what = app::Request::Order{.text = "tax 1 20"}};
            rogue.channel->send(static_cast<std::uint8_t>(app::NetKind::request), app::write_request(r).value(),
                                net.now);
            ++sent;
        }
        while (rogue.channel->poll(net.now)) {
            ++rogue.answers;
        }
        net.step();
    }
    INFO(sent << " sent, " << rogue.answers << " answered");
    CHECK(rogue.answers <= 6 * app::NetHost::kMostRequestsPerSecond);
    CHECK(rogue.answers > 0);
    // Too many who only knock.
    std::vector<std::unique_ptr<net::Connection>> knocking;
    for (int n = 0; n < 40; ++n) {
        knocking.push_back(net.connector.connect(net.place));
    }
    net.step();
    net.step();
    const auto stands = [](const auto& line) {
        while (line->receive()) {  // hello, or the goodbye
        }
        return line->open();
    };
    const auto open = std::ranges::count_if(knocking, stands);
    CHECK(open == static_cast<std::ptrdiff_t>(app::NetHost::kMostAtTheDoor));
    // Who says nothing is sent away, and there is room again.
    net.steps(16000);
    CHECK(std::ranges::none_of(knocking, stands));
}

// ---- the questions of a turn ----

namespace {

// A question of the turn to empire 1 about a star where somebody else has a colony he knows.
struct Asked {
    explicit Asked(TwoTables& t) : turn(state_of(*t.host->save)), hooks(t.table.hooks({})) {
        auto made = save::to_economy_state(*t.host->save, "net");
        REQUIRE(made.has_value());
        tables = std::make_unique<sim::EconomyState>(std::move(*made));
        for (int c = 0; c < turn.num_colonies && star < 0; ++c) {
            star = turn.colonies.i8(c, 0) > 1 ? int{turn.planets.u8(turn.colonies.i16(c, 2), 2)} : -1;
        }
        REQUIRE(star >= 0);
    }
    std::pair<int, int> operator()() { return hooks.battle_target(turn, *tables, star, 1); }
    // He attacks that colony, by the number it has in his copy.
    static std::pair<int, int> attack(const app::TurnQuestion& q) {
        const auto copy = app::copy_from_bytes(q.copy);
        REQUIRE(copy.has_value());
        for (std::size_t c = 0; c < copy->game.colonies.size(); ++c) {
            const save::Colony& colony = copy->game.colonies[c];
            if (colony.used() && colony.owner != 1 && copy->game.planets[colony.planet].star == q.question->star) {
                return {-1, static_cast<int>(c)};
            }
        }
        INFO("he does not know the colony");
        CHECK(copy->game.colonies.empty());
        return app::kNoBattleAnswer;
    }
    sim::TurnState turn;
    sim::TurnHooks hooks;
    std::unique_ptr<sim::EconomyState> tables{};
    int star = -1;
};

}  // namespace

TEST_CASE("network game: a question waits for him over a cut, and has an end (#1971)", "[app][net]") {
    Net net({.least = 1, .most = 10});
    TwoTables t(test::make_galaxy_data("openmoo2-net-question"), 2, {});
    net.open(t, {.question = 30'000});
    net.host->give_away(1);
    int asked = 0;
    const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    net.guests[1] = net.make_guest(1, own, [&](const app::TurnQuestion& q) {
        ++asked;
        net.connector.weather().cut = 10000;  // his answer never leaves
        return Asked::attack(q);
    });
    REQUIRE(net.guests[1]->join());
    first_is_done_at(*t.host);
    REQUIRE(net.host->guests().at(1).here);
    Asked question(t);
    // The first time he does not come back: the turn goes on with "nothing".
    net.comes_back = false;
    const Millis begin = net.now;
    CHECK(question() == app::kNoBattleAnswer);
    CHECK(asked == 1);
    CHECK(net.now - begin >= 30'000);
    CHECK(net.now - begin < 31'000);
    // The second time he comes back at once. The host asks again, and he does not have to: his answer goes once more.
    net.connector.weather().cut = 0;
    REQUIRE(net.guests[1]->join());
    net.comes_back = true;
    const int cuts = net.connector.counts().cut;
    net.connector.listener() = [&, cuts](int, std::span<const std::uint8_t>) {
        if (net.connector.counts().cut > cuts) {
            net.connector.weather().cut = 0;
        }
    };
    asked = 0;
    const Millis again = net.now;
    CHECK(question().second >= 0);
    CHECK(asked == 1);
    CHECK(net.now - again < 20'000);
    CHECK(net.guests[1]->here());
}

// Whoever was asked by number, stars and copy the same again says the same again (above). The program of the host that
// was started anew counts anew: its questions are others, even when the game is the same.
TEST_CASE("network game: a host that was started anew asks no question of before (#2377)", "[app][net]") {
    Net net({});
    TwoTables t(test::make_galaxy_data("openmoo2-net-anew"), 2, {});
    std::vector<std::uint32_t> numbers;
    for (int run = 0; run < 2; ++run) {
        net.guests.clear();
        net.open(t);
        net.host->give_away(1);
        const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
        net.guests[1] = net.make_guest(1, own, [&](const app::TurnQuestion& q) {
            numbers.push_back(net.guests.at(1)->question()->number);
            return Asked::attack(q);
        });
        REQUIRE(net.guests[1]->join());
        if (run == 0) {
            first_is_done_at(*t.host);
        }
        Asked question(t);
        CHECK(question().second >= 0);
        CHECK(question().second >= 0);
    }
    REQUIRE(numbers.size() == 4);
    CHECK(numbers[1] == numbers[0] + 1);
    CHECK(std::set(numbers.begin(), numbers.end()).size() == 4);
    CHECK(net.guests.at(1)->here());  // and his answers are taken
}

TEST_CASE("network game: he may think as long as the turn waits for him (#1971)", "[app][net]") {
    Net net({.least = 1, .most = 10});
    TwoTables t(test::make_galaxy_data("openmoo2-net-thinks"), 2, {});
    net.open(t);
    net.host->give_away(1);
    Millis since = -1;
    int cuts = 0;
    const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    net.guests[1] = net.make_guest(1, own, [&](const app::TurnQuestion& q) -> std::optional<std::pair<int, int>> {
        since = since < 0 ? net.now : since;
        return net.now - since < (cuts == 0 ? 40'000 : 60'000) ? std::nullopt : std::optional{Asked::attack(q)};
    });
    REQUIRE(net.guests[1]->join());
    first_is_done_at(*t.host);
    Asked question(t);
    CHECK(question().second >= 0);
    CHECK(net.connections == 1);  // the same line all the time
    CHECK(net.now - since >= 40'000);
    CHECK(net.now - since < 41'000);
    // Also over a cut: the window that is open stays the same.
    since = -1;
    cuts = 1;
    bool cut_once = false;
    net.connector.listener() = [&](int, std::span<const std::uint8_t>) {
        const bool late = since >= 0 && net.now - since > 20'000;
        net.connector.weather().cut = late && !std::exchange(cut_once, cut_once || late) ? 10000 : 0;
    };
    CHECK(question().second >= 0);
    CHECK(net.connections == 2);
    CHECK(net.now - since >= 60'000);
    CHECK(net.now - since < 61'000);
    CHECK(net.guests[1]->question() == nullptr);
}

TEST_CASE("network game: the council waits longer for him than a battle (#2388)", "[app][net][council]") {
    Net net({.least = 1, .most = 10});
    TwoTables t(test::make_galaxy_data("openmoo2-net-council"), 2, {});
    t.host->save = std::make_shared<const save::SaveFile>(with_one_person(*t.host->save));
    t.host->viewer = 1;
    const sim::CouncilRules rules = app::play_rules(*t.host)->council;
    const sim::CouncilState meeting = council_in(*t.host->save, rules, {0, 12, 40, 35, 9});
    constexpr Millis thinks = 121'000;  // he reads all statements and votes
    Millis since = -1;
    const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    const auto sits_down = [&](app::NetPatience patience) {
        net.guests.clear();
        net.open(t, patience);
        net.host->give_away(1);
        net.guests[1] = net.make_guest(1, own, [&](const app::TurnQuestion&) -> std::optional<std::pair<int, int>> {
            since = since < 0 ? net.now : since;
            return net.now - since < thinks ? std::nullopt : std::optional{std::pair{1, 0}};
        });
        REQUIRE(net.guests[1]->join());
    };
    SECTION("his vote counts after two minutes, too") {
        sits_down({});
        const sim::CouncilPlan plan = t.table.hooks({}).council_vote(meeting, rules);
        CHECK(plan.vote == 1);
        CHECK(plan.answer == 0);
        CHECK(net.now - since >= 121'000);
        // A question of a battle has the time it had.
        since = -1;
        Asked question(t);
        const Millis begin = net.now;
        CHECK(question() == app::kNoBattleAnswer);
        CHECK(net.now - begin >= 120'000);
        CHECK(net.now - begin < 121'000);
    }
    SECTION("but the turn does not wait for ever") {
        sits_down({.council = 60'000});
        const Millis begin = net.now;
        const sim::CouncilPlan plan = t.table.hooks({}).council_vote(meeting, rules);
        CHECK(plan.vote == sim::kCouncilNobody.vote);
        CHECK(plan.answer == sim::kCouncilNobody.answer);
        CHECK(net.now - begin < 61'000);
    }
}

namespace {

// A host that says what the test wants, after the usual beginning.
struct OtherHost {
    OtherHost(Net& n, app::GameList l) : net(n), list(std::move(l)) {}
    Millis step() {
        net.now += 10;
        while (auto line = net.connector.accept()) {
            channel = std::make_unique<net::Channel>(
                std::move(line), [](std::uint8_t) { return std::optional{net::Channel::kMostBytes}; }, net.now);
            say(app::NetKind::hello, app::write_hello(app::own_hello(list)).value());
            say(app::NetKind::list, app::write_list(list).value());
            say(app::NetKind::seat, app::write_seat({.empire = seat, .secret = app::SeatSecret{1}}).value());
        }
        while (channel) {
            const auto m = channel->poll(net.now);
            if (!m) {
                break;
            }
            replies += m->kind == static_cast<std::uint8_t>(app::NetKind::reply) ? 1 : 0;
        }
        return net.now;
    }
    void say(app::NetKind kind, Bytes bytes) {
        channel->send(static_cast<std::uint8_t>(kind), std::move(bytes), net.now);
    }
    void ask(std::uint32_t number, const std::vector<std::uint8_t>& copy, int star = 0) {
        ask(number, copy, app::BattleQuestion{.kind = app::BattleQuestion::Kind::target, .star = star, .human = 1});
    }
    void ask(std::uint32_t number, const std::vector<std::uint8_t>& copy, app::BattleQuestion question) {
        const auto q = std::make_shared<app::BattleQuestion>(std::move(question));
        app::CopyMemory none;
        say(app::NetKind::question,
            app::write_question({.number = number, .asked = {.question = q, .copy = copy}}, none).value());
    }
    Net& net;
    app::GameList list;
    std::unique_ptr<net::Channel> channel{};
    sim::PlayerId seat = 1;
    int replies = 0;
};

}  // namespace

TEST_CASE("network game: a guest takes only what he has asked for and what he can show (#1971)", "[app][net]") {
    Net net({});
    TwoTables t(test::make_galaxy_data("openmoo2-net-other-host"), 2, {});
    first_is_done_at(*t.host);
    t.table.give_away(1);
    const auto copy = t.table.answer(1, {.number = 1}).copy;
    REQUIRE_FALSE(copy.empty());
    OtherHost host(net, app::make_game_list(*t.host, {}, true));
    const auto guest = std::make_unique<app::NetGuest>([&] { return net.connector.connect(net.place); },
                                                       app::make_game_list(*program(t.data, std::nullopt), {}, false),
                                                       [&] { return host.step(); });
    const auto steps = [&] {
        for (int n = 0; n < 20; ++n) {
            guest->pump(host.step());
        }
    };
    REQUIRE(guest->join());
    SECTION("one question at a time, the newest") {
        for (std::uint32_t n = 1; n <= 30; ++n) {
            host.ask(n, copy);
            steps();
            REQUIRE(guest->question() != nullptr);
            CHECK(guest->question()->number == n);
        }
        CHECK_FALSE(guest->reply(29, {-1, -1}));
        CHECK(guest->reply(30, {-1, -1}));
        CHECK_FALSE(guest->reply(30, {-1, -1}));
        CHECK(guest->question() == nullptr);
        steps();
        CHECK(host.replies == 1);
        // The same one again: he has answered it.
        host.ask(30, copy);
        steps();
        CHECK(guest->question() == nullptr);
        CHECK(host.replies == 2);
        CHECK(guest->here());
    }
    SECTION("a question without a copy") {
        host.ask(1, {});
        steps();
        CHECK(guest->question() == nullptr);
        CHECK(guest->ended() == Ended::broken_message);
    }
    SECTION("a question with a copy that is none") {
        host.ask(1, {1, 2, 3});
        steps();
        CHECK(guest->question() == nullptr);
        CHECK(guest->ended() == Ended::broken_message);
    }
    SECTION("a question about a star that its copy does not have") {
        host.ask(1, copy, 300);
        steps();
        CHECK(guest->question() == nullptr);
        CHECK(guest->ended() == Ended::broken_message);
    }
    SECTION("a council of empires that its copy does not have") {
        const auto council = [](int candidate, int voter) {
            return app::BattleQuestion{
                .kind = app::BattleQuestion::Kind::council,
                .human = 1,
                .council = {.candidate = {2, candidate}, .voters = {{.empire = 1}, {.empire = voter}}}};
        };
        host.ask(1, copy, council(3, 4));
        steps();
        REQUIRE(guest->question() != nullptr);
        CHECK(guest->here());
        const auto [candidate, voter] = GENERATE(std::pair{12, 4}, std::pair{3, 12});
        CAPTURE(candidate, voter);
        host.ask(2, copy, council(candidate, voter));
        steps();
        CHECK(guest->ended() == Ended::broken_message);
        CHECK(guest->question()->number == 1);
    }
    SECTION("an answer nobody has asked for") {
        app::CopyMemory none;
        host.say(app::NetKind::answer, app::write_answer({.number = 1, .copy = copy}, none).value());
        steps();
        CHECK(guest->ended() == Ended::unexpected);
    }
    SECTION("another seat than before") {
        host.channel->end(Ended::left);
        steps();
        CHECK_FALSE(guest->here());
        host.seat = 3;
        CHECK_FALSE(guest->join());
        CHECK(guest->ended() == Ended::broken_message);
        CHECK(guest->empire() == sim::PlayerId{1});
        host.seat = 1;
        CHECK(guest->join());
    }
}

// ---- nothing private ----

TEST_CASE("network game: nothing that is sent tells of the computer (#1971)", "[app][net]") {
    Net net({.largest = 512 * 1024});  // each message in one piece
    TwoTables t(data_with_stories("openmoo2-net-zqprivate"), 2, {1}, {}, net.wiring());
    t.host->save_name = "C:/Users/zqprivate/zqprivate.omsave";
    t.host->origin = "C:/Users/zqprivate/zqprivate.GAM";
    // Sentences of the host's program wait for him beside a box that is his business.
    t.host->loaded_windows.push_back(
        {.empire = 1,
         .reports = {"the file ZQPRIVATE.LBX of the game data cannot be read.", "a sentence of zqprivate",
                     "\x01"
                     "1|2|Home|Race"}});
    std::size_t bytes = 0;
    std::vector<std::string> found;
    const std::vector<std::string> secrets{"zqprivate", "ZQPRIVATE", "Users", ".LBX", ".omsave", ".GAM"};
    const auto look = [&](std::span<const std::uint8_t> data, const std::string& where) {
        for (const std::string& secret : secrets) {
            if (!std::ranges::search(data, secret).empty()) {
                found.push_back(where + ": " + secret);
            }
        }
    };
    net.connector.listener() = [&](int side, std::span<const std::uint8_t> packet) {
        bytes += packet.size();
        look(packet, side == 0 ? "from the host" : "from the guest");
    };
    for (int turn = 0; turn < 3; ++turn) {
        t.sit(0);
        t.play_seat(0, static_cast<std::uint32_t>(turn * 5));
        t.end_seat(0);
        REQUIRE(app::sit_down_far(t.player(1)).empty());
        REQUIRE(app::take_seat(*t.one, 1, "one door").has_value());
        if (turn == 0) {
            REQUIRE(t.player(1).pending_reports.size() == 1);
            CHECK(t.player(1).pending_reports[0].find("Race") != std::string::npos);
            CHECK(t.player(1).pending_reports[0].find('|') == std::string::npos);  // worded at his computer
        }
        t.play_seat(1, static_cast<std::uint32_t>(turn * 5 + 3));
        // What he holds at the end, put together from all the changes.
        const auto whole = app::copy_to_bytes(*t.player(1).save, t.player(1).sidecar);
        REQUIRE(whole.has_value());
        look(*whole, "in the copy");
        t.end_seat(1);
        t.end_turn();
    }
    CHECK(bytes > 10000);
    for (const std::string& f : found) {
        FAIL_CHECK(f);
    }
}

TEST_CASE("network game: where the game stands is told to all who sit there (#1971)", "[app][net]") {
    Net net({.lost = 1000, .least = 1, .most = 30});
    TwoTables t(test::make_galaxy_data("openmoo2-net-told"), 3, {1, 2}, {}, net.wiring());
    const app::TurnWord word{.stardate = 35010, .running = true, .missing = {2}, .seconds = 40};
    net.host->tell(word, net.now);
    net.steps(5000);
    for (const std::uint16_t e : {std::uint16_t{1}, std::uint16_t{2}}) {
        REQUIRE(net.guests.at(e)->turn().has_value());
        CHECK(*net.guests.at(e)->turn() == word);
    }
    // The host stops, and everybody hears why.
    net.comes_back = false;
    net.connector.weather() = {};
    net.host->close();
    net.steps(100);
    CHECK(net.guests.at(1)->ended() == Ended::left);
    CHECK_FALSE(net.guests.at(1)->here());
}
