// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A network game in the running program (#2482): two programs with their stacks of screens and what the main loop does
// for them, a bad line between them, and beside them the same game at one computer. The maps open and the turns run by
// themselves; the game stays the same, byte for byte. One process, made-up data; only the test over the library's line
// opens ports, on 127.0.0.1.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../net/bad_line.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/library_line.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "two_tables.hpp"

using namespace two_tables;
using net::Millis;

namespace {

app::SeatSecret counted_secret() {
    static std::uint8_t number = 0;
    app::SeatSecret out{};
    out[0] = out[4] = ++number;
    out[15] = 7;
    return out;
}

// One program: its session, its screens, and a round of its main loop.
struct Program {
    app::Session* session = nullptr;
    std::unique_ptr<ui::ScreenStack> screens = std::make_unique<ui::ScreenStack>();
    void round() {
        screens->tick();
        session->net_game->frame();
    }
    [[nodiscard]] std::string shown() { return screens->empty() ? "" : std::string{screens->top()->name()}; }
    void click() {
        ui::InputEvent e;
        e.pos = {320, 300};
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            screens->handle(e);
        }
    }
};

// The programs of a game of two people, those of `elsewhere` at computers of their own.
class Programs {
public:
    Programs(const std::string& folder, const std::set<std::uint16_t>& elsewhere, bad_line::Weather weather)
        : Programs(folder, elsewhere, std::make_shared<bad_line::Connector>(now, weather, 11), nullptr) {}
    // Over the line of the library, with the clock of the computer. `calls`: what the guests call with.
    Programs(const std::string& folder, const std::set<std::uint16_t>& elsewhere,
             std::shared_ptr<net::Connector> listens, std::shared_ptr<net::Connector> calls)
        : real(calls != nullptr),
          line(std::move(listens)),
          guest_line(calls ? std::move(calls) : line),
          connector(std::dynamic_pointer_cast<bad_line::Connector>(line)),
          t(data_with_stories(folder), 2, elsewhere, {},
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
            auto game = std::make_shared<app::HostedGame>(*tables.host, line, clock, counted_secret);
            const auto opened = game->open({});
            REQUIRE(opened.has_value());
            place = *opened;
            tables.host->net_game = game;
            host.session = tables.host.get();
        }
        auto& hosted = dynamic_cast<app::HostedGame&>(*tables.host->net_game);
        hosted.host()->give_away(static_cast<sim::PlayerId>(e));
        // While he waits for an answer the other computer goes on.
        session.net_game = std::make_shared<app::JoinedGame>(
            session, guest_line, place,
            [this] {
                pass(5);
                host.round();
            },
            clock);
        Program& guest = guests[e];
        guest.session = &session;
        guest.screens->push(app::others_play_screen(session, "one door"));
        for (int n = 0; n < 2000 && !session.door; ++n) {
            pass(16);
            tables.host->net_game->frame();
            session.net_game->frame();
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
    INFO("waited for: " << what << ", the host shows " << p.host.shown() << ", notice: " << p.t.host->data_notice);
    REQUIRE(there());
}

// Turns of the whole game. Whose turn it is sees his map without doing anything; at the host's computer somebody has to
// come first. `few`: only orders that lead to no battle.
void play(Programs& p, int turns, bool few) {
    for (int turn = 0; turn < turns && !p.t.over(); ++turn) {
        INFO("turn " << turn);
        const auto before = save::full_stardate(*p.t.host->save);
        for (const save::Seat& seat : save::living_seats(*p.t.one->save)) {
            Program& computer = p.of(seat.empire);
            INFO("empire " << seat.empire);
            int n = 0;
            until(p, "his map", [&] {
                if (computer.shown() == "hand-over" && !p.guests.contains(seat.empire) && ++n % 60 == 0) {
                    computer.click();
                }
                return computer.shown() == "galaxy-map" && !computer.screens->fading();
            });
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
        sim::TurnHooks hooks;  // a guest says "nothing" to a question until his windows are built (piece 3)
        hooks.tactical_play = [](sim::TurnState&, sim::TacticalSetup&) { return std::optional<int>{}; };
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
    Programs p(bad ? "openmoo2-net-library-bad" : "openmoo2-net-library", {0, 1}, listens,
               std::make_shared<net::LibraryConnector>());
    play(p, bad ? 3 : 5, false);
    CHECK(p.joined(0).guest().here());
    CHECK(p.joined(1).guest().here());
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
    CHECK(app::random_secret() != app::random_secret());
    CHECK(app::random_secret() != app::SeatSecret{});
    Millis now = 0;
    const auto connector = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    auto session = program(test::make_galaxy_data("openmoo2-net-program-classic"), game_of(2));
    session->program_mode = save::SidecarMode::classic;
    app::HostedGame classic(*session, connector, [&now] { return now; });
    CHECK_FALSE(classic.open({1}).has_value());
    CHECK_FALSE(session->guests);
    CHECK(session->far_people.empty());
    CHECK(connector->connect("the next room") == nullptr);  // nothing listens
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
    CHECK(app::write_auto_save(*copy).empty());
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

TEST_CASE("network program: a seat that is played here now is called here (#2482)", "[app][net]") {
    Programs p("openmoo2-net-program-here", {1}, {.least = 1, .most = 10});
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
    } else {
        app::leave_computer(host);
        until(p, "his map", [&] { return p.of(1).shown() == "galaxy-map"; });  // now the seat is his
        p.joined(1).guest().leave();
        p.connector->stop_listening();
        app::leave_computer(host);
        for (int n = 0; n < 5; ++n) {
            p.round();
        }
        REQUIRE(p.game().host()->play_here(1));
    }
    until(p, "the call", [&] { return p.host.shown() == "hand-over" && !called(p.host).empty(); });
    for (int n = 0; n < 200 && p.host.shown() != "galaxy-map"; ++n) {
        p.round();
        if (n % 60 == 59) {
            p.host.click();
        }
    }
    CHECK(p.host.shown() == "galaxy-map");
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

// The game of game_of() in which nobody has met anybody: an empire that wants something is a window whose texts the
// made-up data do not have, and no turn ends before it is answered.
save::SaveFile quiet_game() {
    save::SaveFile game = game_of(2);
    for (std::size_t p = 0; p < game.player_count; ++p) {
        for (std::size_t other = 0; other < game.player_count; ++other) {
            game.players[p].raw[kContact + other] = 0;
            game.players[p].raw[kTreaty + other] = 0;
        }
    }
    return game;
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
    const auto session = program(folder / "data", quiet_game());
    for (std::uint16_t empire = 0; empire < 2; ++empire) {
        works_long_on_a_field(*session, empire);
    }
    const std::string error = app::write_quick_save(*session, folder / "START.omsave");
    INFO(error);
    REQUIRE(error.empty());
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
