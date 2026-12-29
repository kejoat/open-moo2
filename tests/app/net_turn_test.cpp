// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The computer that decides at every moment of a turn (#2455, docs/design/network-step-5.md section 2): the turn runs
// with its thread and its screen as in the program, and the lines to the others live on meanwhile. Nobody is waited for
// without an end. One program, no network, made-up data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/turn_run.hpp"
#include "net_computers.hpp"
#include "openmoo2/app/turn_record.hpp"

using namespace net_computers;
using Kind = app::BattleQuestion::Kind;

namespace {

// The turn of the host as the program runs it: a tick of the open screen, then a moment for the lines.
class TurnOnScreen {
public:
    TurnOnScreen(Net& net, app::Session& host) : net_(net), screen_(app::turn_screen(host, "one door")) {}
    // True: the turn is over; false: `until` has stopped it.
    bool run(const std::function<bool()>& until = {}) {
        constexpr int kMostFrames = 100'000;
        for (int frame = 0; frame < kMostFrames; ++frame) {
            if (until && until()) {
                return false;
            }
            const ui::Transition next = screen_->tick();
            using Next = ui::Transition::Kind;
            if (next.kind == Next::replace || next.kind == Next::restart) {
                return true;
            }
            opened += next.kind == Next::push ? 1 : 0;  // closed at once
            REQUIRE((next.kind == Next::stay || next.kind == Next::push));
            net_.step();
        }
        FAIL_CHECK("the turn does not end");
        return true;
    }
    int opened = 0;  // windows at this computer

private:
    Net& net_;
    std::unique_ptr<ui::Screen> screen_;
};

// Two computers, person 1 at the other one, and everybody through with the orders of this turn.
struct Ready {
    explicit Ready(const std::string& folder, app::NetPatience patience = {})
        : net({.least = 1, .most = 10}), t(test::make_galaxy_data(folder), 2, {}) {
        net.open(t, patience);
        net.host->give_away(1);
        t.host->guests = net.host;
        own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
        first_is_done_at(*t.host);
        turn = state_of(*t.host->save);
        auto made = save::to_economy_state(*t.host->save, "net");
        REQUIRE(made.has_value());
        tables = std::make_unique<sim::EconomyState>(std::move(*made));
        for (int c = 0; c < turn.num_colonies && star < 0; ++c) {
            star = turn.colonies.i8(c, 0) > 1 ? int{turn.planets.u8(turn.colonies.i16(c, 2), 2)} : -1;
        }
        REQUIRE(star >= 0);
    }
    // His program begins, or begins anew with its secret.
    void joins(Net::Thinks thinks) {
        const auto before = net.guests.find(1);
        const app::SeatSecret secret = before != net.guests.end() ? before->second->secret() : app::SeatSecret{};
        net.guests[1] = net.make_guest(1, own, std::move(thinks), secret);
        REQUIRE(net.guests[1]->join());
    }
    [[nodiscard]] app::BattleQuestion target() {
        return {.kind = Kind::target, .turn = &turn, .tables = tables.get(), .star = star, .human = 1};
    }
    [[nodiscard]] app::BattleQuestion report(int attacker, int defender) {
        app::BattleQuestion q{.kind = Kind::report, .turn = &turn, .tables = tables.get(), .star = star};
        q.summary.attacker = attacker;
        q.summary.defender = defender;
        q.summary.star = star;
        return q;
    }
    // Puts a question that somebody elsewhere has to decide, and waits for the end of it.
    std::pair<int, int> decide() {
        REQUIRE(net.host->takes(target()));
        for (int n = 0; n < 200'000; ++n) {
            if (const auto said = net.host->said()) {
                return *said;
            }
            net.step();
        }
        FAIL_CHECK("the turn waits for ever");
        return app::kNoBattleAnswer;
    }
    Net net;
    TwoTables t;
    app::GameList own{};
    sim::TurnState turn{};
    std::unique_ptr<sim::EconomyState> tables{};
    int star = -1;
};

const Net::Thinks kSilent = [](const app::TurnQuestion&) { return std::nullopt; };

}  // namespace

TEST_CASE("network turn: with its thread and its screen the same game as at one computer (#2455)",
          "[app][net][hotseat]") {
    const bool saves = GENERATE(false, true);
    Net net({.lost = 300, .twice = 300, .cut = 3, .least = 2, .most = 30}, 7);
    int asked = 0, loaded = 0, opened = 0;
    const auto turn_on_screen = [&](TwoTables& t) {
        auto screen = std::make_unique<TurnOnScreen>(net, *t.host);
        const auto somebody_asked = [&net] { return net.host->asked().has_value(); };
        if (!screen->run(somebody_asked)) {
            ++asked;
            if (saves) {
                // Saved while the turn waits for somebody elsewhere, closed, and loaded again.
                REQUIRE(t.host->turn);
                const auto lines = app::format_turn_record(*t.host->turn);
                screen.reset();
                CHECK_FALSE(net.host->waits());
                CHECK_FALSE(t.host->turn);
                auto record = app::parse_turn_record(lines);
                REQUIRE(record.has_value());
                t.host->turn = std::make_shared<app::TurnRecord>(std::move(*record));
                screen = std::make_unique<TurnOnScreen>(net, *t.host);
                ++loaded;
            }
            (void)screen->run();
        }
        opened += screen->opened;
        CHECK_FALSE(net.host->waits());
        CHECK(t.host->data_notice.empty());
    };
    const TwoTables::Wiring wires = [&](TwoTables& t, std::uint16_t e, app::Session& session,
                                        const app::AskPerson& ask) {
        net.join(t, e, session, ask);
        t.host->guests = net.host;
        t.host_turn = [&t, &turn_on_screen] { turn_on_screen(t); };
    };
    same_game(saves ? "openmoo2-net-turn-saved" : "openmoo2-net-turn", 2, {0, 1}, 12, false, wires);
    INFO(asked << " turns asked, " << loaded << " loaded, " << opened << " windows at the host");
    CHECK(asked > 0);
    CHECK(loaded == (saves ? asked : 0));
    CHECK(opened == 0);  // nobody sits there
}

TEST_CASE("network turn: a turn that is calculated for more than a minute throws nobody out (#2455)",
          "[app][net][hotseat]") {
    Net net({.least = 1, .most = 20});
    TwoTables t(test::make_galaxy_data("openmoo2-net-long"), 3, {1, 2}, {}, net.wiring());
    t.host->guests = net.host;
    for (const std::uint16_t e : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{2}}) {
        t.sit(e);
        t.end_seat(e);
    }
    net.comes_back = false;
    const int connections = net.connections;
    const Millis begin = net.now;
    std::set<bool> running;
    std::unique_ptr<app::NetGuest> late;
    // The turn's thread works for this long; meanwhile the clock of the others goes on in steps of eight seconds. Only
    // the turn itself can look after the host's lines.
    t.host->test_turn_time = std::chrono::milliseconds{1500};
    t.host->while_turn_runs = [&](const std::function<app::TurnStands()>&) {
        for (int n = 0; n < 800; ++n) {
            net.step_of_guests();
        }
        running.insert(net.guests.at(1)->turn()->running);
    };
    TurnOnScreen screen(net, *t.host);
    const auto before = t.host->save;
    CHECK(screen.run());
    t.host->test_turn_time = {};
    CHECK(net.now - begin >= 60'000);
    CHECK(running == std::set{true});  // they were told
    CHECK(t.host->save != before);
    CHECK(net.connections == connections);
    net.steps(1000);
    for (const std::uint16_t e : {std::uint16_t{1}, std::uint16_t{2}}) {
        CHECK(net.guests.at(e)->here());
        CHECK_FALSE(net.guests.at(e)->turn()->running);
        CHECK(net.guests.at(e)->turn()->stardate == static_cast<std::uint32_t>(save::full_stardate(*t.host->save)));
    }
}

TEST_CASE("network turn: windows that only tell something hold up nobody (#2455)", "[app][net]") {
    Ready r("openmoo2-net-tells");
    std::vector<Kind> seen;
    bool reads = true;
    r.joins([&](const app::TurnQuestion& q) -> std::optional<std::pair<int, int>> {
        if (!reads) {
            return std::nullopt;
        }
        seen.push_back(q.question->kind);
        return app::kNoBattleAnswer;
    });
    app::NetHost& host = *r.net.host;
    host.turn_begins();
    const Millis begin = r.net.now;
    reads = false;
    // His battles go to him alone; the turn goes on in the same moment.
    for (int n = 0; n < 5; ++n) {
        REQUIRE(host.takes(r.report(n % 2 == 0 ? 1 : 2, n % 2 == 0 ? 2 : 1)));
        REQUIRE(host.said() == std::optional{app::kNoBattleAnswer});
        CHECK_FALSE(host.waits());
    }
    CHECK(r.net.now == begin);
    // Those of the person who sits at the host open there, too; those of others neither here nor there.
    CHECK_FALSE(host.takes(r.report(0, 1)));
    CHECK_FALSE(host.takes(r.report(0, 2)));
    CHECK_FALSE(host.waits());
    // The line breaks before all have arrived: what is missing comes over the next one, nothing twice.
    r.net.steps(40);
    r.net.connector.weather().cut = 10'000;
    r.net.steps(5000);
    r.net.connector.weather().cut = 0;
    r.net.steps(5000);
    CHECK(r.net.guests.at(1)->here());
    CHECK(seen.empty());
    reads = true;
    CHECK(r.decide() == app::kNoBattleAnswer);
    CHECK(seen == std::vector<Kind>{Kind::report, Kind::report, Kind::report, Kind::report, Kind::report, Kind::report,
                                    Kind::target});
    host.turn_over();
}

TEST_CASE("network turn: whoever is gone or silent costs the others one question, not all of them (#2455)",
          "[app][net]") {
    Ready r("openmoo2-net-silent");
    app::NetHost& host = *r.net.host;
    const auto took = [&r] {
        const Millis begin = r.net.now;
        const auto said = r.decide();
        return std::pair{r.net.now - begin, said};
    };
    SECTION("he looks and says nothing") {
        r.joins(kSilent);
        host.turn_begins();
        CHECK(r.net.guests.at(1)->question() == nullptr);
        auto [time, said] = took();
        CHECK(said == app::kNoBattleAnswer);
        CHECK(time >= 120'000);
        CHECK(time < 121'000);
        // The window closes there, and he is not asked again in this turn.
        r.net.steps(1000);
        CHECK(r.net.guests.at(1)->question() == nullptr);
        for (int n = 0; n < 10; ++n) {
            CHECK(took().first < 100);
        }
        // Whoever comes back is asked again.
        r.joins([](const app::TurnQuestion& q) { return std::optional{Asked::attack(q)}; });
        CHECK(took().second.second >= 0);
    }
    SECTION("he was never there") {
        host.turn_begins();
        const auto [time, said] = took();
        CHECK(said == app::kNoBattleAnswer);
        CHECK(time <= 121'000);
        CHECK(took().first < 100);
    }
    SECTION("he answers each one in the last moment") {
        Millis since = 0;
        std::uint32_t number = 0;
        r.joins([&](const app::TurnQuestion&) -> std::optional<std::pair<int, int>> {
            const std::uint32_t now = r.net.guests.at(1)->question()->number;
            if (now != number) {  // a new one
                number = now;
                since = r.net.now;
            }
            return r.net.now - since < 115'000 ? std::nullopt : std::optional{app::kNoBattleAnswer};
        });
        host.turn_begins();
        const Millis begin = r.net.now;
        for (int n = 0; n < 20; ++n) {
            (void)r.decide();
        }
        CHECK(r.net.now - begin >= 290'000);
        CHECK(r.net.now - begin <= 302'000);  // all of them together
        // The next turn is a new one.
        host.turn_over();
        host.turn_begins();
        CHECK(took().first >= 115'000);
    }
    SECTION("the person at the host does not want to wait") {
        r.joins(kSilent);
        host.turn_begins();
        REQUIRE(host.takes(r.target()));
        r.net.steps(30'000);
        REQUIRE(host.asked().has_value());
        CHECK(host.asked()->empire == 1);
        CHECK(r.net.now - host.asked()->since >= 30'000);
        CHECK_FALSE(host.said().has_value());
        host.do_not_wait();
        CHECK(host.said() == std::optional{app::kNoBattleAnswer});
        CHECK_FALSE(host.waits());
    }
    host.turn_over();
}

TEST_CASE("network turn: more windows before a question give more time for it (#2455)", "[app][net]") {
    Ready r("openmoo2-net-more-time");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    host.turn_begins();
    for (int n = 0; n < 4; ++n) {
        REQUIRE(host.takes(r.report(2, 1)));
        REQUIRE(host.said().has_value());
    }
    const Millis begin = r.net.now;
    CHECK(r.decide() == app::kNoBattleAnswer);
    CHECK(r.net.now - begin >= 180'000);
    CHECK(r.net.now - begin < 181'000);
    // The windows stay until he has read them; the question is gone.
    r.net.steps(1000);
    for (int n = 0; n < 4; ++n) {
        const app::NetQuestion* q = r.net.guests.at(1)->question();
        REQUIRE(q != nullptr);
        CHECK(q->asked.question->kind == Kind::report);
        CHECK(r.net.guests.at(1)->reply(q->number, {-1, -1}));
    }
    CHECK(r.net.guests.at(1)->question() == nullptr);
    host.turn_over();
}

TEST_CASE("network turn: a seat that is taken back in the middle is asked at this computer (#2455)", "[app][net]") {
    Ready r("openmoo2-net-taken-back");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(1000);
    CHECK(host.waits());
    host.take_back(1);
    CHECK_FALSE(host.waits());
    CHECK_FALSE(host.said().has_value());
    CHECK_FALSE(host.takes(r.target()));  // its window opens here now
    r.net.steps(1000);
    CHECK(r.net.guests.at(1)->ended() == Ended::no_seat);
    host.turn_over();
}

TEST_CASE("network turn: what a guest asks during a turn is answered after it, and a question comes first (#2455)",
          "[app][net]") {
    Ready r("openmoo2-net-held");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    app::NetGuest& guest = *r.net.guests.at(1);
    app::Door door(guest.line(), 1);
    host.turn_begins();
    const Millis begin = r.net.now;
    SECTION("a long turn") {
        r.net.each_step = [&] {
            if (r.net.now - begin == 70'000) {
                host.turn_over();
            }
        };
        const auto sat = door.sit();
        CHECK(sat.has_value());  // one request, one answer
        CHECK(door.number() == 1);
        CHECK_FALSE(door.lost());
        CHECK(r.net.now - begin >= 70'000);
        CHECK(r.net.now - begin < 72'000);
    }
    SECTION("a question of the turn") {
        r.net.each_step = [&] {
            if (r.net.now - begin == 500) {
                CHECK(host.takes(r.target()));
            }
            if (r.net.now - begin == 60'000) {  // both wait for each other: the test ends and fails below
                host.turn_over();
            }
        };
        CHECK_FALSE(door.sit().has_value());
        CHECK(r.net.now - begin < 2000);  // he does not wait for the host, which waits for him
        REQUIRE(guest.question() != nullptr);
        CHECK(guest.reply(guest.question()->number, Asked::attack(guest.question()->asked)));
        r.net.steps(200);
        const auto said = host.said();
        REQUIRE(said.has_value());
        CHECK(said->second >= 0);
        host.turn_over();
        CHECK(door.sit().has_value());
    }
    r.net.each_step = {};
    CHECK(guest.here());
}

TEST_CASE("network turn: what waits to be read goes with the game it belongs to (#2455)", "[app][net]") {
    Ready r("openmoo2-net-other-game");
    app::NetHost& host = *r.net.host;
    r.joins(kSilent);
    r.net.comes_back = false;
    r.net.guests.at(1)->leave();
    r.net.steps(100);
    host.turn_begins();
    REQUIRE(host.takes(r.report(2, 1)));
    REQUIRE(host.said().has_value());
    host.turn_over();
    const bool another = GENERATE(false, true);
    if (another) {
        r.t.host->far_people.clear();  // as a load does (Session::forget_game)
    }
    r.net.steps(100);
    r.joins(kSilent);
    r.net.steps(1000);
    CHECK((r.net.guests.at(1)->question() != nullptr) == !another);
}

TEST_CASE("network turn: whoever comes back finds a way past those who only knock (#2455)", "[app][net]") {
    Ready r("openmoo2-net-door-full");
    r.joins(kSilent);
    r.net.guests.at(1)->leave();
    r.net.comes_back = false;
    std::vector<std::unique_ptr<net::Connection>> knocking;
    // New ones all the time, more than there is room for.
    r.net.each_step = [&] {
        if (r.net.now % 50 == 0) {
            knocking.push_back(r.net.connector.connect(r.net.place));
        }
    };
    r.net.steps(2000);
    const app::SeatSecret secret = r.net.guests.at(1)->secret();
    const auto back = r.net.make_guest(1, r.own, {}, secret);
    CHECK(back->join());
    CHECK(back->empire() == sim::PlayerId{1});
    // Who says nothing is gone after three seconds.
    r.net.each_step = {};
    r.net.steps(3100);
    const auto stands = [](const auto& line) {
        while (line->receive()) {
        }
        return line->open();
    };
    CHECK(std::ranges::none_of(knocking, stands));
    CHECK(back->here());
}
