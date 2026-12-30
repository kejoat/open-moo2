// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Two programs on one computer play a whole game over the network library (#2457). run_two.sh starts this program
// twice:
// "[host]" has the game and one person, "[guest]" is the other person at "another computer". Before that the host plays
// the same game alone, without a line; after every seat and every turn the two have to be the same, byte for byte.
// Made-up data. What the line is like and how long the game lasts stands in the environment (TRIAL_...).
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../app/two_tables.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/net/library_line.hpp"
#include "openmoo2/net/word_door.hpp"

using namespace two_tables;
using net::Ended;
using net::Millis;

namespace {

constexpr std::uint16_t kHere = 0, kFar = 1;  // the empires of the two people

double setting(const char* name, double otherwise) {
    const char* said = std::getenv(name);
    return said != nullptr && *said != '\0' ? std::atof(said) : otherwise;
}
net::LineWeather weather() {
    return {.lost = static_cast<float>(setting("TRIAL_LOST", 0)),
            .twice = static_cast<float>(setting("TRIAL_TWICE", 0)),
            .mixed = static_cast<float>(setting("TRIAL_MIXED", 0)),
            .delay = static_cast<int>(setting("TRIAL_DELAY", 0)),
            .jitter = static_cast<float>(setting("TRIAL_JITTER", 0))};
}
std::uint16_t port() {
    return static_cast<std::uint16_t>(setting("TRIAL_PORT", 41630));
}
// At most; the game is over before that when one of the two loses his empire.
int most_turns() {
    return static_cast<int>(setting("TRIAL_TURNS", 12));
}
// The time from the connection to the seat (NetPatience::join).
app::NetPatience patience_of_both() {
    app::NetPatience out;
    out.join = static_cast<Millis>(setting("TRIAL_JOIN", static_cast<double>(out.join)));
    return out;
}
int cut_after() {
    return static_cast<int>(setting("TRIAL_CUT", 0));
}

Millis now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
// The host reads out the word of the seat, the guest hears it: here through a file (TRIAL_WORD).
fs::path word_file() {
    const char* said = std::getenv("TRIAL_WORD");
    REQUIRE(said != nullptr);
    return said;
}
net::LibraryWay way(std::uint16_t listens) {
    return {.port = listens, .cut_after = cut_after(), .first_packets = static_cast<int>(net::kLargestProof)};
}
Millis tick() {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return now();
}
std::uint32_t roll_of(int turn, std::uint16_t empire) {
    return static_cast<std::uint32_t>(turn * 5 + empire * 3);
}

// What TwoTables::play_seat does, at one table: he reads what the turn brought, then gives his orders.
void play(app::Session& session, std::uint16_t me, std::uint32_t roll) {
    for (int n = 0; n < 60; ++n) {
        const auto reading = next_reading(session, me, roll + static_cast<std::uint32_t>(n));
        if (!reading) {
            break;
        }
        if (app::issue_command(session, *reading).ok()) {
            continue;
        }
        sim::Command no = *reading;
        if (auto* settle = std::get_if<sim::ColoniseShip>(&no.order)) {
            settle->accept = false;
        } else if (auto* reply = std::get_if<sim::AnswerEmpire>(&no.order)) {
            reply->accept = false;
        }
        if (no == *reading || !app::issue_command(session, no).ok()) {
            FAIL_CHECK("not to be read: " << sim::to_text(*reading));
            break;
        }
    }
    for (const sim::Command& order : orders_from(session, me, roll)) {
        (void)app::issue_command(session, order);
    }
    for (const sim::Command& order : same_lists(session, me)) {
        (void)app::issue_command(session, order);
    }
}

using Marks = std::vector<std::string>;  // the SHA-256 of the game after every seat and every turn
void mark(Marks& marks, const app::Session& session) {
    marks.push_back(sha256_hex(std::span<const std::uint8_t>{bytes_of(*session.save)}));
}

// The game without a line: the far person sits in the same program and is called directly.
Marks without_a_line() {
    Marks marks;
    TwoTables t(data_with_stories("openmoo2-trial-alone"), 2, {kFar});
    t.every_order = false;
    for (int n = 0; n < most_turns() && !t.over(); ++n) {
        if (n % 2 == 1) {
            news_to_come(t, n / 2);
        }
        for (const save::Seat& seat : save::living_seats(*t.one->save)) {
            t.sit(seat.empire);
            t.play_seat(seat.empire, roll_of(n, seat.empire));
            t.end_seat(seat.empire);
            mark(marks, *t.host);
        }
        t.end_turn();
        mark(marks, *t.host);
    }
    return marks;
}

}  // namespace

TEST_CASE("the host", "[host]") {
    const Marks expected = without_a_line();
    REQUIRE(expected.size() % 3 == 0);
    const int turns = static_cast<int>(expected.size() / 3);
    REQUIRE(turns > 0);

    const net::LineLibrary library(weather());
    net::LibraryConnector below(way(port()));
    net::WordHost door(below, now, net::address_of, net::take_large);
    REQUIRE(door.listen().has_value());
    {
        const fs::path beside = word_file().string() + ".new";
        std::ofstream(beside) << door.offer(kFar);
        fs::rename(beside, word_file());
    }
    TwoTables t(data_with_stories("openmoo2-trial-host"), 2, {});
    std::random_device luck;
    std::optional<app::TurnWord> stands;
    int lines = 0;
    bool was_here = false;
    std::unique_ptr<app::NetHost> host;
    const auto step = [&] {
        const Millis time = tick();
        while (auto line = door.accept()) {
            ++lines;
            REQUIRE(net::WordHost::seat_of(*line) == kFar);
            host->arrived(std::move(line), time);
        }
        host->pump(time);
        const auto guests = host->guests();
        const auto he = guests.find(static_cast<sim::PlayerId>(kFar));
        const bool here = he != guests.end() && he->second.here;
        if (here && !was_here && stands) {
            host->tell(*stands, time);  // he was away and does not know where the game stands
        }
        was_here = here;
        return time;
    };
    const auto secret = [&luck] {
        app::SeatSecret out{};
        for (auto& b : out) {
            b = static_cast<std::uint8_t>(luck());
        }
        return out;
    };
    host = std::make_unique<app::NetHost>(t.table, app::make_game_list(*t.host, {}, true), step, secret,
                                          patience_of_both());
    host->give_away(static_cast<sim::PlayerId>(kFar));
    const auto tell = [&](bool running, std::vector<std::uint8_t> missing) {
        stands = app::TurnWord{.stardate = static_cast<std::uint32_t>(state_of(*t.host->save).stardate),
                               .running = running,
                               .missing = std::move(missing)};
        host->tell(*stands, now());
    };
    const auto far_done = [&] {
        for (const save::Seat& seat : save::living_seats(*t.host->save)) {
            if (seat.empire == kFar) {
                return seat.done;
            }
        }
        return true;
    };

    const Millis start = now();
    Marks marks;
    const auto same = [&](int turn, const char* when) {
        mark(marks, *t.host);
        INFO("turn " << turn << ", " << when);
        REQUIRE(marks.back() == expected[marks.size() - 1]);
    };
    for (int n = 0; n < turns; ++n) {
        if (n % 2 == 1) {
            t.one->save = t.host->save;
            news_to_come(t, n / 2);
        }
        REQUIRE(app::take_seat(*t.host, kHere, "one door").has_value());
        play(*t.host, kHere, roll_of(n, kHere));
        (void)app::finish_seat(*t.host);
        app::leave_computer(*t.host);
        same(n, "after the person here");
        tell(false, {static_cast<std::uint8_t>(kFar)});
        const Millis patience = now() + 600'000;
        while (!far_done()) {
            (void)step();
            INFO("turn " << n << ", " << lines << " lines, " << host->refused().size() << " refused");
            REQUIRE(now() < patience);
        }
        same(n, "after the person at the other computer");
        tell(true, {});
        sim::TurnHooks hooks;
        hooks.battle_target = [](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            return first_enemy(st.ships, st.num_ships, ts.num_players, star, human);
        };
        const std::string error = app::end_turn(*t.host, t.table.hooks(hooks));
        INFO(error);
        REQUIRE(error.empty());
        t.host->pending_effects.clear();
        t.host->data_notice.clear();
        same(n, "after the turn");
    }
    tell(false, {});
    for (const Millis end = now() + 5000 + 4 * static_cast<Millis>(weather().delay); now() < end;) {
        (void)step();
    }
    host->close();
    // The goodbye is on its way; the end of the library waits for it.
    CHECK(marks == expected);
    CHECK(lines >= 1);
    CHECK_FALSE(door.word(kFar));  // used once
    if (cut_after() > 0) {
        CHECK(lines > 2);
    }
    for (const auto& refused : host->refused()) {
        CHECK(refused.why != Ended::broken_message);
        CHECK(refused.why != Ended::other_parts);
    }
    WARN("host: " << turns << " turns, " << marks.size() << " times the same bytes, " << lines << " lines, "
                  << host->refused().size() << " without a seat, " << (now() - start) / 1000 << " s, the last "
                  << marks.back().substr(0, 16));
}

TEST_CASE("the guest", "[guest]") {
    const net::LineLibrary library(weather());
    net::LibraryConnector below(way(0));
    net::WordGuest door(below, now, net::take_large);
    for (const Millis end = now() + 240'000; !fs::exists(word_file());) {  // the host plays his game alone first
        REQUIRE(now() < end);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::string word;
    std::ifstream(word_file()) >> word;
    REQUIRE(door.use(word));
    auto session = program(data_with_stories("openmoo2-trial-guest"), std::nullopt);
    const std::string place = "127.0.0.1:" + std::to_string(port());
    int lines = 0;
    const auto connect = [&] {
        ++lines;
        return door.connect(place);
    };
    app::NetGuest guest(
        connect, app::make_game_list(*session, {}, false), [] { return tick(); }, {}, patience_of_both());
    int typed = 0;
    for (const Millis end = now() + 240'000; !guest.join() && now() < end;) {
        INFO(net::to_string(guest.ended()));
        REQUIRE_FALSE(guest.final());
        if (door.why() == net::WordEnd::wrong_word) {  // on a very bad line the proof can come too late: typed again
            REQUIRE(++typed < 4);
            REQUIRE(door.use(word));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    REQUIRE(guest.here());
    REQUIRE(guest.empire() == static_cast<sim::PlayerId>(kFar));
    session->door = std::make_shared<app::LibraryPort>(guest.line(), static_cast<sim::PlayerId>(kFar));

    int played = 0;
    int questions = 0;
    std::uint32_t last = 0;
    std::uint32_t answered = 0;
    Millis heard = now();
    bool goodbye = false;
    while (true) {
        guest.pump(tick());
        net::LineLibrary::look_after();
        if (const app::NetQuestion* q = guest.question(); q != nullptr && q->number != answered) {
            const app::BattleQuestion& asked = *q->asked.question;
            const auto copy = app::copy_from_bytes(q->asked.copy);
            REQUIRE(copy.has_value());
            std::pair<int, int> says{-1, -1};
            if (asked.kind == app::BattleQuestion::Kind::target) {
                const sim::TurnState seen = state_of(copy->game);
                says = first_enemy(seen.ships, seen.num_ships, seen.num_players, asked.star, kFar);
            }
            answered = q->number;
            ++questions;
            CHECK(guest.reply(answered, says));
        }
        if (played > 0 && guest.ended() == Ended::left) {
            goodbye = true;
            break;
        }
        if (!guest.here()) {
            INFO(net::to_string(guest.ended()) << " after " << played << " turns");
            REQUIRE_FALSE(guest.final());
            if (played > 0 && now() - heard > 60'000 && (weather().lost > 10 || weather().delay > 500)) {
                break;  // on a very bad line the goodbye may be lost: the host waits three seconds for it
            }
            REQUIRE(now() - heard < 120'000);
            (void)guest.join();
            continue;
        }
        const auto& turn = guest.turn();
        if (turn && !turn->running && turn->stardate != last && turn->missing.size() == 1 && turn->missing[0] == kFar) {
            last = turn->stardate;
            INFO("turn " << played);
            const std::string error = app::sit_down_far(*session);
            INFO(error);
            REQUIRE(error.empty());
            play(*session, kFar, roll_of(played, kFar));
            (void)app::finish_seat(*session);
            ++played;
            heard = now();
        }
        REQUIRE(now() - heard < 900'000);
    }
    WARN("guest: " << played << " turns played, " << questions << " questions answered, " << lines << " lines, goodbye "
                   << (goodbye ? "heard" : "lost"));
}
