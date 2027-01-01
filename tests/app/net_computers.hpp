// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The computers of a network game inside one test program (#1971, #2455): the host's end, those of the guests, the bad
// line between them and one clock for all. No network, made-up data.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../net/bad_line.hpp"
#include "openmoo2/app/net_play.hpp"
#include "two_tables.hpp"

namespace net_computers {

using namespace two_tables;
using net::Ended;
using net::Millis;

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
    void open(TwoTables& t, app::NetPatience patience = {}) { open(t.table, *t.host, patience); }
    // `options`: the switches the host names instead of those of his game.
    void open(app::HostTable& table, const app::Session& session, app::NetPatience patience = {},
              std::vector<std::string> options = {}) {
        list = app::make_game_list(session, {}, true);
        if (!options.empty()) {
            list.options = std::move(options);
        }
        host = std::make_shared<app::NetHost>(
            table, list,
            [this] {
                step();
                return now;
            },
            [this] { return now; }, luck(), patience);
        // Every line from another place: what one address may do is tried in word_door_test.cpp and net_code_test.cpp.
        host->listen([this] { return connector.accept(); },
                     {.address = [this](const net::Connection&) { return net::Origin{std::to_string(++lines)}; }});
    }
    // A new program of empire `e`, which may bring the secret of the one before.
    void join(TwoTables& t, std::uint16_t e, app::Session& session, const app::AskPerson& ask) {
        if (!host) {
            open(t);
        }
        const auto before = guests.find(e);
        const app::SeatKey secret = before != guests.end() ? before->second->secret() : app::SeatKey{};
        if (before == guests.end()) {
            host->give_away(static_cast<sim::PlayerId>(e));
        }
        app::GameList own = app::make_game_list(session, {}, false);
        guests[e] = make_guest(e, std::move(own), ask, secret);
        for (int n = 0; n < 20 && !guests[e]->join(); ++n) {
            if (guests[e]->ended() == Ended::wrong_code) {  // the line broke at the proof: he types it again
                guests[e]->begin_anew(key_for(e));
            }
        }
        INFO(net::to_string(guests[e]->ended()));
        REQUIRE(guests[e]->here());
        REQUIRE(guests[e]->empire() == static_cast<sim::PlayerId>(e));
        session.door = std::make_shared<app::Door>(guests[e]->line(), static_cast<sim::PlayerId>(e));
        t.until_his_turn = [this](std::uint16_t person) {
            for (int n = 0; n < 20'000 && !guests.at(person)->may_sit(); ++n) {
                step();
            }
        };
    }
    // Where the numbers of a host begin: other ones each time.
    app::Luck luck() {
        app::Luck out{};
        out[0] = out[4] = ++hosts;
        return out;
    }
    // The code of this seat, as its person types it; a wrong one when the seat has none.
    [[nodiscard]] app::SeatKey key_for(std::uint16_t e) const {
        const auto code = host ? host->code(static_cast<sim::PlayerId>(e)) : std::nullopt;
        return *net::known_from_word(code.value_or("ABCDEFGH"));
    }
    // The line of a program of somebody's own, which proves this key and then says what it likes.
    [[nodiscard]] std::unique_ptr<net::Connection> dial(const app::SeatKey& key) {
        net::WordGuest word(connector, [this] { return now; });
        const auto letters = key.data();
        REQUIRE((word.use(key) ||
                 word.use(std::string_view{reinterpret_cast<const char*>(letters.data()), letters.size()})));
        auto line = word.connect(place);
        REQUIRE(line);
        return line;
    }
    // `secret`: of his seat; without one he types the code of seat `e`.
    std::unique_ptr<app::NetGuest> make_guest(std::uint16_t e, app::GameList own, Thinks ask = {},
                                              app::SeatKey secret = {}) {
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
            secret != app::SeatKey{} ? secret : key_for(e));
    }
    // Ten milliseconds in which everybody looks after his line, but who waits himself.
    void step() {
        now += 10;
        if (each_step) {
            each_step();
        }
        host->pump(now);
        guests_look();
    }
    // The same, but for the host's program.
    void step_of_guests() {
        now += 10;
        guests_look();
    }
    void guests_look() {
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
    std::shared_ptr<app::NetHost> host{};
    std::map<std::uint16_t, std::unique_ptr<app::NetGuest>> guests{};
    std::map<std::uint16_t, Thinks> asks{};
    std::set<std::uint16_t> busy{};
    std::function<void()> each_step{};  // what else happens meanwhile
    bool comes_back = true;
    int connections = 0;
    std::uint8_t hosts = 0;
    int lines = 0;
};

// The first person is through, so that the second may sit down.
inline void first_is_done_at(app::Session& host) {
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
}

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

}  // namespace net_computers
