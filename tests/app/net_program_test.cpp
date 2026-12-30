// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A network game in the running program (#2482): two programs with their stacks of screens and what the main loop does
// for them, a bad line between them, and beside them the same game at one computer. The maps open and the turns run by
// themselves; the game stays the same, byte for byte. One process, no network, made-up data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../net/bad_line.hpp"
#include "openmoo2/app/net_game.hpp"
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
        : connector(std::make_shared<bad_line::Connector>(now, weather, 11)),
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
        now += 16;
        host.round();
        for (auto& [e, guest] : guests) {
            guest.round();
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
    std::shared_ptr<bad_line::Connector> connector;
    Program host{};
    std::map<std::uint16_t, Program> guests{};
    TwoTables t;

private:
    void begin(TwoTables& tables, std::uint16_t e, app::Session& session) {
        const app::NetClock clock = [this] { return now; };
        if (!tables.host->net_game) {
            auto game = std::make_shared<app::HostedGame>(*tables.host, connector, clock, counted_secret);
            const auto place = game->open({});
            REQUIRE(place.has_value());
            tables.host->net_game = game;
            host.session = tables.host.get();
        }
        auto& hosted = dynamic_cast<app::HostedGame&>(*tables.host->net_game);
        hosted.host()->give_away(static_cast<sim::PlayerId>(e));
        // While he waits for an answer the other computer goes on.
        session.net_game = std::make_shared<app::JoinedGame>(
            session, connector, "the next room",
            [this] {
                now += 5;
                host.round();
            },
            clock);
        Program& guest = guests[e];
        guest.session = &session;
        guest.screens->push(app::others_play_screen(session, "one door"));
        for (int n = 0; n < 2000 && !session.door; ++n) {
            now += 16;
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
