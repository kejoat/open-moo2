// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A network game in the running program (#2482): two programs with their stacks of screens and what the main loop does
// for them, a bad line between them, and beside them the same game at one computer. The maps open and the turns run by
// themselves; the game stays the same, byte for byte. One process, made-up data; only the test over the library's line
// opens ports, on 127.0.0.1.
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../../src/app/src/net_room_flow.hpp"
#include "../../src/app/src/running_session.hpp"
#include "../../src/app/src/turn_run.hpp"
#include "../log_to_file.hpp"
#include "../net/bad_line.hpp"
#include "../test_tmp.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/net_room.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/library_line.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "script_question.hpp"
#include "seat_keys.hpp"
#include "two_tables.hpp"

using namespace two_tables;
using namespace net_programs;

namespace {

// Measuring (#3055): every guest who came in over the library.
struct Join {
    int rounds = 0;
    net::Millis ms = 0;
    int wrong = 0;
    std::string story{};
};
std::vector<Join> joins;
bool measures = false;
struct Calls final : net::Connector {
    explicit Calls(std::shared_ptr<net::Connector> l) : line(std::move(l)) {}
    openmoo2::Expected<std::string, std::string> listen() override { return line->listen(); }
    void stop_listening() override { line->stop_listening(); }
    std::unique_ptr<net::Connection> accept() override { return line->accept(); }
    std::unique_ptr<net::Connection> connect(const std::string& place) override {
        ++calls;
        return line->connect(place);
    }
    std::shared_ptr<net::Connector> line;
    int calls = 0;
};

// The programs of a game of two people, those of `elsewhere` at computers of their own.
class Programs {
public:
    // `boxes`: the data have the pictures of the program's boxes.
    Programs(const std::string& folder, const std::set<std::uint16_t>& elsewhere, bad_line::Weather weather,
             bool boxes = false, std::size_t people = 2)
        : Programs(boxes ? data_with_boxes(folder) : data_with_stories(folder), elsewhere,
                   std::make_shared<bad_line::Connector>(now, weather, 11), nullptr, people) {}
    // Over the line of the library, with the clock of the computer. `calls`: what the guests call with.
    Programs(const fs::path& data, const std::set<std::uint16_t>& elsewhere, std::shared_ptr<net::Connector> listens,
             std::shared_ptr<net::Connector> calls, std::size_t people = 2)
        : real(calls != nullptr),
          line(std::move(listens)),
          guest_line(calls ? std::move(calls) : line),
          connector(std::dynamic_pointer_cast<bad_line::Connector>(line)),
          t(data, people, elsewhere, {},
            [this](TwoTables& tables, std::uint16_t e, app::Session& session, const app::AskPerson&) {
                begin(tables, e, session);
            }) {
        host.session = t.host.get();
        auto first = app::open_next_player(*t.host, "one door");
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first.has_value());
        host.screens->push(std::move(*first));
    }
    ~Programs() {
        // The screens go before what they show, the programs of the guests before the host's.
        for (auto& [e, guest] : guests) {
            guest.screens.reset();
            guest.session->net_game.reset();
        }
        host.screens.reset();
        t.host->net_game.reset();
    }
    Programs(const Programs&) = delete;
    Programs& operator=(const Programs&) = delete;

    // A moment of all programs.
    void round() {
        pass(16);
        host.round();
        for (auto& [e, guest] : guests) {
            guest.round();
        }
    }
    void pass_round_of_host() {
        now += 16;
        host.round();
    }
    void pass(Millis time) {
        now += time;
        if (real) {
            net::LineLibrary::look_after();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    [[nodiscard]] Program& of(std::uint16_t e) {
        const auto guest = guests.find(e);
        return guest != guests.end() ? guest->second : host;
    }
    [[nodiscard]] app::HostedGame& game() { return dynamic_cast<app::HostedGame&>(*t.host->net_game); }
    [[nodiscard]] app::JoinedGame& joined(std::uint16_t e) {
        return dynamic_cast<app::JoinedGame&>(*guests.at(e).session->net_game);
    }

    Millis now = 0;
    bool real = false;
    std::string place{};
    std::shared_ptr<net::Connector> line, guest_line;
    std::shared_ptr<bad_line::Connector> connector;  // the same, null with the library
    Program host{};
    std::map<std::uint16_t, Program> guests{};
    TwoTables t;

private:
    void begin(TwoTables& tables, std::uint16_t e, app::Session& session) {
        const app::NetClock clock = [this] { return real ? app::steady_millis() : now; };
        if (!tables.host->net_game) {
            // Compared with a game at one computer.
            tables.host->net_luck = [](std::uint32_t given) { return given; };
            auto game = std::make_shared<app::HostedGame>(*tables.host, line, clock, counted_luck);
            const auto opened = game->open({});
            REQUIRE(opened.has_value());
            place = *opened;
            tables.host->net_game = game;
            host.session = tables.host.get();
        }
        auto& hosted = dynamic_cast<app::HostedGame&>(*tables.host->net_game);
        hosted.host()->give_away(static_cast<sim::PlayerId>(e));
        const net::Millis begun = app::steady_millis();
        const auto calls = std::dynamic_pointer_cast<Calls>(guest_line);
        Join join;
        const auto code = [&hosted, e] {
            return *net::known_from_word(hosted.host()->code(static_cast<sim::PlayerId>(e)).value());
        };
        // While he waits for an answer the other computer goes on.
        session.net_game = std::make_shared<app::JoinedGame>(
            session, guest_line, place,
            [this] {
                pass(5);
                host.round();
            },
            clock, code());
        Program& guest = guests[e];
        guest.session = &session;
        guest.screens->push(app::others_play_screen(session, "one door"));
        std::string seen;
        for (int n = 0; (measures ? app::steady_millis() < begun + 58'000 : n < 2000) && !session.door; ++n) {
            ++join.rounds;
            const auto& g = joined(e).guest();
            const std::string now_seen =
                std::format("{}{}{}{}", calls ? calls->calls : 0, g.joining() ? " joins" : " waits",
                            g.host() ? " knows the host" : "",
                            g.ended() == net::Ended::no ? std::string{} : " " + std::string{net::to_string(g.ended())});
            if (now_seen != seen) {
                seen = now_seen;
                join.story += std::format("[{} ms: call {}] ", app::steady_millis() - begun, seen);
            }
            pass(16);
            tables.host->net_game->frame();
            session.net_game->frame();
            if (joined(e).guest().ended() == net::Ended::wrong_code) {  // the line broke at the proof: typed again
                ++join.wrong;
                joined(e).guest().begin_anew(code());
            }
        }
        join.ms = app::steady_millis() - begun;
        if (measures) {
            if (!session.door) {
                join.story += "NEVER";
            }
            joins.push_back(join);
        }
        REQUIRE(session.door);
        REQUIRE(joined(e).guest().empire() == static_cast<sim::PlayerId>(e));
    }
};

// Rounds until `there` says so.
template <class There>
void until(Programs& p, const char* what, const There& there) {
    int n = 0;
    for (; n < 60'000 && !there(); ++n) {
        p.round();
    }
    std::string seen = "the host shows " + p.host.shown() + ", notice: " + p.t.host->data_notice;
    for (auto& [e, guest] : p.guests) {
        seen += std::format("; guest {} shows {}, notice: {}", e, guest.shown(), guest.session->data_notice);
    }
    INFO("waited for: " << what << "; " << seen);
    REQUIRE(there());
}

// Turns of the whole game. Whose turn it is sees his map without doing anything; at the host's computer somebody has to
// come first. `few`: only orders that lead to no battle.
void play(Programs& p, int turns, bool few) {
    for (int turn = 0; turn < turns && !p.t.over(); ++turn) {
        INFO("turn " << turn);
        const auto before = save::full_stardate(*p.t.host->save);
        // In the order of the row, but whoever has no line at that moment is passed over: so it goes by whose map
        // opens.
        std::vector<save::Seat> open = save::living_seats(*p.t.one->save);
        while (!open.empty()) {
            auto next = open.end();
            int n = 0;
            until(p, "somebody's map", [&] {
                next = std::ranges::find_if(open, [&](const save::Seat& waits) {
                    Program& his = p.of(waits.empire);
                    if (his.shown() == "hand-over" && !p.guests.contains(waits.empire) && ++n % 60 == 0) {
                        his.click();
                    }
                    return his.shown() == "galaxy-map" && !his.screens->fading();
                });
                return next != open.end();
            });
            const save::Seat seat = *next;
            open.erase(next);
            Program& computer = p.of(seat.empire);
            INFO("empire " << seat.empire);
            CHECK(computer.session->viewer == seat.empire);
            for (auto& [e, guest] : p.guests) {
                CHECK((guest.shown() == "galaxy-map") == (e == seat.empire));  // nobody else plays meanwhile
            }
            REQUIRE(app::take_seat(*p.t.one, seat.empire, "one door").has_value());
            p.t.same("after sitting down");
            const auto roll = static_cast<std::uint32_t>(turn * 5 + seat.empire * 3);
            if (few) {
                for (int k = 0; k < 60; ++k) {
                    const auto reading = next_reading(*computer.session, seat.empire, roll);
                    if (!reading || !p.t.give(seat.empire, *reading).ok()) {
                        break;
                    }
                }
                (void)p.t.give(seat.empire,
                               {.player = seat.empire,
                                .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))}});
                for (const sim::Command& order : same_lists(*computer.session, seat.empire)) {
                    (void)p.t.give(seat.empire, order);
                }
            } else {
                p.t.play_seat(seat.empire, roll);
            }
            const bool last = app::finish_seat(*p.t.one);
            app::leave_computer(*p.t.one);
            computer.screens->request(app::end_seat(*computer.session, "one door"));
            if (!last) {
                p.t.same("after the end of a seat");
            }
        }
        sim::TurnHooks hooks;
        p.t.calculate_guest_battles(hooks);
        const std::string error = app::end_turn(*p.t.one, hooks);
        INFO(error);
        REQUIRE(error.empty());
        until(p, "the turn", [&] { return save::full_stardate(*p.t.host->save) != before; });
        p.t.one->pending_effects.clear();
        p.t.host->pending_effects.clear();
        p.t.same("after the turn");
    }
}

}  // namespace

TEST_CASE("network program: two guests play a whole game, and the host's program calculates it by itself (#2482)",
          "[app][net][hotseat]") {
    Programs p("openmoo2-net-programs", {0, 1},
               {.lost = 300, .twice = 300, .cut = 4, .least = 2, .most = 30, .largest = 1200});
    play(p, 10, false);
    CHECK(p.connector->counts().cut > 0);
    CHECK(p.joined(0).guest().here());
    CHECK(p.joined(1).guest().here());
}

TEST_CASE("network program: the same over the line of the library, also a bad one (#2482)", "[app][net][hotseat]") {
    if (content::environment_variable("OPENMOO2_LINE_TESTS").empty()) {
        SKIP("opens ports on 127.0.0.1: only with OPENMOO2_LINE_TESTS, see tests/CMakeLists.txt");
    }
    const bool bad = GENERATE(false, true);
    CAPTURE(bad);
    const net::LineLibrary library(bad ? net::LineWeather{.lost = 5, .twice = 5, .mixed = 5, .delay = 20}
                                       : net::LineWeather{});
    REQUIRE(net::LineLibrary::started());
    std::random_device luck;
    std::shared_ptr<net::LibraryConnector> listens;
    for (int n = 0; n < 50 && !listens; ++n) {  // the library wants a number, so numbers are tried
        listens = std::make_shared<net::LibraryConnector>(
            net::LibraryWay{.port = static_cast<std::uint16_t>(20000 + luck() % 40000)});
        if (!listens->listen().has_value()) {
            listens.reset();
        }
    }
    REQUIRE(listens);
    Programs p(data_with_stories(bad ? "openmoo2-net-library-bad" : "openmoo2-net-library"), {0, 1}, listens,
               std::make_shared<net::LibraryConnector>());
    play(p, bad ? 3 : 5, false);
    // On a slow machine a line may just be broken; the program makes it anew every two seconds (#2733).
    until(p, "both lines", [&] { return p.joined(0).guest().here() && p.joined(1).guest().here(); });
}

TEMPLATE_TEST_CASE_SIG("zz join measure", "[app][net]", ((int N), N), 0, 1, 2, 3, 4, 5, 6, 7) {
    if (content::environment_variable("OPENMOO2_LINE_TESTS").empty()) {
        SKIP("opens ports on 127.0.0.1");
    }
    measures = true;
    const bool busy = N >= 4;  // beside it threads that do nothing but work
    std::atomic<bool> ends{false};
    std::vector<std::thread> work;
    for (int n = 0; busy && n < 4; ++n) {
        work.emplace_back([&ends] {
            volatile std::uint64_t x = 0;
            while (!ends) {
                x = x + 1;
            }
        });
    }
    std::string fault;
    const net::Millis start = app::steady_millis();
    try {
        const net::LineLibrary library(net::LineWeather{.lost = 5, .twice = 5, .mixed = 5, .delay = 20});
        std::random_device luck;
        const fs::path data = data_with_stories(std::format("openmoo2-net-measure-{}", N));
        while (app::steady_millis() < start + 270'000) {
            std::shared_ptr<net::LibraryConnector> listens;
            for (int n = 0; n < 50 && !listens; ++n) {
                listens = std::make_shared<net::LibraryConnector>(
                    net::LibraryWay{.port = static_cast<std::uint16_t>(20000 + luck() % 40000)});
                if (!listens->listen().has_value()) {
                    listens.reset();
                }
            }
            const Programs p(data, {0, 1}, listens, std::make_shared<Calls>(std::make_shared<net::LibraryConnector>()));
        }
    } catch (...) {
        fault = "a game came to an end early";
    }
    ends = true;
    for (std::thread& t : work) {
        t.join();
    }
    std::vector<net::Millis> ms;
    std::size_t over = 0, never = 0, again = 0, wrong = 0;
    double rounds = 0, all = 0;
    std::string slow;
    for (const Join& j : joins) {
        ms.push_back(j.ms);
        over += j.rounds > 2000 ? 1U : 0U;
        never += j.story.ends_with("NEVER") ? 1U : 0U;
        again += j.story.find("call 2") != std::string::npos ? 1U : 0U;
        wrong += j.wrong > 0 ? 1U : 0U;
        rounds += j.rounds;
        all += static_cast<double>(j.ms);
        if ((j.rounds > 2000 || j.ms > 2500 || j.wrong > 0) && slow.size() < 12'000) {
            slow += std::format("SLOW {} rounds {} ms wrong {}: {}\n", j.rounds, j.ms, j.wrong, j.story);
        }
    }
    REQUIRE_FALSE(ms.empty());
    std::ranges::sort(ms);
    const auto at = [&](double part) {
        return ms[static_cast<std::size_t>(part * static_cast<double>(ms.size() - 1))];
    };
    std::cout
        << slow
        << std::format(
               "JOINS {} busy {}: {} guests, over 2000 rounds {}, never {}, called again {}, wrong code {}, {:.2f} ms "
               "a round; ms: half {}, 90% {}, 99% {}, 99.9% {}, most {}; {}\n",
               N, busy, ms.size(), over, never, again, wrong, all / rounds, at(.5), at(.9), at(.99), at(.999),
               ms.back(), fault);
    FAIL("only so that the numbers are shown");
}

TEST_CASE("network program: the person at the host and one elsewhere play one after the other (#2482)",
          "[app][net][hotseat]") {
    Programs p("openmoo2-net-program-host", {1}, {.least = 1, .most = 10});
    play(p, 4, true);
}

TEST_CASE("network program: nobody at the host sits down for a guest or while he plays (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-row", {1}, {.least = 1, .most = 10});
    app::HostedGame& game = p.game();
    until(p, "the first word", [&] { return game.host()->told().missing.size() == 2; });
    CHECK(game.may_sit(0));
    CHECK_FALSE(game.may_sit(1));
    REQUIRE(app::take_seat(*p.t.host, 0, "one door").has_value());
    p.round();
    CHECK_FALSE(game.may_sit(0));  // somebody plays
    (void)app::finish_seat(*p.t.host);
    app::leave_computer(*p.t.host);
    until(p, "the guest's map", [&] { return p.of(1).shown() == "galaxy-map"; });
    CHECK_FALSE(game.may_sit(0));
    CHECK(app::human_at_computer(*p.t.host) == std::uint16_t{1});
    // A click on the console of the host changes nothing.
    for (int n = 0; n < 200; ++n) {
        p.round();
        p.host.click();
    }
    CHECK(app::human_at_computer(*p.t.host) == std::uint16_t{1});
    CHECK(p.of(1).shown() == "galaxy-map");

    // The game is closed: whoever is left plays at this computer alone, with both people.
    game.close();
    CHECK(p.t.host->far_people.empty());
    CHECK_FALSE(p.t.host->guests);
    CHECK(game.may_sit(1));
    for (int n = 0; n < 40; ++n) {
        p.round();
    }
    CHECK_FALSE(p.joined(1).guest().here());
}

TEST_CASE("network program: a guest whose line is gone does not hold up his program (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-line", {1}, {.least = 1, .most = 10});
    app::NetGuest& guest = p.joined(1).guest();
    until(p, "the first word", [&] { return guest.turn().has_value(); });
    p.connector->stop_listening();
    p.connector->weather().cut = 10'000;
    until(p, "the cut", [&] { return !guest.here(); });
    // Every round takes the time of a round and no more, also while he tries again.
    const Millis begin = p.now;
    for (int n = 0; n < 500; ++n) {
        p.round();
    }
    CHECK(p.now - begin == 500 * 16);
    CHECK_FALSE(guest.here());
    // A click on his console does not end his program.
    for (int n = 0; n < 10; ++n) {
        p.of(1).click();
    }
    CHECK(p.of(1).shown() == "hand-over");
    p.connector->weather().cut = 0;
    REQUIRE(p.connector->listen().has_value());
    until(p, "the line", [&] { return guest.here(); });
}

TEST_CASE("network program: who comes next goes by the row, and whoever is gone is passed over (#2482)", "[app][net]") {
    app::TurnWord word{.missing = {0, 2, 5}};
    CHECK(app::next_in_row(word) == std::uint8_t{0});
    word.gone = {0};
    CHECK(app::next_in_row(word) == std::uint8_t{2});
    word.gone = {0, 2, 5};
    CHECK(app::next_in_row(word) == std::uint8_t{0});  // all of them: the row again
    word.playing = 2;
    CHECK(app::next_in_row(word) == std::nullopt);
    word.playing.reset();
    word.running = true;
    CHECK(app::next_in_row(word) == std::nullopt);
    CHECK(app::next_in_row({}) == std::nullopt);
}

TEST_CASE("network program: Classic opens no network game, and secrets are never the same (#2482)", "[app][net]") {
    CHECK(app::random_luck() != app::random_luck());
    CHECK(app::random_luck() != app::Luck{});
    Millis now = 0;
    const auto connector = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    auto session = program(test::make_galaxy_data("openmoo2-net-program-classic"), game_of(2));
    session->program_mode = save::SidecarMode::classic;
    app::HostedGame classic(*session, connector, [&now] { return now; });
    CHECK_FALSE(classic.open({1}).has_value());
    CHECK(classic.host() == nullptr);
    CHECK(app::HostTable(*session).roster().people.empty());
    CHECK_FALSE(session->guests);
    CHECK(session->far_people.empty());
    CHECK(connector->connect("the next room") == nullptr);  // nothing listens
}

// ---- the room at the host (#2766) ----

namespace {

Room::Buttons blocked_by(Block why) {
    return {why, why, why, why};
}

// The code of this seat, as somebody types it who has heard it.
app::SeatKey code_of(Programs& p, sim::PlayerId empire) {
    return *net::known_from_word(p.game().host()->code(empire).value());
}

// Another program at the door. The test can stop between the seat and its confirmation.
app::NetGuest visitor(Programs& p, app::GameList list, const app::SeatKey& key) {
    return app::NetGuest([&p] { return p.connector->connect(p.place); }, std::move(list), [&p] { return p.now; }, key);
}

}  // namespace

TEST_CASE("network room: only the public list of people, including a free seat (#2766)", "[app][net]") {
    Programs p("openmoo2-room-people", {1}, {.least = 1, .most = 10}, true, 3);
    p.round();  // the confirmation of the seat
    app::NetHost& host = *p.game().host();
    const Room before = host.waiting_room();
    REQUIRE(before.seats.size() == 3);
    CHECK(before.computers == 2);
    CHECK(before.begin == Block::none);
    CHECK(before.refused.empty());
    for (std::size_t e = 0; e < before.seats.size(); ++e) {
        const auto& seat = before.seats[e];
        const auto& player = p.t.host->save->players[e];
        CHECK(seat.person.empire == e);
        CHECK(seat.person.name == player.leader);
        CHECK(seat.person.race == player.race);
        CHECK(seat.person.race_picture == player.raw[0x25]);
        CHECK(seat.person.banner == player.raw[0x26]);
        CHECK_FALSE(seat.code);
        CHECK_FALSE(seat.gone_since);
        CHECK(seat.ended == net::Ended::no);
    }
    CHECK(before.seats[0].who == Who::mine);
    CHECK(before.seats[0].buttons == blocked_by(Block::mine));
    CHECK(before.seats[1].who == Who::here);
    CHECK(before.seats[1].buttons == Room::Buttons{Block::none, Block::here, Block::here, Block::here});

    auto other = std::make_shared<save::SaveFile>(*p.t.host->save);
    ++other->players[1].treasury_bc;
    other->players[3].leader = "Hidden";
    other->players[3].race = "Hidden";
    p.t.host->save = other;
    CHECK(host.waiting_room() == before);

    host.give_away(2);
    const Room free = host.waiting_room();
    CHECK(free.begin == Block::free);
    const auto& seat = free.seats.at(2);
    CHECK(seat.who == Who::free);
    REQUIRE(seat.code);
    CHECK(net::known_from_word(*seat.code));
    CHECK(seat.wrong_codes == 0);
    CHECK_FALSE(seat.closed);
    CHECK_FALSE(seat.gone_since);
    CHECK_FALSE(seat.other_data);
    CHECK(seat.buttons == Room::Buttons{Block::free, Block::none, Block::none, Block::none});
    host.take_back(2);
    CHECK(host.waiting_room() == before);
    other->players[3].raw[save::kSeatEliminatedOffset] = 1;
    CHECK(host.waiting_room().computers == 1);
    host.close();
    CHECK(host.waiting_room() == Room{});
}

TEST_CASE("network room: a newcomer gets the living seat after a load", "[app][net]") {
    Programs p("openmoo2-room-living", {1}, {.least = 1, .most = 1}, true, 3);
    auto& host = *p.game().host();
    host.give_away(0);
    host.give_away(2);
    auto other = std::make_shared<save::SaveFile>(*p.t.host->save);
    other->players[0].raw[save::kSeatEliminatedOffset] = 1;
    p.t.host->save = other;
    p.t.host->far_people.clear();
    p.t.host->own_files = std::make_shared<app::OwnFiles>();
    p.game().game_changed();
    host.look_anew();
    REQUIRE(host.told().fallen == std::vector<std::uint8_t>{0});
    auto guest = visitor(p, app::make_game_list(*p.of(1).session, {}, false), code_of(p, 2));
    REQUIRE(guest.start());
    for (int n = 0; n < 100 && !guest.here(); ++n) {
        p.round();
        guest.pump(p.now);
    }
    REQUIRE(guest.empire() == 2);
    p.round();
    CHECK(host.waiting_room().begin == Block::none);
}

TEST_CASE("network room: the first seat on its way, lost or confirmed, and a data warning (#2766)", "[app][net]") {
    Programs p("openmoo2-room-joining", {1}, {.least = 1, .most = 10}, true, 3);
    p.round();
    app::NetHost& host = *p.game().host();
    host.give_away(2);
    const Room free = host.waiting_room();
    auto list = app::make_game_list(*p.of(1).session, {}, false);
    list.data_number = std::string(64, 'b');
    auto guest = visitor(p, std::move(list), code_of(p, 2));
    REQUIRE(guest.start());
    for (int n = 0; n < 100 && !host.guests().at(2).here; ++n) {
        p.round();
        guest.pump(p.now);
    }
    REQUIRE(host.guests().at(2).here);
    REQUIRE_FALSE(guest.here());
    const Room joining = host.waiting_room();
    CHECK(joining.begin == Block::joining);
    CHECK(joining.seats.at(2).who == Who::joining);
    CHECK(joining.seats.at(2).buttons == Room::Buttons{Block::none, Block::none, Block::joining, Block::joining});
    CHECK_FALSE(joining.seats.at(2).code.has_value());
    SECTION("cut before the seat arrives: it is his, the game waits for him, and NEW CODE ends that") {
        guest.leave();
        p.round();
        const Room gone = host.waiting_room();
        CHECK(gone.seats.at(2).who == Who::gone);
        CHECK(gone.begin == Block::joining);
        CHECK(gone.seats.at(2).buttons == Room::Buttons{Block::none, Block::none, Block::gone, Block::none});
        REQUIRE(host.offer_anew(2));
        Room anew = host.waiting_room();
        REQUIRE(anew.seats.at(2).code.has_value());
        CHECK(anew.seats.at(2).code != free.seats.at(2).code);
        anew.seats.at(2).code = free.seats.at(2).code;
        CHECK(anew == free);
    }
    SECTION("the secret proves receipt even when both receipts are lost") {
        p.round();
        guest.pump(p.now);
        REQUIRE(guest.here());
        p.connector->weather().cut = 10'000;
        guest.leave();
        p.connector->weather().cut = 0;
        p.round();
        REQUIRE(host.waiting_room().seats.at(2).who == Who::gone);
        REQUIRE(guest.start());
        for (int n = 0; n < 100 && !host.guests().at(2).here; ++n) {
            p.round();
            guest.pump(p.now);
        }
        REQUIRE(host.guests().at(2).here);
        CHECK(host.secrets().at(2) == guest.secret());
        for (int n = 0; n < 5; ++n) {
            p.round();
            guest.pump(p.now);
        }
        CHECK(host.waiting_room().seats.at(2).who == Who::here);
        guest.leave();
        p.round();
        CHECK(host.waiting_room().seats.at(2).who == Who::gone);
    }
    SECTION("confirmed") {
        p.round();
        guest.pump(p.now);
        REQUIRE(guest.here());
        p.round();
        const Room here = host.waiting_room();
        CHECK(here.begin == Block::none);
        CHECK(here.seats.at(2).who == Who::here);
        CHECK(here.seats.at(2).other_data);
        CHECK(here.seats.at(1).other_data == !p.joined(1).guest().differences().empty());
    }
}

namespace {

void another_game(app::Session& session);

// The line of a program that stops in the middle of sitting down: from `mute` on nothing it says goes out and nothing
// comes in, but its line stays alive.
class Halting final : public net::Connection {
public:
    Halting(std::unique_ptr<net::Connection> line, const bool& mute) : line_(std::move(line)), mute_(mute) {}
    void send(std::span<const std::uint8_t> packet) override {
        if (!mute_) {
            line_->send(packet);
        }
    }
    void stays_alive() {
        constexpr std::array<std::uint8_t, 1> kAlive{2};
        line_->send(kAlive);
    }
    std::optional<std::vector<std::uint8_t>> receive() override { return mute_ ? std::nullopt : line_->receive(); }
    [[nodiscard]] std::size_t largest_packet() const noexcept override { return line_->largest_packet(); }
    [[nodiscard]] bool open() const noexcept override { return line_->open(); }
    void close() override { line_->close(); }

private:
    std::unique_ptr<net::Connection> line_;
    const bool& mute_;
};

}  // namespace

TEST_CASE("network room: whoever takes a seat and never says that it has arrived holds up nobody (#2766)",
          "[app][net]") {
    Programs p("openmoo2-room-arrives", {1}, {.least = 1, .most = 5}, true, 3);
    p.round();
    app::NetHost& host = *p.game().host();
    host.give_away(2);
    // A program of his own: it proves the code and asks for the seat as any other.
    bool mute = false;
    net::WordGuest word(*p.connector, [&p] { return p.now; });
    REQUIRE(word.use(host.code(2).value()));
    auto own = std::make_unique<Halting>(word.connect(p.place), mute);
    Halting* const line = own.get();
    net::Channel guest(std::move(own), [](std::uint8_t) { return std::optional{net::Channel::kMostBytes}; }, p.now);
    const app::GameList list = app::make_game_list(*p.of(1).session, {}, false);
    const auto say = [&](app::NetKind kind, app::NetBytes bytes) {
        guest.send(static_cast<std::uint8_t>(kind), std::move(bytes.value()), p.now);
    };
    say(app::NetKind::hello, app::write_hello(app::own_hello(list)));
    say(app::NetKind::list, app::write_list(list));
    say(app::NetKind::seat, app::write_seat({}));
    for (int n = 0; n < 200 && !host.guests().at(2).here; ++n) {
        p.round();
        if (!host.guests().at(2).here) {
            (void)guest.poll(p.now);
        }
    }
    REQUIRE(host.waiting_room().seats.at(2).who == Who::joining);
    mute = true;
    const app::NetPatience patience;
    CHECK(host.waiting_room().seats.at(2).buttons.new_code == Block::none);  // also meanwhile
    const Millis begin = p.now;
    const auto passes = [&](Millis until) {
        for (int n = 0; p.now - begin < until; ++n) {
            p.round();
            if (n % 60 == 0) {
                line->stays_alive();
            }
        }
    };
    passes(patience.join - 2000);
    CHECK(host.waiting_room().seats.at(2).who == Who::joining);
    passes(patience.join + 500);
    CHECK(host.waiting_room().seats.at(2).who == Who::gone);  // the code has been used
    REQUIRE(host.offer_anew(2));
    const Room room = host.waiting_room();
    CHECK(room.seats.at(2).who == Who::free);
    CHECK(room.seats.at(2).buttons.mine == Block::none);
    CHECK(room.seats.at(2).buttons.play_for == Block::none);
    CHECK(room.seats.at(1).who == Who::here);  // whoever sits there stays
    CHECK(host.play_here(2, true));
}

TEST_CASE("network room: a seat that is offered anew stays free, whatever its last line still does (#2766)",
          "[app][net]") {
    Programs p("openmoo2-room-anew", {1}, {.least = 1, .most = 5}, true);
    app::Session& session = *p.t.host;
    app::NetHost& host = *p.game().host();
    for (int n = 0; n < 20; ++n) {
        p.round();
    }
    REQUIRE(host.waiting_room().seats.at(1).who == Who::here);
    // A game in which the computer plays his empire: his line says goodbye, and its last words do not arrive.
    const auto his = session.save;
    auto without = std::make_shared<save::SaveFile>(*his);
    without->players[1].raw[save::kSeatControlOffset] = 0;
    session.save = std::move(without);
    another_game(session);
    p.connector->weather().lost = 10'000;
    host.pump(p.now += 16);
    session.save = his;
    another_game(session);
    REQUIRE(host.offer_anew(1));
    for (int n = 0; n < 5; ++n) {
        host.pump(p.now += 16);
    }
    CHECK(host.waiting_room().seats.at(1).who == Who::free);
    CHECK(host.secrets().empty());
}

TEST_CASE("network room: during the turn the lines change without a look into the game (#2766)", "[app][net]") {
    Programs p("openmoo2-room-turn", {1}, {.least = 1, .most = 10});
    p.round();
    app::NetHost& host = *p.game().host();
    auto& guest = p.joined(1).guest();
    const Room before = host.waiting_room();
    REQUIRE(before.seats.at(1).who == Who::here);
    const int turn = host.turn_begins();
    const auto game = std::exchange(p.t.host->save, nullptr);  // the turn owns it
    guest.leave();
    p.pass(16);
    p.game().frame();
    const Millis gone = p.now;
    p.pass(500);
    p.game().frame();
    const Room away = host.waiting_room();
    CHECK(away.begin == Block::turn_running);
    CHECK(away.computers == before.computers);
    REQUIRE(away.seats.size() == 2);
    for (std::size_t e = 0; e < away.seats.size(); ++e) {
        CHECK(away.seats[e].person == before.seats[e].person);
        CHECK(away.seats[e].buttons == blocked_by(Block::turn_running));
    }
    CHECK(away.seats[1].who == Who::gone);
    CHECK(away.seats[1].gone_since == gone);
    CHECK(away.seats[1].ended == net::Ended::left);
    CHECK_FALSE(away.seats[1].other_data);
    REQUIRE(guest.start());
    for (int n = 0; n < 100 && !guest.here(); ++n) {
        p.pass(16);
        p.game().frame();
        p.joined(1).frame();
    }
    REQUIRE(guest.here());
    const Room back = host.waiting_room();
    CHECK(back.seats.at(1).who == Who::here);
    CHECK_FALSE(back.seats.at(1).gone_since);
    CHECK(back.seats.at(1).ended == net::Ended::no);
    CHECK(back.seats.at(1).buttons == blocked_by(Block::turn_running));
    CHECK(away.seats[1].gone_since == gone);  // the earlier copy stands on its own
    p.t.host->save = game;
    host.turn_over(turn);
    CHECK(host.waiting_room() == before);
}

TEST_CASE("network room: only the last refusals, newest first, one of each kind (#2766)", "[app][net]") {
    Programs p("openmoo2-room-refused", {1}, {.least = 1, .most = 10}, true, 3);
    p.round();
    const auto& host = *p.game().host();
    const auto good = app::make_game_list(*p.of(1).session, {}, false);
    p.game().host()->give_away(2);
    app::SeatKey key = code_of(p, 2);  // the code opens the seat once, then it is his secret
    const auto refused = [&](app::GameList list, net::Ended why) {
        const auto count = host.refused().size();
        auto guest = visitor(p, std::move(list), key);
        REQUIRE(guest.start());
        for (int n = 0; n < 400 && (guest.joining() || host.refused().size() == count); ++n) {
            p.round();
            guest.pump(p.now);
        }
        REQUIRE(guest.ended() == why);
        REQUIRE(host.refused().size() == count + 1);
        key = guest.secret();
    };
    auto version = good;
    version.build = "foreign-words";
    auto parts = good;
    parts.ruleset = "other-rules";
    parts.mods = {{.id = "foreign-mod", .version = "1", .sha256 = std::string(64, 'a')},
                  {.id = "another-mod", .version = "2", .sha256 = std::string(64, 'b')}};
    parts.data_number = std::string(64, 'b');  // a warning alone never refuses anybody
    refused(version, net::Ended::other_version);
    refused(parts, net::Ended::other_parts);
    refused(parts, net::Ended::other_parts);
    refused(version, net::Ended::other_version);
    refused(parts, net::Ended::other_parts);
    using What = app::ListDifference::What;
    const Room room = host.waiting_room();
    REQUIRE(room.refused.size() == 4);
    CHECK(room.refused[0].why == net::Ended::other_parts);
    REQUIRE(room.refused[0].differences.size() == 2);  // the second mod is of the same kind
    CHECK(room.refused[0].differences[0].what == What::rules);
    CHECK(room.refused[0].differences[1].what == What::mod_extra);
    CHECK(room.refused[0].differences[1].id == "foreign-mod");
    CHECK(room.refused[1] ==
          Room::Refusal{net::Ended::other_version,
                        {app::program_difference(app::program_words(good.version, good.build),
                                                 app::program_words(good.version, "foreign-words"))}});
    CHECK(room.refused[3] == room.refused[0]);
    CHECK(room.seats.at(1).who == Who::here);
    CHECK(room.seats.at(2).who == Who::gone);  // it is his, only his program does not fit
    CHECK(room.begin == Block::joining);
    CHECK(host.waiting_room() == room);
}

// ---- what the reading of this piece found ----

namespace {

// As after a load or a new game (Session::forget_game): the session does not know who sits elsewhere.
void another_game(app::Session& session) {
    session.far_people.clear();
    session.own_files = std::make_shared<app::OwnFiles>();
}

// Whom the console of the host calls; "" = nobody, it only waits.
std::string called(Program& host) {
    const auto* console = dynamic_cast<const ui::HandOverScreen*>(host.screens->top());
    REQUIRE(console != nullptr);
    return console->ruler();
}

// The guest ends his turn without orders.
void ends_turn(Program& guest) {
    REQUIRE(guest.shown() == "galaxy-map");
    guest.screens->request(app::end_seat(*guest.session, "one door"));
}

}  // namespace

TEST_CASE("network program: a game of his own is the guest's alone (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-own", {1}, {.least = 1, .most = 10});
    Program& guest = p.of(1);
    app::HostedGame& game = p.game();
    until(p, "the line", [&] { return p.joined(1).guest().here(); });
    // He loads or begins one: the door goes (Session::forget_game), the game is his.
    another_game(*guest.session);
    guest.session->door.reset();
    const auto own = std::make_shared<const save::SaveFile>(game_of(2));
    guest.session->save = own;
    guest.session->in_game = true;
    for (int n = 0; n < 400; ++n) {
        p.pass_round_of_host();
        app::look_after_net_game(*guest.session);
    }
    CHECK_FALSE(guest.session->net_game);
    CHECK_FALSE(guest.session->door);
    CHECK(guest.session->save == own);
    CHECK_FALSE(game.host()->guests().at(1).here);  // the host has heard that he is gone
    CHECK(app::issue_command(*guest.session, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    p.guests.clear();
}

TEST_CASE("network program: only from the main menu of the Remake, and a copy is never saved (#2482)", "[app][net]") {
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const fs::path data = test::make_galaxy_data("openmoo2-net-program-refused");
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto session = classic ? program(data, std::nullopt) : program(data, game_of(2));
        if (classic) {
            session->program_mode = save::SidecarMode::classic;
        }
        const auto save = session->save;
        session->net_game =
            std::make_shared<app::JoinedGame>(*session, line, "the next room", [] {}, [&now] { return now; });
        CHECK_FALSE(dynamic_cast<app::JoinedGame&>(*session->net_game).fault().empty());
        app::look_after_net_game(*session);
        CHECK_FALSE(session->net_game);
        CHECK_FALSE(session->door);
        CHECK(session->save == save);
    }
    auto copy = program(data, game_of(2));
    copy->save_dir = test::unique_root("openmoo2-net-program-copy");
    copy->in_game = true;
    copy->door = std::make_shared<app::Door>([](const app::Request&) { return std::nullopt; }, sim::PlayerId{1});
    CHECK_FALSE(app::write_auto_save(*copy).empty());  // not saved, and it says so
    CHECK((!fs::exists(copy->save_dir) || fs::is_empty(copy->save_dir)));
}

TEST_CASE("network program: a turn that fails gives the seat back to the guest, not to the host's screen (#2482)",
          "[app][net]") {
    Programs p("openmoo2-net-program-fails", {1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    // The host has data of its own, of which the files a turn reads go away later.
    const fs::path data = test::unique_root("openmoo2-net-program-fails-host");
    fs::copy(p.t.data, data, fs::copy_options::recursive);
    host.files = std::make_unique<content::DataFiles>(data);
    REQUIRE(host.files->error().empty());
    app::open_assets(host);
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
    Program& guest = p.of(1);
    const auto his_map = [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); };
    until(p, "his map", his_map);
    const auto before = save::full_stardate(*host.save);
    const fs::path away = data / "away";
    fs::create_directories(away);
    for (const std::string& name : test::turn_files()) {
        test::rename_when_free(data / name, away / name);
    }
    ends_turn(guest);
    until(p, "the notice", [&] { return !host.data_notice.empty(); });
    host.data_notice.clear();
    until(p, "his map again", his_map);
    CHECK(save::full_stardate(*host.save) == before);
    CHECK(p.host.shown() != "galaxy-map");
    CHECK(called(p.host).empty());
    CHECK(app::human_at_computer(host) == std::uint16_t{1});
    // With the files it goes on.
    for (const std::string& name : test::turn_files()) {
        test::rename_when_free(away / name, data / name);
    }
    ends_turn(guest);
    until(p, "the turn", [&] { return save::full_stardate(*host.save) != before; });
}

TEST_CASE("network program: after a load at the host nobody is called who sits elsewhere (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-load", {1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    const bool last = GENERATE(false, true);
    CAPTURE(last);
    if (last) {
        host.save = std::make_shared<const save::SaveFile>(with_one_person(*host.save));
        host.viewer = 1;
    }
    another_game(host);
    host.net_game->game_changed();
    auto next = app::open_next_player(host, "one door");  // what a load opens
    REQUIRE(next.has_value());
    p.host.screens->request(ui::Transition::restart(std::move(*next)));
    p.round();
    p.round();
    CHECK(host.far_people == std::set<std::uint16_t>{1});
    CHECK(p.host.shown() == "hand-over");
    CHECK(called(p.host).empty() == last);  // the person here is called, the one elsewhere never
    CHECK(app::human_at_computer(host) != std::uint16_t{0});
}

namespace {
void goes_on_alone(Programs& p);
}  // namespace

TEST_CASE("network program: a seat that is played here now is called here (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-here", {1}, {.least = 1, .most = 10}, true);
    app::Session& host = *p.t.host;
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    auto next = app::open_next_player(host, "one door");
    REQUIRE(next.has_value());
    p.host.screens->request(ui::Transition::restart(std::move(*next)));
    p.round();
    CHECK(called(p.host).empty());  // it waits for the guest
    const bool closed = GENERATE(false, true);
    CAPTURE(closed);
    if (closed) {
        p.game().close();
        goes_on_alone(p);
    } else {
        app::leave_computer(host);
        until(p, "his map", [&] { return p.of(1).shown() == "galaxy-map"; });  // now the seat is his
        p.joined(1).guest().leave();                                           // in the middle of his turn
        p.connector->stop_listening();
        for (int n = 0; n < 5; ++n) {
            p.round();
        }
        CHECK(app::human_at_computer(host) == std::uint16_t{1});
        REQUIRE(p.game().host()->play_here(1));
    }
    until(p, "the list", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
    click_line(p.host);
    until(p, "the map here", [&] { return p.host.shown() == "galaxy-map"; });
    CHECK(host.viewer == 1);
}

TEST_CASE("network program: the last person of a game plays on from elsewhere (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-last", {1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    host.save = std::make_shared<const save::SaveFile>(with_one_person(*host.save));
    host.viewer = 1;
    auto next = app::open_next_player(host, "one door");
    REQUIRE(next.has_value());
    p.host.screens->request(ui::Transition::restart(std::move(*next)));
    Program& guest = p.of(1);
    for (int turn = 0; turn < 3; ++turn) {
        CAPTURE(turn);
        until(p, "his map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
        const auto before = save::full_stardate(*host.save);
        CHECK(p.host.shown() != "galaxy-map");
        ends_turn(guest);
        until(p, "the turn", [&] { return save::full_stardate(*host.save) != before; });
        CHECK(p.host.shown() != "galaxy-map");
        // Only such a game has a council (#2388).
        CHECK(save::game_mode(*host.save) == save::GameMode::single);
    }
}

TEST_CASE("network program: an order does not hold up a guest whose line is gone (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-order", {1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
    Program& guest = p.of(1);
    until(p, "his map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
    const auto order = [&](std::uint8_t percent) {
        const Millis begin = p.now;
        const bool ok =
            app::issue_command(*guest.session, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
        return std::pair{ok, p.now - begin};
    };
    CHECK(order(10).first);
    // A short break costs nothing.
    p.connector->weather().cut = 10'000;
    p.round();
    until(p, "the cut", [&] { return !p.joined(1).guest().here(); });
    p.connector->weather().cut = 0;
    const auto [through, time] = order(20);
    CHECK(through);
    CHECK(time < 3000);
    // The other computer goes off without a word: some seconds until that is known, not minutes.
    const bool silent = GENERATE(false, true);
    CAPTURE(silent);
    if (silent) {
        p.connector->weather().lost = 10'000;
    } else {
        p.connector->stop_listening();
        p.connector->weather().cut = 10'000;
    }
    const auto [refused, long_time] = order(30);
    CHECK_FALSE(refused);
    CHECK(long_time < (silent ? 19'000 : 3000));
    CHECK(order(10).second < 50);  // from then on at once
}

TEST_CASE("network program: he does not ask again and again while somebody plays for him (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-asks", {1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    const auto person_here_is_done = [&] {
        REQUIRE(app::take_seat(host, 0, "one door").has_value());
        (void)app::finish_seat(host);
        app::leave_computer(host);
    };
    // A whole turn, so that the seat is his and he waits at the console.
    person_here_is_done();
    until(p, "his map", [&] { return p.of(1).shown() == "galaxy-map" && !p.of(1).screens->fading(); });
    const auto before = save::full_stardate(*host.save);
    ends_turn(p.of(1));
    until(p, "the turn", [&] { return save::full_stardate(*host.save) != before && p.host.shown() == "hand-over"; });
    p.joined(1).guest().leave();
    p.connector->stop_listening();
    for (int n = 0; n < 5; ++n) {
        p.round();
    }
    REQUIRE(p.game().host()->play_here(1));
    person_here_is_done();
    REQUIRE(app::take_seat(host, 1, "one door").has_value());  // somebody here sits at the game for him
    REQUIRE(p.connector->listen().has_value());
    until(p, "the line", [&] { return p.joined(1).guest().here(); });
    REQUIRE(p.of(1).session->door);
    const std::uint32_t asked = p.of(1).session->door->number();
    for (int n = 0; n < 500; ++n) {
        p.round();
    }
    CHECK(p.of(1).session->door->number() == asked);
    CHECK(p.of(1).shown() == "hand-over");
    app::leave_computer(host);
    until(p, "his map", [&] { return p.of(1).shown() == "galaxy-map"; });
}

TEST_CASE("network program: the console says at every computer what each person does (#2493)", "[app][net]") {
    Programs p("openmoo2-net-program-console", {0, 1}, {.least = 1, .most = 10});
    const auto map_of = [&](std::uint16_t e) {
        until(p, "his map", [&] { return p.of(e).shown() == "galaxy-map" && !p.of(e).screens->fading(); });
        for (int n = 0; n < 60; ++n) {
            p.round();  // everybody hears of it
        }
    };
    map_of(0);
    const auto leader = [&](std::uint16_t e) { return p.t.host->save->players[e].leader; };
    CHECK(says(p.host).line == leader(0) + " is playing");
    REQUIRE(says(p.host).rows.size() == 2);
    CHECK(says(p.host).rows[0] ==
          ui::OthersView::Row{p.t.host->save->players[0].raw[0x26], leader(0), "is playing", true});
    CHECK(says(p.host).rows[1].state == "waits");
    CHECK(says(p.of(1)).rows.empty());  // he has not sat down yet and knows nobody
    CHECK(says(p.of(1)).line == "Somebody else is playing");
    ends_turn(p.of(0));
    map_of(1);
    for (Program* program : {&p.host, &p.of(0)}) {
        CHECK(says(*program).line == leader(1) + " is playing");
        REQUIRE(says(*program).rows.size() == 2);
        CHECK(says(*program).rows[0].state == "done");
        CHECK_FALSE(says(*program).rows[0].strong);
        CHECK(says(*program).rows[1].state == "is playing");
        CHECK(says(*program).title.starts_with("Stardate 3500."));
    }
    // A broken line: the host says who is gone, the guest that he tries again, and for how long.
    CHECK(p.joined(0).sign().empty());
    p.connector->stop_listening();
    p.connector->weather().cut = 10'000;
    until(p, "the cut", [&] { return !p.joined(0).guest().here() && !p.joined(1).guest().here(); });
    for (int n = 0; n < 400; ++n) {
        p.round();
    }
    CHECK(says(p.host).rows[0].state == "gone");
    CHECK(says(p.host).rows[1].state == "gone");
    CHECK(p.joined(1).sign().starts_with("No connection, trying again ("));
    CHECK(says(p.of(0)).line == p.joined(0).sign());
    p.of(0).session->language = Language::german;
    CHECK(p.joined(0).sign().starts_with("Keine Verbindung, neuer Versuch"));
    // Back again: it is gone.
    p.connector->weather().cut = 0;
    REQUIRE(p.connector->listen().has_value());
    until(p, "the line", [&] { return p.joined(0).guest().here() && p.joined(1).guest().here(); });
    p.round();
    CHECK(p.joined(0).sign().empty());
    CHECK(p.joined(1).sign().empty());
}

TEST_CASE("network program: without the pictures of the box a guest goes on trying (#2493)", "[app][net]") {
    Programs p("openmoo2-net-program-tries", {1}, {.least = 1, .most = 10});
    p.connector->stop_listening();
    p.connector->weather().cut = 10'000;
    until(p, "the cut", [&] { return !p.joined(1).guest().here(); });
    Program& guest = p.of(1);
    const Millis begin = p.now;
    while (p.now - begin < 2 * app::JoinedGame::kTriesFor) {
        p.round();
    }
    CHECK(guest.shown() == "hand-over");
    p.connector->weather().cut = 0;
    REQUIRE(p.connector->listen().has_value());
    until(p, "the line", [&] { return p.joined(1).guest().here(); });
}

TEST_CASE("network program: a guest's program knows that a game runs, and when he has left it (#2493)", "[app][net]") {
    Programs p("openmoo2-net-program-runs", {0, 1}, {.least = 1, .most = 10});
    app::Session& guest = *p.of(0).session;
    until(p, "his map", [&] { return p.of(0).shown() == "galaxy-map" && !p.of(0).screens->fading(); });
    CHECK(guest.in_game);
    CHECK_FALSE(p.of(1).session->in_game);  // he has not sat down yet
    // What the program says about the game: it goes on at the other computer, and nobody saves it here.
    const std::string words = app::reimport_question(guest);
    CHECK(words.find("goes on at the other computer") != std::string::npos);
    CHECK(words.find("slot 10") == std::string::npos);
    CHECK_FALSE(app::write_auto_save(guest).empty());
    ends_turn(p.of(0));
    until(p, "the other's map", [&] { return p.of(1).shown() == "galaxy-map"; });
    CHECK(guest.in_game);  // also while he waits
    CHECK_FALSE(p.joined(0).over());
    // The main menu: he has left, the others hear it, and his seat stays his.
    guest.in_game = false;
    p.round();
    CHECK_FALSE(guest.net_game);
    CHECK_FALSE(guest.door);
    for (int n = 0; n < 60; ++n) {
        p.round();
    }
    CHECK_FALSE(p.game().host()->guests().at(0).here);
    CHECK(p.t.host->far_people.contains(0));
}

TEST_CASE("network program: a guest who leaves is back where no game is (#2493)", "[app][net]") {
    Programs p("openmoo2-net-program-leaves", {1}, {.least = 1, .most = 10});
    until(p, "the line", [&] { return p.joined(1).guest().here(); });
    app::Session& guest = *p.of(1).session;
    int menus = 0;
    guest.main_menu = [&menus] {
        ++menus;
        return ui::Transition::quit();
    };
    (void)p.joined(1).leave();
    CHECK(menus == 1);
    CHECK_FALSE(guest.save);
    CHECK_FALSE(guest.door);
    CHECK_FALSE(guest.in_game);
    CHECK(guest.net_game->over());
    app::look_after_net_game(guest);
    CHECK_FALSE(guest.net_game);
    for (int n = 0; n < 60; ++n) {
        p.pass_round_of_host();
    }
    CHECK_FALSE(p.game().host()->guests().at(1).here);  // his seat stays his
    p.guests.clear();
}

namespace {

// Counts what the program does with a network game.
struct Counted final : app::NetGame {
    struct Seen {
        int frames = 0;
        bool gone = false;
    };
    Counted(std::shared_ptr<Seen> s, int lasts) : seen(std::move(s)), rounds(lasts) {}
    ~Counted() override { seen->gone = true; }
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;
    void frame() override { ++seen->frames; }
    void begins_waiting() override {}
    ui::Transition goes_on(const std::string&) override { return ui::Transition::stay(); }
    [[nodiscard]] bool may_sit(sim::PlayerId) const override { return true; }
    [[nodiscard]] ui::OthersView others() const override { return {}; }
    [[nodiscard]] bool over() const override { return seen->frames >= rounds; }
    std::shared_ptr<Seen> seen;
    int rounds;
};

}  // namespace

TEST_CASE("network program: the main loop looks after the game in every round and lets it go at the end (#2482)",
          "[app][net]") {
    const fs::path data = test::make_galaxy_data("openmoo2-net-program-loop");
    const fs::path file = data / "START.GAM";
    REQUIRE(save::write_original_save_file(file, game_of(2)).has_value());
    for (const int lasts : {1000, 7}) {
        CAPTURE(lasts);
        const auto seen = std::make_shared<Counted::Seen>();
        app::Options o;
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.data_dir = content::to_utf8(data);
        o.load = content::to_utf8(file);
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(data / "saves");
        o.frames = 40;
        o.test_session = [seen, lasts](app::Session& session) {
            session.net_game = std::make_shared<Counted>(seen, lasts);
        };
        REQUIRE(app::run(o) == 0);
        CHECK(seen->frames == std::min(lasts, 40));  // one that is over goes at once
        CHECK(seen->gone);
    }
}

// ---- the files for two real programs (tests/two_programs.cmake) ----

namespace {
fs::path files_folder() {
    const std::string folder = content::environment_variable("OPENMOO2_NET_FILES");
    if (folder.empty()) {
        SKIP("OPENMOO2_NET_FILES is not set: tests/two_programs.cmake runs this");
    }
    return content::from_utf8(folder);
}

// Two people and a computer player far from each other, before anybody travels to the stars. Who meets an empire gets a
// window whose texts the made-up data do not have, and no turn ends before it is answered; in game_of() that happens in
// the first turn.
save::SaveFile far_apart() {
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
    const sim::NewGameSettings settings{.difficulty = 0, .galaxy_size = 3, .players = 3, .tech_level = 0};
    auto built =
        save::build_new_game_save(test::make_input(settings, kSeed, test::plain_picks(), std::span{kSeats}), "far");
    REQUIRE(built.has_value());
    return std::move(*built);
}

// He researches the field that costs most: the choice of the next one is such a window, too.
void works_long_on_a_field(app::Session& session, std::uint16_t empire) {
    REQUIRE(app::take_seat(session, empire, "two programs").has_value());
    auto state = save::to_research_state(*session.save, "two programs");
    REQUIRE(state.has_value());
    const sim::Research research(*state, app::play_rules(session)->research);
    const auto fields = research.human_choices(empire);
    REQUIRE(fields.has_value());
    REQUIRE_FALSE(fields->empty());
    const auto longest = std::ranges::max_element(
        *fields, {}, [&](const auto& choice) { return research.field_cost(empire, choice.field); });
    const sim::ChooseResearch order{.field = static_cast<std::uint8_t>(longest->field),
                                    .app = static_cast<std::uint16_t>(longest->apps.front())};
    REQUIRE(app::issue_command(session, {.player = static_cast<sim::PlayerId>(empire), .order = order}).ok());
    app::leave_computer(session);
}
}  // namespace

TEST_CASE("network files: made-up data and a game of two people for two programs (#2482)", "[.][net-files]") {
    const fs::path folder = files_folder();
    fs::remove_all(folder / "data");
    fs::create_directories(folder);
    fs::copy(data_with_stories("openmoo2-net-two"), folder / "data", fs::copy_options::recursive);
    const auto session = program(folder / "data", far_apart());
    for (std::uint16_t empire = 0; empire < 2; ++empire) {
        works_long_on_a_field(*session, empire);
    }
    const std::string error = app::write_quick_save(*session, folder / "START.omsave");
    INFO(error);
    REQUIRE(error.empty());
}

// A third program beside the two that play, over the real line. It waits until the code of the free seat is used.
TEST_CASE("network files: whoever guesses is heard five times, and the others play on (#2595)", "[.][net-guesses]") {
    const fs::path codes = files_folder() / "codes.txt";
    const std::string place = content::environment_variable("OPENMOO2_NET_PLACE");
    REQUIRE_FALSE(place.empty());
    bool seen = false;
    const auto text = [&codes] {
        std::ifstream in(codes);
        return std::string{std::istreambuf_iterator<char>(in), {}};
    };
    for (int n = 0; n < 6000 && !(seen && text().empty()); ++n) {
        seen = seen || !text().empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE(seen);
    const net::LineLibrary library;
    REQUIRE(net::LineLibrary::started());
    net::LibraryConnector line(net::LibraryWay{.first_packets = static_cast<int>(net::kLargestProof)});
    std::vector<net::Ended> ends;
    for (int n = 0; n < net::WordHost::kWrongOfAddress + 1; ++n) {
        app::NetGuest guest([&] { return line.connect(place); }, app::GameList{},
                            [] {
                                net::LineLibrary::look_after();
                                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                                return app::steady_millis();
                            },
                            *net::known_from_word("ABCDEFGH"), {}, net::take_large);
        CHECK_FALSE(guest.join());
        CHECK_FALSE(guest.host().has_value());
        ends.push_back(guest.ended());
    }
    std::vector<net::Ended> expected(net::WordHost::kWrongOfAddress, net::Ended::wrong_code);
    expected.push_back(net::Ended::locked_out);
    CHECK(ends == expected);
}

TEST_CASE("network files: the two programs have played (#2482)", "[.][net-check]") {
    const fs::path folder = files_folder();
    const auto start = save::read_remake_save_file(folder / "START.omsave");
    const auto end = save::read_remake_save_file(folder / "END.omsave");
    REQUIRE(start.has_value());
    REQUIRE(end.has_value());
    const auto date = [](const save::RemakeSave& save) {
        const auto game = save::to_game_save(save, "two programs");
        REQUIRE(game.has_value());
        return save::full_stardate(*game);
    };
    WARN("from " << date(*start) << " to " << date(*end));
    CHECK(date(*end) >= date(*start) + 3);
}

// ---- the last person of a game sits elsewhere (#2482, network-step-5.md section 2 "Who plays here") ----

namespace {

// The question before a game of several computers goes on at one (S204): "Go on alone", or the main menu.
void answers_alone(ui::ScreenStack& screens, std::size_t option = 0) {
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(screens.top());
    REQUIRE(box != nullptr);
    REQUIRE(box->options().size() == 2);
    const auto place = box->option_rect(option);
    REQUIRE(place.has_value());
    click_at(screens, {place->x + place->w / 2, place->y + place->h / 2});
}
void goes_on_alone(Programs& p) {
    until(p, "the question", [&] { return p.host.shown() == "choice-box" && !p.host.screens->fading(); });
    for (int n = 0; n < 60; ++n) {
        p.round();  // an answer that comes at once counts for nothing
    }
    answers_alone(*p.host.screens);
}

// The computer that decides gets data of its own, of which files go away and come back. The program opens its data
// anew each time, as after a start: what it has read before does not count.
struct OwnData {
    OwnData(app::Session& host, const fs::path& from, const char* name)
        : session(host), folder(test::unique_root(name)), away(folder / "away") {
        fs::remove_all(folder);
        fs::copy(from, folder, fs::copy_options::recursive);
        fs::create_directories(away);
        open();
    }
    void take(const std::vector<std::string>& names) {
        for (const std::string& name : names) {
            test::rename_when_free(folder / name, away / name);
            gone.push_back(name);
        }
        open();
    }
    void give_back() {
        for (const std::string& name : std::exchange(gone, {})) {
            test::rename_when_free(away / name, folder / name);
        }
        open();
    }
    app::Session& session;
    fs::path folder, away;

private:
    void open() {
        old_assets.push_back(std::move(session.assets));  // an open screen still reads them
        old_files.push_back(std::move(session.files));
        session.files = std::make_unique<content::DataFiles>(folder);
        REQUIRE(session.files->error().empty());
        app::open_assets(session);
    }
    std::vector<std::string> gone{};
    std::vector<std::unique_ptr<content::DataFiles>> old_files{};
    std::vector<std::unique_ptr<ui::Assets>> old_assets{};
};

// Two programs, person 0 at the host and person 1 at another computer, and beside them the same game at one computer.
// Nobody meets anybody and both people research for long, so TURN asks nothing. The empire of `falls` has lost
// everything: the first turn ends it; with kNobodyFalls both play on. Nothing here sets the mode of the game, only the
// program does.
struct LastPerson {
    LastPerson(const std::string& folder, std::uint16_t falls) : p(folder, {1}, {.least = 1, .most = 10}, true) {
        for (app::Session* s : {p.t.one.get(), p.t.host.get()}) {
            auto game = std::make_shared<save::SaveFile>(far_apart());
            for (save::Colony& c : game->colonies) {
                if (c.used() && c.owner == falls) {
                    c.owner = 2;  // the computer player
                    c.raw[0] = 2;
                }
            }
            for (save::Ship& ship : game->ships) {
                if (ship.owner == falls) {
                    ship.mode = save::kShipFreeMode;
                    ship.raw[kShipMode] = save::kShipFreeMode;
                }
            }
            s->save = std::move(game);
            for (std::uint16_t e = 0; e < 2; ++e) {
                works_long_on_a_field(*s, e);
            }
        }
        host_plays();
        guest_plays();
        at_one_computer({0, 1});
        next_turn("the turn that ends an empire");
    }

    app::Session& host() { return *p.t.host; }
    app::Session& one() { return *p.t.one; }
    [[nodiscard]] static std::int64_t date(const app::Session& s) { return save::full_stardate(*s.save); }

    // Whoever is called at the host clicks, until a map is open there.
    void host_sits_down() {
        int n = 0;
        until(p, "the host's map", [&] {
            const bool list = p.host.shown() == "next-player";
            if ((list || p.host.shown() == "hand-over" || box_open(p.host)) && ++n % 60 == 0) {
                if (list) {
                    click_line(p.host);
                } else {
                    click_at(*p.host.screens, kSomewhere);
                }
            }
            return p.host.shown() == "galaxy-map" && !p.host.screens->fading();
        });
    }
    // Reads the boxes over the map, one after the other: the news of the turn, and what the program had to say.
    void reads(Program& program) {
        for (int n = 1; n <= 400; ++n) {
            p.round();
            if (n % 40 == 0 && box_open(program)) {
                click_at(*program.screens, kSomewhere);
            }
        }
        INFO("he sees " << program.shown());
        REQUIRE(program.shown() == "galaxy-map");
    }
    // TURN until the map is gone or the turn is over. A box over the map is read first, and a window that cannot be
    // shown takes a click of its own.
    void presses_turn(Program& program) {
        before = date(host());
        news_seen = 0;
        const auto plays = [&] { return program.shown() == "galaxy-map" || box_open(program); };
        for (int n = 0; n < 6000 && plays() && date(host()) == before; ++n) {
            if (n % 60 == 0) {
                click_at(*program.screens, program.shown() == "galaxy-map" ? kTurnButton : kSomewhere);
            }
            p.round();
            news_seen = std::max(news_seen, host().pending_news.size());
        }
        INFO("he sees " << program.shown() << ", notice: " << program.session->data_notice);
        REQUIRE((!plays() || date(host()) != before));
    }
    void host_plays() {
        host_sits_down();
        presses_turn(p.host);
    }
    void guest_sits_down() {
        int n = 0;
        until(p, "the guest's map", [&] {
            if (box_open(p.of(1)) && ++n % 60 == 0) {
                click_at(*p.of(1).screens, kSomewhere);
            }
            return p.of(1).shown() == "galaxy-map" && !p.of(1).screens->fading();
        });
    }
    void guest_plays() {
        guest_sits_down();
        presses_turn(p.of(1));
    }
    // At one computer they end their turn in this order, then it runs.
    void at_one_computer(const std::vector<std::uint16_t>& people) {
        for (const std::uint16_t e : people) {
            REQUIRE(app::take_seat(one(), e, "one door").has_value());
            (void)app::finish_seat(one());
            app::leave_computer(one());
        }
        run_one();
    }
    void run_one() {
        sim::TurnHooks hooks;
        hooks.tactical_play = [](sim::TurnState&, sim::TacticalSetup&) { return std::optional<int>{}; };
        const std::string error = app::end_turn(one(), hooks);
        INFO(error);
        REQUIRE(error.empty());
        news_of_one = one().pending_news.size();
    }
    // Until the turn is over at the host. The news it leaves in the session at any moment are counted.
    void next_turn(const char* what) {
        until(p, what, [&] {
            news_seen = std::max(news_seen, host().pending_news.size());
            return date(host()) != before;
        });
        news_seen = std::max(news_seen, host().pending_news.size());
        host().pending_effects.clear();
        one().pending_effects.clear();
    }
    // The calls after the turn at one computer, clicked away until somebody sits there.
    void one_sits_down() {
        ui::ScreenStack screens;
        auto next = app::open_next_player(one(), "one door");
        REQUIRE(next.has_value());
        screens.push(std::move(*next));
        for (int n = 1; n < 3000 && (screens.top()->name() != "galaxy-map" || screens.fading()); ++n) {
            screens.tick();
            if (n % 60 == 0) {
                click_at(screens, kSomewhere);
            }
        }
        REQUIRE(screens.top()->name() == "galaxy-map");
        news_of_one = std::max(news_of_one, one().pending_news.size());
    }
    // A program of its own, without a network, opens a save, and whoever is called clicks: its session, and in `calls`
    // how often somebody was.
    std::unique_ptr<app::Session> alone(const fs::path& file, int& calls) {
        auto s = program(p.t.data, std::nullopt);
        app::Options options;
        options.data_dir = content::to_utf8(p.t.data);
        options.load = content::to_utf8(file);
        auto screen = app::open_galaxy_map(options, *s);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        ui::ScreenStack screens;
        screens.push(std::move(*screen));
        calls = 0;
        for (int n = 1; n < 3000 && (screens.top()->name() != "galaxy-map" || screens.fading()); ++n) {
            screens.tick();
            if (n % 60 == 0 && screens.top()->name() == "choice-box") {
                CHECK(calls == 0);  // before anybody is called
                answers_alone(screens);
            } else if (n % 60 == 0 && screens.top()->name() == "hand-over") {
                ++calls;
                click_at(screens, kSomewhere);
            }
        }
        REQUIRE(screens.top()->name() == "galaxy-map");
        return s;
    }
    // The stories somebody has heard: his log holds a line for each (data_with_stories). The fall of the empire is one.
    [[nodiscard]] static std::ptrdiff_t stories(const MessageLog& log) {
        return std::ranges::count_if(log.events(),
                                     [](const auto& e) { return e.text.find("story") != std::string::npos; });
    }
    // LOAD in the running program of the host.
    void host_loads(const fs::path& file) {
        app::Options options;
        options.data_dir = content::to_utf8(host().files->dir());
        auto game = app::load_game(options, host(), file);
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        loaded_shows = std::string{game->map->name()};
        p.host.screens->request(std::move(*game).transition());
    }
    fs::path saved(const char* name) {
        const fs::path folder = test::unique_root("openmoo2-net-last-saves");  // never beside the game data
        const fs::path file = folder / (std::string{name} + ".omsave");
        const std::string error = app::write_quick_save(host(), file);
        INFO(error);
        REQUIRE(error.empty());
        return file;
    }
    // The line of the guest is gone, and nobody listens until further notice.
    void guest_goes() {
        p.joined(1).guest().leave();
        p.connector->stop_listening();
        for (int n = 0; n < 5; ++n) {
            p.round();
        }
    }

    Programs p;
    std::int64_t before = 0;
    std::size_t news_of_one = 0, news_seen = 0;
    std::string loaded_shows{};
};

}  // namespace

TEST_CASE("network last person: after a guest's empire has fallen the host plays as alone, with its news (#2482)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-fallen-guest", 1);
    CHECK(g.host().far_people.contains(1));  // the line still has its seat
    const Room room = g.p.game().host()->waiting_room();
    REQUIRE(room.seats.size() == 1);
    CHECK(room.seats.front().person.empire == 0);
    CHECK(room.computers == 1);
    CHECK_FALSE(app::person_elsewhere(g.host()));
    g.host_sits_down();
    g.one_sits_down();
    CHECK(g.host().viewer == 0);
    CHECK_FALSE(app::played_by_seats(g.host()));
    CHECK(save::game_mode(*g.host().save) == save::GameMode::single);
    news_to_come(g.p.t, 0);
    const auto heard = LastPerson::stories(g.host().log);
    g.host_plays();
    g.run_one();
    g.next_turn("the next turn");
    CHECK(g.news_of_one > 0);
    CHECK(LastPerson::stories(g.host().log) == heard + static_cast<std::ptrdiff_t>(g.news_of_one));
    g.p.t.same("after the turn of the one who is left");
}

TEST_CASE("network last person: the rules see a game of one, as when he sits at one computer (#2482)",
          "[app][net][hotseat][council]") {
    LastPerson g("openmoo2-net-fallen-host", 0);
    CHECK(app::person_elsewhere(g.host()));
    // Whoever has fallen at the host reads it when he likes: nobody is called there, and the guest goes on.
    bool call_here = false;
    until(g.p, "the guest's map", [&] {
        call_here = call_here || (g.p.host.shown() == "hand-over" && !called(g.p.host).empty());
        return g.p.of(1).shown() == "galaxy-map" && !g.p.of(1).screens->fading();
    });
    CHECK_FALSE(call_here);
    // It stands on the console, and no box over it stops the others. The signal for a missing file is not touched.
    const auto* console = dynamic_cast<const ui::HandOverScreen*>(g.p.host.screens->top());
    REQUIRE(console != nullptr);
    CHECK(console->noticed().ends_with(": Your empire has fallen."));
    CHECK(g.host().data_notice.empty());
    g.one_sits_down();
    CHECK(save::game_mode(*g.one().save) == save::GameMode::single);
    CHECK(save::game_mode(*g.host().save) == save::GameMode::single);  // only such a game has a council
    CHECK(app::played_by_seats(g.host()));
    CHECK(app::human_at_computer(g.host()) == std::uint16_t{1});
    CHECK(called(g.p.host).empty());
    g.p.t.same("after the last person has sat down");
    // Turns with news: he hears them, as at one computer, and nobody at the host does.
    for (int turn = 0; turn < 3; ++turn) {
        CAPTURE(turn);
        news_to_come(g.p.t, 0);
        g.guest_plays();
        g.run_one();
        g.next_turn("the turn of the last person");
        CHECK(g.p.host.shown() != "galaxy-map");
        CHECK(g.host().pending_news.empty());
        std::size_t heard = 0;
        until(g.p, "his map", [&] {
            heard = std::max(heard, g.p.of(1).session->pending_news.size());
            return g.p.of(1).shown() == "galaxy-map" && !g.p.of(1).screens->fading();
        });
        CHECK(g.news_of_one > 0);
        CHECK(heard == g.news_of_one);
        CHECK(save::game_mode(*g.host().save) == save::GameMode::single);
        CHECK(g.p.host.shown() != "galaxy-map");
    }
}

TEST_CASE("network last person: a load at the host opens no map of his, and his log and news are there (#2482)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-load", 0);
    g.guest_sits_down();
    g.p.of(1).session->log.add({.turn = 1, .text = "A line of his own"});
    news_to_come(g.p.t, 0);
    g.guest_plays();
    g.next_turn("the turn");
    REQUIRE(g.host().seats);
    const auto known = LastPerson::stories(g.host().seats->views[1].log);
    const fs::path file = g.saved("LAST");  // nobody has heard the news of this turn
    g.host_loads(file);
    CHECK(g.loaded_shows == "hand-over");
    CHECK(g.host().far_people == std::set<std::uint16_t>{1});
    CHECK_FALSE(app::human_at_computer(g.host()).has_value());
    const auto has_line = [](const MessageLog& log) {
        return std::ranges::any_of(log.events(), [](const auto& e) { return e.text == "A line of his own"; });
    };
    REQUIRE(g.host().seats);
    CHECK(has_line(g.host().seats->views[1].log));
    std::size_t heard = 0;
    bool map_here = false;
    until(g.p, "his map", [&] {
        map_here = map_here || g.p.host.shown() == "galaxy-map";
        heard = std::max(heard, g.p.of(1).session->pending_news.size());
        return g.p.of(1).shown() == "galaxy-map" && !g.p.of(1).screens->fading();
    });
    CHECK_FALSE(map_here);
    CHECK(called(g.p.host).empty());
    CHECK(heard > 0);
    CHECK(has_line(g.p.of(1).session->log));
    // The same save in a program without a network: the person is called, sits down and hears them.
    int calls = 0;
    const auto alone = g.alone(file, calls);
    CHECK(calls == 1);
    CHECK(alone->viewer == 1);
    CHECK(LastPerson::stories(alone->log) == known + static_cast<std::ptrdiff_t>(heard));
    CHECK(has_line(alone->log));
    CHECK_FALSE(app::played_by_seats(*alone));
}

TEST_CASE("network last person: whoever plays on for him here hears the news of the turn (#2482)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-here", 0);
    g.guest_sits_down();
    g.one_sits_down();
    news_to_come(g.p.t, 0);
    g.guest_plays();
    g.run_one();
    g.next_turn("the turn");
    REQUIRE(g.host().seats);
    const auto known = LastPerson::stories(g.host().seats->views[1].log);
    const bool closes = GENERATE(false, true);
    CAPTURE(closes);
    if (closes) {
        g.p.game().close();
        goes_on_alone(g.p);
    } else {
        g.p.joined(1).guest().leave();  // before he has sat down
        g.p.connector->stop_listening();
        for (int n = 0; n < 10; ++n) {
            g.p.pass_round_of_host();  // until his goodbye is there
        }
        REQUIRE(g.p.game().host()->play_here(1));
    }
    g.one_sits_down();
    int clicks = 0, calls = 0;
    until(g.p, "the map here", [&] {
        if (g.p.host.shown() == "hand-over" && !called(g.p.host).empty() && ++clicks % 60 == 0) {
            ++calls;
            click_at(*g.p.host.screens, kSomewhere);
        }
        return g.p.host.shown() == "galaxy-map" && !g.p.host.screens->fading();
    });
    CHECK(calls == 1);
    CHECK(g.host().viewer == 1);
    CHECK(g.news_of_one > 0);
    CHECK(LastPerson::stories(g.host().log) == known + static_cast<std::ptrdiff_t>(g.news_of_one));
    CHECK_FALSE(app::played_by_seats(g.host()));  // from here on a game of one person at this computer
}

TEST_CASE("network last person: he gets his seat back when the turn runs that somebody plays for him (#2482)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-back", 0);
    g.guest_goes();  // while he waits for his turn
    app::NetHost& host = *g.p.game().host();
    const Room gone = host.waiting_room();
    REQUIRE(gone.seats.size() == 1);
    CHECK(gone.seats[0].person.empire == 1);
    CHECK(gone.seats[0].who == Who::gone);
    REQUIRE(gone.seats[0].gone_since.has_value());
    CHECK(gone.seats[0].buttons == Room::Buttons{Block::none, Block::none, Block::gone, Block::none});
    CHECK(gone.begin == Block::none);
    REQUIRE(host.play_here(1));
    const Room played_for = host.waiting_room();
    CHECK(played_for.seats.at(0).who == Who::stand_in);
    CHECK(played_for.seats.at(0).gone_since == gone.seats[0].gone_since);
    CHECK(played_for.seats.at(0).buttons == Room::Buttons{Block::none, Block::none, Block::stand_in, Block::stand_in});
    CHECK(played_for.begin == Block::none);
    g.host_sits_down();
    CHECK(g.host().viewer == 1);
    // He is back in the middle of that turn: one seat, one person.
    REQUIRE(g.p.connector->listen().has_value());
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    g.reads(g.p.host);
    CHECK(g.p.host.shown() == "galaxy-map");
    CHECK(g.p.of(1).shown() != "galaxy-map");
    CHECK_FALSE(g.host().far_people.contains(1));
    CHECK(g.p.game().host()->guests().at(1).stand_in);
    const Room back = host.waiting_room();
    CHECK(back.seats.at(0).who == Who::back);
    CHECK_FALSE(back.seats.at(0).gone_since);
    CHECK(back.seats.at(0).buttons == Room::Buttons{Block::none, Block::here, Block::stand_in, Block::stand_in});
    const auto played = static_cast<std::uint32_t>(LastPerson::date(g.host()));
    g.host_plays();
    g.next_turn("the turn that was played for him");
    CHECK(g.host().far_people.contains(1));
    CHECK_FALSE(g.p.game().host()->guests().at(1).stand_in);
    g.guest_sits_down();
    CHECK(host.waiting_room().seats.at(0).who == Who::here);
    CHECK(g.p.host.shown() == "hand-over");
    CHECK(called(g.p.host).empty());
    CHECK(g.p.joined(1).guest().played() == std::vector{played});
}

TEST_CASE("network last person: a saved turn that does not go on shows the host no map of his (#2482)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-turn", 0);
    g.guest_sits_down();
    const bool broken = GENERATE(false, true);
    CAPTURE(broken);
    // Saved in the middle of a turn that he has ended: with a record nobody can read, or with a good one, but a file
    // the turn needs is gone when it is loaded.
    const fs::path file = g.saved("TURN");
    auto save = save::read_remake_save_file(file);
    REQUIRE(save.has_value());
    if (broken) {
        save->turn = {"no line of a turn"};
    } else {
        app::Session copy;
        copy.save = g.host().save;
        copy.game_mode = save::SidecarMode::modern;
        copy.turn = std::make_shared<app::TurnRecord>();
        copy.turn->kept = true;
        save->turn = app::turn_record_lines(copy);
        REQUIRE_FALSE(save->turn.empty());
        const fs::path data = test::unique_root("openmoo2-net-last-turn-host");
        fs::copy(g.p.t.data, data, fs::copy_options::recursive);
        for (const std::string& name : test::turn_files()) {
            fs::remove(data / name);
        }
        g.host().files = std::make_unique<content::DataFiles>(data);
        REQUIRE(g.host().files->error().empty());
        app::open_assets(g.host());
    }
    REQUIRE(save::write_remake_save_file(file, *save).has_value());
    g.host_loads(file);
    bool map_here = false, call_here = false, box_here = false;
    const auto date = LastPerson::date(g.host());
    int tries = 0, tries_alone = 0;
    g.host().window_rests = false;
    for (int n = 0; n < 600; ++n) {
        g.p.round();
        tries += std::exchange(g.host().window_rests, false) ? 1 : 0;  // set when a turn begins to run
        map_here = map_here || g.p.host.shown() == "galaxy-map";
        call_here = call_here || (g.p.host.shown() == "hand-over" && !called(g.p.host).empty());
        box_here = box_here || box_open(g.p.host);
        tries_alone = n < 400 ? tries : tries_alone;
        if (n >= 400 && n % 60 == 59) {  // nobody is at the host, then somebody comes by
            click_at(*g.p.host.screens, kSomewhere);
        }
    }
    CHECK_FALSE(map_here);
    CHECK_FALSE(call_here);
    CHECK_FALSE(box_here);
    if (broken) {
        // The game goes on before that turn, at his computer, and the console says why.
        CHECK(app::console_notice(g.host()).find("saved with another version") != std::string::npos);
        // His first TURN is of the game before the load: it brings him onto his new map.
        int n = 0;
        until(g.p, "the turn again", [&] {
            Program& guest = g.p.of(1);
            const bool map = guest.shown() == "galaxy-map";
            if (++n % 60 == 0 && (map || box_open(guest))) {
                click_at(*guest.screens, map ? kTurnButton : kSomewhere);
            }
            return LastPerson::date(g.host()) != date;
        });
    } else {
        // The turn did fail, and it was tried again without a click, but not at every moment: 600 rounds are about ten
        // seconds.
        CHECK(LastPerson::date(g.host()) == date);
        CHECK(tries_alone >= 2);
        CHECK(tries <= 4);
        CHECK_FALSE(app::console_notice(g.host()).empty());
    }
    CHECK(g.host().far_people.contains(1));
}

TEST_CASE("network program: he joins after another game, whose rest is gone then (#2482)", "[app][net]") {
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    auto session = program(test::make_galaxy_data("openmoo2-net-program-after"), game_of(2));
    session->in_game = false;  // as in the main menu after that game
    app::JoinedGame joined(*session, line, "the next room", [] {}, [&now] { return now; });
    CHECK(joined.fault().empty());
    CHECK_FALSE(joined.over());
    CHECK_FALSE(session->save);
    CHECK_FALSE(session->sidecar.has_value());
}

TEST_CASE("network program: with everybody elsewhere the host's screen says that the save failed (#2482)",
          "[app][net][hotseat]") {
    Programs p("openmoo2-net-program-no-save", {0, 1}, {.least = 1, .most = 10});
    app::Session& host = *p.t.host;
    host.save_dir = p.t.data / "a-file";
    std::ofstream(host.save_dir) << "no folder";
    const auto before = save::full_stardate(*host.save);
    for (const std::uint16_t e : {std::uint16_t{0}, std::uint16_t{1}}) {
        until(p, "his map", [&] { return p.of(e).shown() == "galaxy-map" && !p.of(e).screens->fading(); });
        ends_turn(p.of(e));
    }
    until(p, "the turn", [&] { return save::full_stardate(*host.save) != before; });
    CHECK_FALSE(app::console_notice(host).empty());
    CHECK(host.data_notice.empty());
}

// His program puts his view away when he ends his turn, as every computer does for the one who gets up.
TEST_CASE("network program: a guest's map and message log are the same in his next turn (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-view", {0, 1}, {.least = 1, .most = 10});
    app::Session& guest = *p.of(0).session;
    const auto his_map = [&](std::uint16_t e) {
        until(p, "his map", [&] { return p.of(e).shown() == "galaxy-map" && !p.of(e).screens->fading(); });
    };
    const auto lines = [](const MessageLog& log) {
        return std::ranges::count_if(log.events(), [](const auto& e) { return e.text == "A line of his own"; });
    };
    his_map(0);
    guest.map_camera.scale = 10;
    guest.fleet_filters.combat = false;
    guest.last_destination = 3;
    guest.log.add({.turn = 0, .text = "A line of his own"});
    for (int turn = 0; turn < 3; ++turn) {
        CAPTURE(turn);
        ends_turn(p.of(0));
        his_map(1);
        CHECK(guest.map_camera.scale == 0);  // nothing of it stays open while he waits
        ends_turn(p.of(1));
        his_map(0);
        CHECK(guest.map_camera.scale == 10);
        CHECK_FALSE(guest.fleet_filters.combat);
        CHECK(guest.last_destination == 3);
        CHECK(lines(guest.log) == 1);
        // The computer that decides keeps his log for the save.
        REQUIRE(p.t.host->seats);
        CHECK(lines(p.t.host->seats->at_computer == std::uint16_t{0} ? p.t.host->log : p.t.host->seats->views[0].log) ==
              1);
    }
}

namespace {

// Each program reads the report from its own language slots, six per message.
void battle_words(app::Session& session, bool german) {
    const auto dir = data_with_room(german ? "openmoo2-net-report-de" : "openmoo2-net-report-en");
    if (german) {
        for (const auto& [from, to] : {std::pair{"ESTRINGS.LBX", "ESTRGERM.LBX"},
                                       {"FONTS.LBX", "FONTSG.LBX"},
                                       {"HESTRNGS.LBX", "HGSTRNGS.LBX"},
                                       {"RSTRING0.LBX", "RSTRING1.LBX"},
                                       {"EVENTMSE.LBX", "EVENTMSG.LBX"}}) {
            fs::copy_file(dir / from, dir / to, fs::copy_options::overwrite_existing);
        }
    }
    formats::Bytes names(600, 0);
    names.push_back('x');
    names.push_back(0);
    test::write_galaxy_file(dir / "TECHNAME.LBX", test::make_lbx({names, names}));
    const auto ships = test::make_table(672, 16, "");
    test::write_galaxy_file(dir / "SHIPNAME.LBX", test::make_lbx({ships, ships}));
    std::vector<formats::Bytes> words(144, test::make_table(1, 200, ""));
    words[6 * 18] = test::make_table(1, 200, "Combat at ");
    words[6 * 18 + 1] = test::make_table(1, 200, "Gefecht bei ");
    words[6 * 21] = test::make_table(1, 200, "Attacker wins");
    words[6 * 21 + 1] = test::make_table(1, 200, "Angreifer gewinnt");
    words[6 * 22] = test::make_table(1, 200, "Defender wins");
    words[6 * 22 + 1] = test::make_table(1, 200, "Verteidiger gewinnt");
    words[6 * 23] = test::make_table(1, 200, "Draw");
    words[6 * 23 + 1] = test::make_table(1, 200, "Unentschieden");
    test::write_galaxy_file(dir / "KENTEXT1.LBX", test::make_lbx(words));
    session.data_language = german ? DataLanguage::german : DataLanguage::english;
    session.language = german ? Language::german : Language::english;
    session.language_chosen = true;
    session.files = app::open_data_files(session, dir);
    app::open_assets(session);
    REQUIRE(session.files->language() == session.data_language);
}

// The computer's fleet stays at an otherwise empty star. The larger fleet attacks.
int meeting(app::Session& session, bool defends) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    auto state = state_of(*game);
    int star = -1;
    for (int s = 0; s < state.num_stars && star < 0; ++s) {
        const auto& place = game->stars[static_cast<std::size_t>(s)];
        bool empty = state.stars.mask(s, 0x38) == 0 && !place.name.empty() && place.color < 6;
        for (int i = 0; i < state.num_ships && empty; ++i) {
            empty = state.ships.u8(i, kShipMode) != 0 || state.ships.i16(i, kShipStar) != s;
        }
        if (empty) {
            star = s;
        }
    }
    REQUIRE(star >= 0);
    sim::Mission mission;
    mission.groups = 2;
    mission.designs.resize(1);
    auto& ship = mission.designs.front();
    ship.name = "Scout";
    ship.hull = 2;
    ship.armour = 4;
    ship.shield = 3;
    ship.drive = 3;
    ship.weapons[0] = {.weapon = 9, .count = 6, .arc = 16};
    auto groups = sim::start_mission(mission, {});
    for (const int who : {0, 3}) {
        const sim::CampaignOrder order{.kind = sim::CampaignOrderKind::create_ships,
                                       .who = who,
                                       .star = star,
                                       .index = who == 0 ? 0 : 1,
                                       .number = 0,
                                       .amount = (who == 0) == defends ? 1 : 8,
                                       .hold = who == 3};
        const auto error =
            sim::apply_campaign_order(state, mission, groups, order, nullptr, app::play_rules(session).get());
        INFO(error);
        REQUIRE(error.empty());
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, state, "meeting").has_value());
    session.save = std::move(game);
    return star;
}

std::ptrdiff_t reports_at(const MessageLog& log, int star, std::string_view start) {
    return std::ranges::count_if(log.events(), [&](const TurnEvent& e) {
        return e.place == EventPlace::star && e.number == star && e.text.starts_with(start);
    });
}

}  // namespace

TEST_CASE("network program: a planet in a report belongs to the battle's map", "[app][net]") {
    Programs p("openmoo2-net-new-star", {0}, {.least = 1, .most = 1}, true);
    auto& guest = p.of(0);
    auto& s = *guest.session;
    battle_words(s, false);
    until(p, "the guest's map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
    auto copy = std::make_shared<save::SaveFile>(*s.save);
    auto turn = state_of(*copy);
    auto tables = save::to_economy_state(*copy, "report");
    REQUIRE(tables.has_value());
    int planet = -1;
    for (int c = 0; c < turn.num_colonies && planet < 0; ++c) {
        if (tables->colonies.i8(c, 0) == 0) {
            planet = tables->colonies.i16(c, 2);
        }
    }
    REQUIRE(planet >= 0);
    const int star = tables->planets.u8(planet, 2);
    auto& place = copy->stars.at(static_cast<std::size_t>(star));
    place.name = "New";
    place.orbit = {static_cast<std::uint16_t>(planet + 1), 0xFFFF, static_cast<std::uint16_t>(planet), 0xFFFF, 0xFFFF};
    app::BattleQuestion q{.kind = app::BattleQuestion::Kind::report, .turn = &turn, .tables = &*tables};
    q.summary.star = star;
    q.summary.planet = planet;
    q.summary.attacker = 0;
    q.summary.defender = 3;
    auto screen = app::battle_question_screen(s, q, copy, {}, [](app::BattleAnswer) {});
    REQUIRE(screen.has_value());
    const auto* report = dynamic_cast<const ui::CombatReportScreen*>(screen->get());
    REQUIRE(report);
    CHECK(report->report().title == "Combat at New II");
    CHECK(report->report().result == "Draw");
    REQUIRE_FALSE(s.log.empty());
    CHECK(s.log.events().back().text.starts_with("Battle at New II"));
}

TEST_CASE("network program: only battles involving a remote seat skip tactical combat (#2781)", "[app][net]") {
    enum class Game { alone, hotseat, classic, elsewhere, fighting, loaded_here, older_away };
    const auto game = GENERATE(Game::alone, Game::hotseat, Game::classic, Game::elsewhere, Game::fighting,
                               Game::loaded_here, Game::older_away);
    CAPTURE(game);
    auto session = program(data_with_stories("openmoo2-net-local-battle"), game_of(game == Game::alone ? 1 : 2));
    if (game == Game::classic) {
        session->program_mode = save::SidecarMode::classic;
        session->game_mode = save::SidecarMode::classic;
        session->sidecar.reset();
        app::apply_settings(*session, effective_comfort_settings({}, true));
    }
    const int star = meeting(*session, false);
    const auto before = session->save;
    if (game == Game::elsewhere || game == Game::fighting || game == Game::older_away) {
        app::send_elsewhere(*session, game == Game::elsewhere ? 1 : 0);
    }
    if (game == Game::fighting || game == Game::loaded_here || game == Game::older_away) {
        session->turn = std::make_shared<app::TurnRecord>();
        session->turn->options = app::turn_switches(*session);
        if (game != Game::fighting) {
            session->turn->again = session->turn->replaying = true;
            if (game == Game::loaded_here) {
                session->turn->calculated = {1};
            }
        }
    }
    int tactical = 0, computed = 0, fallback = 0;
    sim::TurnHooks hooks;
    hooks.battle_target = [&](sim::TurnState&, sim::EconomyState&, int at, int human) {
        const auto answer = at == star && human == 0 ? app::BattleAnswer{3, -1} : app::kNoBattleAnswer;
        if (game == Game::fighting && computed == 0) {
            session->turn->steps.push_back(
                {.question = static_cast<int>(app::BattleQuestion::Kind::target), .answer = answer});
        }
        return answer;
    };
    hooks.tactical_battle = [&](sim::TurnState&, sim::EconomyState&, const sim::BattleFight& f) {
        if (session->turn) {
            session->turn->replaying = false;
        }
        tactical += f.star == star ? 1 : 0;
        return 1;
    };
    hooks.battle_summary = [&](sim::TurnState&, sim::EconomyState&, const sim::CombatSummary& s) {
        if (session->turn) {
            session->turn->replaying = false;
        }
        computed += s.star == star ? 1 : 0;
    };
    hooks.fallback_report = [&](sim::EconomyState&, const sim::CombatSummary&) { ++fallback; };
    const auto error = app::end_turn(*session, hooks);
    INFO(error);
    REQUIRE(error.empty());
    const bool calculated = game == Game::fighting || game == Game::loaded_here;
    CHECK(tactical == (calculated ? 0 : 1));
    CHECK(computed == (calculated ? 1 : 0));
    if (calculated) {
        REQUIRE(session->turn);
        CHECK(session->turn->calculated == std::vector<int>{1});
        REQUIRE(session->replay.record());
        CHECK(std::ranges::count(session->replay.record()->entries, app::ReplayEntry::Kind::taken,
                                 &app::ReplayEntry::kind) == 1);
    }
    if (game == Game::fighting) {
        // The record ends just before the report. Open it again with both people at one computer.
        auto saved = app::parse_turn_record(app::format_turn_record(*session->turn));
        REQUIRE(saved.has_value());
        auto local = program(data_with_boxes("openmoo2-net-local-resume"), *before);
        battle_words(*local, false);
        local->turn = std::make_shared<app::TurnRecord>(std::move(*saved));
        Program screen;
        screen.session = local.get();
        screen.screens->push(app::turn_screen(*local, "battle"));
        for (int n = 0; n < 2000 && screen.shown() == "turn-battles"; ++n) {
            screen.round();
        }
        CHECK(screen.shown() == "combat-report");
    }
    CHECK(fallback == 0);
    CHECK(session->save->header.raw[save::kTacticalOffOffset] == 0);
}

// Saved in the middle of a battle on the screen of one computer, and opened again with that person elsewhere.
TEST_CASE("network program: a battle open in a save never comes to the host's screen for a guest (#2781)",
          "[app][net]") {
    const bool elsewhere = GENERATE(false, true);
    CAPTURE(elsewhere);
    const fs::path data = data_with_boxes("openmoo2-net-open-battle");
    auto first = program(data, game_of(2));
    const int star = meeting(*first, false);
    const auto before = first->save;
    app::TurnRecord record;
    record.options = app::turn_switches(*first);
    bool fought = false;
    sim::TurnHooks hooks;
    hooks.battle_target = [&](sim::TurnState&, sim::EconomyState&, int at, int human) {
        const auto answer = at == star && human == 0 ? app::BattleAnswer{3, -1} : app::kNoBattleAnswer;
        if (!fought) {
            record.steps.push_back({.question = static_cast<int>(app::BattleQuestion::Kind::target), .answer = answer});
        }
        return answer;
    };
    hooks.tactical_battle = [&](sim::TurnState&, sim::EconomyState&, const sim::BattleFight&) {
        if (!std::exchange(fought, true)) {
            record.steps.push_back(
                {.kind = app::TurnStep::Kind::battle, .moves = std::make_shared<sim::TacticalMoves>()});
        }
        return 1;
    };
    REQUIRE(app::end_turn(*first, hooks).empty());
    REQUIRE(fought);

    auto saved = app::parse_turn_record(app::format_turn_record(record));
    REQUIRE(saved.has_value());
    auto session = program(data, *before);
    battle_words(*session, false);
    session->turn = std::make_shared<app::TurnRecord>(std::move(*saved));
    if (elsewhere) {
        app::send_elsewhere(*session, 0);
    }
    Program screen;
    screen.session = session.get();
    screen.screens->push(app::turn_screen(*session, "battle"));
    std::set<std::string> seen;
    for (int n = 0; n < 3000 && session->turn; ++n) {
        screen.round();
        seen.insert(screen.shown());
        if (seen.contains("tactical") || seen.contains("hand-over")) {
            break;  // the battle, or the call to the one who fights it
        }
    }
    CHECK((seen.contains("tactical") || seen.contains("hand-over")) == !elsewhere);
    if (elsewhere) {
        CHECK_FALSE(session->turn);  // the turn is over
        REQUIRE(session->seats);
        CHECK(reports_at(session->seats->views[0].log, star, "Battle at ") == 1);
    }
}

TEST_CASE("network program: a guest's computed battle survives a cut and the next sit (#2781, #2782)", "[app][net]") {
    enum class Cut { none, before, on_way, after, reload, stand_in, overflow };
    const Cut cut =
        GENERATE(Cut::none, Cut::before, Cut::on_way, Cut::after, Cut::reload, Cut::stand_in, Cut::overflow);
    const bool defends = GENERATE(false, true);
    const bool tactical = GENERATE(false, true);
    CAPTURE(cut, defends, tactical);
    Programs p("openmoo2-net-battle", {0}, {.least = 1, .most = 1}, true);
    auto& host = *p.t.host;
    auto& guest = p.of(0);
    auto& line = p.joined(0).guest();
    if (!tactical) {
        auto game = std::make_shared<save::SaveFile>(*host.save);
        game->header.raw[save::kTacticalOffOffset] = 1;
        host.save = std::move(game);
    }
    battle_words(host, defends);
    battle_words(*guest.session, !defends);
    const auto host_words = defends ? "Kampf bei " : "Battle at ";
    const auto guest_words = defends ? "Battle at " : "Kampf bei ";
    const auto save_and_load = [&] {
        const auto file = test::unique_root("openmoo2-net-meeting") / "MEETING.omsave";
        const auto error = app::write_quick_save(host, file);
        INFO(error);
        REQUIRE(error.empty());
        app::Options options;
        options.data_dir = content::to_utf8(host.files->dir());
        auto loaded = app::load_game(options, host, file);
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        p.host.screens->request(std::move(*loaded).transition());
    };
    if (cut == Cut::none) {
        save_and_load();
    }
    // The test holds the computer's ships in place. Only a campaign saves such a mark.
    const int star = meeting(host, defends);
    const auto at_map = [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); };
    until(p, "the guest's first turn", at_map);
    guest.session->log.add({.turn = 0, .text = "Earlier"});
    ends_turn(guest);
    until(p, "the other seat", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
    click_line(p.host);
    until(p, "the host's map", [&] { return p.host.shown() == "galaxy-map" && !p.host.screens->fading(); });
    const auto date = save::full_stardate(*host.save);
    // The guest's goodbye cuts the wire, including any receipt still on the way back.
    const auto drop = [&] {
        p.connector->stop_listening();
        p.connector->weather().cut = 10'000;
        line.leave();
        p.connector->weather().cut = 0;
    };
    if (cut == Cut::stand_in) {
        p.connector->stop_listening();
        line.leave();
        until(p, "the empty chair", [&] { return !p.game().host()->guests().at(0).here; });
        REQUIRE(p.game().host()->play_here(0));
        host.seats->views[0].log.add({.text = "Stand-in"});
        REQUIRE(p.connector->listen().has_value());
        until(p, "the guest is back", [&] { return line.here(); });
    }
    const bool connected = cut == Cut::none || cut == Cut::stand_in;
    const bool absent = defends && cut == Cut::reload;
    if (absent) {
        drop();
    }
    ends_turn(p.host);

    // Take the target from the line before its dialog opens. The defender may be asked first.
    using Kind = app::BattleQuestion::Kind;
    if (!absent) {
        until(p, "the first battle window", [&] { return line.question() != nullptr; });
        if (line.question()->asked.question->kind == Kind::target) {
            REQUIRE(line.question()->asked.question->star == star);
            REQUIRE(line.reply(line.question()->number, defends ? app::kNoBattleAnswer : app::BattleAnswer{3, -1}));
            until(p, "the answer at the host", [&] { return !p.game().host()->asked(); });
        } else {
            REQUIRE(defends);
            REQUIRE(line.question()->asked.question->kind == Kind::attacked);
        }
    }
    if (!absent && (cut == Cut::before || cut == Cut::reload || cut == Cut::overflow)) {
        drop();
    } else if (cut == Cut::on_way) {
        p.connector->stop_listening();
        p.connector->listener() = [&](int from, std::span<const std::uint8_t>) {
            if (from == 0 && host.seats && reports_at(host.seats->views[0].log, star, host_words) == 1) {
                p.connector->weather().cut = 10'000;
            }
        };
    } else if (cut == Cut::after || connected) {
        until(p, "the report before the host hears of it", [&] {
            if (guest.shown() == "battle-attacked") {
                guest.click();
            }
            return line.question() && line.question()->asked.question->kind == Kind::report;
        });
        const auto& report = line.question()->asked.question->summary;
        CHECK(report.star == star);
        CHECK(report.attacker == (defends ? 3 : 0));
        CHECK(report.defender == (defends ? 0 : 3));
        if (cut == Cut::after) {
            drop();
        }
    }
    bool shown_here = false;
    until(p, "the end of the battle turn", [&] {
        if (absent && p.game().host()->asked()) {
            p.game().host()->do_not_wait();
        }
        shown_here = shown_here || p.host.shown() == "combat-report" || p.host.shown() == "tactical";
        return (connected || !line.here()) && !host.turn && save::full_stardate(*host.save) != date;
    });
    p.connector->listener() = {};
    p.connector->weather().cut = 0;
    CHECK_FALSE(shown_here);
    REQUIRE(p.connector->counts().cut == (connected ? 0 : 1));
    CHECK(host.save->header.raw[save::kTacticalOffOffset] == (tactical ? 0 : 1));
    REQUIRE(host.seats);
    CHECK(reports_at(host.seats->views[0].log, star, host_words) == 1);
    CHECK(reports_at(host.seats->views[1].log, star, host_words) == 0);
    CHECK(reports_at(host.log, star, host_words) == 0);

    if (cut == Cut::reload) {
        save_and_load();
        REQUIRE(host.seats);
        CHECK(reports_at(host.seats->views[0].log, star, host_words) == 1);
        CHECK(reports_at(host.seats->views[1].log, star, host_words) == 0);
    }
    if (cut == Cut::overflow) {
        // Make the report fall out of the row while the line is broken.
        auto& net = *p.game().host();
        const int run = net.turn_begins();
        auto state = state_of(*host.save);
        auto tables = save::to_economy_state(*host.save, "notices");
        REQUIRE(tables.has_value());
        for (std::size_t n = 0; n < app::NetHost::kMostWindows; ++n) {
            REQUIRE(net.takes({.kind = Kind::noncombat, .turn = &state, .tables = &*tables, .human = 0}));
            REQUIRE(net.said().has_value());
        }
        net.turn_over(run);
    }
    if (!connected) {
        REQUIRE(p.connector->listen().has_value());
    }
    int reports = 0;
    std::string last;
    until(p, "the next map after all reports", [&] {
        const auto shown = guest.shown();
        if (shown != last && shown == "combat-report") {
            ++reports;
            const auto* report = dynamic_cast<const ui::CombatReportScreen*>(guest.screens->top());
            REQUIRE(report);
            CHECK(report->report().black_outline == !defends);
            CHECK(report->report().title.starts_with(defends ? "Combat at " : "Gefecht bei "));
            const auto events = guest.session->log.events();
            const auto battle = std::ranges::find_if(
                events, [&](const TurnEvent& e) { return e.number == star && e.text.starts_with(guest_words); });
            REQUIRE(battle != events.end());
            const auto says = [&](const char* en, const char* de) {
                return battle->text.find(defends ? en : de) != std::string::npos;
            };
            const bool attacker = says("the attacker won", "der Angreifer siegte");
            const bool defender = says("the defender won", "der Verteidiger siegte");
            REQUIRE((attacker || defender || says("nobody won", "keiner siegte")));
            const auto expected = attacker   ? (defends ? "Attacker wins" : "Angreifer gewinnt")
                                  : defender ? (defends ? "Defender wins" : "Verteidiger gewinnt")
                                             : (defends ? "Draw" : "Unentschieden");
            const auto texts = ui::combat_report_texts(report->report());
            CHECK(std::ranges::count(texts, expected, &ui::CombatReportText::text) == 1);
        }
        last = shown;
        if (!guest.screens->fading() && (shown == "combat-report" || shown == "battle-attacked" || box_open(guest))) {
            guest.click();
        }
        return at_map() && line.here();
    });
    const bool log_only = cut == Cut::reload || cut == Cut::overflow;
    CHECK(reports == (log_only ? 0 : 1));
    const auto& log = guest.session->log;
    CHECK(std::ranges::count(log.events(), "Earlier", &TurnEvent::text) == 1);
    if (cut == Cut::stand_in) {
        CHECK(std::ranges::count(log.events(), "Stand-in", &TurnEvent::text) == 1);
    }
    const auto check_words = [&](const MessageLog& saved) {
        CHECK(reports_at(saved, star, guest_words) == (log_only ? 0 : 1));
        CHECK(reports_at(saved, star, host_words) == (log_only ? 1 : 0));
    };
    check_words(log);
    ends_turn(guest);
    until(p, "the guest's log back at the host", [&] { return save::living_seats(*host.save).front().done; });
    check_words(host.seats->views[0].log);
}

// Nobody is at the computer that decides. What it has to say must not stop the game of the others (#2489).
TEST_CASE("network last person: whatever the host has to say, nobody waits for a click there (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-nobody", 0);
    g.host().save_dir = g.p.t.data / "a-file";
    std::ofstream(g.host().save_dir) << "no folder";  // so the automatic saves fail
    for (int turn = 0; turn < 5; ++turn) {
        CAPTURE(turn);
        g.guest_plays();
        g.next_turn("the turn, without a click at the host");
        CHECK(g.p.host.shown() != "notice-box");
        CHECK(g.host().data_notice.empty());
    }
    // Said once, however often it has happened.
    const std::string told = app::console_notice(g.host());
    const std::size_t first = told.find("Your empire has fallen.");
    REQUIRE(first != std::string::npos);
    CHECK(told.find("Your empire has fallen.", first + 1) == std::string::npos);
    CHECK(told.size() < 600);
}

TEST_CASE("network program: a box comes when somebody sits at the host again (#2489)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-box-later", 0);
    g.guest_sits_down();
    REQUIRE_FALSE(app::console_notice(g.host()).empty());
    g.p.game().close();
    goes_on_alone(g.p);
    bool box = false;
    int n = 0;
    until(g.p, "the box", [&] {
        const auto* shown = dynamic_cast<const ui::NoticeBoxScreen*>(g.p.host.screens->top());
        box = box || (shown != nullptr && shown->text().ends_with(": Your empire has fallen."));
        if ((g.p.host.shown() == "hand-over" || box_open(g.p.host)) && ++n % 60 == 0) {
            click_at(*g.p.host.screens, kSomewhere);  // the news of the turn come in a box of their own
        }
        return box;
    });
    CHECK(g.host().seats->notices.empty());
}

TEST_CASE("network last person: he comes back before the click at the host (#2489, S186)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-last-early", 0);
    g.guest_goes();
    REQUIRE(g.p.game().host()->play_here(1));
    until(g.p, "the call", [&] { return g.p.host.shown() == "hand-over" && !called(g.p.host).empty(); });
    REQUIRE(g.p.connector->listen().has_value());
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    CHECK(g.p.game().host()->waiting_room().seats.at(0).who == Who::here);
    CHECK_FALSE(g.p.game().host()->play_here(1));  // the old choice no longer fits
    int n = 0;
    until(g.p, "his map", [&] {
        CHECK(g.p.host.shown() != "galaxy-map");
        if (++n % 60 == 0) {
            click_at(*g.p.host.screens, kSomewhere);  // too late
        }
        return g.p.of(1).shown() == "galaxy-map" && !g.p.of(1).screens->fading();
    });
    CHECK(called(g.p.host).empty());
    g.guest_plays();
    g.next_turn("his turn");
    CHECK(g.p.host.shown() != "galaxy-map");
}

TEST_CASE("network last person: a turn that fails at once leaves no map of his at the host (#2489)",
          "[app][net][hotseat]") {
    // With a second person at the host, who is through, nothing else takes the map away.
    const std::uint16_t falls = GENERATE(std::uint16_t{0}, kNobodyFalls);
    CAPTURE(falls);
    LastPerson g("openmoo2-net-last-at-once", falls);
    if (falls == kNobodyFalls) {
        g.host_plays();
    }
    g.guest_goes();
    REQUIRE(g.p.game().host()->play_here(1));
    OwnData data(g.host(), g.p.t.data, "openmoo2-net-last-at-once-host");
    g.host_sits_down();
    CHECK(g.host().viewer == 1);
    g.reads(g.p.host);
    REQUIRE(g.p.connector->listen().has_value());
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    data.take(test::turn_files());
    const auto before = LastPerson::date(g.host());
    g.presses_turn(g.p.host);
    until(g.p, "his seat", [&] { return g.host().far_people.contains(1); });
    until(g.p, "the console", [&] { return g.p.host.shown() == "hand-over"; });
    CHECK(LastPerson::date(g.host()) == before);
    // With the files it goes on, at his computer.
    data.give_back();
    g.guest_plays();
    g.next_turn("the turn at last");
}

// ---- who has to click when nobody sits at the host? nobody (#2489, app::nobody_clicks) ----

namespace {

std::unique_ptr<ui::Screen> box_with(app::Session& session, const std::string& words) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    REQUIRE(art.has_value());
    REQUIRE(fonts.has_value());
    return std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, words, std::uint8_t{0});
}

}  // namespace

TEST_CASE("network last person: whatever opens at the host while nobody plays there stops nobody (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-nobody-clicks", 0);
    g.guest_sits_down();
    REQUIRE(g.p.host.shown() == "hand-over");
    // A box over the console, and one over a map that opened by mistake.
    g.p.host.screens->push(box_with(g.host(), "The first word."));
    g.p.round();
    CHECK(g.p.host.shown() == "hand-over");
    CHECK(app::console_notice(g.host()).starts_with("The first word."));
    auto map = app::build_galaxy_map(g.host(), "one door");
    REQUIRE(map.has_value());
    g.p.host.screens->request(ui::Transition::restart(std::move(*map), box_with(g.host(), "The second word.")));
    g.p.round();
    CHECK(g.p.host.shown() == "hand-over");
    CHECK(called(g.p.host).empty());
    CHECK(app::console_notice(g.host()).starts_with("The second word. The first word."));
    // What stands there already comes only once.
    g.p.host.screens->push(box_with(g.host(), "The first word."));
    g.p.round();
    CHECK(app::console_notice(g.host()).starts_with("The second word. The first word."));
    g.guest_plays();
    g.next_turn("the turn");
    // What somebody has opened by hand stays, with the box over it.
    g.p.host.screens->push(std::make_unique<Menu>());
    g.p.host.screens->push(box_with(g.host(), "An answer to him."));
    g.p.round();
    CHECK(g.p.host.shown() == "notice-box");
    CHECK(g.p.host.screens->names().size() == 3);
}

TEST_CASE("network last person: a turn that fails builds no map of his, also when none can be shown (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-no-map", 0);
    g.guest_sits_down();
    g.reads(g.p.of(1));
    OwnData data(g.host(), g.p.t.data, "openmoo2-net-no-map-host");
    std::vector<std::string> names = test::turn_files();
    names.emplace_back("BUFFER0.LBX");  // the pictures of the map
    data.take(names);
    const auto before = LastPerson::date(g.host());
    g.presses_turn(g.p.of(1));
    bool other = false;
    for (int n = 0; n < 900; ++n) {
        g.p.round();
        other = other || (g.p.host.shown() != "hand-over" && g.p.host.shown() != "turn-battles");
    }
    CHECK_FALSE(other);
    CHECK(g.p.host.shown() == "hand-over");
    CHECK(LastPerson::date(g.host()) == before);
    CHECK_FALSE(app::console_notice(g.host()).empty());  // it says which file
    data.give_back();
    g.guest_plays();
    g.next_turn("the turn at last");
    CHECK(g.host().data_notice.empty());
}

TEST_CASE("network program: with one person at the host, what waits there says why nothing happens (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-says-why", kNobodyFalls);
    OwnData data(g.host(), g.p.t.data, "openmoo2-net-says-why-host");
    until(g.p, "the list", [&] { return g.p.host.shown() == "next-player" && !g.p.host.screens->fading(); });
    const auto noticed = [&] {
        const auto* console = dynamic_cast<const ui::HandOverScreen*>(g.p.host.screens->top());
        return console != nullptr ? console->noticed() : std::string{};
    };
    // He clicks his line and a file is missing: a box over the list says so, with all its words.
    data.take(test::turn_files());
    click_line(g.p.host);
    std::string told;
    for (int n = 0; n < 120; ++n) {
        g.p.round();
        const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(g.p.host.screens->top());
        told = box != nullptr ? box->text() : told;
    }
    CHECK(told.find(".LBX") != std::string::npos);
    CHECK(g.p.host.screens->names() == std::vector<std::string_view>{"next-player", "notice-box"});
    click_at(*g.p.host.screens, kSomewhere);
    CHECK(g.p.host.shown() == "next-player");
    // With the file he sits down, and the old words do not follow him.
    data.give_back();
    g.host_sits_down();
    CHECK(g.host().data_notice.empty());
    g.reads(g.p.host);
    // He is done, the other one ends the turn, and it fails: he reads why, and the other one plays on.
    g.presses_turn(g.p.host);
    g.guest_sits_down();
    g.reads(g.p.of(1));
    CHECK(g.p.host.shown() == "hand-over");  // nobody here has a line to click
    data.take(test::turn_files());
    const auto before = LastPerson::date(g.host());
    g.presses_turn(g.p.of(1));
    until(g.p, "the reason", [&] { return noticed().find(".LBX") != std::string::npos; });
    CHECK(LastPerson::date(g.host()) == before);
    data.give_back();
    g.guest_plays();
    g.next_turn("the turn at last");
    CHECK(g.host().data_notice.empty());
}

TEST_CASE("network program: whoever is called after a turn that failed may be back at his own computer (#2489, S186)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-called-back", kNobodyFalls);
    g.guest_goes();
    REQUIRE(g.p.game().host()->play_here(1));
    // Saved when both had ended the turn, the one who is played here as the last. The turn fails after the load, so the
    // host calls him.
    auto done = std::make_shared<save::SaveFile>(*g.host().save);
    save::set_turn_done(*done, 0, true);
    save::set_turn_done(*done, 1, true);
    save::set_current_player(*done, 1);
    g.host().save = std::move(done);
    const fs::path file = g.saved("CALLED");
    OwnData data(g.host(), g.p.t.data, "openmoo2-net-called-back-host");
    data.take(test::turn_files());
    g.host_loads(file);
    const std::string leader = g.host().save->players[1].leader;
    until(g.p, "the call", [&] { return g.p.host.shown() == "hand-over" && called(g.p.host) == leader; });
    REQUIRE(g.p.connector->listen().has_value());
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    until(g.p, "his seat", [&] { return g.host().far_people.contains(1); });
    data.give_back();
    int n = 0;
    until(g.p, "his map", [&] {
        CHECK(g.p.host.shown() != "galaxy-map");
        if (++n % 60 == 0) {
            click_at(*g.p.host.screens, kSomewhere);  // too late
        }
        return g.p.of(1).shown() == "galaxy-map" && !g.p.of(1).screens->fading();
    });
}

TEST_CASE("network program: a game loaded in the middle of a turn keeps that turn when others join it (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-turn-kept", 0);
    g.guest_sits_down();
    const fs::path file = g.saved("MIDDLE");
    auto save = save::read_remake_save_file(file);
    REQUIRE(save.has_value());
    app::Session copy;
    copy.save = g.host().save;
    copy.game_mode = save::SidecarMode::modern;
    copy.turn = std::make_shared<app::TurnRecord>();
    copy.turn->kept = true;
    copy.turn->council_winner = 2;  // something that only the record knows
    save->turn = app::turn_record_lines(copy);
    REQUIRE(save::write_remake_save_file(file, *save).has_value());
    // A program of its own loads it, then the seat goes to somebody elsewhere (--load with --host).
    auto s = program(g.p.t.data, std::nullopt);
    app::Options options;
    options.data_dir = content::to_utf8(g.p.t.data);
    options.load = content::to_utf8(file);
    options.net_port = 47624;
    auto screen = app::open_galaxy_map(options, *s);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack screens;
    screens.push(std::move(*screen));
    REQUIRE(screens.top()->name() == "hand-over");  // nothing of the turn is seen before the game is open
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const auto game = std::make_shared<app::HostedGame>(*s, line, [&now] { return now; });
    REQUIRE(game->open({1}).has_value());
    s->net_game = game;
    app::show_net_game(*s, screens, "one door");
    CHECK(screens.names() == std::vector<std::string_view>{"turn-battles"});
    CHECK(screens.top()->waits_for_others());
    REQUIRE(s->turn);
    CHECK(s->turn->again);
    CHECK(s->turn->council_winner == 2);
    // That such a turn then goes on to its end is tried with a real one (net_turn_data_test.cpp).
    screens.reset(std::make_unique<Menu>());
    s->net_game.reset();
}

// The question came with the load, whose screens go when the game is opened for others: without it no turn would end.
TEST_CASE("network program: the question about the scripts of the game's mods comes back when others join it (#2801)",
          "[app][net][mods][script]") {
    const bool in_turn = GENERATE(false, true);
    CAPTURE(in_turn);
    const auto s = program(data_with_question("openmoo2-net-scripts"), with_one_person(game_of(2)));
    s->viewer = 1;
    s->mod_scripts = unknown_scripts();
    if (in_turn) {
        s->turn = std::make_shared<app::TurnRecord>();
        s->turn->options = app::turn_switches(*s);
        s->turn->kept = s->turn->again = true;
    }
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const auto game = std::make_shared<app::HostedGame>(*s, line, [&now] { return now; });
    REQUIRE(game->open({1}).has_value());
    s->net_game = game;
    ui::ScreenStack screens;
    screens.set_fade_speed(0);
    screens.push(std::make_unique<Menu>());
    app::show_net_game(*s, screens, "one door");
    for (int n = 0; n < 60; ++n) {
        screens.tick();
    }
    CHECK(screens.top()->name() == "confirm-box");
    screens.reset(std::make_unique<Menu>());
    s->net_game.reset();
}

// ---- the program starts anew (#2766) ----

namespace {

// The computer that decides after a new start: the save is loaded, and the game open again for those who sat elsewhere.
struct OpenedAgain {
    OpenedAgain(const fs::path& data, const fs::path& file, std::shared_ptr<app::SeatStore> store)
        : line(std::make_shared<bad_line::Connector>(now, bad_line::Weather{.least = 1, .most = 5}, 5)),
          session(program(data, std::nullopt)) {
        app::Options options;
        options.data_dir = content::to_utf8(data);
        options.load = content::to_utf8(file);
        options.net_port = 47624;
        const auto screen = app::open_galaxy_map(options, *session);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        game = std::make_shared<app::HostedGame>(*session, line, [this] { return now; }, counted_luck);
        game->keep_seats_in(std::move(store));
        const std::vector<sim::PlayerId> seats(session->seats_elsewhere.begin(), session->seats_elsewhere.end());
        const auto where = game->open(seats);
        REQUIRE(where.has_value());
        place = *where;
        session->net_game = game;
    }
    ~OpenedAgain() { session->net_game.reset(); }
    OpenedAgain(const OpenedAgain&) = delete;
    OpenedAgain& operator=(const OpenedAgain&) = delete;
    // `secret`: of a seat he has; without one he types the code of seat 1, or a wrong one when there is none.
    std::unique_ptr<app::NetGuest> guest(const app::SeatKey& secret) {
        const auto code = net::known_from_word(game->host()->code(1).value_or("ABCDEFGH"));
        return std::make_unique<app::NetGuest>([this] { return line->connect(place); },
                                               app::make_game_list(*session, {}, false), [this] { return now; },
                                               secret != app::SeatKey{} ? secret : *code);
    }
    // Until he sits there or is sent away. True: he sits.
    bool comes(app::NetGuest& guest) {
        REQUIRE(guest.start());
        for (int n = 0; n < 500 && !guest.here() && (guest.joining() || guest.ended() == net::Ended::no); ++n) {
            pass(guest);
        }
        for (int n = 0; n < 10; ++n) {
            pass(guest);
        }
        return guest.here();
    }
    void pass(app::NetGuest& guest) {
        now += 16;
        game->frame();
        guest.pump(now);
    }
    [[nodiscard]] Who who(std::size_t seat) const { return game->host()->waiting_room().seats.at(seat).who; }

    Millis now = 0;
    std::shared_ptr<bad_line::Connector> line;
    std::unique_ptr<app::Session> session;
    std::shared_ptr<app::HostedGame> game{};
    std::string place{};
};

}  // namespace

TEST_CASE("network seats: after a new start of both programs everybody has the seat of before (#2766)",
          "[app][net][save]") {
    const fs::path log = test::unique_root("openmoo2-seats-log") / "log.txt";
    fs::create_directories(log.parent_path());
    test::log_to(log);
    const auto store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-host"));
    const auto his_store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-guest"));
    app::SeatKey secret{};
    fs::path file = test::unique_root("openmoo2-seats-save") / "GAME.omsave";
    fs::create_directories(file.parent_path());
    fs::path data;
    {
        Programs p("openmoo2-seats-restart", {1}, {.least = 1, .most = 10}, true);
        data = p.t.data;
        p.game().keep_seats_in(store);
        p.joined(1).keep_seat_in(his_store, false);
        for (int n = 0; n < 20; ++n) {
            p.round();
        }
        secret = p.joined(1).guest().secret();
        REQUIRE(secret != app::SeatKey{});
        CHECK(store->seats_of(p.t.host->net_game_id) == app::SeatStore::Seats{{1, secret}});
        CHECK(his_store->seat_at(p.place) == secret);
        const std::string error = app::write_quick_save(*p.t.host, file);
        INFO(error);
        REQUIRE(error.empty());
    }
    const auto count_in = [](const fs::path& in, const std::string& what) {
        std::ifstream stream(in, std::ios::binary);
        const std::string all{std::istreambuf_iterator<char>(stream), {}};
        REQUIRE_FALSE(all.empty());
        return all.find(what) != std::string::npos;
    };
    const std::string raw = test::raw_of(secret), hex = test::hex_of(secret);
    CHECK_FALSE(count_in(file, raw));
    CHECK_FALSE(count_in(file, hex));
    CHECK(count_in(store->file(), hex));

    SECTION("the same computer: he comes back, nobody else gets his seat") {
        OpenedAgain again(data, file, store);
        CHECK(again.who(1) == Who::gone);
        const auto stranger = again.guest({});
        CHECK_FALSE(again.comes(*stranger));
        CHECK(stranger->ended() == net::Ended::wrong_code);
        const auto guest = again.guest(secret);
        REQUIRE(again.comes(*guest));
        CHECK(guest->empire() == 1);
        CHECK(guest->secret() == secret);
        CHECK(again.who(1) == Who::here);
        CHECK_FALSE(again.game->host()->offer_anew(1));  // he is here

        // NEW CODE: the old secret is worth nothing any more, here and in the file.
        guest->leave();
        again.pass(*guest);
        again.pass(*guest);
        REQUIRE(again.game->host()->offer_anew(1));
        CHECK(again.who(1) == Who::free);
        again.pass(*guest);
        CHECK(store->seats_of(again.session->net_game_id).empty());
        CHECK_FALSE(again.comes(*guest));
        CHECK(guest->ended() == net::Ended::no_seat);
        const auto newcomer = again.guest({});
        REQUIRE(again.comes(*newcomer));
        CHECK(newcomer->empire() == 1);
        CHECK(newcomer->secret() != secret);
        CHECK(store->seats_of(again.session->net_game_id) == app::SeatStore::Seats{{1, newcomer->secret()}});
        // The game is over: nothing of it stays. The ending opens in the same round as the turn, before the lines get
        // their next moment, and takes the end out of the session.
        again.session->game_end.emplace();
        (void)app::open_end_of_game(*again.session, {});
        CHECK(store->seats_of(again.session->net_game_id).empty());
    }
    SECTION("the save at another computer gives nobody a seat, not even him") {
        OpenedAgain other(data, file, std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-other")));
        CHECK(other.who(1) == Who::free);
        const auto guest = other.guest(secret);
        CHECK_FALSE(other.comes(*guest));
        const auto newcomer = other.guest({});
        CHECK(other.comes(*newcomer));
    }
    const auto lines = test::end_log(log);
    REQUIRE_FALSE(lines.empty());
    CHECK(std::ranges::none_of(lines, [&](const std::string& line) {
        return line.find(hex) != std::string::npos || line.find(raw) != std::string::npos;
    }));
}

TEST_CASE("network seats: a game that is loaded brings the people it knows (#2766)", "[app][net][save]") {
    LastPerson g("openmoo2-seats-load", kNobodyFalls);
    const auto store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-load-host"));
    g.p.game().keep_seats_in(store);
    g.p.round();
    app::NetHost& host = *g.p.game().host();
    const app::SeatKey his = g.p.joined(1).guest().secret();
    const std::string here = g.host().net_game_id;
    REQUIRE(store->seats_of(here) == app::SeatStore::Seats{{1, his}});
    const fs::path same = g.saved("SAME");
    // The same with another number: a game of the same two seats with somebody else on the second one.
    const std::string there(32, 'c');
    const app::SeatKey other = test::seat_key(42);
    REQUIRE(store->keep_seats(there, {{1, other}}));
    g.host().net_game_id = there;
    const fs::path another = g.saved("OTHER");
    g.host().net_game_id = std::string(32, 'd');
    const fs::path unknown = g.saved("UNKNOWN");
    g.host().net_game_id = here;

    SECTION("his own game: he keeps his seat") {
        g.host_loads(same);
        CHECK(host.secrets() == app::SeatStore::Seats{{1, his}});
        CHECK(host.guests().at(1).here);
    }
    SECTION("a game this computer knows nobody of: the seat is free, whoever is here hears that it is another game") {
        g.host_loads(unknown);
        g.p.round();
        CHECK(host.secrets().empty());
        CHECK(host.waiting_room().seats.at(1).who == Who::free);
        CHECK(g.host().far_people.contains(1));  // nobody here is called for it
        CHECK(store->seats_of(std::string(32, 'd')).empty());
        CHECK(store->seats_of(here) == app::SeatStore::Seats{{1, his}});
        Program& guest = g.p.of(1);
        until(g.p, "the box", [&] { return guest.shown() == "choice-box" && !guest.screens->fading(); });
        CHECK(g.p.joined(1).guest().ended() == net::Ended::other_game);
        const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top());
        REQUIRE(box != nullptr);
        CHECK(box->words().text.find("Another game was loaded") != std::string::npos);
        CHECK(box->words().text.find("a new code") != std::string::npos);
        // Another try with the old secret gives him no seat there, and in his own game it does.
        g.p.joined(1).try_again();
        until(g.p, "no seat", [&] { return g.p.joined(1).guest().ended() == net::Ended::no_seat; });
        CHECK(host.waiting_room().seats.at(1).who == Who::free);
        g.host_loads(same);
        g.p.round();
        g.p.joined(1).try_again();
        until(g.p, "his seat", [&] { return g.p.joined(1).guest().here(); });
        CHECK(host.secrets() == app::SeatStore::Seats{{1, his}});
    }
    SECTION("a game that was played at one computer: the same") {
        g.host().net_game_id.clear();
        const auto elsewhere = std::exchange(g.host().seats_elsewhere, {});
        const fs::path hotseat = g.saved("HOTSEAT");
        g.host().net_game_id = here;
        g.host().seats_elsewhere = elsewhere;
        g.host_loads(hotseat);
        g.p.round();
        CHECK(host.secrets().empty());
        CHECK(host.waiting_room().seats.at(1).who == Who::free);
        until(g.p, "his goodbye", [&] { return g.p.joined(1).guest().ended() == net::Ended::other_game; });
    }
    SECTION("a load that fails at its end changes nobody's seat") {
        // A game for which this computer knows somebody else on that seat. As load_into_session() does it: the other
        // game stands in the session and its first screen is asked for, then the one before is put back.
        const auto now = g.host().save;
        app::RunningGame before(g.host());
        g.host().forget_game();
        g.host().save = std::make_shared<const save::SaveFile>(*now);
        g.host().net_game_id = there;
        g.host().seats_elsewhere = {1};
        g.p.game().game_changed();
        g.p.game().begins_waiting();
        CHECK(g.host().far_people.contains(1));
        std::move(before).restore(g.host());
        for (int n = 0; n < 100; ++n) {
            g.p.round();
        }
        CHECK(g.host().save == now);
        CHECK(host.secrets() == app::SeatStore::Seats{{1, his}});
        CHECK(host.guests().at(1).here);
        CHECK(g.host().far_people == std::set<std::uint16_t>{1});
        CHECK(store->seats_of(here) == app::SeatStore::Seats{{1, his}});
        CHECK(store->seats_of(there) == app::SeatStore::Seats{{1, other}});
        g.host_plays();
        g.guest_plays();
        g.next_turn("the game before goes on");
    }
    SECTION("somebody else's: their seat waits for them") {
        g.host_loads(another);
        g.p.round();
        CHECK(host.secrets() == app::SeatStore::Seats{{1, other}});
        until(g.p, "his goodbye", [&] { return g.p.joined(1).guest().ended() == net::Ended::other_game; });
        CHECK_FALSE(host.guests().at(1).here);
        CHECK(g.host().far_people.contains(1));  // nobody here is called for them
        CHECK(store->seats_of(here) == app::SeatStore::Seats{{1, his}});
        // And back again.
        g.host_loads(same);
        g.p.round();
        CHECK(host.secrets() == app::SeatStore::Seats{{1, his}});
    }
}

TEST_CASE("network seats: whoever sat elsewhere has a seat, also when nobody names him (#2766)", "[app][net][save]") {
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const auto session = program(test::make_galaxy_data("openmoo2-seats-named"), game_of(3));
    session->in_game = true;
    session->seats_elsewhere = {1, 2};
    session->net_game_id = std::string(32, 'e');
    const auto store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-named-file"));
    const app::SeatKey one = test::seat_key(1), two = test::seat_key(2);
    const app::SeatStore::Seats both{{1, one}, {2, two}};
    REQUIRE(store->keep_seats(session->net_game_id, both));
    const auto game = std::make_shared<app::HostedGame>(*session, line, [&now] { return now; }, counted_luck);
    session->net_game = game;
    game->keep_seats_in(store);
    REQUIRE(game->open({1}).has_value());
    game->frame();
    CHECK(game->host()->secrets() == both);
    CHECK(session->far_people == std::set<std::uint16_t>{1, 2});
    CHECK(store->seats_of(session->net_game_id) == both);
    session->net_game.reset();
}

TEST_CASE("network seats: seats that cannot be written are told and written later (#2766)", "[app][net]") {
    Programs p("openmoo2-seats-unkept", {1}, {.least = 1, .most = 10});
    const fs::path folder = seats_file("openmoo2-seats-unkept-files").parent_path();
    // Two folders that are not there yet, as a drive that comes back.
    const auto store = std::make_shared<app::SeatStore>(folder / "host" / "network-seats.txt");
    const auto his_store = std::make_shared<app::SeatStore>(folder / "guest" / "network-seats.txt");
    p.game().keep_seats_in(store);
    p.joined(1).keep_seat_in(his_store, false);
    p.round();
    const app::SeatKey his = p.joined(1).guest().secret();
    CHECK(p.game().waiting_room().unkept);
    CHECK(p.of(1).session->data_notice.find("cannot be remembered") != std::string::npos);
    p.of(1).session->data_notice.clear();
    fs::create_directories(folder / "host");
    fs::create_directories(folder / "guest");
    p.round();
    CHECK(p.game().waiting_room().unkept);  // not in every frame
    p.pass(app::HostedGame::kKeepAgain);
    p.round();
    CHECK_FALSE(p.game().waiting_room().unkept);
    CHECK(store->seats_of(p.t.host->net_game_id) == app::SeatStore::Seats{{1, his}});
    CHECK(his_store->seat_at(p.place) == his);
    CHECK(p.of(1).session->data_notice.empty());  // told once

    // A seat that is ended while the folder is away: the file still has it, and the room says what that means.
    fs::rename(folder / "host", folder / "away");
    std::ofstream(folder / "host") << "no folder";
    CHECK_FALSE(p.game().waiting_room().may_return);
    p.game().host()->take_back(1);
    p.game().host()->give_away(1);
    p.round();
    CHECK(p.game().waiting_room().unkept);
    CHECK(p.game().waiting_room().may_return);
    fs::remove(folder / "host");
    fs::rename(folder / "away", folder / "host");
    p.pass(app::HostedGame::kKeepAgain);
    p.round();
    CHECK_FALSE(p.game().waiting_room().unkept);
    CHECK_FALSE(p.game().waiting_room().may_return);
    CHECK(store->seats_of(p.t.host->net_game_id).empty());
}

TEST_CASE("network seats: the game a guest has come back to is the one used last (#2766)", "[app][net]") {
    Programs p("openmoo2-seats-order", {1}, {.least = 1, .most = 10});
    const auto store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-order-file"));
    const app::SeatKey his = p.joined(1).guest().secret();
    REQUIRE(store->keep_seat_at({.place = p.place, .secret = his}));
    for (int n = 0; n < 15; ++n) {
        REQUIRE(store->keep_seat_at({.place = "place" + std::to_string(n), .secret = his}));
    }
    p.joined(1).keep_seat_in(store, true);  // his program has it from there
    p.round();
    REQUIRE(store->keep_seat_at({.place = "one-more", .secret = his}));
    CHECK(store->seat_at(p.place) == his);
    CHECK_FALSE(store->seat_at("place0"));
}

TEST_CASE("network seats: a program with the secrets of other games proves one after the other, and sends none (#2595)",
          "[app][net]") {
    Programs p("openmoo2-seats-stale", {1}, {.least = 1, .most = 10}, false, 3);
    const app::SeatKey stale = test::seat_key(9), good = test::seat_key(8);
    p.game().host()->give_away(2, good);
    p.round();
    std::string said;  // all that goes over the line, both ways
    p.connector->listener() = [&said](int, std::span<const std::uint8_t> packet) {
        said.append(packet.begin(), packet.end());
    };
    const auto store = std::make_shared<app::SeatStore>(seats_file("openmoo2-seats-stale-file"));
    REQUIRE(store->keep_seat_at({.place = p.place, .secret = good, .stardate = 35010}));
    REQUIRE(store->keep_seat_at({.place = p.place, .secret = test::seat_key(7), .stardate = 35010}));
    REQUIRE(store->keep_seat_at({.place = p.place, .secret = stale, .stardate = 35010}));
    const bool of_the_file = GENERATE(true, false);
    CAPTURE(of_the_file);
    const auto session = program(p.t.data, std::nullopt);
    const auto joined =
        std::make_shared<app::JoinedGame>(*session, p.guest_line, p.place, [] {}, [&p] { return p.now; }, stale);
    joined->keep_seat_in(store, of_the_file);
    for (int n = 0; n < 400 && !joined->guest().here(); ++n) {
        p.round();
        joined->frame();
    }
    CHECK(joined->guest().here() == of_the_file);
    if (of_the_file) {
        p.round();
        joined->frame();
        CHECK(joined->guest().empire() == 2);
        CHECK(store->seat_at(p.place) == good);
        CHECK(joined->guest().secret() == good);
        CHECK(store->guest_seats().size() == 3);
    } else {
        CHECK(joined->guest().ended() == net::Ended::no_seat);
    }
    p.connector->listener() = {};
    REQUIRE(said.size() > 300);
    for (const app::SeatKey& mine : {stale, good, test::seat_key(7)}) {
        CHECK(said.find(test::raw_of(mine)) == std::string::npos);
        CHECK(said.find(test::raw_of(mine).substr(0, 8)) == std::string::npos);
    }
}

TEST_CASE("network program: the guests hear that the game is over (#2489)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-over", 0);
    g.guest_sits_down();
    const auto over = [&] {
        const auto& turn = g.p.joined(1).guest().turn();
        return turn && turn->over;
    };
    CHECK_FALSE(over());
    const bool menu = GENERATE(false, true);
    CAPTURE(menu);
    if (menu) {
        g.guest_plays();
        g.next_turn("a turn");
        g.host().in_game = false;  // the main menu at the host
    } else {
        // The last person's empire falls, too, and the turn ends the game.
        for (app::Session* s : {&g.one(), &g.host()}) {
            auto game = std::make_shared<save::SaveFile>(*s->save);
            for (save::Colony& c : game->colonies) {
                if (c.used() && c.owner == 1) {
                    c.owner = 2;
                    c.raw[0] = 2;
                }
            }
            for (save::Ship& ship : game->ships) {
                if (ship.owner == 1) {
                    ship.mode = save::kShipFreeMode;
                    ship.raw[kShipMode] = save::kShipFreeMode;
                }
            }
            s->save = std::move(game);
        }
        g.presses_turn(g.p.of(1));
    }
    until(g.p, "the word", over);
    CHECK(g.p.game().host()->waiting_room() == Room{});
    const auto journal = g.host().journal.size();
    for (int n = 0; n < 500; ++n) {
        g.p.round();
        CHECK(g.p.of(1).shown() != "galaxy-map");
    }
    CHECK(g.host().journal.size() == journal);  // nothing of him changes what stands behind the end
    REQUIRE(g.p.of(1).session->door);
    CHECK_FALSE(app::issue_command(*g.p.of(1).session, {.player = 1, .order = sim::SetTaxRate{.percent = 20}}).ok());
}

TEST_CASE("network program: only a person of the game can sit elsewhere, and only he can answer in a talk (#2489)",
          "[app][net]") {
    Millis now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    auto session = program(test::make_galaxy_data("openmoo2-net-program-people"), game_of(2));
    app::HostedGame game(*session, line, [&now] { return now; });
    CHECK_FALSE(game.open({4}).has_value());  // a computer player
    CHECK(session->far_people.empty());
    CHECK(line->connect("the next room") == nullptr);  // nothing listens then
    REQUIRE(game.open({1}).has_value());
    CHECK(app::sits_elsewhere(*session, 1));
    CHECK_FALSE(app::sits_elsewhere(*session, 0));
    CHECK_FALSE(app::sits_elsewhere(*session, 4));
    game.close();
    CHECK_FALSE(app::sits_elsewhere(*session, 1));
}

// ---- who has to click: every row of the table in network-step-5.md section 2, through the step of the main loop ----

namespace {

// Something the program has to say by itself: a text of its start, an own picture that cannot be used, a line of the
// settings file. In the program three places open a box for these.
void has_to_say(Program& program, const std::string& words) {
    program.words.lost_folder = words;
}
void refuses(Program& program, const std::string& picture) {
    program.session->file_notices.add(app::FileNotice::Kind::picture_refused, picture);
}
void does_not_understand(Program& program, const std::string& line, const fs::path& folder) {
    program.words.settings = {
        .mistakes = {{.line = 3, .text = line}}, .file = "settings.toml", .told = folder / "told.txt", .waits = true};
}
// Until the guest sits at the turn that runs at the host, not only at a map that is open from before. Reads the boxes
// over it and returns their words.
std::string sits_down_anew(LastPerson& g) {
    Program& guest = g.p.of(1);
    until(g.p, "his map of this turn", [&] {
        return app::human_at_computer(g.host()) == std::uint16_t{1} && guest.shown() == "galaxy-map" &&
               !guest.screens->fading();
    });
    std::string words;
    for (int n = 1; n <= 300; ++n) {
        g.p.round();
        if (n % 60 == 0 && box_open(guest)) {
            words += box_says(guest) + "\n";
            click_at(*guest.screens, kSomewhere);
        }
    }
    return words;
}

// A question with YES and NO, which only somebody who sits here can answer.
class Question final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "confirm-box"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("network clicks: whoever is next at the host gets a box over the list, and stops nobody (#2489, #2725)",
          "[app][net][hotseat]") {
    // The guest is the first in the row, person 1 sits at the host and comes after him.
    Programs p("openmoo2-net-clicks-list", {0}, {.least = 1, .most = 10}, true);
    Program& guest = p.of(0);
    // While the guest plays the console takes the words.
    until(p, "the guest's map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
    has_to_say(p.host, "The first word.");
    for (int n = 0; n < 60; ++n) {
        p.round();
        CHECK(p.host.shown() == "hand-over");
    }
    CHECK(has(app::console_notice(*p.t.host), "The first word."));
    ends_turn(guest);
    until(p, "the list", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
    has_to_say(p.host, "The second word.");
    until(p, "the box", [&] { return p.host.shown() == "notice-box"; });
    CHECK(has(box_says(p.host), "The second word."));
    for (int n = 0; n < 60; ++n) {
        p.round();
    }
    CHECK(p.host.screens->names() == std::vector<std::string_view>{"next-player", "notice-box"});
    click_at(*p.host.screens, kSomewhere);
    REQUIRE(p.host.shown() == "next-player");
}

TEST_CASE("network clicks: with two people at the host the list has a line only for whoever is next (#2725)",
          "[app][net][hotseat]") {
    // Person 0 sits elsewhere and is the first in the row.
    Programs p("openmoo2-net-clicks-two-here", {0}, {.least = 1, .most = 10}, true, 3);
    Program& guest = p.of(0);
    const auto leader = [&](std::size_t e) { return p.t.host->save->players[e].leader; };
    bool list = false;
    until(p, "the guest's map", [&] {
        list = list || p.host.shown() == "next-player";
        return guest.shown() == "galaxy-map" && !guest.screens->fading();
    });
    for (int n = 0; n < 60; ++n) {
        p.round();
        list = list || p.host.shown() == "next-player";
    }
    CHECK_FALSE(list);  // neither of them may sit down now
    CHECK(says(p.host).line == leader(0) + " is playing");
    ends_turn(guest);
    for (const std::uint16_t person : {std::uint16_t{1}, std::uint16_t{2}}) {
        CAPTURE(person);
        until(p, "the list", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
        const auto* const screen = dynamic_cast<const ui::NextPlayerScreen*>(p.host.screens->top());
        REQUIRE(screen != nullptr);
        CHECK(screen->held_buttons().size() == 2);  // one line and its banner
        click_line(p.host);
        until(p, "his map", [&] { return p.host.shown() == "galaxy-map" && !p.host.screens->fading(); });
        CHECK(p.t.host->viewer == person);
        if (person == 1) {
            ends_turn(p.host);
            CHECK(save::living_seats(*p.t.host->save)[person].done);
        }
    }
}

TEST_CASE("network clicks: a box over the list stops nobody when whoever was played for is back (#2489, S186)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-back", kNobodyFalls);
    g.host_plays();  // the person at the host is through
    g.guest_goes();
    REQUIRE(g.p.game().host()->play_here(1));
    until(g.p, "the list", [&] { return g.p.host.shown() == "next-player" && !g.p.host.screens->fading(); });
    has_to_say(g.p.host, "The first word.");
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK(g.p.host.screens->names() == std::vector<std::string_view>{"next-player", "notice-box"});
    // He comes back before anybody has sat down for him, and nobody clicks at the host.
    REQUIRE(g.p.connector->listen().has_value());
    (void)sits_down_anew(g);
    CHECK(g.p.host.shown() == "hand-over");
    CHECK(has(app::console_notice(g.host()), "The first word."));
    g.guest_plays();
    g.next_turn("the turn");
}

TEST_CASE("network clicks: a guest's map closes by itself when it is not his turn there any more (#2493, S186)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-old-map", kNobodyFalls);
    Program& guest = g.p.of(1);
    enum class While : std::uint8_t { short_break, called, played };  // what happens at the host while he is gone
    const auto what = GENERATE(While::short_break, While::called, While::played);
    CAPTURE(static_cast<int>(what));
    g.host_plays();
    g.guest_sits_down();
    g.reads(guest);
    g.guest_goes();
    if (what != While::short_break) {
        REQUIRE(g.p.game().host()->play_here(1));
    }
    if (what == While::played) {
        g.host_sits_down();
        CHECK(g.host().viewer == 1);
        g.presses_turn(g.p.host);
        g.next_turn("the turn that somebody played for him");
    }
    CHECK(guest.shown() == "galaxy-map");  // he can look at it without a connection
    REQUIRE(g.p.connector->listen().has_value());
    if (what == While::short_break) {
        for (int n = 0; n < 300; ++n) {
            g.p.round();
            CHECK(guest.shown() == "galaxy-map");
        }
        CHECK(g.p.joined(1).guest().here());
    } else {
        if (what == While::played) {
            until(g.p, "the console", [&] { return guest.shown() == "hand-over"; });
            g.host_plays();  // he comes first in the row
        }
        const std::string words = sits_down_anew(g);
        CHECK_FALSE(has(words, "Another state"));  // nothing was loaded
        CHECK(LastPerson::date(*guest.session) == LastPerson::date(g.host()));
    }
    g.guest_plays();  // TURN once
    g.next_turn("his turn");
}

TEST_CASE("network clicks: over the map at the host, and over what is opened by hand, a box stays (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-map", kNobodyFalls);
    g.host_sits_down();
    g.reads(g.p.host);
    has_to_say(g.p.host, "The second word.");
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK(has(box_says(g.p.host), "The second word."));
    click_at(*g.p.host.screens, kSomewhere);
    g.p.host.screens->push(std::make_unique<Menu>());
    has_to_say(g.p.host, "The third word.");
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK(g.p.host.screens->names() == std::vector<std::string_view>{"galaxy-map", "menu", "notice-box"});
    CHECK(has(box_says(g.p.host), "The third word."));
    CHECK((!g.host().seats || g.host().seats->notices.empty()));
}

TEST_CASE("network clicks: whoever is through at the host stops nobody, the console takes the words (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-console", kNobodyFalls);
    g.host_plays();  // he is through, the guest plays
    g.guest_sits_down();
    REQUIRE(g.p.host.shown() == "hand-over");
    refuses(g.p.host, "first.png");
    g.p.host.screens->push(box_with(g.host(), "What is left of a turn."));
    bool box = false;
    for (int n = 0; n < 200; ++n) {
        g.p.round();
        box = box || g.p.host.shown() != "hand-over";
    }
    CHECK_FALSE(box);
    const std::string words = app::console_notice(g.host());
    CHECK(has(words, "first.png"));
    CHECK(has(words, "What is left of a turn."));
    // The guest ends the turn, and it runs without a click at the host.
    g.guest_plays();
    g.next_turn("the turn");
    // Whoever sits down there next reads both in a box.
    g.host_sits_down();
    std::string read;
    int n = 0;
    until(g.p, "both boxes", [&] {
        read += box_says(g.p.host);
        if (++n % 60 == 0 && box_open(g.p.host)) {
            click_at(*g.p.host.screens, kSomewhere);
        }
        return has(read, "first.png") && has(read, "What is left of a turn.");
    });
}

TEST_CASE("network clicks: what lies over a running turn at the host stays, and the turn goes on (#2489, #2766)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-turn", kNobodyFalls);
    auto done = std::make_shared<save::SaveFile>(*g.host().save);
    save::set_turn_done(*done, 0, true);
    save::set_turn_done(*done, 1, true);
    g.host().save = std::move(done);
    const auto before = LastPerson::date(g.host());
    // A turn that failed for want of a file has left words. The next one begins without them: it says them anew when
    // the file is still missing, and nobody has to click them away.
    g.host().data_missing = "TECHNAME.LBX";
    g.host().data_notice = "The turn did not run: the file TECHNAME.LBX cannot be read.";
    // The turn stands at its first step, and what the program has to say waits for its end.
    g.p.host.screens->request(ui::Transition::restart(app::turn_screen(g.host(), "one door")));
    CHECK(g.host().data_notice.empty());
    REQUIRE(g.p.host.screens->top()->waits_for_others());
    refuses(g.p.host, "first.png");
    has_to_say(g.p.host, "The first word.");
    does_not_understand(g.p.host, "colour = blue", g.p.t.data / "notes");
    app::windows_of_the_round(g.host(), *g.p.host.screens, g.p.host.words);
    CHECK(g.p.host.screens->names() == std::vector<std::string_view>{"turn-battles"});
    CHECK_FALSE(g.host().file_notices.empty());
    CHECK_FALSE(g.p.host.words.lost_folder.empty());
    CHECK(g.p.host.words.settings.waits);
    // Something opens over it that is none of its windows: one that only tells, and a question.
    const bool question = GENERATE(false, true);
    CAPTURE(question);
    if (question) {
        g.p.host.screens->push(std::make_unique<Question>());
    } else {
        g.p.host.screens->push(box_with(g.host(), "There is news of a battle."));
    }
    const std::string window = g.p.host.shown();
    until(g.p, "the end of the turn", [&] {
        CHECK(g.p.host.screens->has(window));
        return LastPerson::date(g.host()) != before;
    });
    for (int n = 0; n < 100; ++n) {
        g.p.round();
    }
    // Below it stands what comes after the turn, and nobody has clicked for him.
    CHECK(g.p.host.screens->has(window));
    CHECK(g.p.host.screens->names().front() == "next-player");
}

TEST_CASE("network clicks: while nobody plays at the host, no question goes away and no word stops the others (#2489)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-nobody", 0);
    g.guest_sits_down();
    REQUIRE(g.p.host.shown() == "hand-over");
    refuses(g.p.host, "first.png");
    has_to_say(g.p.host, "No folder for the saves.");
    does_not_understand(g.p.host, "colour = blue", g.p.t.data / "notes");
    for (int n = 0; n < 60; ++n) {
        g.p.round();
        CHECK(g.p.host.shown() == "hand-over");
    }
    CHECK(has(app::console_notice(g.host()), "first.png"));
    CHECK(has(app::console_notice(g.host()), "No folder for the saves."));
    CHECK(has(app::console_notice(g.host()), "colour = blue"));
    g.guest_plays();
    g.next_turn("the turn");
    // A question that somebody has called up there stays, also with a word of the program after it.
    g.p.host.screens->push(std::make_unique<Question>());
    has_to_say(g.p.host, "The second word.");
    for (int n = 0; n < 60; ++n) {
        g.p.round();
    }
    CHECK(g.p.host.screens->names() == std::vector<std::string_view>{"hand-over", "confirm-box", "notice-box"});
}

TEST_CASE("network clicks: at a guest no box stops the others, it waits for his map (#2489)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-clicks-guest", 0);
    Program& guest = g.p.of(1);
    g.guest_sits_down();
    // Over his map it opens at once and stays.
    g.reads(guest);
    has_to_say(guest, "The first word.");
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK(has(box_says(guest), "The first word."));
    // While he waits for the others none opens, and his next map comes without a click.
    g.guest_plays();
    refuses(guest, "second.png");
    has_to_say(guest, "No folder for the saves.");
    does_not_understand(guest, "colour = blue", g.p.t.data / "notes");
    guest.session->data_notice = "Your folder lacks a file.";  // of the start: no file is looked for again
    bool covered = false;
    until(g.p, "his next map", [&] {
        const auto names = guest.screens->names();
        covered = covered || (names.size() > 1 && names[0] == "hand-over");
        return std::ranges::find(names, "galaxy-map") != names.end();
    });
    CHECK_FALSE(covered);
    // There he reads all of it.
    std::string read;
    for (int n = 1; n <= 1200; ++n) {
        g.p.round();
        read += n % 60 == 0 ? box_says(guest) + "|" : std::string{};
        if (n % 60 == 0 && box_open(guest)) {
            click_at(*guest.screens, kSomewhere);
        }
    }
    using Catch::Matchers::ContainsSubstring;
    CHECK_THAT(read, ContainsSubstring("second.png"));
    CHECK_THAT(read, ContainsSubstring("No folder for the saves."));
    CHECK_THAT(read, ContainsSubstring("colour = blue"));
    CHECK_THAT(read, ContainsSubstring("Your folder lacks a file."));
}

// ---- the room and what the person at the host can do (#2766, app/src/net_room_flow.hpp) ----

TEST_CASE("network room flow: nobody plays before the game begins, and then everybody does (#2766)",
          "[app][net][hotseat]") {
    Opened o("openmoo2-net-flow-begin");
    o.open();
    CHECK(o.host.shown() == "net-room");
    CHECK(o.who(0) == Who::mine);
    CHECK(o.who(1) == Who::free);
    CHECK(o.who(2) == Who::free);
    CHECK_FALSE(app::human_at_computer(*o.session).has_value());
    o.press(Action::begin);  // dark
    o.round();
    CHECK(o.host.shown() == "net-room");
    Program& first = o.joins();
    Program& second = o.joins();
    REQUIRE(Opened::line_of(first).here());
    REQUIRE(Opened::line_of(second).here());
    CHECK(o.who(1) == Who::here);
    CHECK(o.who(2) == Who::here);
    // They wait: nobody's map opens, and the console says why. A program that asks all the same hears "not now".
    o.rounds(400);
    REQUIRE(Opened::line_of(first).turn().has_value());
    CHECK(Opened::line_of(first).turn()->gathers);
    CHECK_FALSE(Opened::line_of(first).may_sit());
    CHECK(first.shown() == "net-room");  // that of a guest
    CHECK_FALSE(app::human_at_computer(*o.session).has_value());
    CHECK(app::console_buttons(*o.session).empty());

    o.press(Action::begin);
    o.host_sits_down();
    CHECK(o.session->viewer == 0);
    CHECK(first.shown() == "hand-over");
    o.ends(o.host);
    o.until("the first guest's map", [&] { return first.shown() == "galaxy-map"; });
    CHECK(second.shown() == "hand-over");
    o.ends(first);
    o.until("the second guest's map", [&] { return second.shown() == "galaxy-map"; });
    const auto before = save::full_stardate(*o.session->save);
    o.ends(second);
    o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
}

TEST_CASE("network room flow: a request to sit down is refused while the people gather (#2766)", "[app][net]") {
    Opened o("openmoo2-net-flow-early", 2);
    first_is_done(*o.session);  // so the guest is next
    o.open();
    app::NetGuest guest([&] { return o.line->connect("the next room"); }, app::make_game_list(*o.session, {}, false),
                        [&] {
                            o.now += 5;
                            o.host.round();
                            return o.now;
                        },
                        o.free_code());
    REQUIRE(guest.join());
    // His program has heard that it is his turn, and the people gather again before its request is there.
    app::NetHost& host = *o.game().host();
    host.gather(false);
    for (int n = 0; n < 200 && !guest.may_sit(); ++n) {
        o.round();
        guest.pump(o.now);
    }
    REQUIRE(guest.may_sit());
    REQUIRE_FALSE(app::human_at_computer(*o.session).has_value());
    host.gather(true);
    const app::Request sit{.number = 1,
                           .what = app::Request::Sit{.game = guest.turn()->game, .stardate = guest.turn()->stardate}};
    const auto answer = guest.line()(sit);
    REQUIRE(answer.has_value());
    CHECK(answer->code == app::Answer::Code::not_now);
    CHECK(answer->copy.empty());
    CHECK_FALSE(app::human_at_computer(*o.session).has_value());
    // Once his program has heard of it, it does not ask any more, although he is the next one.
    for (int n = 0; n < 20; ++n) {
        o.round();
        guest.pump(o.now);
    }
    REQUIRE(guest.turn()->gathers);
    CHECK_FALSE(guest.may_sit());
    host.gather(false);
    for (int n = 0; n < 20; ++n) {
        o.round();
        guest.pump(o.now);
    }
    CHECK(guest.may_sit());
}

TEST_CASE("network room flow: a seat is taken here, freed, and offered anew (#2766, S206)", "[app][net]") {
    Opened o("openmoo2-net-flow-seats");
    o.open();
    o.press(Action::mine, 2);
    o.round();
    CHECK(o.who(2) == Who::mine);
    CHECK_FALSE(o.session->seats_elsewhere.contains(2));
    Program& guest = o.joins();
    REQUIRE(o.who(1) == Who::here);
    const app::SeatKey old = Opened::line_of(guest).secret();

    // REMOVE asks, and CLOSE leaves everything as it was.
    o.press(Action::remove, 1);
    REQUIRE(o.host.shown() == "choice-box");
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(o.host.screens->top());
    CHECK(box->words().text.find("KEPT1") != std::string::npos);  // the save is named
    CHECK(box->words().text.starts_with(o.session->save->players[1].leader));
    o.escapes();
    o.rounds(5);
    CHECK(o.host.shown() == "net-room");
    CHECK(o.who(1) == Who::here);
    CHECK(o.kept_saves() == 0);

    // Without a save nobody is removed.
    o.session->save_dir = o.data / "a-file";
    std::ofstream(o.session->save_dir) << "no folder";
    o.press(Action::remove, 1);
    o.answers(0);
    o.rounds(5);
    CHECK(o.who(1) == Who::here);
    o.session->save_dir = o.saves;
    while (o.host.shown() != "net-room") {
        click_at(*o.host.screens, kSomewhere);
        o.rounds(60);
    }

    o.press(Action::remove, 1);
    o.answers(0);
    o.rounds(20);
    CHECK(o.kept_saves() == 1);
    CHECK(o.who(1) == Who::free);
    CHECK_FALSE(Opened::line_of(guest).here());
    CHECK(Opened::line_of(guest).ended() == net::Ended::no_seat);
    CHECK(o.game().host()->secrets().empty());

    // Whoever comes now gets the seat, and with NEW CODE loses it again once gone.
    Program& other = o.joins();
    REQUIRE(o.who(1) == Who::here);
    CHECK(Opened::line_of(other).secret() != old);
    Opened::line_of(other).leave();
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    o.press(Action::new_code, 1);
    o.round();
    CHECK(o.who(1) == Who::free);
    CHECK(o.game().host()->secrets().empty());
}

TEST_CASE("network room flow: closing saves first, tells the others and leads to the main menu (#2766)", "[app][net]") {
    Opened o("openmoo2-net-flow-close", 2);
    o.open();
    Program& guest = o.joins();
    REQUIRE(o.who(1) == Who::here);
    const app::SeatKey secret = Opened::line_of(guest).secret();
    const bool plays = GENERATE(false, true);
    CAPTURE(plays);
    if (plays) {
        o.press(Action::begin);
        o.host_sits_down();
        o.ends(o.host);
        o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
        o.press(ConsoleAction::room);
        REQUIRE(o.host.shown() == "net-room");
    }
    o.press(Action::close);
    REQUIRE(o.host.shown() == "choice-box");
    o.escapes();
    o.rounds(5);
    REQUIRE(o.host.shown() == "net-room");
    CHECK(Opened::line_of(guest).here());
    o.press(Action::close);
    o.answers(0);
    o.rounds(20);
    CHECK(o.host.shown() == "menu");
    CHECK_FALSE(o.session->net_game);
    CHECK_FALSE(o.session->guests);
    CHECK_FALSE(o.session->save);
    CHECK_FALSE(o.session->in_game);
    CHECK(Opened::line_of(guest).closed());
    CHECK(o.line->connect("the next room") == nullptr);  // nothing listens any more
    REQUIRE(o.saved);

    // LOAD of the network game: the room again, with the same people, and no question whether to go on alone (S204).
    app::Options options;
    options.data_dir = content::to_utf8(o.data);
    options.into_room = true;
    auto game = app::load_game(options, *o.session, o.saves / "left.omsave");
    INFO((game ? std::string{} : game.error()));
    REQUIRE(game.has_value());
    CHECK(game->map->name() == "net-room");
    o.host.screens->request(std::move(*game).transition());
    o.round();
    CHECK(o.who(0) == Who::mine);
    CHECK(o.who(1) == Who::gone);  // the seat is still theirs
    CHECK_FALSE(app::human_at_computer(*o.session).has_value());
    Program& back = o.joins(secret);
    REQUIRE(o.who(1) == Who::here);
    CHECK(Opened::line_of(back).secret() == secret);
    o.press(Action::begin);
    if (plays) {  // the host had ended the turn
        o.until("the guest's map", [&] { return back.shown() == "galaxy-map"; });
        CHECK(o.host.shown() == "hand-over");
    } else {
        o.host_sits_down();
    }
}

TEST_CASE("network room flow: when this computer cannot listen, nothing of it stays (#2766)", "[app][net]") {
    Opened o("openmoo2-net-flow-deaf", 2);
    o.session->new_net_game = [&o] {
        class Deaf final : public net::Connector {
            Expected<std::string, std::string> listen() override { return Unexpected<std::string>{"port 5 is taken"}; }
            void stop_listening() override {}
            std::unique_ptr<net::Connection> accept() override { return nullptr; }
            std::unique_ptr<net::Connection> connect(const std::string& /*place*/) override { return nullptr; }
        };
        return std::make_shared<app::HostedGame>(*o.session, std::make_shared<Deaf>(), [&o] { return o.now; });
    };
    const auto room = app::open_net_room(*o.session, "one door");
    REQUIRE_FALSE(room.has_value());
    CHECK(room.error().find("port") == std::string::npos);  // that is for the log
    CHECK_FALSE(o.session->net_game);
    CHECK_FALSE(o.session->guests);
    CHECK(o.session->far_people.empty());
}

TEST_CASE("network console: play for somebody after a question, also for a free seat (#2766, S186, S206)",
          "[app][net][hotseat]") {
    Opened o("openmoo2-net-console-play");
    o.open();
    Program& first = o.joins();
    Program& second = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    CHECK_FALSE(o.offers(ConsoleAction::play_for));
    o.ends(o.host);
    o.until("the first guest's map", [&] { return first.shown() == "galaxy-map"; });
    CHECK(o.offers(ConsoleAction::save));
    CHECK(o.offers(ConsoleAction::room));
    CHECK_FALSE(o.offers(ConsoleAction::play_for));
    CHECK_FALSE(o.offers(ConsoleAction::do_not_wait));
    // One leaves for good in the middle of the turn, the other for a moment.
    const app::SeatKey secret = Opened::line_of(first).secret();
    Opened::line_of(first).leave();
    first.session->net_game.reset();
    Opened::line_of(second).leave();
    second.session->net_game.reset();
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    REQUIRE(o.who(2) == Who::gone);
    REQUIRE(o.offers(ConsoleAction::play_for));

    // The room frees one seat; it lies over the console and goes with "Back".
    o.press(ConsoleAction::room);
    REQUIRE(o.host.shown() == "net-room");
    o.press(Action::new_code, 2);
    o.round();
    CHECK(o.who(2) == Who::free);
    o.press(Action::begin);
    o.round();
    REQUIRE(o.host.shown() == "hand-over");

    // Two seats without a person: whose first, then the question. Without the answer nothing is seen.
    o.press(ConsoleAction::play_for);
    REQUIRE(o.host.shown() == "choice-box");
    o.answers(1);
    REQUIRE(o.host.shown() == "choice-box");
    CHECK(o.who(2) == Who::free);
    o.answers(0);
    o.rounds(5);
    CHECK(o.who(2) == Who::stand_in);
    CHECK(o.who(1) == Who::gone);
    o.press(ConsoleAction::play_for);
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(o.host.screens->top());
    REQUIRE(box != nullptr);
    CHECK(box->options().size() == 1);
    CHECK(box->words().text.starts_with(o.session->save->players[1].leader));
    o.answers(0);
    o.rounds(5);
    CHECK(o.who(1) == Who::stand_in);
    o.host_sits_down();
    CHECK(o.session->viewer == 1);
    // Back with the secret, the seat is theirs when nobody sits there for them any more.
    Program& back = o.joins(secret);
    CHECK(o.who(1) == Who::back);
    o.ends(o.host);
    o.until("the seat", [&] { return o.who(1) == Who::here; });
    CHECK(Opened::line_of(back).empire() == sim::PlayerId{1});
    // The free seat is played here for a whole turn. Somebody new gets it in the next one in the same way, and hears
    // nothing of the turn before.
    const auto date = static_cast<std::uint32_t>(save::full_stardate(*o.session->save));
    o.host_sits_down();
    CHECK(o.session->viewer == 2);
    o.ends(o.host);
    o.until("the next turn", [&] { return save::full_stardate(*o.session->save) != date; });
    CHECK(o.who(2) == Who::stand_in);
    Program& fresh = o.joins();
    o.until("the free seat", [&] { return o.who(2) == Who::here; });
    CHECK(Opened::line_of(fresh).empire() == sim::PlayerId{2});
    CHECK(std::ranges::count(Opened::line_of(fresh).played(), date) == 0);
}

TEST_CASE(
    "network room flow: the empire of a removed player goes to a computer player or leaves the game (S206, #2766)",
    "[app][net][hotseat]") {
    Opened o("openmoo2-net-flow-removed");
    battle_words(*o.session, false);  // a computer player designs ships, whose names come from the data
    o.open();
    Program& first = o.joins();
    Program& second = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the first guest's map", [&] { return first.shown() == "galaxy-map"; });
    // Only the host decides that: the program of a guest cannot do it for anybody.
    for (const sim::PlayerId who : {sim::PlayerId{1}, sim::PlayerId{0}}) {
        CHECK_FALSE(app::issue_command(*first.session, {.player = who, .order = sim::LeaveGame{}}).ok());
    }
    CHECK(save::living_seats(*o.session->save).size() == 3);
    const int computers = o.game().waiting_room().computers;
    const auto of_first = [&](const auto& records) {
        return std::ranges::count_if(records, [](const auto& r) { return r.used() && r.owner == 1; });
    };
    const auto colonies = std::ranges::count_if(o.session->save->colonies,
                                                [](const save::Colony& c) { return c.used() && c.owner == 1; });
    REQUIRE(colonies > 0);
    REQUIRE(of_first(o.session->save->ships) > 0);

    const bool gone = GENERATE(false, true);
    CAPTURE(gone);
    o.press(ConsoleAction::room);
    REQUIRE(o.host.shown() == "net-room");
    o.press(Action::remove, 1);  // in the middle of their turn
    o.answers(gone ? 2 : 1);
    o.rounds(20);
    INFO("notice: " << o.session->data_notice);
    CHECK(o.kept_saves() == 1);
    CHECK(Opened::line_of(first).ended() == net::Ended::no_seat);
    const save::SaveFile& game = *o.session->save;
    CHECK(save::living_seats(game).size() == 2);
    CHECK(o.game().waiting_room().seats.size() == 2);
    CHECK(o.game().waiting_room().computers == computers + (gone ? 0 : 1));
    CHECK((game.players[1].raw[save::kSeatEliminatedOffset] != 0) == gone);
    CHECK((game.players[1].raw[save::kSeatControlOffset] != save::kHumanControl) == !gone);
    const auto left =
        std::ranges::count_if(game.colonies, [](const save::Colony& c) { return c.used() && c.owner == 1; });
    CHECK(left == (gone ? 0 : colonies));
    CHECK((of_first(game.ships) > 0) == !gone);
    if (gone) {  // nothing of it is left with the others, and nobody has points for it
        constexpr std::size_t kConquered = 0x1F2;  // a date for each empire
        for (const std::size_t other : {0U, 2U, 3U, 4U}) {
            CAPTURE(other);
            CHECK(game.players[other].raw[kTreaty + 1] == 0);
            CHECK(game.players[other].raw[kConquered + 2] == 0);
            CHECK(game.players[other].raw[kConquered + 3] == 0);
        }
    }
    CHECK_FALSE(o.session->seats_elsewhere.contains(1));
    // Nobody gets a free seat of it, and the others play on, also the new computer player.
    Program& late = o.joins();
    CHECK(Opened::line_of(late).ended() == net::Ended::wrong_code);
    if (o.host.shown() == "net-room") {
        o.escapes();
    }
    for (int turn = 0; turn < 2; ++turn) {
        CAPTURE(turn);
        o.until("the second guest's map", [&] { return second.shown() == "galaxy-map"; });
        const auto before = save::full_stardate(*o.session->save);
        o.ends(second);
        o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
        plays_again(*o.session);  // the recording has the order, too
        o.host_sits_down();
        o.ends(o.host);
    }
    CHECK(app::console_notice(*o.session).find("has fallen") == std::string::npos);
}

TEST_CASE("network room flow: the order that a person leaves is read back as it was written (#2766)", "[sim][net]") {
    const sim::Command gone{.player = 4, .order = sim::LeaveGame{}};
    const sim::Command computer{
        .player = 4,
        .order = sim::LeaveGame{.to_computer = true, .personality = 5, .objective = 4, .class_mix = 3, .theme = 6}};
    CHECK(sim::to_text(gone) == "leave-game 4");
    CHECK(sim::to_text(computer) == "leave-game 4 5 4 3 6");
    for (const sim::Command& order : {gone, computer}) {
        const auto read = sim::parse_command(sim::to_text(order));
        REQUIRE(read.has_value());
        CHECK(*read == order);
    }
    for (const char* bad : {"leave-game", "leave-game 4 1", "leave-game 4 1 2 3", "leave-game 4 1 100 3 4",
                            "leave-game 4 1 2 4 4", "leave-game 4 1 2 3 7", "leave-game 4 1 2 3 4 5"}) {
        INFO(bad);
        CHECK_FALSE(sim::parse_command(bad).has_value());
    }
    // Only for an empire that a person plays.
    auto session = program(data_with_stories("openmoo2-net-leave-order"), game_of(2));
    CHECK_FALSE(app::issue_command(*session, {.player = 3, .order = sim::LeaveGame{}}).ok());
}

TEST_CASE("network clicks: a menu opened by hand at the host stops nobody (#2766)", "[app][net][hotseat]") {
    Opened o("openmoo2-net-console-menu", 2);
    o.open();
    Program& guest = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const bool room = GENERATE(false, true);
    CAPTURE(room);
    o.press(room ? ConsoleAction::room : ConsoleAction::save);
    const std::string over = room ? "net-room" : "menu";
    REQUIRE(o.host.shown() == over);
    // The guest ends the turn: it runs, and the host is next. The menu stays, the room gives way.
    const auto before = save::full_stardate(*o.session->save);
    o.ends(guest);
    o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
    o.rounds(60);
    if (room) {
        CHECK(o.host.screens->names() == std::vector<std::string_view>{"next-player"});
    } else {
        CHECK(o.host.screens->names() == std::vector<std::string_view>{"next-player", "menu"});
        o.host.screens->request(ui::Transition::pop());
    }
    o.host_sits_down();
    CHECK(o.session->viewer == 0);
}

TEST_CASE("network clicks: a window of the turn at the host has the time of a guest's (#2766)", "[app][net][hotseat]") {
    Opened o("openmoo2-net-console-time", 2);
    battle_words(*o.session, false);
    meeting(*o.session, false);  // his ships and those of a computer player
    o.open();
    Program& guest = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const auto before = save::full_stardate(*o.session->save);
    o.ends(guest);
    o.until("the call to the host",
            [&] { return o.host.screens->names() == std::vector<std::string_view>{"turn-battles", "hand-over"}; });
    const bool alone = GENERATE(false, true);
    CAPTURE(alone);
    const app::NetPatience patience;
    if (alone) {  // nobody waits for him: the time stands still
        Opened::line_of(guest).leave();
        o.guests.back().session->net_game.reset();
        o.rounds(static_cast<int>(2 * patience.question / 16));
        CHECK(o.host.screens->names() == std::vector<std::string_view>{"turn-battles", "hand-over"});
        CHECK(save::full_stardate(*o.session->save) == before);
        return;
    }
    o.rounds(static_cast<int>(patience.question / 16) - 100);
    REQUIRE(o.host.screens->names() == std::vector<std::string_view>{"turn-battles", "hand-over"});
    // Something else he has opened over it does not help.
    o.host.screens->push(std::make_unique<Menu>());
    const Millis passed = o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
    CHECK(passed <= patience.person);
    CHECK_FALSE(o.host.screens->has("menu"));
    o.rounds(30);
    CHECK(app::console_notice(*o.session).find("without your answer") != std::string::npos);
}

TEST_CASE("network console: why somebody could not join, for a minute (#2766)", "[app][net]") {
    Opened o("openmoo2-net-console-refused", 2);
    o.open();
    Program& guest = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const auto noticed = [&] {
        const auto* const console = dynamic_cast<const ui::HandOverScreen*>(o.host.screens->top());
        REQUIRE(console != nullptr);
        return console->noticed();
    };
    CHECK(noticed().empty());
    // His program ends, and the next one has a mod on.
    const app::SeatKey secret = Opened::line_of(guest).secret();
    Opened::ends_program(guest);
    o.dress_guest = [](app::Session& session) {
        session.mods_on = [] {
            return std::vector<app::ListedPart>{
                {.id = "test.looks", .version = "1.0.0", .sha256 = std::string(64, 'a')}};
        };
    };
    Program& late = o.joins(secret);
    CHECK(Opened::line_of(late).ended() == net::Ended::other_parts);
    CHECK(noticed() == "Somebody could not join. The guest has a mod on that the host has not.");
    late.session->net_game.reset();
    o.rounds(static_cast<int>(app::HostedGame::kRefusalFor / 16) + 10);
    CHECK(noticed().empty());
    CHECK_FALSE(o.game().waiting_room().refused.empty());  // the room says it longer
}

TEST_CASE("network console: do not wait, after half a minute (#2766)", "[app][net][hotseat]") {
    Opened o("openmoo2-net-console-wait", 2);
    battle_words(*o.session, false);
    o.session->save = [&] {  // the guest's ships meet those of a computer player
        meeting(*o.session, false);
        auto game = std::make_shared<save::SaveFile>(*o.session->save);
        for (save::Ship& ship : game->ships) {
            if (ship.owner == 0 && ship.mode == 0) {
                ship.owner = 1;
                ship.raw[kShipOwner] = 1;
            }
        }
        return game;
    }();
    o.open();
    Program& guest = o.joins();
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const auto before = save::full_stardate(*o.session->save);
    o.ends(guest);
    o.until("the question to the guest", [&] { return o.game().host()->asked().has_value(); });
    REQUIRE(o.host.shown() == "turn-battles");
    CHECK_FALSE(o.offers(ConsoleAction::do_not_wait));
    o.press(ConsoleAction::do_not_wait);  // dark
    o.rounds(10);
    REQUIRE(o.game().host()->asked().has_value());
    o.until("the button", [&] { return o.offers(ConsoleAction::do_not_wait); });
    // The room opens over the running turn, all dark but for the way back.
    o.press(ConsoleAction::room);
    REQUIRE(o.host.shown() == "net-room");
    CHECK(o.game().waiting_room().seats.at(1).buttons.remove == app::NetRoom::Block::turn_running);
    o.escapes();
    o.round();
    REQUIRE(o.host.shown() == "turn-battles");
    // The window loses the button while it is held: letting it go presses nothing.
    o.rounds(ui::kCallDeafTicks + 1);
    const render::Rect button = ui::HandOverScreen::button_rect(static_cast<std::size_t>(ConsoleAction::do_not_wait));
    ui::InputEvent held;
    held.pos = {button.x + button.w / 2, button.y + button.h / 2};
    held.button = ui::MouseButton::left;
    held.type = ui::InputEvent::Type::mouse_down;
    (void)o.host.screens->top()->handle(held);
    o.host.screens->top()->press_lost();
    held.type = ui::InputEvent::Type::mouse_up;
    (void)o.host.screens->top()->handle(held);
    o.rounds(5);
    REQUIRE(o.game().host()->asked().has_value());
    o.press(ConsoleAction::do_not_wait);
    const Millis passed = o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
    CHECK(passed < 5000);
    CHECK(Opened::line_of(guest).here());  // the seat stays theirs
}

namespace {

// A click on any of the places that can be pressed now, if there is one.
void press_one_or_nothing(ui::ScreenStack& screens, int number) {
    const auto places = screens.top()->mark_fields().places;
    if (!places.empty()) {
        const render::Rect at = places[static_cast<std::size_t>(number) % places.size()];
        click_at(screens, {at.x + at.w / 2, at.y + at.h / 2});
    }
}

app::SeatKey secret_of(Program& guest) {
    return Opened::line_of(guest).secret();
}

// The host's person presses whatever the room, the console and their boxes offer, while the guests play, go for good
// or for a while and come back, and the game is closed and opened again. Nobody waits for ever, nobody has a seat of
// somebody else, and the host sees the map of a guest only after the question.
// Adds to `done` how often each thing was done.
void buttons_walk(std::uint32_t seed, int turns, std::map<std::string, int>& done) {
    CAPTURE(seed);
    Opened o(std::format("openmoo2-net-buttons-{}", seed));
    battle_words(*o.session, false);
    std::mt19937 luck(seed);  // the same numbers with every compiler
    const auto roll = [&luck](int below) { return static_cast<int>(luck() % static_cast<unsigned>(below)); };
    o.open();
    int played = 0;
    std::set<std::uint16_t> agreed;  // the empires he may play here
    std::int64_t date = LastPerson::date(*o.session);
    Millis since = o.now;
    // The programs of people who come: with the secret of a seat they had, or as somebody new.
    std::vector<app::SeatKey> gone;
    const auto alive = [&] {
        return std::ranges::count_if(o.guests, [](Opened::Guest& g) { return g.session->net_game != nullptr; });
    };
    const auto leaves = [&](Opened::Guest& guest) {
        gone.push_back(secret_of(guest.program));
        Opened::line_of(guest.program).leave();
        guest.program.screens.reset();
        guest.session->net_game.reset();
        guest.program.screens = std::make_unique<ui::ScreenStack>();
        guest.program.screens->push(std::make_unique<Menu>());
    };
    const auto comes = [&] {
        app::SeatKey secret{};
        if (!gone.empty() && roll(4) != 0) {
            const auto at = static_cast<std::ptrdiff_t>(roll(static_cast<int>(gone.size())));
            secret = gone[static_cast<std::size_t>(at)];
            gone.erase(gone.begin() + at);
        }
        o.joins(secret);
    };
    const auto press_one = [&] {  // any button that the room offers now
        const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top());
        const auto fields = room->mark_fields().places;
        REQUIRE_FALSE(fields.empty());
        const render::Rect at = fields[static_cast<std::size_t>(roll(static_cast<int>(fields.size())))];
        const bool takes = std::ranges::any_of(o.game().waiting_room().seats, [&](const auto& seat) {
            return room->place_of(Action::mine, seat.person.empire) == at;
        });
        if (takes && roll(20) != 0) {
            return;  // seldom: with all seats here nobody else would come
        }
        click_at(*o.host.screens, {at.x + at.w / 2, at.y + at.h / 2});
    };
    while (played < turns) {
        std::string story;
        for (const auto& [what, count] : done) {
            story += std::format("{} {}, ", count, what);
        }
        std::string now_there;
        if (o.session->net_game && o.game().host() != nullptr) {
            for (const auto& seat : o.game().waiting_room().seats) {
                now_there += std::format("{}:{} ", seat.person.empire, static_cast<int>(seat.who));
            }
        }
        INFO("turn " << played << ": " << story << "the host shows " << o.host.shown() << ", guests " << alive()
                     << ", seats " << now_there << ", known secrets " << gone.size());
        REQUIRE(o.now - since < 3'000'000);
        o.round();
        if (o.session->save && LastPerson::date(*o.session) != date) {
            ++played;
            date = LastPerson::date(*o.session);
            since = o.now;
        }
        // At most three programs of guests, and those that end by themselves (no seat) are let go.
        for (Opened::Guest& guest : o.guests) {
            if (!guest.session->net_game) {
                continue;
            }
            const std::string shown = guest.program.shown();
            if (roll(60) == 0) {
                if (shown == "galaxy-map" && !guest.program.screens->fading()) {
                    o.ends(guest.program);
                } else if (shown == "choice-box") {
                    // The game was closed, or he has no seat in it: then his secret is worth nothing.
                    const bool none = Opened::line_of(guest.program).ended() == net::Ended::no_seat;
                    leaves(guest);
                    if (none) {
                        gone.pop_back();
                        ++done["guests without a seat"];
                    }
                } else if (box_open(guest.program) || shown == "combat-report" || shown == "battle-attacked") {
                    guest.program.click();
                }
            } else if (roll(1500) == 0 && Opened::line_of(guest.program).here()) {
                leaves(guest);
                ++done["goodbyes"];
            }
        }
        if (alive() < 3 && roll(900) == 0) {
            comes();
            ++done["arrivals"];
        }
        if (o.host.screens->fading() || roll(80) != 0) {
            continue;
        }
        const std::string shown = o.host.shown();
        if (shown == "galaxy-map") {
            const std::uint16_t viewer = o.session->viewer;
            CHECK((viewer == 0 || agreed.contains(viewer)));
            CHECK_FALSE(o.session->far_people.contains(viewer));
            o.ends(o.host);
        } else if (shown == "next-player") {
            if (!o.host.screens->top()->mark_fields().places.empty()) {
                click_line(o.host);
            }
        } else if (shown == "net-room") {
            const auto before = o.game().waiting_room();
            press_one();
            for (std::size_t n = 0; n < before.seats.size(); ++n) {  // MINE: he plays that one from now on
                const auto now = o.game().waiting_room();
                if (now.seats.size() == before.seats.size() && now.seats[n].who == Who::mine) {
                    agreed.insert(now.seats[n].person.empire);
                }
            }
            ++done["room"];
        } else if (const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(o.host.screens->top())) {
            // The third answer of REMOVE would end the walk early: few people are left then.
            const auto many = static_cast<int>(box->options().size());
            const int option = many == 3 ? (roll(8) == 0 ? 1 : 0) : roll(many);
            const std::string title = box->words().title;
            const auto place = box->option_rect(static_cast<std::size_t>(option));
            REQUIRE(place.has_value());
            const bool closes = has(title, "Close the game");
            if (roll(8) < (closes ? 7 : 2)) {  // seldom closed: whoever plays on has more to do
                o.escapes();
                continue;
            }
            const auto stood_in = [&] {
                std::set<std::uint16_t> out;
                for (const auto& seat : o.game().waiting_room().seats) {
                    if (seat.who == Who::stand_in) {
                        out.insert(seat.person.empire);
                    }
                }
                return out;
            };
            click_at(*o.host.screens, {place->x + place->w / 2, place->y + place->h / 2});
            ++done[title];
            if (o.session->net_game && o.game().host() != nullptr) {
                agreed.merge(stood_in());
            }
            if (closes && o.host.shown() == "menu") {
                o.rounds(5);
                REQUIRE_FALSE(o.session->net_game);
                app::Options options;
                options.data_dir = content::to_utf8(o.session->files->dir());
                options.into_room = true;
                auto game = app::load_game(options, *o.session, o.saves / "left.omsave");
                INFO((game ? std::string{} : game.error()));
                REQUIRE(game.has_value());
                o.host.screens->request(std::move(*game).transition());
                date = LastPerson::date(*o.session);
                since = o.now;
                agreed.clear();
                for (const auto& seat : o.game().waiting_room().seats) {
                    if (seat.who == Who::mine) {
                        agreed.insert(seat.person.empire);
                    }
                }
                CHECK(agreed.contains(0));
            }
        } else if (shown == "hand-over" || shown == "turn-battles") {
            press_one_or_nothing(*o.host.screens, roll(1000));
            ++done["console"];
        } else {
            click_at(*o.host.screens, kSomewhere);
            if (o.host.shown() == "menu") {
                o.host.screens->request(ui::Transition::pop());
            }
        }
        // Whoever is on the line has the seat of the secret they brought, and no two have one.
        if (o.session->net_game && o.game().host() != nullptr) {
            std::set<int> seats;
            for (Opened::Guest& guest : o.guests) {
                if (guest.session->net_game && Opened::line_of(guest.program).here()) {
                    CHECK(seats.insert(int{*Opened::line_of(guest.program).empire()}).second);
                }
            }
        }
    }
}

}  // namespace

TEST_CASE("network clicks: the host walks through all buttons while guests come and go (#2766)",
          "[app][net][hotseat]") {
    std::map<std::string, int> done;
    for (std::uint32_t seed = 1; seed <= 4; ++seed) {
        buttons_walk(seed, 10, done);
    }
    std::string story;
    for (const auto& [what, count] : done) {
        story += std::format("{} {}, ", count, what);
    }
    INFO(story);
    for (const char* what :
         {"arrivals", "goodbyes", "room", "console", "Play for somebody", "Remove a player", "Close the game"}) {
        CAPTURE(what);
        CHECK(done[what] > 0);
    }
}

// The others play on without him: his program must not wait for ever without a word (#2493).
TEST_CASE("network last person: a guest whose empire has fallen is told so, once (#2493)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-fallen-told", 1);
    Program& guest = g.p.of(1);
    const auto box = [&] { return dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top()); };
    until(g.p, "the box", [&] { return box() != nullptr && !guest.screens->fading(); });
    CHECK(box()->words().title == "Your empire has fallen");
    REQUIRE(box()->options().size() == 2);
    for (int n = 0; n < 60; ++n) {
        g.p.round();  // he reads
    }
    const auto stay = box()->option_rect(0);
    REQUIRE(stay.has_value());
    click_at(*guest.screens, {stay->x + stay->w / 2, stay->y + stay->h / 2});
    for (int n = 0; n < 300; ++n) {
        g.p.round();
        CHECK(box() == nullptr);
    }
    REQUIRE(guest.shown() == "hand-over");
    REQUIRE(says(guest).rows.size() == 1);
    CHECK(says(guest).rows[0].name == g.host().save->players[0].leader);
    // The person at the host plays on, and the box does not come again after the next turn.
    g.host_plays();
    g.next_turn("the next turn");
    for (int n = 0; n < 300; ++n) {
        g.p.round();
        CHECK(guest.shown() == "hand-over");
    }
    // Another game in which his empire has fallen, too: he reads it there again.
    g.host_loads(g.saved("FALLEN"));
    until(g.p, "the box of the new game", [&] { return box() != nullptr && !guest.screens->fading(); });
    CHECK(box()->words().title == "Your empire has fallen");
}

TEST_CASE("network last person: a guest hears that another state of the game is open (#2493)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-other-state", 0);
    Program& guest = g.p.of(1);
    const bool on_map = GENERATE(false, true);  // the load comes while he plays
    CAPTURE(on_map);
    g.guest_sits_down();
    const fs::path file = g.saved("BEFORE");
    const auto then = LastPerson::date(g.host());
    g.guest_plays();
    g.next_turn("a turn");
    if (on_map) {
        g.guest_sits_down();
    }
    g.host_loads(file);
    REQUIRE(LastPerson::date(g.host()) == then);
    std::string told;
    int n = 0;
    until(g.p, "the word", [&] {
        const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(guest.screens->top());
        told = box != nullptr ? box->text() : told;
        if (!told.starts_with("Another state") && ++n % 60 == 0) {
            if (box_open(guest)) {
                click_at(*guest.screens, kSomewhere);  // the map of the turn that is gone closes by itself
            }
        }
        return told.starts_with("Another state");
    });
    CHECK(told == std::format("Another state of the game was opened at the other computer: stardate {}.{}.", then / 10,
                              then % 10));
    CHECK(LastPerson::date(*guest.session) == then);
    CHECK(LastPerson::date(g.host()) == then);
}

// ---- a reading of the whole of step 5, as the players live it (#2715 to #2725) ----

TEST_CASE("network last person: after an order without an answer he sits down anew by himself (#2718)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-order-lost", 0);
    Program& guest = g.p.of(1);
    g.guest_sits_down();
    g.reads(guest);
    const auto order = [&](std::uint8_t percent) {
        return app::issue_command(*guest.session, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
    };
    REQUIRE(order(10));
    g.p.connector->stop_listening();
    g.p.connector->weather().cut = 10'000;
    g.p.round();
    until(g.p, "the cut", [&] { return !g.p.joined(1).guest().here(); });
    CHECK_FALSE(order(20));
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK(guest.shown() == "galaxy-map");  // he can look at it without a line
    g.p.connector->weather().cut = 0;
    REQUIRE(g.p.connector->listen().has_value());
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    const std::string words = sits_down_anew(g);
    CHECK(has(words, "The connection was broken."));
    CHECK_FALSE(has(words, "Another state"));
    CHECK(order(30));
    g.guest_plays();
    g.next_turn("the turn");
}

TEST_CASE("network last person: after a minute he is asked, also when every try gets no answer (#2719)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-no-answer", 0);
    Program& guest = g.p.of(1);
    g.guest_sits_down();
    g.reads(guest);
    g.p.connector->weather().lost = 10'000;  // whoever calls is not refused, nothing comes back
    until(g.p, "the cut", [&] { return !g.p.joined(1).guest().here(); });
    const Millis begin = g.p.now;
    until(g.p, "the question", [&] { return guest.shown() == "choice-box" || g.p.now - begin > 200'000; });
    REQUIRE(guest.shown() == "choice-box");
    CHECK(g.p.now - begin >= app::JoinedGame::kTriesFor);
    CHECK(g.p.now - begin < app::JoinedGame::kTriesFor + app::NetPatience{}.join + 1000);
    // Another try, and the line is good again.
    g.p.connector->weather().lost = 0;
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top());
    REQUIRE(box != nullptr);
    REQUIRE(box->options().size() == 2);
    for (int n = 0; n < 60; ++n) {
        g.p.round();
    }
    const auto again = box->option_rect(0);
    REQUIRE(again.has_value());
    click_at(*guest.screens, {again->x + again->w / 2, again->y + again->h / 2});
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    CHECK(guest.shown() == "galaxy-map");
}

TEST_CASE("network last person: the console names nobody of a game that is not open any more (#2722)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-old-names", kNobodyFalls);
    Program& guest = g.p.of(1);
    g.host_plays();
    g.guest_plays();
    g.next_turn("a turn");  // the guest waits: person 0 comes first
    until(g.p, "the console", [&] { return guest.shown() == "hand-over" && !guest.screens->fading(); });
    g.p.round();
    REQUIRE(says(guest).rows.size() == 2);
    const auto now = g.host().save;
    auto other = std::make_shared<save::SaveFile>(*now);
    other->players[0].leader = "Newcomer";
    g.host().save = std::move(other);
    const fs::path file = g.saved("OTHER");
    g.host().save = now;
    g.host_loads(file);
    const auto here = g.p.joined(1).guest().turn()->game;
    until(g.p, "the word", [&] { return g.p.joined(1).guest().turn()->game != here; });
    for (int n = 0; n < 60; ++n) {
        g.p.round();
    }
    CHECK(says(guest).rows.empty());
    CHECK(has(says(guest).line, "next one"));
    // Once he has sat down in the new one he knows its people.
    g.host_plays();
    (void)sits_down_anew(g);
    g.guest_plays();
    g.next_turn("a turn of the new game");
    until(g.p, "the console again", [&] { return guest.shown() == "hand-over" && !guest.screens->fading(); });
    REQUIRE(says(guest).rows.size() == 2);
    CHECK(says(guest).rows[0].name == "Newcomer");
}

TEST_CASE("network last person: the question about an end stays until he has answered (#2723)", "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-end-stays", 0);
    Program& guest = g.p.of(1);
    g.guest_plays();
    g.next_turn("a turn");
    until(g.p, "his map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
    // A window of a question is open there until the word of the end arrives.
    const auto over = [&] { return g.p.joined(1).guest().turn()->over; };
    g.host().in_game = false;  // the main menu at the host
    until(g.p, "the word", [&] {
        guest.session->data_notice.clear();  // of the windows before
        if (!over()) {
            g.p.joined(1).shows(77, guest.session->save);
        }
        return over();
    });
    until(g.p, "the box", [&] { return guest.shown() == "choice-box"; });
    for (int n = 0; n < 300; ++n) {
        g.p.round();
        CHECK(guest.shown() == "choice-box");
    }
}

// ---- what the reading of these repairs found ----

TEST_CASE("network last person: his seat waits while a game without his person is open (#2716)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-seat-waits", kNobodyFalls);
    Program& guest = g.p.of(1);
    const fs::path his = g.saved("HIS");
    const auto now = g.host().save;
    auto other = std::make_shared<save::SaveFile>(*now);
    constexpr std::size_t kControl = 0x28;
    other->players[1].raw[kControl] = 0;  // the computer plays his empire
    g.host().save = std::move(other);
    const fs::path without = g.saved("WITHOUT");
    g.host().save = now;
    g.host_loads(without);
    until(g.p, "the box", [&] { return guest.shown() == "choice-box" && !guest.screens->fading(); });
    const Room without_guest = g.p.game().host()->waiting_room();
    REQUIRE(without_guest.seats.size() == 1);
    CHECK(without_guest.seats[0].person.empire == 0);
    CHECK(without_guest.computers == 2);
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top());
    REQUIRE(box != nullptr);
    CHECK(has(box->words().text, "no seat"));
    REQUIRE(box->options().size() == 2);  // another try, or the main menu
    const auto again = [&] {
        const auto place = box->option_rect(0);
        REQUIRE(place.has_value());
        click_at(*guest.screens, {place->x + place->w / 2, place->y + place->h / 2});
    };
    g.host_loads(his);
    for (int n = 0; n < 60; ++n) {
        g.p.round();
    }
    again();
    until(g.p, "the line", [&] { return g.p.joined(1).guest().here(); });
    const Room with_guest = g.p.game().host()->waiting_room();
    REQUIRE(with_guest.seats.size() == 2);
    CHECK(with_guest.seats[1].who == Who::here);
    CHECK(with_guest.computers == 1);
    g.host_plays();
    (void)sits_down_anew(g);
    g.guest_plays();
    g.next_turn("a turn of the right game");
}

TEST_CASE("network program: a game for several people that a guest loads asks who plays (#2725)",
          "[app][net][hotseat]") {
    LastPerson g("openmoo2-net-own-hotseat", kNobodyFalls);
    Program& guest = g.p.of(1);
    const fs::path file = g.saved("OWN");
    app::Options options;
    options.data_dir = content::to_utf8(guest.session->files->dir());
    auto game = app::load_game(options, *guest.session, file);
    INFO((game ? std::string{} : game.error()));
    REQUIRE(game.has_value());
    guest.screens->request(std::move(*game).transition());
    for (int n = 0; n < 200; ++n) {
        g.p.round();
    }
    CHECK_FALSE(guest.session->net_game);
    REQUIRE(guest.shown() == "choice-box");  // the others are missing: he is asked as everybody is (S204)
    answers_alone(*guest.screens);
    until(g.p, "the list", [&] { return guest.shown() == "next-player" && !guest.screens->fading(); });
    const auto* const list = dynamic_cast<const ui::NextPlayerScreen*>(guest.screens->top());
    REQUIRE(list != nullptr);
    CHECK(list->held_buttons().size() == 4);  // both may choose
    click_line(guest);
    until(g.p, "his map", [&] { return guest.shown() == "galaxy-map"; });
}

TEST_CASE("network clicks: whoever is back while a box lies over the list takes the light from it (#2725)",
          "[app][net][hotseat]") {
    // Person 0 sits elsewhere and is not there yet, so person 1 at the host is next.
    Programs p("openmoo2-net-clicks-back-first", {0}, {.least = 1, .most = 10}, true);
    p.connector->stop_listening();
    p.joined(0).guest().leave();
    until(p, "the list", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
    has_to_say(p.host, "The first word.");
    until(p, "the box", [&] { return p.host.shown() == "notice-box"; });
    // He comes and sits down before anybody has read the box.
    REQUIRE(p.connector->listen().has_value());
    Program& guest = p.of(0);
    until(p, "the guest's map", [&] { return guest.shown() == "galaxy-map" && !guest.screens->fading(); });
    click_at(*p.host.screens, kSomewhere);
    for (int n = 0; n < 60; ++n) {
        p.round();
    }
    CHECK(p.host.shown() == "hand-over");
    ends_turn(guest);
    until(p, "the list again", [&] { return p.host.shown() == "next-player" && !p.host.screens->fading(); });
    click_line(p.host);
    until(p, "his map", [&] { return p.host.shown() == "galaxy-map"; });
    CHECK(p.t.host->viewer == 1);
}

namespace {

// Two whole programs with people who only click what they see, while the line breaks for a moment or for minutes,
// somebody at the host plays for the one who is gone, and the host loads older games.
void programs_walk(std::uint32_t seed, int turns) {
    CAPTURE(seed);
    LastPerson g(std::format("openmoo2-net-programs-walk-{}", seed), kNobodyFalls);
    Program& guest = g.p.of(1);
    std::uint32_t luck = seed;
    const auto roll = [&luck](int below) {
        luck = luck * 1664525U + 1013904223U;
        return static_cast<int>((luck >> 8U) % static_cast<std::uint32_t>(below));
    };
    int played = 0, loads = 0, away = 0, stand_ins = 0, told_loads = 0;
    std::string words;  // of the boxes the guest has read
    const auto clicks = [&](Program& who) {
        ui::ScreenStack& screens = *who.screens;
        if (screens.fading()) {
            return;
        }
        if (who.shown() == "galaxy-map") {
            return click_at(screens, kTurnButton);
        }
        if (who.shown() == "next-player") {
            if (!screens.top()->mark_fields().places.empty()) {
                click_line(who);
            }
            return;
        }
        if (const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(screens.top())) {
            const auto place = box->option_rect(0);  // another try, or he stays
            REQUIRE(place.has_value());
            return click_at(screens, {place->x + place->w / 2, place->y + place->h / 2});
        }
        words = &who == &guest ? box_says(who) : std::string{};
        click_at(screens, kSomewhere);
    };
    std::vector<fs::path> files{g.saved("0")};
    auto date = LastPerson::date(g.host());
    Millis since = g.p.now, back_at = 0;
    bool loaded = false;
    int calm = 0;  // rounds in which he has his map and the host says that he plays
    while (played < turns) {
        INFO("turn " << played << ", " << loads << " loads, " << away << " times gone, " << stand_ins
                     << " times played for; the host shows " << g.p.host.shown() << ", the guest " << guest.shown());
        REQUIRE(g.p.now - since < 1'500'000);  // nobody is ever stuck
        g.p.round();
        if (LastPerson::date(g.host()) != date) {
            date = LastPerson::date(g.host());
            since = g.p.now;
            ++played;
            if (roll(4) == 0 && !g.host().turn) {
                files.push_back(g.saved(std::format("{}", files.size()).c_str()));
            }
        }
        if (roll(50) == 0) {
            clicks(g.p.host);
        }
        if (roll(50) == 0) {
            words.clear();
            clicks(guest);
            // Only a load is told as one, and nobody has asked him anything.
            if (has(words, "Another state")) {
                CHECK(std::exchange(loaded, false));
                ++told_loads;
            }
            CHECK_FALSE(has(words, "without your answer"));
        }
        if (back_at == 0 && roll(1200) == 0) {
            const int kind = roll(10);
            back_at = g.p.now + (kind < 5 ? roll(1500) : kind < 8 ? 3000 + roll(20'000) : 65'000 + roll(40'000));
            g.p.connector->stop_listening();
            g.p.connector->weather().cut = 10'000;
            ++away;
        } else if (back_at != 0 && g.p.now >= back_at) {
            back_at = 0;
            g.p.connector->weather().cut = 0;
            REQUIRE(g.p.connector->listen().has_value());
        }
        app::NetHost& host = *g.p.game().host();
        if (back_at != 0 && roll(700) == 0 && !host.guests().at(1).stand_in && host.play_here(1)) {
            ++stand_ins;
        }
        if (played > 2 && roll(4000) == 0 && !g.host().turn && !g.p.host.screens->fading()) {
            g.host_loads(files[static_cast<std::size_t>(roll(static_cast<int>(files.size())))]);
            date = LastPerson::date(g.host());
            since = g.p.now;
            loaded = true;
            ++loads;
        }
        // The map he has open for a while is that of the turn he plays.
        const bool his = app::human_at_computer(g.host()) == std::uint16_t{1} && g.host().far_people.contains(1) &&
                         guest.shown() == "galaxy-map" && !guest.screens->fading() && g.p.joined(1).guest().here();
        calm = his ? calm + 1 : 0;
        if (calm == 100) {
            CHECK(LastPerson::date(*guest.session) == LastPerson::date(g.host()));
        }
    }
    INFO(loads << " loads, " << told_loads << " told, " << away << " times gone, " << stand_ins << " times played for");
    CHECK(told_loads <= loads);
}

}  // namespace

TEST_CASE("network clicks: two programs walk through broken lines, loads and turns played for him (#2715)",
          "[app][net][hotseat]") {
    programs_walk(GENERATE(range(std::uint32_t{1}, std::uint32_t{4})), 25);
}

// By hand, as the many walks of net_walk_test.cpp.
TEST_CASE("network clicks: as many walks of two programs as somebody wants to wait for", "[.][net-walk]") {
    std::istringstream seeds(content::environment_variable("OPENMOO2_WALK_SEEDS"));
    std::uint32_t first = 0, last = 0;
    REQUIRE((seeds >> first >> last));
    for (std::uint32_t seed = first; seed < last; ++seed) {
        programs_walk(seed, 25);
        std::map<std::string, int> done;
        buttons_walk(seed, 12, done);
    }
}
