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
#include <future>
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
        const app::SeatKey secret = before != net.guests.end() ? before->second->secret() : app::SeatKey{};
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

// The session holds another game now, as after a load or a new one (Session::forget_game): the people stay.
void another_game(app::Session& session) {
    session.far_people.clear();
    session.own_files = std::make_shared<app::OwnFiles>();
}

// He sits down once, as whoever plays already.
void sits_once(Ready& r) {
    app::Door door(r.net.guests.at(1)->line(), 1);
    REQUIRE(door.sit().has_value());
    app::leave_computer(*r.t.host);
    r.net.steps(50);
}

// The next turn has begun.
void next_date(app::Session& session) {
    auto next = std::make_shared<save::SaveFile>(*session.save);
    ++next->header.stardate_x10;
    session.save = std::move(next);
}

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
    net.steps(500);  // everything said so far has arrived
    net.comes_back = false;
    const int connections = net.connections;
    const Millis begin = net.now;
    std::set<bool> running;
    std::unique_ptr<app::NetGuest> late;
    // The turn's thread works until the clock of the others has gone on for more than a minute, in steps of eight
    // seconds; how long that takes here is no matter (#3010). Only the turn itself can look after the host's lines.
    std::promise<void> minute;
    const std::shared_future<void> over = minute.get_future().share();
    bool told = false;
    // At most so long: a check that fails meanwhile must not leave the thread waiting for ever.
    t.host->test_turn_holds = [over] { (void)over.wait_for(std::chrono::minutes{2}); };
    t.host->while_turn_runs = [&](const std::function<app::TurnStands()>&) {
        for (int n = 0; n < 800; ++n) {
            net.step_of_guests();
        }
        running.insert(net.guests.at(1)->turn()->running);
        if (net.now - begin >= 64'000 && !std::exchange(told, true)) {
            minute.set_value();
        }
    };
    TurnOnScreen screen(net, *t.host);
    const auto before = t.host->save;
    CHECK(screen.run());
    t.host->test_turn_holds = {};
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
    int turn = 0;
    turn = host.turn_begins();
    const Millis begin = r.net.now;
    reads = false;
    REQUIRE(r.t.host->seats);
    const auto& views = r.t.host->seats->views;
    const auto before = views[0].log.size();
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
    CHECK(views[1].log.size() == 5);
    CHECK(views[0].log.size() == before);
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
    CHECK(views[1].log.size() == 5);
    host.turn_over(turn);
}

TEST_CASE("network turn: a report for two guests leaves one saved line for each (#2782)", "[app][net]") {
    Ready r("openmoo2-net-shared-report");
    r.t.host->comforts.message_log = GENERATE(true, false);
    auto& host = *r.net.host;
    host.give_away(0);
    const int turn = host.turn_begins();
    REQUIRE(r.t.host->seats);
    const auto before = r.t.host->seats->views[0].log.size();
    r.t.host->turn = std::make_shared<app::TurnRecord>();
    auto report = r.report(0, 1);
    REQUIRE(host.takes(report));
    CHECK(r.t.host->turn->told);
    REQUIRE(host.said().has_value());
    report.told = r.t.host->turn->told;  // a save already held the line at this window
    REQUIRE(host.takes(report));
    REQUIRE(host.said().has_value());
    REQUIRE(r.t.host->seats->views[0].log.size() == before + 1);
    REQUIRE(r.t.host->seats->views[1].log.size() == 1);
    const auto first = r.t.host->seats->views[0].log.events().back().report;
    const auto second = r.t.host->seats->views[1].log.events().back().report;
    CHECK(first != 0);
    CHECK(second != 0);
    CHECK(first != second);
    CHECK((first >> 32U) == host.told().game);
    CHECK((second >> 32U) == host.told().game);
    CHECK(r.t.host->log.empty());
    host.turn_over(turn);
}

TEST_CASE("network turn: whoever is gone or silent costs the others one question, not all of them (#2455)",
          "[app][net]") {
    Ready r("openmoo2-net-silent");
    app::NetHost& host = *r.net.host;
    int turn = 0;
    const auto took = [&r] {
        const Millis begin = r.net.now;
        const auto said = r.decide();
        return std::pair{r.net.now - begin, said};
    };
    SECTION("he looks and says nothing") {
        r.joins(kSilent);
        turn = host.turn_begins();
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
        turn = host.turn_begins();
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
        turn = host.turn_begins();
        const Millis begin = r.net.now;
        for (int n = 0; n < 20; ++n) {
            (void)r.decide();
        }
        CHECK(r.net.now - begin >= 290'000);
        CHECK(r.net.now - begin <= 302'000);  // all of them together
        // The next turn is a new one.
        host.turn_over(turn);
        turn = host.turn_begins();
        CHECK(took().first >= 115'000);
    }
    SECTION("the person at the host does not want to wait") {
        r.joins(kSilent);
        turn = host.turn_begins();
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
    host.turn_over(turn);
}

TEST_CASE("network turn: more windows before a question give more time for it (#2455)", "[app][net]") {
    Ready r("openmoo2-net-more-time");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    int turn = 0;
    turn = host.turn_begins();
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
    host.turn_over(turn);
}

TEST_CASE("network turn: a seat that is taken back in the middle is asked at this computer (#2455)", "[app][net]") {
    Ready r("openmoo2-net-taken-back");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    int turn = 0;
    turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(1000);
    CHECK(host.waits());
    host.take_back(1);
    CHECK_FALSE(host.waits());
    CHECK_FALSE(host.said().has_value());
    CHECK_FALSE(host.takes(r.target()));  // its window opens here now
    r.net.steps(1000);
    CHECK(r.net.guests.at(1)->ended() == Ended::no_seat);
    host.turn_over(turn);
}

TEST_CASE("network turn: what a guest asks during a turn waits, only sitting down does not (#2455, #2721)",
          "[app][net]") {
    Ready r("openmoo2-net-held");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    int turn = 0;
    app::NetGuest& guest = *r.net.guests.at(1);
    app::Door door(guest.line(), 1);
    turn = host.turn_begins();
    const Millis begin = r.net.now;
    SECTION("a long turn") {
        r.net.each_step = [&] {
            if (r.net.now - begin == 70'000) {
                host.turn_over(turn);
            }
        };
        // By an old word he thinks that it is his turn: "not now" at once, and one request has one answer.
        CHECK_FALSE(door.sit().has_value());
        CHECK(door.away());
        CHECK(r.net.now - begin < 1000);
        CHECK(door.number() == 1);
        // Anything else waits for the end of the turn.
        const auto answer = guest.line()({.number = 2, .what = app::Request::Order{.text = "tax 1 20"}});
        REQUIRE(answer.has_value());
        CHECK(answer->code == app::Answer::Code::not_now);  // he does not sit there
        CHECK(r.net.now - begin >= 70'000);
        CHECK(r.net.now - begin < 72'000);
        r.net.steps(100);  // "turn" says that it is his
        app::Door again(guest.line(), 1);
        CHECK(again.sit().has_value());
    }
    SECTION("what was carried out before the turn is said again at once") {
        host.turn_over(turn);
        REQUIRE(door.sit().has_value());
        const app::Request done{.number = 2, .what = app::Request::Done{}};
        const auto first = guest.line()(done);
        REQUIRE(first.has_value());
        CHECK(first->code == app::Answer::Code::ok);
        turn = host.turn_begins();
        const Millis again = r.net.now;
        r.net.each_step = [&] {
            if (r.net.now - again == 60'000) {  // he would wait as long as the turn: the test ends and fails below
                host.turn_over(turn);
            }
        };
        const auto second = guest.line()(done);  // the answer was lost
        REQUIRE(second.has_value());
        CHECK(second->code == app::Answer::Code::ok);
        CHECK(r.net.now - again < 1000);
        host.turn_over(turn);
    }
    SECTION("a question of the turn") {
        r.net.each_step = [&] {
            if (r.net.now - begin == 500) {
                CHECK(host.takes(r.target()));
            }
            if (r.net.now - begin == 60'000) {  // both wait for each other: the test ends and fails below
                host.turn_over(turn);
            }
        };
        CHECK_FALSE(door.sit().has_value());
        CHECK_FALSE(guest.line()({.number = 2, .what = app::Request::Order{.text = "tax 1 20"}}).has_value());
        CHECK(r.net.now - begin < 2000);  // he does not wait for the host, which waits for him
        REQUIRE(guest.question() != nullptr);
        CHECK(guest.reply(guest.question()->number, Asked::attack(guest.question()->asked)));
        r.net.steps(200);
        const auto said = host.said();
        REQUIRE(said.has_value());
        CHECK(said->second >= 0);
        host.turn_over(turn);
        r.net.steps(100);
        app::Door again(guest.line(), 1);
        CHECK(again.sit().has_value());
    }
    r.net.each_step = {};
    CHECK(guest.here());
}

TEST_CASE("network turn: what waits to be read goes with the game it belongs to (#2455)", "[app][net]") {
    Ready r("openmoo2-net-other-game");
    app::NetHost& host = *r.net.host;
    int turn = 0;
    r.joins(kSilent);
    const bool arrived = GENERATE(false, true);  // at his computer, or still at the host
    const bool another = GENERATE(false, true);
    CAPTURE(arrived, another);
    if (!arrived) {
        r.net.comes_back = false;
        r.net.guests.at(1)->leave();
        r.net.steps(100);
    }
    turn = host.turn_begins();
    for (int n = 0; n < 5; ++n) {
        REQUIRE(host.takes(r.report(2, 1)));
        REQUIRE(host.said().has_value());
    }
    r.net.steps(1000);
    host.turn_over(turn);
    if (another) {
        another_game(*r.t.host);
    }
    r.net.steps(100);
    if (!arrived) {
        r.joins(kSilent);
    }
    r.net.steps(1000);
    CHECK((r.net.guests.at(1)->question() != nullptr) == !another);
    // The next question of the turn is the first thing he sees in the other game.
    turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(1000);
    REQUIRE(r.net.guests.at(1)->question() != nullptr);
    CHECK((r.net.guests.at(1)->question()->asked.question->kind == Kind::target) == another);
    host.turn_over(turn);
}

// So a guest whose program stayed open reads nothing any more that came before (the test above).
TEST_CASE("network turn: a host that was started anew names another game (#2455)", "[app][net]") {
    Ready r("openmoo2-net-host-anew");
    r.joins(kSilent);
    r.net.steps(100);
    REQUIRE(r.net.guests.at(1)->turn().has_value());
    const std::uint32_t before = r.net.guests.at(1)->turn()->game;
    r.net.guests.clear();
    r.t.host->guests.reset();
    r.net.open(r.t);
    r.net.host->give_away(1);
    r.joins(kSilent);
    r.net.steps(100);
    CHECK(r.net.guests.at(1)->turn()->game != before);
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
    const app::SeatKey secret = r.net.guests.at(1)->secret();
    const auto back = r.net.make_guest(1, r.own, {}, secret);
    CHECK(back->join());
    CHECK(back->empire() == sim::PlayerId{1});
    // Who says nothing is gone after five seconds.
    r.net.each_step = {};
    r.net.steps(5100);
    const auto stands = [](const auto& line) {
        while (line->receive()) {
        }
        return line->open();
    };
    CHECK(std::ranges::none_of(knocking, stands));
    CHECK(back->here());
}

// ---- what the reader of this piece found missing ----

TEST_CASE("network turn: a guest's bombs all fall, then he is asked what comes next (#2455)", "[app][net]") {
    Ready r("openmoo2-net-bombs");
    app::NetHost& host = *r.net.host;
    std::vector<app::BattleQuestion> asked;
    r.joins([&asked](const app::TurnQuestion& q) {
        asked.push_back(*q.question);
        return std::optional{app::kNoBattleAnswer};
    });
    int colony = -1;
    for (int c = 0; c < r.tables->num_colonies; ++c) {
        colony = r.tables->colonies.i8(c, 0) > 1 ? c : colony;
    }
    REQUIRE(colony >= 0);
    int fallen = 0;
    app::BattleQuestion q{.kind = Kind::bombing, .turn = &r.turn, .tables = r.tables.get()};
    q.choice.colony = colony;
    q.choice.attacker = 1;
    q.choice.stage = 1;
    q.choice.bombs = 3;
    q.bombing.hits = 3;
    q.bombing.drop = [&fallen] { return 3 - ++fallen; };
    const int turn = host.turn_begins();
    REQUIRE(host.takes(q));
    CHECK(fallen == 3);
    for (int n = 0; n < 1000 && host.waits() && !host.said(); ++n) {
        r.net.step();
    }
    CHECK_FALSE(host.waits());
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].kind == Kind::choice);
    CHECK(asked[0].choice.stage == 2);
    CHECK(asked[0].choice.bombs < 0);
    host.turn_over(turn);
}

TEST_CASE("network turn: the end of an old turn does not end the one that runs (#2455)", "[app][net]") {
    Ready r("openmoo2-net-old-turn");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    const int old = host.turn_begins();
    host.turn_over(old);
    const int turn = host.turn_begins();
    REQUIRE(turn != old);
    REQUIRE(host.takes(r.target()));
    host.turn_over(old);  // a window has held its worker for longer
    CHECK(host.waits());
    r.net.steps(100);
    CHECK(r.net.guests.at(1)->turn()->running);
    host.turn_over(turn);
    CHECK_FALSE(host.waits());
}

TEST_CASE("network turn: everybody hears for whom the turn waits, also at the host (#2455)", "[app][net]") {
    Ready r("openmoo2-net-whom");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    const auto asked = [&r] {
        r.net.steps(200);
        return r.net.guests.at(1)->turn()->asked;
    };
    const int turn = host.turn_begins();
    CHECK(asked() == std::nullopt);
    REQUIRE(host.takes(r.target()));
    CHECK(asked() == std::uint8_t{1});
    host.do_not_wait();
    REQUIRE(host.said().has_value());
    CHECK(asked() == std::nullopt);
    // He let it run out, so he is not asked, and nobody says that he is.
    REQUIRE(host.takes(r.target()));
    CHECK(asked() == std::nullopt);
    REQUIRE(host.said().has_value());
    // A window at the host: the others see why they wait. The turn goes on when its thread works again.
    CHECK_FALSE(host.takes(r.report(0, 2)));
    CHECK(asked() == std::uint8_t{0});
    host.look_after();
    CHECK(asked() == std::nullopt);
    host.waits_here(sim::PlayerId{0});  // a battle on the screen of the host
    CHECK(asked() == std::uint8_t{0});
    host.turn_over(turn);
    CHECK(asked() == std::nullopt);
}

TEST_CASE("network turn: a speech whose texts are missing does not go on as if there were none (#541, #2455)",
          "[app][net]") {
    Ready r("openmoo2-net-no-texts");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    const int turn = host.turn_begins();
    app::BattleQuestion q{.kind = Kind::speech, .turn = &r.turn, .tables = r.tables.get()};
    q.attacker = 2;
    q.defender = 1;
    q.message = 5;
    REQUIRE(host.takes(q));  // the made-up data have no such file
    CHECK_FALSE(host.fault().empty());
    REQUIRE(host.said().has_value());
    r.net.steps(500);
    CHECK(r.net.guests.at(1)->question() == nullptr);
    REQUIRE(host.takes(r.report(2, 1)));
    CHECK(host.fault().empty());
    host.turn_over(turn);
}

TEST_CASE("network turn: an answer that has arrived counts when the host's program stood still (#2455)", "[app][net]") {
    Ready r("openmoo2-net-asleep");
    bool answers = false;
    r.joins(
        [&answers](const app::TurnQuestion& q) { return answers ? std::optional{Asked::attack(q)} : std::nullopt; });
    app::NetHost& host = *r.net.host;
    const int turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(500);
    REQUIRE(r.net.guests.at(1)->question() != nullptr);
    // He answers, but this computer sleeps before it has looked at its lines again.
    answers = true;
    for (int n = 0; n < 200; ++n) {
        r.net.step_of_guests();
    }
    CHECK(r.net.guests.at(1)->question() == nullptr);
    r.net.now += 200'000;
    const auto said = host.said();
    REQUIRE(said.has_value());
    CHECK(said->second >= 0);
    host.turn_over(turn);
}

TEST_CASE("network turn: a very large war does not break the line of a guest (#2455)", "[app][net]") {
    Ready r("openmoo2-net-large-war");
    int read = 0;
    r.joins([&read](const app::TurnQuestion&) {
        ++read;
        return std::optional{app::kNoBattleAnswer};
    });
    app::NetHost& host = *r.net.host;
    const int connections = r.net.connections;
    const int turn = host.turn_begins();
    constexpr int kWindows = 220;
    for (int n = 0; n < kWindows; ++n) {
        REQUIRE(host.takes(r.report(2, 1)));
        REQUIRE(host.said().has_value());
        r.net.steps(50);  // the turn goes on meanwhile, and what was sent arrives
    }
    r.net.steps(120'000);
    CHECK(r.net.connections == connections);
    CHECK(r.net.guests.at(1)->here());
    CHECK(read > app::NetHost::kMostAtOnce);  // the oldest of a very long row may go, the line stays
    host.turn_over(turn);
}

TEST_CASE("network turn: nobody gets in after the host has closed the game (#2455)", "[app][net]") {
    Ready r("openmoo2-net-closed");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    const int turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(100);
    host.close();
    CHECK(host.said() == std::optional{app::kNoBattleAnswer});  // and nobody waits for him
    r.net.steps(40'000);                                        // his program tries again and again
    CHECK_FALSE(r.net.guests.at(1)->here());
    CHECK_FALSE(host.guests().at(1).here);
    // Whoever knocks hears it at once and does not wait for the end of his patience.
    const Millis begin = r.net.now;
    CHECK_FALSE(r.net.guests.at(1)->join());
    CHECK(r.net.guests.at(1)->ended() == Ended::left);
    CHECK(r.net.now - begin < 1000);
    host.turn_over(turn);
}

TEST_CASE("network turn: somebody here plays for a person who is gone, and he gets his seat back (#2455, S186)",
          "[app][net]") {
    Ready r("openmoo2-net-stand-in");
    app::NetHost& host = *r.net.host;
    app::HostTable& table = r.t.table;
    CHECK_FALSE(host.play_here(1));  // nobody has ever sat there
    r.joins(kSilent);
    r.net.steps(100);
    app::Door door(r.net.guests.at(1)->line(), 1);
    REQUIRE(door.sit().has_value());
    CHECK_FALSE(host.play_here(1));  // he is there
    CHECK_FALSE(host.play_here(0));  // that is no seat of a guest
    r.net.comes_back = false;
    r.net.guests.at(1)->leave();
    app::leave_computer(*r.t.host);
    r.net.steps(100);

    // He goes in the middle of a turn: the question opens here.
    const std::uint32_t date = static_cast<std::uint32_t>(save::full_stardate(*r.t.host->save));
    int turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    CHECK(host.play_here(1));
    CHECK_FALSE(host.waits());
    CHECK_FALSE(host.takes(r.target()));
    CHECK_FALSE(table.far(1));
    CHECK(host.guests().at(1).stand_in);
    // He is back before the turn is over: he waits for its end.
    r.joins(kSilent);
    r.net.steps(100);
    CHECK_FALSE(table.far(1));
    CHECK(r.net.guests.at(1)->turn()->stand_in == std::vector<std::uint8_t>{1});
    host.turn_over(turn);
    // Then somebody sits at the game for him: he gets the seat when they are through.
    REQUIRE(app::take_seat(*r.t.host, 1, "one door").has_value());
    r.net.steps(1000);
    CHECK_FALSE(table.far(1));
    CHECK(r.net.guests.at(1)->turn()->playing == std::uint8_t{1});
    app::leave_computer(*r.t.host);
    r.net.steps(100);
    CHECK(table.far(1));
    CHECK_FALSE(host.guests().at(1).stand_in);
    CHECK(r.net.guests.at(1)->turn()->stand_in.empty());
    CHECK(r.net.guests.at(1)->played() == std::vector{date});  // what he is told
    // He plays as before, and asks for his seat by the same secret.
    app::Door again(r.net.guests.at(1)->line(), 1);
    CHECK(again.sit().has_value());
    r.net.guests.at(1)->forget_played();
    r.joins(kSilent);
    CHECK(r.net.guests.at(1)->played().empty());  // told once
    turn = host.turn_begins();
    CHECK(host.takes(r.target()));
    host.turn_over(turn);
}

// ---- what the second reading found ----

TEST_CASE("network turn: another game while somebody plays for a guest leaves nothing of the old one (#2455)",
          "[app][net]") {
    Ready r("openmoo2-net-other-game-here");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    app::NetGuest& guest = *r.net.guests.at(1);
    sits_once(r);
    r.net.comes_back = false;
    const bool arrived = GENERATE(false, true);
    const bool another = GENERATE(false, true);
    CAPTURE(arrived, another);
    int turn = host.turn_begins();
    REQUIRE(host.takes(r.report(2, 1)));
    REQUIRE(host.said().has_value());
    r.net.steps(arrived ? 500 : 0);
    guest.leave();
    r.net.steps(100);
    host.turn_over(turn);
    REQUIRE(host.play_here(1));
    turn = host.turn_begins();  // a turn that somebody plays for him
    host.turn_over(turn);
    if (another) {
        another_game(*r.t.host);
    }
    r.net.steps(100);
    REQUIRE(guest.join());  // the same program
    r.net.steps(1000);
    CHECK((guest.question() != nullptr) == !another);
    CHECK(guest.played().empty() == another);
}

TEST_CASE("network turn: the last person of a game gets his seat back, too (#2455, S186)", "[app][net]") {
    Ready r("openmoo2-net-last-back");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    sits_once(r);
    r.net.comes_back = false;
    r.net.guests.at(1)->leave();
    r.net.steps(100);
    // The person at the host has fallen: a game of one, whose person is always the one who plays.
    r.t.host->save = std::make_shared<const save::SaveFile>(with_one_person(*r.t.host->save));
    r.t.host->viewer = 1;
    REQUIRE(host.play_here(1));
    r.net.steps(100);
    CHECK_FALSE(r.t.table.far(1));
    r.joins(kSilent);
    r.net.steps(100);
    // Whoever plays for him never gets up from the game: he has his seat when that turn runs, before anything asks.
    CHECK_FALSE(r.t.table.far(1));
    CHECK(host.guests().at(1).stand_in);
    host.turn_comes();
    CHECK(r.t.table.far(1));
    CHECK_FALSE(host.guests().at(1).stand_in);
    r.net.steps(100);
    app::Door door(r.net.guests.at(1)->line(), 1);
    CHECK(door.sit().has_value());
}

TEST_CASE("network turn: whoever comes back hears only of turns that somebody played for him (#2455, S186)",
          "[app][net]") {
    Ready r("openmoo2-net-played");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    sits_once(r);
    r.net.comes_back = false;
    r.net.guests.at(1)->leave();
    r.net.steps(100);
    REQUIRE(host.play_here(1));
    r.net.steps(100);
    const auto date = static_cast<std::uint32_t>(save::full_stardate(*r.t.host->save));
    SECTION("he is back before anybody has done anything") {
        r.joins(kSilent);
        r.net.steps(500);
        CHECK(r.t.table.far(1));
        CHECK(r.net.guests.at(1)->played().empty());
    }
    SECTION("one turn was played, and he is in time for the next") {
        const int turn = host.turn_begins();
        host.turn_over(turn);
        next_date(*r.t.host);
        r.net.steps(100);
        r.joins(kSilent);
        r.net.steps(500);
        CHECK(r.t.table.far(1));
        CHECK(r.net.guests.at(1)->played() == std::vector{date});
    }
    SECTION("somebody sits at the next one already") {
        const int turn = host.turn_begins();
        host.turn_over(turn);
        next_date(*r.t.host);
        REQUIRE(app::take_seat(*r.t.host, 1, "one door").has_value());
        r.net.steps(100);
        r.joins(kSilent);
        r.net.steps(500);
        CHECK_FALSE(r.t.table.far(1));
        CHECK(r.net.guests.at(1)->played() == std::vector{date, date + 1});
        app::leave_computer(*r.t.host);
    }
}

TEST_CASE("network turn: a closed game waits for nobody who would be asked later (#2455)", "[app][net]") {
    Ready r("openmoo2-net-closed-later");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    const int turn = host.turn_begins();
    host.close();  // while the turn is calculated
    for (int n = 0; n < 3; ++n) {
        REQUIRE(host.takes(r.target()));
        CHECK(host.said() == std::optional{app::kNoBattleAnswer});
    }
    host.turn_over(turn);
}

TEST_CASE("network turn: whoever has answered in time is asked again after the host has slept (#2455)", "[app][net]") {
    Ready r("openmoo2-net-slept");
    r.joins([](const app::TurnQuestion& q) { return std::optional{Asked::attack(q)}; });
    app::NetHost& host = *r.net.host;
    const int turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(100);        // he answers at once
    r.net.now += 1'000'000;  // the host's computer sleeps before its turn has looked
    const auto first = host.said();
    REQUIRE(first.has_value());
    CHECK(first->second >= 0);
    r.net.steps(5000);  // his line has broken meanwhile, and he is back
    REQUIRE(r.net.guests.at(1)->here());
    CHECK(r.decide().second >= 0);
    host.turn_over(turn);
}

// ---- a reading of the whole of step 5, as the players live it (#2715 to #2725) ----

namespace {

// The computer plays empire 1 in this game.
save::SaveFile without_him(save::SaveFile game) {
    constexpr std::size_t kControl = 0x28;
    game.players[1].raw[kControl] = 0;
    return game;
}

// The line of person 1 breaks, and nobody gets through until comes_back().
void cut_off(Ready& r) {
    r.net.comes_back = false;
    r.net.connector.stop_listening();
    r.net.connector.weather().cut = 10'000;
    for (int n = 0; n < 5000 && (r.net.guests.at(1)->here() || r.net.host->guests().at(1).here); ++n) {
        r.net.step();
    }
    REQUIRE_FALSE(r.net.guests.at(1)->here());
    REQUIRE_FALSE(r.net.host->guests().at(1).here);
}
void comes_back(Ready& r) {
    r.net.connector.weather().cut = 0;
    REQUIRE(r.net.connector.listen().has_value());
    REQUIRE(r.net.guests.at(1)->join());
}

}  // namespace

TEST_CASE("network turn: two guests who leave at the same moment (#2715)", "[app][net]") {
    Net net({.least = 1, .most = 1});
    TwoTables t(test::make_galaxy_data("openmoo2-net-both-leave"), 3, {});
    net.open(t);
    const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    for (std::uint16_t e = 0; e < 3; ++e) {  // their lines stand in this order at the host
        net.host->give_away(e);
        net.guests[e] = net.make_guest(e, own, kSilent);
        REQUIRE(net.guests[e]->join());
        REQUIRE(net.guests[e]->empire() == e);
    }
    net.steps(100);
    net.comes_back = false;
    net.guests.at(0)->leave();
    net.guests.at(2)->leave();
    for (int n = 0; n < 5; ++n) {
        net.step_of_guests();  // both goodbyes are there before the host looks again
    }
    net.host->pump(net.now);
    const auto guests = net.host->guests();
    CHECK_FALSE(guests.at(0).here);
    CHECK(guests.at(1).here);
    CHECK_FALSE(guests.at(2).here);
    CHECK(guests.at(0).ended == Ended::left);
    CHECK(guests.at(2).ended == Ended::left);
    net.steps(100);
    CHECK(net.guests.at(1)->here());
}

TEST_CASE("network turn: a loaded game in which the computer plays his empire has no seat for him (#2716)",
          "[app][net]") {
    Ready r("openmoo2-net-no-person");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    app::Session& session = *r.t.host;
    sits_once(r);
    const auto his = session.save;
    r.net.comes_back = false;
    another_game(session);
    session.save = std::make_shared<const save::SaveFile>(without_him(*his));
    r.net.steps(200);
    CHECK_FALSE(r.t.table.far(1));
    CHECK(session.far_people.empty());
    CHECK_FALSE(r.net.guests.at(1)->here());
    CHECK(r.net.guests.at(1)->ended() == Ended::no_seat);
    // Nothing of that empire goes to him, and nobody plays for him.
    const int turn = host.turn_begins();
    CHECK_FALSE(host.takes(r.report(2, 1)));
    host.turn_over(turn);
    CHECK_FALSE(host.play_here(1));
    // Neither he nor somebody new gets a seat there.
    const auto again = r.net.make_guest(1, r.own, {}, r.net.guests.at(1)->secret());
    CHECK_FALSE(again->join());
    CHECK(again->ended() == Ended::no_seat);
    CHECK_FALSE(r.net.host->code(1).has_value());
    // A game with him is open again: his seat has waited.
    another_game(session);
    session.save = his;
    r.net.steps(200);
    r.joins(kSilent);
    CHECK(r.t.table.far(1));
    app::Door door(r.net.guests.at(1)->line(), 1);
    CHECK(door.sit().has_value());
}

TEST_CASE("network turn: a seat is his before he has sat down for the first time (#2717)", "[app][net]") {
    Ready r("openmoo2-net-first-seat");
    app::NetHost& host = *r.net.host;
    r.net.comes_back = false;
    const auto somebody_new = [&r] {
        const auto guest = r.net.make_guest(1, r.own);
        return std::pair{guest->join(), guest->ended()};
    };
    SECTION("his line breaks while he waits for his turn") {
        r.joins(kSilent);
        r.net.steps(100);
        cut_off(r);
        r.net.connector.weather().cut = 0;
        REQUIRE(r.net.connector.listen().has_value());
        CHECK(somebody_new() == std::pair{false, Ended::wrong_code});
        CHECK(host.play_here(1));
        r.joins(kSilent);  // with his secret
        CHECK(r.net.guests.at(1)->empire() == sim::PlayerId{1});
    }
    SECTION("the word that he sits there has never reached him: his code was used all the same, and he has the seat") {
        auto guest = r.net.make_guest(1, r.own);
        REQUIRE(guest->start());
        for (int n = 0; n < 1000 && !host.guests().at(1).here; ++n) {
            r.net.step();
            guest->pump(r.net.now);
        }
        REQUIRE(host.guests().at(1).here);
        REQUIRE_FALSE(guest->here());
        const app::SeatKey secret = guest->secret();
        CHECK(secret.seat_secret());
        guest.reset();  // his program ends in this moment
        r.net.steps(100);
        CHECK_FALSE(host.guests().at(1).here);
        CHECK_FALSE(host.code(1).has_value());
        CHECK(somebody_new() == std::pair{false, Ended::wrong_code});
        if (GENERATE(false, true)) {
            r.net.guests[1] = r.net.make_guest(1, r.own, {}, secret);
            CHECK(r.net.guests[1]->join());
        } else {  // a new code ends it
            REQUIRE(host.offer_anew(1));
            CHECK(somebody_new().first);
            const auto late = r.net.make_guest(1, r.own, {}, secret);
            CHECK_FALSE(late->join());
            CHECK(late->ended() == Ended::no_seat);
        }
    }
}

TEST_CASE("network turn: an answer without a line that comes too late is told to him (#2720)", "[app][net]") {
    Ready r("openmoo2-net-late-answer");
    r.joins(kSilent);
    app::NetHost& host = *r.net.host;
    app::NetGuest& guest = *r.net.guests.at(1);
    sits_once(r);
    const int turn = host.turn_begins();
    REQUIRE(host.takes(r.target()));
    r.net.steps(100);
    REQUIRE(guest.question() != nullptr);
    const std::uint32_t number = guest.question()->number;
    const auto attack = Asked::attack(guest.question()->asked);
    const bool answers = GENERATE(true, false);
    const bool in_time = GENERATE(false, true);
    CAPTURE(answers, in_time);
    cut_off(r);
    if (answers) {
        CHECK(guest.reply(number, attack));
    }
    std::optional<std::pair<int, int>> said;
    if (!in_time) {
        for (int n = 0; n < 200'000 && !said; ++n) {
            r.net.step();
            said = host.said();
        }
        CHECK(said == std::optional{app::kNoBattleAnswer});
    }
    comes_back(r);
    r.net.steps(500);
    if (in_time && answers) {
        said = host.said();
        REQUIRE(said.has_value());
        CHECK(said->second >= 0);  // it counts
    }
    CHECK(guest.take_missed() == (answers && !in_time));
    CHECK_FALSE(guest.take_missed());  // once
    host.do_not_wait();
    (void)host.said();
    host.turn_over(turn);
}

TEST_CASE("network turn: whoever comes back hears that the turn is over behind its windows (#2721)", "[app][net]") {
    Ready r("openmoo2-net-word-behind");
    int read = 0;
    const bool gone = GENERATE(false, true);  // or his line stands all the time
    CAPTURE(gone);
    r.joins([&read](const app::TurnQuestion&) {
        ++read;
        return std::optional{app::kNoBattleAnswer};
    });
    app::NetHost& host = *r.net.host;
    app::NetGuest& guest = *r.net.guests.at(1);
    sits_once(r);
    const int turn = host.turn_begins();
    r.net.steps(100);
    REQUIRE(guest.turn()->running);
    if (gone) {
        cut_off(r);
    }
    constexpr int kWindows = 5;
    for (int n = 0; n < kWindows; ++n) {
        REQUIRE(host.takes(r.report(2, 1)));
        REQUIRE(host.said().has_value());
    }
    next_date(*r.t.host);
    host.turn_over(turn);
    host.pump(r.net.now);
    if (gone) {
        comes_back(r);
    }
    for (int n = 0; n < 1000 && guest.turn()->running; ++n) {
        r.net.step();
    }
    REQUIRE_FALSE(guest.turn()->running);
    // All of them are here already, read or not: no time passes any more.
    while (const app::NetQuestion* const window = guest.question()) {
        ++read;
        REQUIRE(guest.reply(window->number, app::kNoBattleAnswer));
    }
    CHECK(read == kWindows);
    CHECK(guest.turn()->stardate == static_cast<std::uint32_t>(save::full_stardate(*r.t.host->save)));
}

// A request that goes out again over a new line would name the newest turn, although he has not read its windows.
TEST_CASE("network turn: whoever has windows to read does not sit down before (#2721)", "[app][net]") {
    Ready r("openmoo2-net-unread");
    r.joins(kSilent);  // they stay open
    app::NetHost& host = *r.net.host;
    app::NetGuest& guest = *r.net.guests.at(1);
    sits_once(r);
    const int turn = host.turn_begins();
    for (int n = 0; n < 2; ++n) {
        REQUIRE(host.takes(r.report(2, 1)));
        REQUIRE(host.said().has_value());
    }
    next_date(*r.t.host);
    host.turn_over(turn);
    r.net.steps(1000);
    // Everything is there: the windows, and behind them the word that it is his turn.
    REQUIRE(guest.question() != nullptr);
    REQUIRE_FALSE(guest.turn()->running);
    app::Door door(guest.line(), 1);
    CHECK_FALSE(door.sit().has_value());
    CHECK(door.away());
    CHECK_FALSE(app::human_at_computer(*r.t.host).has_value());
    while (const app::NetQuestion* const window = guest.question()) {
        REQUIRE(guest.reply(window->number, app::kNoBattleAnswer));
    }
    CHECK(door.sit().has_value());
}
