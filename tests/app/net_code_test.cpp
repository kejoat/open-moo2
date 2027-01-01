// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The codes of the seats of a network game between whole programs (#2595, docs/design/network-step-5.md): each opens
// one seat, once; nothing of the game goes over a line before both sides have proved the same; and what a stranger or a
// guest may do costs the others nothing. The proof itself is tried in tests/net/word_door_test.cpp. Made-up data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/net_luck.hpp"
#include "../../src/app/src/net_windows.hpp"
#include "../log_to_file.hpp"
#include "../test_tmp.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/net/word_door.hpp"
#include "openmoo2/sim/rng.hpp"
#include "seat_keys.hpp"

using namespace net_programs;

namespace {

app::SeatKey typed(const std::string& code) {
    return *net::known_from_word(code);
}
std::string code_of(Opened& o, std::size_t seat) {
    return o.game().waiting_room().seats.at(seat).code.value();
}
// Meant for the same seat, and wrong.
std::string nearly(std::string code) {
    code.back() = code.back() == 'A' ? 'B' : 'A';
    return code;
}
std::string sentence(Program& guest) {
    return app::why_not_connected(*guest.session, Opened::line_of(guest));
}
// His program goes, so that the next one can be counted.
void ends(Opened& o, Program& guest) {
    Opened::ends_program(guest);
    o.rounds(5);
}
net::Ended tries(Opened& o, const std::string& code) {
    Program& guest = o.joins(typed(code));
    const net::Ended why = Opened::line_of(guest).ended();
    ends(o, guest);
    return why;
}

}  // namespace

TEST_CASE("network codes: every free seat has a code of its own, and it leads to exactly that seat (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-seats", 4);
    o.open();
    std::set<std::string> codes;
    std::set<char> first;
    for (std::size_t seat = 1; seat < 4; ++seat) {
        const std::string code = code_of(o, seat);
        CHECK(code.size() == net::kWordLetters);
        CHECK(code.find_first_of("IO") == std::string::npos);  // they look like figures
        codes.insert(code);
        first.insert(code.front());
    }
    CHECK(codes.size() == 3);
    CHECK(first.size() == 3);
    CHECK_FALSE(o.game().waiting_room().seats.at(0).code.has_value());  // played here
    const std::string before = code_of(o, 1);
    o.rounds(2000);
    CHECK(code_of(o, 1) == before);  // it never changes by itself

    // The code of the last seat leads there, not to the first free one.
    const std::string last = code_of(o, 3);
    Program& guest = o.joins(typed(last));
    REQUIRE(Opened::line_of(guest).here());
    CHECK(Opened::line_of(guest).empire() == sim::PlayerId{3});
    CHECK(o.who(1) == Who::free);
    CHECK(o.who(3) == Who::here);
    CHECK_FALSE(o.game().waiting_room().seats.at(3).code.has_value());
    CHECK(code_of(o, 1) == before);
    // It works once: whoever has heard it, too, comes too late.
    CHECK(tries(o, last) == net::Ended::wrong_code);
    CHECK(Opened::line_of(guest).here());
    CHECK(o.game().host()->secrets().size() == 1);
}

TEST_CASE("network codes: a wrong code opens nothing, is counted, and the right one works afterwards (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-wrong", 2);
    o.open();
    const std::string code = code_of(o, 1);
    std::string said;  // what the host sends, whole
    o.line->listener() = [&said](int side, std::span<const std::uint8_t> packet) {
        if (side == 0) {
            said.append(packet.begin(), packet.end());
        }
    };
    Program& guest = o.joins(typed(nearly(code)));
    CHECK(Opened::line_of(guest).ended() == net::Ended::wrong_code);
    CHECK(Opened::line_of(guest).final());  // no program tries again by itself
    CHECK(sentence(guest) == "The code is not right, or the line broke. Please type it again.");
    CHECK_FALSE(Opened::line_of(guest).host().has_value());
    CHECK_FALSE(Opened::line_of(guest).turn().has_value());
    CHECK(Opened::line_of(guest).secret() == app::SeatKey{});
    CHECK(o.game().waiting_room().seats.at(1).wrong_codes == 1);
    CHECK(code_of(o, 1) == code);
    o.rounds(1000);
    CHECK(o.game().waiting_room().seats.at(1).wrong_codes == 1);
    // The steps of the proof and nothing else: no name, no version, no date, and not the code.
    CHECK(said.size() < 300);
    CHECK(said.find(code) == std::string::npos);
    CHECK(said.find(o.session->save->players[0].leader) == std::string::npos);
    CHECK(said.find(app::own_hello(app::list_of_program(*o.session, true)).version) == std::string::npos);
    // The right one: he is in. (That he corrects it on the page is tried in net_join_test.cpp.)
    ends(o, guest);
    Program& in = o.joins(typed(code));
    CHECK(Opened::line_of(in).here());
    CHECK(o.who(1) == Who::here);
    CHECK(o.game().waiting_room().seats.at(1).wrong_codes == 0);
    CHECK(said.find(code) == std::string::npos);
    CHECK(said.find(test::raw_of(Opened::line_of(in).secret())) == std::string::npos);
    o.line->listener() = {};
    // And a game is played.
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return in.shown() == "galaxy-map"; });
    const auto date = save::full_stardate(*o.session->save);
    o.ends(in);
    o.until("the turn", [&] { return save::full_stardate(*o.session->save) != date; });
}

TEST_CASE("network codes: after five wrong ones from one address no code is heard from there for ten minutes (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-five", 4);
    o.open();
    o.from = "one home";
    Program& sits = o.joins(typed(code_of(o, 1)));
    REQUIRE(o.who(1) == Who::here);
    const std::string two = code_of(o, 2);
    for (int n = 0; n < net::WordHost::kWrongOfAddress; ++n) {
        CHECK(tries(o, nearly(two)) == net::Ended::wrong_code);
    }
    Program& late = o.joins(typed(two));  // the right one is not heard either
    CHECK(Opened::line_of(late).ended() == net::Ended::locked_out);
    CHECK(sentence(late) == "Too many tries. Please wait ten minutes.");
    CHECK(o.game().waiting_room().seats.at(2).wrong_codes == net::WordHost::kWrongOfAddress);
    ends(o, late);
    // Whoever sits there plays on, and comes back from the same address: his secret is no guess.
    CHECK(Opened::line_of(sits).here());
    const app::SeatKey secret = Opened::line_of(sits).secret();
    ends(o, sits);
    REQUIRE(o.who(1) == Who::gone);
    CHECK(Opened::line_of(o.joins(secret)).here());
    CHECK(o.who(1) == Who::here);
    // Nobody elsewhere is kept out.
    o.from = "another home";
    CHECK(Opened::line_of(o.joins(typed(code_of(o, 3)))).here());
    // After ten minutes he is heard again.
    o.from = "one home";
    o.now += net::WordHost::kWrongTime;
    o.rounds(5);
    CHECK(Opened::line_of(o.joins(typed(two))).here());
    CHECK(o.who(2) == Who::here);
}

TEST_CASE("network codes: after 2000 wrong ones in all the seat takes nobody until it is offered again (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-closed", 3);
    o.open();
    Program& sits = o.joins(typed(code_of(o, 1)));
    REQUIRE(o.who(1) == Who::here);
    const std::string code = code_of(o, 2);
    const auto view = [&o] { return dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top())->view(); };
    // Each from another address, many at once.
    net::WordGuest none(*o.line, [&o] { return o.now; });
    int wrong = 0;
    const auto guesses = [&](int most) {
        while (wrong < most) {
            std::vector<std::unique_ptr<net::WordGuest>> people;
            std::vector<std::unique_ptr<net::Connection>> lines;
            for (int n = 0; n < 50 && wrong + n < most; ++n) {
                people.push_back(std::make_unique<net::WordGuest>(*o.line, [&o] { return o.now; }));
                REQUIRE(people.back()->use(nearly(code)));
                lines.push_back(people.back()->connect("the next room"));
            }
            for (int n = 0; n < 12; ++n) {
                o.round();
                for (const auto& line : lines) {
                    (void)line->receive();
                }
            }
            for (const auto& person : people) {
                REQUIRE(person->why() == net::WordEnd::wrong_word);
            }
            wrong += static_cast<int>(people.size());
            REQUIRE(o.game().waiting_room().seats.at(2).wrong_codes == wrong);
        }
    };
    guesses(net::WordHost::kWarnFrom - 1);
    CHECK(view().battles.find("Each code is for one seat") == 0);
    guesses(net::WordHost::kWarnFrom);
    CHECK(view().battles.find("Somebody is guessing codes") == 0);
    CHECK(view().seats.at(2).more == "20 wrong codes");
    CHECK(view().seats.at(2).state == code.substr(0, 4) + " " + code.substr(4));  // it is still good
    guesses(net::WordHost::kWrongOfWord);
    o.round();
    CHECK(o.who(2) == Who::free);
    CHECK(o.game().waiting_room().seats.at(2).closed);
    CHECK_FALSE(o.game().waiting_room().seats.at(2).code.has_value());
    CHECK(view().seats.at(2).state == "closed");
    CHECK(view().battles.find("Too many wrong codes") == 0);
    const auto buttons = view().seats.at(2).buttons;
    CHECK(std::ranges::any_of(buttons, [](const auto& b) { return b.word == "Offer again" && b.enabled; }));
    CHECK(tries(o, code) == net::Ended::wrong_code);  // the right one opens it no more
    CHECK(Opened::line_of(sits).here());              // whoever sits there plays on
    // OFFER AGAIN: another code, and it works.
    o.press(Action::new_code, 2);
    o.round();
    REQUIRE(o.game().waiting_room().seats.at(2).code.has_value());
    CHECK(code_of(o, 2) != code);
    CHECK_FALSE(o.game().waiting_room().seats.at(2).closed);
    CHECK(o.game().waiting_room().seats.at(2).wrong_codes == 0);
    CHECK(Opened::line_of(o.joins(typed(code_of(o, 2)))).here());
}

TEST_CASE("network codes: NEW CODE works in every state of a seat in which nobody sits there (#2595)",
          "[app][net][code][hotseat]") {
    Opened o("openmoo2-net-code-anew", 3);
    o.open();
    SECTION("free: the old code is worth nothing any more") {
        const std::string old = code_of(o, 1);
        o.press(Action::new_code, 1);
        o.round();
        CHECK(code_of(o, 1) != old);
        CHECK(tries(o, old) == net::Ended::wrong_code);
        CHECK(Opened::line_of(o.joins(typed(code_of(o, 1)))).empire() == sim::PlayerId{1});
    }
    SECTION("on the way: whoever has used the code and never sits down loses it") {
        net::WordGuest word(*o.line, [&o] { return o.now; });
        REQUIRE(word.use(code_of(o, 1)));
        const auto silent = word.connect("the next room");
        for (int n = 0; n < 30; ++n) {
            o.round();
            (void)silent->receive();
        }
        REQUIRE(o.who(1) == Who::joining);
        CHECK(o.game().waiting_room().begin == Block::free);  // the other seat
        o.press(Action::new_code, 1);
        for (int n = 0; n < 10; ++n) {
            o.round();
            (void)silent->receive();
        }
        CHECK_FALSE(silent->open());
        CHECK(o.who(1) == Who::free);
        Program& late = o.joins(word.secret().value());  // he knows the secret of the old offer
        CHECK(Opened::line_of(late).ended() == net::Ended::no_seat);
        CHECK(o.game().waiting_room().seats.at(1).wrong_codes == 0);
        ends(o, late);
        CHECK(Opened::line_of(o.joins(typed(code_of(o, 1)))).empire() == sim::PlayerId{1});
    }
    SECTION("gone, and somebody here plays for him: the seat goes to somebody new, and the game goes on") {
        Program& first = o.joins(typed(code_of(o, 1)));
        Program& second = o.joins(typed(code_of(o, 2)));
        o.press(Action::begin);
        o.host_sits_down();
        const app::SeatKey secret = Opened::line_of(first).secret();
        ends(o, first);
        o.ends(o.host);
        o.until("the second guest's map", [&] { return second.shown() == "galaxy-map"; });
        o.press(ConsoleAction::play_for);
        o.answers(0);
        o.rounds(20);
        REQUIRE(o.who(1) == Who::stand_in);
        o.press(ConsoleAction::room);
        o.rounds(5);
        o.press(Action::new_code, 1);
        o.rounds(5);
        CHECK(o.who(1) == Who::stand_in);  // that goes on until somebody has the seat
        Program& late = o.joins(secret);
        CHECK(Opened::line_of(late).ended() == net::Ended::no_seat);
        ends(o, late);
        Program& fresh = o.joins(typed(code_of(o, 1)));
        CHECK(Opened::line_of(fresh).here());
        CHECK(o.who(1) == Who::here);  // nobody sat at the game for the seat at that moment
        CHECK(Opened::line_of(fresh).played().empty());
    }
}

TEST_CASE("network codes: whoever has lost the seat is turned away at the door and hears nothing of the game (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-lost", 3);
    o.open();
    Program& guest = o.joins(typed(code_of(o, 1)));
    const app::SeatKey secret = Opened::line_of(guest).secret();
    ends(o, guest);
    const auto comes_back = [&] {
        Program& late = o.joins(secret);
        const bool nothing = Opened::line_of(late).refused_at_door() && !Opened::line_of(late).host();
        ends(o, late);
        return nothing;
    };
    SECTION("the seat is no one for a guest any more") {
        o.game().host()->take_back(1);
        CHECK(comes_back());
    }
    SECTION("it is offered to somebody else") {
        REQUIRE(o.game().host()->offer_anew(1));
        CHECK(comes_back());
        CHECK(Opened::line_of(o.joins(typed(code_of(o, 1)))).here());
        CHECK(comes_back());
    }
}

TEST_CASE("network codes: a line that broke needs no code, also when it broke in the middle of a turn (#2595)",
          "[app][net][code][hotseat]") {
    Opened o("openmoo2-net-code-back", 2);
    o.open();
    Program& guest = o.joins(typed(code_of(o, 1)));
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const app::SeatKey secret = Opened::line_of(guest).secret();
    for (int n = 0; n < 3; ++n) {
        o.line->weather().cut = 10'000;
        o.until("the cut", [&] { return !Opened::line_of(guest).here(); });
        o.line->weather().cut = 0;
        o.until("the line", [&] { return Opened::line_of(guest).here(); });
        CHECK(Opened::line_of(guest).secret() == secret);
        CHECK(guest.shown() == "galaxy-map");
    }
    CHECK(o.who(1) == Who::here);
}

TEST_CASE("network codes: no code and no secret stands in the log, at neither end (#2595)", "[app][net][code]") {
    const fs::path log = test::unique_root("openmoo2-net-code-log") / "log.txt";
    fs::create_directories(log.parent_path());
    test::log_to(log);
    std::vector<std::string> words;
    {
        Opened o("openmoo2-net-code-log-game", 3);
        o.open();
        const std::string one = code_of(o, 1), two = code_of(o, 2);
        Program& guest = o.joins(typed(one));
        CHECK(tries(o, nearly(two)) == net::Ended::wrong_code);
        o.press(Action::new_code, 2);
        o.round();
        const app::SeatKey secret = Opened::line_of(guest).secret();
        REQUIRE(secret.seat_secret());
        words = {one,
                 two,
                 code_of(o, 2),
                 one.substr(0, 4) + " " + one.substr(4),
                 test::raw_of(secret),
                 test::hex_of(secret)};
    }
    const auto lines = test::end_log(log);
    REQUIRE(lines.size() > 20);
    for (const std::string& word : words) {
        CHECK(std::ranges::none_of(lines, [&word](const std::string& l) { return l.find(word) != std::string::npos; }));
    }
}

TEST_CASE("network codes: a false no on the way back stops nobody: his program goes on trying and gets in (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-false-no", 2);
    o.open();
    Program& guest = o.joins(typed(code_of(o, 1)));
    const app::SeatKey secret = Opened::line_of(guest).secret();
    ends(o, guest);
    REQUIRE(o.who(1) == Who::gone);
    // Whoever answers the first call says at once that the secret is wrong. Nobody can prove who that was.
    class Detour final : public net::Connector {
    public:
        Detour(std::shared_ptr<net::Connector> line, const Millis& now) : line_(std::move(line)), false_(now, {}, 9) {
            (void)false_.listen();
        }
        Expected<std::string, std::string> listen() override { return line_->listen(); }
        void stop_listening() override {}
        std::unique_ptr<net::Connection> accept() override { return nullptr; }
        std::unique_ptr<net::Connection> connect(const std::string& place) override {
            if (++calls > 1) {
                return line_->connect(place);
            }
            auto out = false_.connect("the next room");
            constexpr std::array<std::uint8_t, 3> kNoWrongWord{0, 2, 1};
            answers_ = false_.accept();
            answers_->send(kNoWrongWord);
            return out;
        }
        int calls = 0;

    private:
        std::shared_ptr<net::Connector> line_;
        bad_line::Connector false_;
        std::unique_ptr<net::Connection> answers_{};
    };
    const auto session = two_tables::program(o.data, std::nullopt);
    const auto detour = std::make_shared<Detour>(o.line, o.now);
    app::JoinedGame joined(*session, detour, "the next room", [] {}, [&o] { return o.now; }, secret);
    const auto frames = [&](int count) {
        for (int n = 0; n < count; ++n) {
            o.round();
            joined.frame();
        }
    };
    frames(20);
    REQUIRE(joined.guest().ended() == net::Ended::no_seat);
    CHECK_FALSE(joined.guest().final());
    CHECK(joined.guest().secret() == secret);  // he keeps it
    CHECK(app::why_not_connected(*session, joined.guest()).find("or the line was disturbed") != std::string::npos);
    CHECK(detour->calls == 1);
    frames(5000 / 16);
    CHECK(detour->calls == 1);  // seldom
    frames(7000 / 16);
    CHECK(joined.guest().here());
    CHECK(o.who(1) == Who::here);
}

TEST_CASE("network luck: nothing of a guest's orders tells what comes next, and the recording still plays (#2595)",
          "[app][net][luck][hotseat]") {
    Opened o("openmoo2-net-luck", 2);
    o.open();
    Program& guest = o.joins(typed(code_of(o, 1)));
    REQUIRE(Opened::line_of(guest).here());
    o.press(Action::begin);
    o.host_sits_down();
    CHECK(o.luck_given.empty());  // nobody elsewhere has given an order, and no turn has run
    o.ends(o.host);
    o.until("the guest's map", [&] { return guest.shown() == "galaxy-map"; });
    const auto state = [&o] { return o.session->save->header.rng_seed; };
    // An order that draws nothing leaves the state alone.
    const std::uint32_t before = state();
    REQUIRE(app::issue_command(*guest.session, {.player = 1, .order = sim::SetTaxRate{.percent = 20}}).ok());
    CHECK(state() == before);
    CHECK(o.luck_given.empty());
    // One that draws: the next state is a number of its own, and none that follows from the one before.
    for (std::size_t n = 1; n <= 5; ++n) {
        std::uint32_t follows = state();
        const sim::CommandResult talk =
            app::issue_command(*guest.session, {.player = 1, .order = sim::TalkScene{.other = 3, .opens = true}});
        INFO(talk.message);
        REQUIRE(talk.ok());
        REQUIRE(o.luck_given.size() == n);
        CHECK(state() == o.luck_given.back());
        for (int step = 0; step < 100; ++step) {
            follows = sim::rng_step(follows);
            CHECK(follows != state());
        }
    }
    plays_again(*o.session);
    // A turn begins and ends with one.
    const std::size_t orders = o.luck_given.size();
    const auto date = save::full_stardate(*o.session->save);
    o.ends(guest);
    o.until("the turn", [&] { return save::full_stardate(*o.session->save) != date; });
    REQUIRE(o.luck_given.size() == orders + 2);
    CHECK(state() == o.luck_given.back());
    plays_again(*o.session);
    // Closed, the game goes on at this computer alone with its one stream.
    o.session->net_game.reset();
    const std::size_t all = o.luck_given.size();
    const std::uint32_t alone = state();
    app::take_fresh_luck(*o.session, "in a test");
    CHECK(o.luck_given.size() == all);
    CHECK(state() == alone);
}

TEST_CASE("network luck: a turn out of a save goes on with the state it was started with (#2595)", "[app][net][luck]") {
    Opened o("openmoo2-net-luck-saved", 2);
    o.open();
    REQUIRE(o.session->guests);
    o.session->turn = std::make_shared<app::TurnRecord>();
    o.session->turn->again = true;
    (void)app::end_turn(*o.session);
    CHECK(o.luck_given.size() <= 1);  // at most the one behind it, never one before
    if (!o.luck_given.empty()) {
        CHECK(o.session->save->header.rng_seed == o.luck_given.back());
    }
}

TEST_CASE("network luck: hotseat, a game alone and Classic keep their one stream (#2595)", "[app][net][luck]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto session = two_tables::program(data_with_room("openmoo2-net-luck-alone"), game_of(2));
        int asked = 0;
        session->net_luck = [&asked](std::uint32_t now) {
            ++asked;
            return ~now;
        };
        if (classic) {
            session->program_mode = session->game_mode = save::SidecarMode::classic;
        }
        const std::uint32_t before = session->save->header.rng_seed;
        app::take_fresh_luck(*session, "in a test");
        CHECK(asked == 0);
        CHECK(session->save->header.rng_seed == before);
    }
}

TEST_CASE("network codes: a guest who says more than a person can loses the line, and nobody waits for him (#2595)",
          "[app][net][code]") {
    Opened o("openmoo2-net-code-much", 3);
    o.open();
    Program& plays = o.joins(typed(code_of(o, 1)));
    net::WordGuest word(*o.line, [&o] { return o.now; });
    REQUIRE(word.use(code_of(o, 2)));
    // A program of his own that sits down and then sends its largest message again and again.
    o.line->weather().largest = 32 << 10;
    net::Channel rogue(
        word.connect("the next room"), [](std::uint8_t) { return std::optional{net::Channel::kMostBytes}; }, o.now);
    const app::GameList list = app::list_of_program(*plays.session, false);
    const auto say = [&](app::NetKind kind, app::NetBytes bytes) {
        rogue.send(static_cast<std::uint8_t>(kind), std::move(bytes.value()), o.now);
    };
    say(app::NetKind::hello, app::write_hello(app::own_hello(list)));
    say(app::NetKind::list, app::write_list(list));
    say(app::NetKind::seat, app::write_seat({}));
    app::Request::Keep keep;
    keep.own.log.assign(1000, std::string(1000, 'x'));
    const app::Request lines{.number = 1, .what = keep};
    std::size_t sent = 0;
    const Millis begin = o.now;
    while (rogue.ended() == net::Ended::no && o.now - begin < 60'000) {
        if (rogue.all_arrived()) {
            auto bytes = app::write_request(lines);
            REQUIRE(bytes.has_value());
            sent += bytes->size();
            say(app::NetKind::own_lines, std::move(bytes));
        }
        o.round();
        while (rogue.poll(o.now)) {
        }
    }
    INFO(sent << " bytes in " << o.now - begin << " ms");
    CHECK(rogue.ended() == net::Ended::too_much);
    CHECK(rogue.told());
    CHECK(sent >= 2 * app::largest_message(app::NetKind::own_lines));  // an honest turn never comes near it
    CHECK(sent <= app::NetHost::kMostSaid + 3 * app::largest_message(app::NetKind::own_lines));
    CHECK(Opened::line_of(plays).here());
}
