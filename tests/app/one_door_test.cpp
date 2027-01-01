// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One door for every change of a game (#1722, docs/design/one-door.md): people who sit at other computers, each with a
// session that holds only his copy, play the same game as people at one computer, byte for byte. Host and guests are
// sessions of one program; the line between them is a call that can lose what it carries. Made-up data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/door_seat.hpp"
#include "../../src/app/src/settings_effects.hpp"
#include "../../src/app/src/turn_windows.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/sim/order_numbers.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "two_tables.hpp"

using namespace openmoo2;
using namespace two_tables;

TEST_CASE("one door: a person at another computer plays the game of one computer, byte for byte (#1722)",
          "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door", 2, {1}, 12, true);
}

TEST_CASE("one door: the same when the first person sits elsewhere (#1722)", "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door-first", 2, {0}, 16, false);
}

TEST_CASE("one door: the same with three people who all sit elsewhere (#1722)", "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door-three", 3, {0, 1, 2}, 12, false);
}

TEST_CASE("one door: a line that loses requests and answers changes nothing (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-line");
    using Loses = TwoTables::Loses;
    // Every third request is lost, every fourth answer.
    TwoTables t(data, 2, {1}, [](std::uint32_t n) {
        return n % 3 == 0 ? Loses::request : n % 4 == 0 ? Loses::answer : Loses::nothing;
    });
    for (int turn = 0; turn < 6; ++turn) {
        INFO("turn " << turn);
        t.turn(turn);
    }
    CHECK(t.done > 50);
}

TEST_CASE("one door: whoever loses the line comes back to the same place (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-back");
    using Loses = TwoTables::Loses;
    bool cut = false;
    Loses how = Loses::request;
    TwoTables t(data, 2, {1}, [&](std::uint32_t) { return cut ? how : Loses::nothing; });
    for (int turn = 0; turn < 6; ++turn) {
        INFO("turn " << turn);
        t.sit(0);
        t.play_seat(0, static_cast<std::uint32_t>(turn * 5));
        t.end_seat(0);
        t.sit(1);
        t.play_seat(1, static_cast<std::uint32_t>(turn * 5 + 3));
        // The line is cut at an order: once before it arrives, once before its answer comes back.
        const sim::Command order{.player = 1, .order = sim::SetTaxRate{.percent = 50}};
        how = turn % 2 == 0 ? Loses::request : Loses::answer;
        cut = true;
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());
        cut = false;
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());  // nothing goes through until he has sat down anew
        if (turn % 3 == 0) {
            t.join(1);  // his program was closed
        }
        if (how == Loses::answer) {
            REQUIRE(app::issue_command(*t.one, order).ok());  // it was carried out, once
        }
        REQUIRE(app::sit_down_far(t.player(1)).empty());
        t.same("after he came back");
        const auto tax = static_cast<std::uint8_t>(10 * (turn % 3));
        (void)t.give(1, {.player = 1, .order = sim::SetTaxRate{.percent = tax}});
        t.end_seat(1);
        t.end_turn();
    }
}

TEST_CASE("one door: orders are taken back at both computers (#1722)", "[app][one-door][undo]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-undo");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    while (const auto reading = next_reading(guest, 1, 1)) {
        REQUIRE(t.give(1, *reading).ok());
    }
    guest.undo.observe(guest);
    std::vector<std::vector<std::uint8_t>> copies{bytes_of(*guest.save)};
    std::vector<std::vector<std::uint8_t>> games{bytes_of(*t.host->save)};
    for (const sim::Command& order : orders_from(guest, 1, 7)) {
        if (app::undo_end_of(order) != app::UndoEnd::nothing || !app::issue_command(guest, order).ok()) {
            continue;
        }
        guest.undo.observe(guest);
        if (guest.undo.size() == copies.size()) {
            copies.push_back(bytes_of(*guest.save));
            games.push_back(bytes_of(*t.host->save));
        }
    }
    REQUIRE(copies.size() > 5);
    while (guest.undo.size() > 0) {
        copies.pop_back();
        games.pop_back();
        REQUIRE(guest.undo.take_back(guest).has_value());
        CHECK(bytes_of(*guest.save) == copies.back());
        CHECK(bytes_of(*t.host->save) == games.back());
    }
    CHECK(copies.size() == 1);
    // What was drawn or told stays: nothing goes back behind it, whatever a changed program asks for.
    const std::uint32_t before = guest.door->number();
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::TalkScene{.other = 2, .opens = true}}).ok());
    const auto game = t.host->save;
    CHECK(guest.door->back(guest, before) == nullptr);
    CHECK(t.host->save == game);
}

TEST_CASE("one door: nobody orders for others, at the wrong time or what is no order (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-others");
    TwoTables t(data, 2, {1});
    using Code = app::Answer::Code;
    std::uint32_t n = 0;
    const auto ask = [&](auto what) { return t.table.answer(1, {.number = ++n, .what = std::move(what)}); };
    const auto order = [](const std::string& text) { return app::Request::Order{.text = text}; };
    // Before he sits there, and while the other one does.
    CHECK(ask(order("tax 1 20")).code == Code::not_now);
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    const auto at_table = t.host->save;
    CHECK(ask(app::Request::Sit{}).code == Code::not_now);
    CHECK(ask(app::Request::Done{}).code == Code::not_now);
    CHECK(t.host->save == at_table);
    (void)app::finish_seat(*t.host);
    app::leave_computer(*t.host);
    REQUIRE(ask(app::Request::Sit{}).code == Code::ok);

    // Whose order it is, the connection says.
    constexpr std::size_t kTax = 0x31;
    REQUIRE(ask(order("tax 0 30")).code == Code::ok);
    CHECK(t.host->save->players[1].raw[kTax] == 30);
    CHECK(t.host->save->players[0].raw[kTax] != 30);
    const auto sitting = t.host->save;
    // Nor can he say what the other one agreed to.
    const sim::Command agreed{.player = 1, .order = sim::ProposeTreaty{.other = 0, .kind = 7}, .consent = true};
    CHECK(ask(order(sim::to_text(agreed))).code == Code::refused);
    for (const std::string& nonsense :
         {std::string{}, std::string{"tax"}, std::string{"tax 1 999"}, std::string(20000, 'x'),
          std::string{"move 1 5 -1 65535"}, std::string{"build-queue 1 249 0 -1 -1 -1 -1 -1 -1 -1"},
          std::string{"build-queue 1 0 0 -32768 -1 -1 -1 -1 -1 -1"}, std::string{"found 1 499 359"}}) {
        INFO(nonsense.substr(0, 40));
        CHECK(ask(order(nonsense)).code != Code::ok);
    }
    CHECK(ask(app::Request::Talk{.other = 1}).code != Code::ok);
    CHECK(ask(app::Request::Talk{.other = 200}).code != Code::ok);
    REQUIRE(ask(app::Request::Talk{.other = 2}).talk.has_value());
    // Nor does he hear of the luck: only the counter-offer to a treaty is told before the order.
    CHECK(ask(app::Request::Preview{.text = "scrap 1 0"}).code != Code::ok);
    using Kind = app::ScreenMark::Kind;
    for (const Kind kind : {Kind::colony_opened, Kind::colonists_back, Kind::colony_calculated, Kind::notice_read,
                            Kind::home_star, static_cast<Kind>(77)}) {
        CHECK(ask(app::Request::Mark{.mark = {.kind = kind, .number = 249}}).code == Code::not_understood);
    }
    CHECK(ask(app::Request::Back{.to = 0}).code != Code::ok);
    CHECK(t.host->save == sitting);
    // A number out of the row is nothing.
    CHECK(t.table.answer(1, {.number = n + 5, .what = order("tax 1 0")}).code == Code::out_of_step);
    CHECK(t.table.answer(0, {.number = 1, .what = app::Request::Sit{}}).code == Code::not_now);
    CHECK(t.host->save == sitting);
}

// What the copy refuses is refused with its answer, and an answer never has the words of the computer that decides.
TEST_CASE("one door: a refusal tells nothing (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-refusal");
    TwoTables t(data, 2, {1});
    // He has not met the last empire, so he does not know its colonies.
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        next->players[1].raw[kContact + 4] = next->players[4].raw[kContact + 1] = 0;
        s->save = std::move(next);
    }
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const auto known = static_cast<std::uint16_t>(t.host->person_numbers.at(1).colonies.size());
    REQUIRE(known < t.host->save->header.colony_slot_high_water);  // there are some he does not know
    std::set<std::string> answers;
    for (std::uint16_t c = known; c < 250; ++c) {
        const auto r = app::issue_command(guest, {.player = 1, .order = sim::BuyProduction{.colony = c}});
        CHECK_FALSE(r.ok());
        answers.insert(std::regex_replace(r.message, std::regex{"[0-9]+"}, "n"));
    }
    CHECK(answers.size() == 1);  // the same for the number of a colony of the game and for one that is none
    // The state of the luck is in no answer, neither in the copy nor behind a reply.
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::TalkScene{.other = 2, .opens = true}}).ok());
    const std::uint32_t before = t.host->save->header.rng_seed;
    const auto gift =
        app::issue_command(guest, {.player = 1, .order = sim::OfferGift{.other = 2, .kind = 4, .amount = 10}});
    const auto copy = bytes_of(*guest.save);
    for (const std::uint32_t secret : {before, t.host->save->header.rng_seed}) {
        CHECK(gift.reply_wording != secret);
        CHECK(gift.offer_wording != secret);
        const std::array<std::uint8_t, 4> raw{
            static_cast<std::uint8_t>(secret), static_cast<std::uint8_t>(secret >> 8U),
            static_cast<std::uint8_t>(secret >> 16U), static_cast<std::uint8_t>(secret >> 24U)};
        CHECK(std::ranges::search(copy, raw).empty());
    }
}

TEST_CASE("one door: the marks of the screens reach the game (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-marks");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    std::uint16_t his = save::kNoRecord;
    for (std::uint16_t c = 0; c < guest.save->colonies.size(); ++c) {
        his = guest.save->colonies[c].owner == 1 && his == save::kNoRecord ? c : his;
    }
    REQUIRE(his != save::kNoRecord);
    const std::uint16_t of_game = save::colony_of_game(numbers, *t.host->save, his).value_or(save::kNoRecord);
    const std::size_t star = guest.save->planets[guest.save->colonies[his].planet].star;
    CHECK(app::colony_of_star(guest, star) == his);
    CHECK(app::colony_of_star(*t.one, star) == of_game);
    t.same("after a click on a star");
    const auto& mine = guest.save->players[1].raw;
    const std::size_t home = guest.save->planets[static_cast<std::size_t>(mine[0x29] | (mine[0x2A] << 8))].star;
    CHECK(app::name_home_star(*t.one, "Our star"));
    guest.door->mark(guest, {.kind = app::ScreenMark::Kind::home_star, .name = "Our star"});
    CHECK(guest.save->stars[home].name == "Our star");
    t.same("after the name of the home star");
    for (const std::string& odd : {std::string{}, std::string{"\x01"}, std::string{"\x7F"}, std::string(15, 'a')}) {
        guest.door->mark(guest, {.kind = app::ScreenMark::Kind::home_star, .name = odd});
        CHECK(guest.save->stars[home].name == "Our star");  // the rule of an order that renames
    }
    t.same("after names that are none");
    app::note_summary_shown(*t.one);
    app::note_summary_shown(guest);
    t.same("after the summary");
}

namespace {

// The person at the other computer sits, sends a ship out to explore and puts more on a colony's list than fits.
void explores_and_waits(TwoTables& t) {
    // He has been at no star but his own, so there is something to explore.
    constexpr std::size_t kExplored = 0x33, kColonies = 0x38;
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        for (save::Star& star : next->stars) {
            star.raw[kExplored] &= static_cast<std::uint8_t>(0xFDU | (star.raw[kColonies] & 2U));
        }
        s->save = std::move(next);
    }
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    const auto ship = std::ranges::find_if(
        guest.save->ships, [](const save::Ship& s) { return s.owner == 1 && s.mode == 0 && s.raw[kShipKind] == 0; });
    REQUIRE(ship != guest.save->ships.end());
    const auto his = static_cast<std::uint16_t>(ship - guest.save->ships.begin());
    REQUIRE(app::toggle_scouts(*t.one, {save::ship_of_game(numbers, his).value()}).started == 1);
    CHECK(app::toggle_scouts(guest, {his}).started == 1);
    const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != guest.save->colonies.end());
    const auto place = static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
    std::vector<std::int16_t> items;
    for (std::int16_t building = 1; building < 40; ++building) {
        items.push_back(building);
    }
    items = tidy_build_items(items);  // as the window with the lists gives them
    const auto here = app::put_on_colony(*t.one, save::colony_of_game(numbers, *t.host->save, place).value(), items);
    CHECK(app::put_on_colony(guest, place, items).waiting == here.waiting);
    CHECK(here.waiting > 0);
    t.same("after the orders");
}

}  // namespace

// What his program orders by itself, and what stands beside the game, for a person at another computer.
TEST_CASE("one door: exploring ships and waiting build items (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-scouts");
    TwoTables t(data, 2, {1});
    explores_and_waits(t);
    t.end_seat(1);
    int orders = 0;
    for (int turn = 0; turn < 8; ++turn) {
        INFO("turn " << turn);
        CHECK(t.host->scouts == t.one->scouts);  // in the save of the game, with its numbers
        CHECK(t.host->build_waits == t.one->build_waits);
        t.end_turn();
        const auto before = t.host->journal.size();
        t.sit(0);
        t.end_seat(0);
        const auto first = t.host->journal.size();
        t.sit(1);  // his program gives the orders of the new turn
        orders += static_cast<int>(t.host->journal.size() - first);
        CHECK(first >= before);
        t.end_seat(1);
    }
    CHECK(orders > 0);
}

// Each program has the names in the signs of its own data: the copy comes turned over, his orders go back turned.
TEST_CASE("one door: a person with data of another language sees and gives the same names (#2149)",
          "[app][one-door][names]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-letters");
    fs::copy_file(data / "ESTRINGS.LBX", data / "ESTRGERM.LBX");
    fs::copy_file(data / "HESTRNGS.LBX", data / "HGSTRNGS.LBX");
    TwoTables t(data, 2, {1});
    const auto speaks = [](app::Session& s, DataLanguage language) {
        s.files->choose_language(language);
        app::open_assets(s);
        REQUIRE(app::names_language(s) == language);
    };
    speaks(*t.one, DataLanguage::english);
    speaks(*t.host, DataLanguage::english);
    speaks(t.player(1), DataLanguage::german);
    t.sit(0);
    t.end_seat(0);
    {
        auto next = std::make_shared<save::SaveFile>(*t.host->save);
        next->players[1].leader = "No#1 M\xFCll";
        t.host->save = std::move(next);
    }
    app::Session& guest = t.player(1);
    REQUIRE(app::sit_down_far(guest).empty());
    CHECK(app::data_name(guest, guest.save->players[1].leader) == "No#1 Müll");
    CHECK_FALSE(guest.names_unknown);
    const auto ship = std::ranges::find_if(
        guest.save->ships, [](const save::Ship& s) { return s.owner == 1 && s.mode == 0 && s.raw[kShipKind] == 0; });
    REQUIRE(ship != guest.save->ships.end());
    const auto his = static_cast<std::uint16_t>(ship - guest.save->ships.begin());
    const std::uint16_t of_game = save::ship_of_game(t.host->person_numbers.at(1), his).value();
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::RenameShip{.ship = his, .name = "B[r"}}).ok());
    CHECK(guest.save->ships[his].name == "B[r");
    CHECK(app::data_name(*t.host, t.host->save->ships[of_game].name) == "Bär");
    // His star, and a ship that explores: its mark is made of the name.
    const auto& mine = guest.save->players[1].raw;
    const std::size_t home = guest.save->planets[static_cast<std::size_t>(mine[0x29] | (mine[0x2A] << 8))].star;
    guest.door->mark(guest, {.kind = app::ScreenMark::Kind::home_star, .name = "{l"});
    CHECK(guest.save->stars[home].name == "{l");
    CHECK(app::data_name(*t.host, t.host->save->stars[home].name) == "Öl");
    guest.scouts = {{.empire = 1, .ship = his, .name = scout_name("B[r")}};
    guest.door->keep(guest);
    REQUIRE(t.host->scouts.size() == 1);
    CHECK(t.host->scouts[0].ship == of_game);
    CHECK(t.host->scouts[0].name == scout_name(t.host->save->ships[of_game].name));
    guest.door->keep(guest);  // the copy's lines come back in his signs
    CHECK(guest.scouts[0].name == scout_name(guest.save->ships[his].name));
    // A game whose language nobody knows: his program does not know it either, and nothing is turned over.
    t.host->names_unknown = true;
    const auto copy = app::copy_to_bytes(*t.host->save, app::make_sidecar(*t.host), app::names_written(*t.host));
    REQUIRE(copy.has_value());
    const auto got = app::copy_from_bytes(*copy, DataLanguage::german);
    REQUIRE(got.has_value());
    CHECK(got->beside.names_unknown);
    CHECK_FALSE(got->beside.names_language.has_value());
    CHECK(got->game.players[1].leader == t.host->save->players[1].leader);
    REQUIRE(app::sit_down_far(guest).empty());
    CHECK(guest.names_unknown);
    CHECK_FALSE(app::names_written(guest).has_value());
}

// His program tells the host once a turn what still explores and waits. An order taken back must not bring back what
// was so before: a save of the host, or his program after a crash, would have the ships without their task.
TEST_CASE("one door: taking an order back keeps the exploring ships (#2376)", "[app][one-door][undo]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-scouts-undo"), 2, {1});
    explores_and_waits(t);
    t.end_seat(1);
    int sent_out = 0;
    for (int turn = 0; turn < 8; ++turn) {
        INFO("turn " << turn);
        t.end_turn();
        t.sit(0);
        t.end_seat(0);
        const auto first = t.host->journal.size();
        t.sit(1);
        const bool sent =
            std::ranges::any_of(t.host->journal.begin() + static_cast<std::ptrdiff_t>(first), t.host->journal.end(),
                                [](const std::string& line) { return line.find(" move ") != std::string::npos; });
        sent_out += sent ? 1 : 0;
        app::Session& guest = t.player(1);
        guest.undo.observe(guest);
        const auto percent = static_cast<std::uint8_t>(t.host->save->players[1].raw[0x31] == 30 ? 40 : 30);
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok());
        guest.undo.observe(guest);
        REQUIRE(guest.undo.take_back(guest) == app::UndoWhat::tax);
        CHECK(t.host->scouts == t.one->scouts);
        CHECK(t.host->build_waits == t.one->build_waits);
        t.same("after the undo");
        if (sent) {  // his program ends without a word, and a new one takes its place
            t.join(1);
            REQUIRE(app::sit_down_far(t.player(1)).empty());
            CHECK(t.player(1).scouts.size() == t.one->scouts.size());
            CHECK(t.player(1).build_waits.size() == t.one->build_waits.size());
        }
        t.end_seat(1);
    }
    CHECK(sent_out > 0);
}

// The numbers go into the save of the game, and whoever comes back after loading finds the same ones.
TEST_CASE("one door: the numbers of a person are saved with the game (#1722)", "[app][one-door][save]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-saved");
    TwoTables t(data, 2, {1});
    for (int turn = 0; turn < 8 && !t.over(); ++turn) {
        t.turn(turn);
    }
    const save::Sidecar beside = app::make_sidecar(*t.host);
    REQUIRE_FALSE(beside.person_numbers.empty());
    const auto bytes = app::copy_to_bytes(*t.host->save, beside);  // any game goes through the format of the Remake
    REQUIRE(bytes.has_value());
    const auto read = app::copy_from_bytes(*bytes);
    REQUIRE(read.has_value());
    CHECK(read->beside.person_numbers == beside.person_numbers);
    CHECK(read->beside.options == beside.options);
    const auto before = t.host->person_numbers;
    t.host->sidecar->person_numbers = read->beside.person_numbers;
    app::restore_person_numbers(*t.host);
    CHECK(t.host->person_numbers == before);
    // A game in which nobody ever sat elsewhere has no such line, and its file no such section.
    const auto alone = app::copy_to_bytes(*t.one->save, app::make_sidecar(*t.one));
    REQUIRE(alone.has_value());
    const std::string tag{"nums"};
    CHECK(std::ranges::search(*alone, tag).empty());
    CHECK_FALSE(std::ranges::search(*bytes, tag).empty());
}

// ---- a program that was changed, or is no OpenMOO2 at all ----

TEST_CASE("one door: a preview tells the counter-offer and nothing else (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-preview");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    int plain = 0;
    for (std::uint8_t other = 2; other < 5; ++other) {
        for (std::uint8_t kind = 0; kind < 12; ++kind) {
            const sim::Command treaty{.player = 1, .order = sim::ProposeTreaty{.other = other, .kind = kind}};
            const auto would = save::preview_command(*t.host->save, *app::play_rules(*t.host), treaty, "one door");
            REQUIRE(would.has_value());
            const app::Answer told = ask(app::Request::Preview{.text = sim::to_text(treaty)});
            CAPTURE(int{other}, int{kind}, would->answer, would->reply, would->offer_kind);
            CHECK(told.result.ok() == would->ok());
            CHECK(told.result.answer == 0);
            CHECK(told.result.reply == 0);
            CHECK(told.result.reply_wording == 0);
            CHECK((told.result.message.empty() || !told.result.ok()));  // a refusal has the words of his copy
            CHECK_FALSE(told.drew);
            CHECK(told.copy.empty());
            CHECK(told.result.offer_kind == would->offer_kind);
            CHECK(told.result.offer_bc == (would->offer_kind != 0 ? would->offer_bc : 0));
            plain += would->ok() && would->offer_kind == 0 && (would->answer != 0 || would->reply != 0) ? 1 : 0;
            if (told.result.ok()) {
                (void)ask(order_of(sim::ProposeTreaty{.other = other, .kind = kind}));  // his answer to the question
            }
        }
    }
    CHECK(plain > 0);  // there was something to hide
    // Why an order was refused that his copy cannot judge: always the same.
    std::set<sim::CommandRefusal> why;
    for (std::uint8_t kind = 0; kind < 12; ++kind) {
        for (const std::uint16_t what : std::array<std::uint16_t, 4>{0, 1, 40, 200}) {
            const auto demand = ask(order_of(sim::Demand{.other = 2, .kind = kind, .target = what}));
            const auto gift = ask(
                order_of(sim::OfferGift{.other = 2, .kind = kind, .amount = static_cast<std::uint16_t>(60000 + what)}));
            for (const app::Answer& a : {demand, gift}) {
                if (a.code == app::Answer::Code::refused) {
                    why.insert(a.result.refusal);
                    CHECK(a.result.message.empty());
                }
            }
        }
    }
    CHECK(why == std::set{sim::CommandRefusal::not_possible});
}

TEST_CASE("one door: an upload replaces only the battle reports it carries", "[app][one-door]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-unread"), 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    t.host->log.add({.text = "Battle", .report = 1});
    t.host->log.add({.text = "Battle", .report = 2});
    MessageLog log;
    log.add({.text = "Kampf", .report = 2});
    REQUIRE(ask(app::Request::Done{.own = {.log = log.to_lines(true)}}).code == app::Answer::Code::ok);
    const auto kept = t.host->seats->views[1].log.events();
    REQUIRE(kept.size() == 2);
    CHECK(kept[0].text == "Kampf");
    CHECK(kept[0].report == 0);
    CHECK(kept[1].text == "Battle");
    CHECK(kept[1].report == 1);
}

TEST_CASE("one door: whatever somebody sends to be kept, the game can be saved (#1722)", "[app][one-door][save]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-flood");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    const app::Answer sat = ask(app::Request::Sit{});
    REQUIRE(sat.code == app::Answer::Code::ok);
    const auto copy = app::copy_from_bytes(sat.copy);
    REQUIRE(copy.has_value());
    const auto number_of = [](const auto& list, std::uint8_t owner) {
        return static_cast<std::uint16_t>(
            std::ranges::find_if(list, [owner](const auto& r) { return r.owner == owner; }) - list.begin());
    };
    const std::uint16_t mine = number_of(copy->game.colonies, 1), ship = number_of(copy->game.ships, 1);
    REQUIRE((mine < copy->game.colonies.size() && ship < copy->game.ships.size()));
    const std::string wait = format_build_wait({.empire = 1, .colony = mine, .items = {7, 8}});
    const std::string scout = format_scout({.empire = 1, .ship = ship, .name = 4000000000U});
    const auto savable = [&t] {
        const auto bytes = app::copy_to_bytes(*t.host->save, app::make_sidecar(*t.host));
        INFO((bytes ? std::string{} : bytes.error()));
        CHECK(bytes.has_value());
    };
    // The same line again and again, more than any game has: nothing is taken.
    app::OwnLines flood{.waits = std::vector(100000, wait), .scouts = std::vector(100000, scout)};
    CHECK(ask(app::Request::Keep{.own = flood}).code == app::Answer::Code::not_understood);
    CHECK(t.host->build_waits.empty());
    CHECK(t.host->scouts.empty());
    savable();
    CHECK(ask(app::Request::Done{.own = flood}).code == app::Answer::Code::not_understood);
    CHECK(app::human_at_computer(*t.host) == std::uint16_t{1});  // his turn goes on
    // As many as are looked at: one for a colony and one for a ship, and none for what is not his.
    MapNotes notes;
    notes.set({.star = 1, .text = "here"});
    notes.set({.star = 900, .text = "nowhere"});
    app::OwnLines own{.log = std::vector(8000, std::string{"3 "} + std::string{event_kind_key(EventKind{})} +
                                                   " none 0 " + std::string(240, 'x')),
                      .notes = notes.to_lines(),
                      .waits = std::vector(4000, wait),
                      .scouts = std::vector(4000, scout)};
    for (std::uint16_t c = 0; c < 250; ++c) {
        if (copy->game.colonies[c].owner != 1) {
            own.waits.push_back(format_build_wait({.empire = 1, .colony = c, .items = {7}}));
        }
    }
    for (std::uint16_t s = 0; s < 500; ++s) {
        if (copy->game.ships[s].owner != 1) {
            own.scouts.push_back(format_scout({.empire = 1, .ship = s, .name = 1}));
        }
    }
    CHECK(ask(app::Request::Keep{.own = own}).code == app::Answer::Code::ok);
    CHECK(t.host->build_waits.size() == 1);
    CHECK(t.host->scouts.size() == 1);
    CHECK(t.host->log.size() == kLogLimitMax);
    REQUIRE(t.host->notes.size() > 1);
    CHECK(t.host->notes[1].to_lines().size() == 1);
    savable();
    CHECK(ask(app::Request::Done{.own = own}).code == app::Answer::Code::ok);
    savable();
}

TEST_CASE("one door: a program that asks without end does not fill the memory (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-memory");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    // Every game that somebody still holds.
    std::vector<std::weak_ptr<const save::SaveFile>> games;
    const auto held = [&games] {
        return static_cast<std::size_t>(std::ranges::count_if(games, [](const auto& g) { return !g.expired(); }));
    };
    using Kind = app::ScreenMark::Kind;
    for (std::uint32_t n = 0; n < 400; ++n) {
        REQUIRE(
            ask(app::Request::Mark{.mark = {.kind = Kind::info_page, .value = static_cast<std::uint8_t>(n % 2 + 1)}})
                .code == app::Answer::Code::ok);
        games.emplace_back(t.host->save);
    }
    CHECK(held() <= 3);  // a look at a screen is no state to go back to
    games.clear();
    constexpr std::size_t kPlan = 2000;  // orders in a turn (docs/design/network-steps.md)
    std::size_t given = 0;
    for (; given < 500; ++given) {
        const auto percent = static_cast<std::uint8_t>(given % 2 * 10);
        REQUIRE(ask(order_of(sim::SetTaxRate{.percent = percent})).code == app::Answer::Code::ok);
        games.emplace_back(t.host->save);
    }
    CHECK(held() <= 2 * app::kUndoSteps + 2);
    // More orders than anybody gives are refused, and he can still end his turn. Sitting down again counts no anew.
    for (; given < kPlan; ++given) {
        (void)ask(app::Request::Order{.text = "tax"});
    }
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    const auto before = t.host->save;
    CHECK(ask(order_of(sim::SetTaxRate{.percent = 50})).code == app::Answer::Code::refused);
    CHECK(t.host->save == before);
    for (int n = 0; n < 10000; ++n) {
        (void)ask(app::Request::Back{.to = 0});
    }
    CHECK(ask(app::Request::Talk{.other = 2}).code == app::Answer::Code::refused);
    CHECK(ask(app::Request::Done{}).code == app::Answer::Code::ok);
}

// ---- the other computer was started anew ----

TEST_CASE("one door: whoever asked too early and comes back with a new program gets in (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-early");
    TwoTables t(data, 2, {1});
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    CHECK_FALSE(app::sit_down_far(t.player(1)).empty());
    (void)app::finish_seat(*t.host);
    app::leave_computer(*t.host);
    auto fresh = program(data, std::nullopt);  // the line of the first program ends with it
    fresh->door = std::make_shared<app::Door>(
        [&t](const app::Request& r) { return std::optional{t.table.answer(1, r)}; }, sim::PlayerId{1});
    CHECK(app::sit_down_far(*fresh).empty());
}

TEST_CASE("one door: a program that stays open gets in again when the other computer was started anew (#1722)",
          "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-restart");
    const auto host = program(data, game_of(2));
    auto table = std::make_unique<app::HostTable>(*host);
    table->give_away(1);
    const auto guest = program(data, std::nullopt);
    const app::Line line = [&table](const app::Request& r) { return std::optional{table->answer(1, r)}; };
    guest->door = std::make_shared<app::Door>(line, sim::PlayerId{1});
    const auto tax = [&guest](std::uint8_t percent) {
        return app::issue_command(*guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
    };
    // The program that decides ends and comes back with this state of the game.
    const auto restart = [&](const std::shared_ptr<const save::SaveFile>& game) {
        table.reset();
        app::leave_computer(*host);
        host->save = game;
        host->scouts.clear();
        host->person_numbers.clear();
        table = std::make_unique<app::HostTable>(*host);
        table->give_away(1);
    };
    first_is_done(*host);
    REQUIRE(app::sit_down_far(*guest).empty());
    const auto start = host->save;
    for (int n = 0; n < 5; ++n) {
        REQUIRE(tax(static_cast<std::uint8_t>(10 * (n % 2 + 1))));
    }
    const auto ship = std::ranges::find_if(
        guest->save->ships, [](const save::Ship& s) { return s.owner == 1 && s.mode == 0 && s.raw[kShipKind] == 0; });
    REQUIRE(ship != guest->save->ships.end());
    guest->scouts = {{.empire = 1, .ship = static_cast<std::uint16_t>(ship - guest->save->ships.begin()), .name = 1}};
    // An order is what he notices it by: it is not carried out, and he sits down again.
    restart(start);
    CHECK_FALSE(tax(30));
    CHECK_FALSE(tax(30));
    CHECK(host->save == start);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(guest->scouts.empty());  // the older state of the game has none
    CHECK(tax(30));
    CHECK(tax(40));
    // The same when sitting down is the first thing he asks for, and when his seat was taken back for a while.
    restart(host->save);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(tax(20));
    table->take_back(1);
    CHECK_FALSE(tax(30));
    table->give_away(1);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(tax(30));
    constexpr std::size_t kTax = 0x31;
    CHECK(host->save->players[1].raw[kTax] == 30);
    // Whoever only lost the line keeps what his program remembers.
    guest->scouts = {{.empire = 1, .ship = 0, .name = 1}};
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(guest->scouts.size() == 1);
}

TEST_CASE("one door: another game at the host's computer is a new one for the people at the others (#2380)",
          "[app][one-door][hotseat]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-load"), 2, {1});
    first_is_done(*t.host);
    app::Session& guest = t.player(1);
    REQUIRE(app::sit_down_far(guest).empty());
    const auto older = t.host->save;
    const auto tax = [&guest](std::uint8_t percent) {
        return app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
    };
    for (int n = 0; n < 5; ++n) {
        REQUIRE(tax(static_cast<std::uint8_t>(10 * (n % 2 + 1))));
    }
    // What a load leaves of the session: the table is the same.
    const auto load = [&] {
        const save::Sidecar beside = *t.host->sidecar;
        t.host->forget_game();
        t.host->sidecar = beside;
        t.host->save = older;
        REQUIRE(t.host->far_people.empty());
    };
    SECTION("his program sits down as for the first time") {
        guest.scouts = {{.empire = 1, .ship = 0, .name = 1}};
        load();
        CHECK_FALSE(tax(30));
        CHECK(t.host->save == older);
        REQUIRE(app::sit_down_far(guest).empty());
        CHECK(guest.scouts.empty());  // the older state of the game has none
        CHECK(tax(30));
        CHECK(t.host->save->players[1].raw[0x31] == 30);
        CHECK(guest.undo.size() == 0);
    }
    SECTION("the turn knows who sits elsewhere, before he has asked for anything") {
        load();
        (void)t.table.hooks({});
        CHECK(t.host->far_people == std::set<std::uint16_t>{1});
    }
    SECTION("also when the seat is given away again") {
        load();
        t.table.give_away(1);
        CHECK(t.table.answer(1, {.number = 7, .what = app::Request::Sit{}}).code == app::Answer::Code::out_of_step);
        CHECK(t.table.answer(1, {.number = 1, .what = app::Request::Sit{}}).first_time);
    }
}

TEST_CASE("one door: whoever comes back in the middle of his turn does not begin it again (#1722)",
          "[app][one-door][hotseat]") {
    TwoTables t(data_with_stories("openmoo2-one-door-again"), 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != guest.save->colonies.end());
    const auto place = static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
    const std::uint16_t of_game = save::colony_of_game(numbers, *t.host->save, place).value();
    std::vector<std::int16_t> items;
    for (std::int16_t building = 1; building < 40; ++building) {
        items.push_back(building);
    }
    items = tidy_build_items(items);
    sim::SetBuildQueue full{.colony = place};  // with ships, so that also what he can build has to wait
    full.items.fill(-50);
    REQUIRE(t.give(1, {.player = 1, .order = full}).ok());
    REQUIRE(app::put_on_colony(*t.one, of_game, items).waiting > 0);
    REQUIRE(app::put_on_colony(guest, place, items).waiting > 0);
    t.end_seat(1);
    news_to_come(t, 1);
    t.end_turn();
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    REQUIRE_FALSE(guest.pending_news.empty());
    // He makes room in the list and loses the line: the waiting items come with the next turn, as at one computer.
    sim::SetBuildQueue shorter{.colony = place};
    shorter.items.fill(-1);
    shorter.items[0] = -50;
    REQUIRE(t.give(1, {.player = 1, .order = shorter}).ok());
    REQUIRE(app::sit_down_far(guest).empty());
    t.same("after he came back");
    CHECK(guest.build_waits.size() == 1);
    // As long as he has not read the reports they come again, afterwards no more.
    CHECK_FALSE(guest.pending_news.empty());
    t.play_seat(1, 7);
    REQUIRE(t.unread == 0);
    REQUIRE(t.give(1, {.player = 1, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::all}}).ok());
    REQUIRE(save::reports_done(*t.host->save, 1));
    guest.pending_news.clear();
    guest.pending_reports.clear();
    REQUIRE(app::sit_down_far(guest).empty());
    CHECK(guest.pending_news.empty());
    CHECK(guest.pending_reports.empty());
    CHECK_FALSE(guest.pending_summary);
    t.same("after he came back again");
    t.end_seat(1);
}

// ---- what goes with a question of the turn ----

TEST_CASE("one door: a question of the turn has only what its window shows (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-questions");
    TwoTables t(data, 2, {1});
    using Kind = app::BattleQuestion::Kind;
    std::vector<app::BattleQuestion> asked;
    t.table.give_away(1, [&asked](const app::TurnQuestion& q) {
        asked.push_back(*q.question);
        return std::pair{-1, -1};
    });
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    REQUIRE(ask(app::Request::Done{}).code == app::Answer::Code::ok);

    sim::TurnState turn = state_of(*t.host->save);
    auto tables = save::to_economy_state(*t.host->save, "one door");
    REQUIRE(tables.has_value());
    int colony = -1;
    for (int c = 0; c < turn.num_colonies; ++c) {
        colony = turn.colonies.i8(c, 0) == 1 ? c : colony;
    }
    REQUIRE(colony >= 0);
    const sim::TurnHooks hooks = t.table.hooks({});
    sim::InvasionResult fight{.seed = 77, .screen_seed = 78, .techs = {3, 4, 5, 6}, .tech_count = 4, .planet = 0};
    fight.attacker[0] = 2;  // empire 2 attacks empire 1
    fight.defender[0] = 1;
    hooks.invasion_shown(turn, *tables, colony, 2, true, fight);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].kind == Kind::invasion);
    CHECK(asked[0].won);
    CHECK(asked[0].replay.attacker == fight.attacker);
    CHECK(asked[0].replay.defender == fight.defender);
    CHECK(asked[0].replay.techs == std::array<int, 4>{});  // nothing tells him what the other one has learned
    CHECK(asked[0].replay.tech_count == 0);
    CHECK(asked[0].replay.seed == 0);
    CHECK(asked[0].replay.screen_seed == 0);
    CHECK(asked[0].techs.empty());

    // The box after a bombing lists what was destroyed; how many hits the fleet had stands in no line.
    sim::BombRecord record{};
    for (std::size_t b = 0; b < record.size(); ++b) {
        record[b] = static_cast<std::uint8_t>(b + 1);
    }
    record[5] = 0;  // no biological weapon: the count of its dead is not shown either
    sim::set_bombed_colony(record, colony);
    asked.clear();
    hooks.colony_bombed(turn, *tables, colony, 2, record);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].kind == Kind::bombed);
    for (const std::size_t shown :
         {std::size_t{0}, std::size_t{8}, std::size_t{0xD}, std::size_t{0xE}, std::size_t{0x3E}, std::size_t{0x42}}) {
        CHECK(asked[0].record[shown] == record[shown]);
    }
    for (const std::size_t hidden : {std::size_t{2}, std::size_t{3}, std::size_t{4}, std::size_t{6}, std::size_t{7},
                                     std::size_t{0x3F}, std::size_t{0x40}, std::size_t{0x41}}) {
        CAPTURE(hidden);
        CHECK(asked[0].record[hidden] == 0);
    }
    record[5] = 9;
    asked.clear();
    hooks.colony_bombed(turn, *tables, colony, 2, record);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].record[5] == 1);
    CHECK(asked[0].record[0x3F] == record[0x3F]);
}

// The state of the game at both tables, changed in the same way.
template <class Change>
void change_both(TwoTables& t, Change change) {
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        sim::TurnState state = state_of(*next);
        change(state);
        REQUIRE_FALSE(save::apply_turn_state(*next, state, "one door").has_value());
        s->save = std::move(next);
    }
}

// Who asks for a technology has a price in mind, and what the others know counts, too: a copy has neither.
TEST_CASE("one door: what may be chosen for a technology an empire asks for comes from the game (#2292)",
          "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-exchange");
    TwoTables t(data, 2, {1});
    constexpr int kTechState = 0x117, kKnown = 3, kMessage = 0x657, kPrice = 0x78F, kWanted = 0x7AF;
    constexpr int kAsks = 2, kWish = 50;
    static constexpr std::array<int, 4> kHas{25, 71, 77, 101};
    t.sit(0);
    t.end_seat(0);
    change_both(t, [](sim::TurnState& state) {
        sim::RecordTable& pl = state.players;
        pl.w8(1, kTechState + kWish, kKnown);
        pl.w8(kAsks, kTechState + kWish, 0);
        for (const int tech : kHas) {
            pl.w8(1, kTechState + tech, 0);
            pl.w8(kAsks, kTechState + tech, kKnown);
        }
        pl.w8_of(kAsks, kMessage, 1, app::kExchangeRequest);
        pl.w8_of(kAsks, kWanted, 1, kWish);
        pl.w32_of(kAsks, kPrice, 1, 0x7FFFFFFF);
    });
    t.sit(1);
    app::Session& guest = t.player(1);
    sim::TurnState here = state_of(*t.one->save), copy = state_of(*guest.save);
    t.one->viewer = 1;
    const auto all = app::techs_to_choose(*t.one, here, kAsks);
    REQUIRE(all.has_value());
    REQUIRE(all->size() >= kHas.size());
    CHECK(app::techs_to_choose(guest, copy, kAsks) == all);
    // The copy itself cannot tell: the price is not in it, and it says so of nobody else either.
    const auto rules = app::play_rules(guest);
    CHECK(sim::empire_request_techs(copy, rules->diplomacy, rules->research, 1, kAsks).empty());
    CHECK(copy.players.u32_of(kAsks, kPrice, 1) == 0);
    for (int e = 0; e < copy.num_players; ++e) {
        CHECK(guest.door->talk(static_cast<std::uint8_t>(e)).value_or(app::TalkOffer{}).request_techs.empty() ==
              (e != kAsks));
    }
    // A lower price: fewer lines, at both computers the same ones.
    std::optional<std::vector<std::uint16_t>> some;
    for (int price = 0x40000000; price > 0 && (!some || some->size() == all->size()); price /= 2) {
        change_both(t, [price](sim::TurnState& state) { state.players.w32_of(kAsks, kPrice, 1, price); });
        here = state_of(*t.one->save);
        some = app::techs_to_choose(*t.one, here, kAsks);
    }
    REQUIRE(some.has_value());
    REQUIRE_FALSE(some->empty());
    CHECK(some->size() < all->size());
    CHECK(app::techs_to_choose(guest, copy, kAsks) == some);
    change_both(t, [](sim::TurnState& state) { state.players.w32_of(kAsks, kPrice, 1, 0x7FFFFFFF); });
    // What he chooses changes hands.
    REQUIRE(t.give(1, {.player = 1, .order = sim::AnswerEmpire{.empire = kAsks, .accept = true, .take = all->back()}})
                .ok());
    CHECK(state_of(*guest.save).players.u8(1, kTechState + all->back()) == kKnown);
    t.same("after the exchange");
    CHECK(guest.door->talk(kAsks).value_or(app::TalkOffer{}).request_techs.empty());
    // Without an answer there is no list, which is not the same as an empty one.
    guest.door =
        std::make_shared<app::Door>([](const app::Request&) { return std::optional<app::Answer>{}; }, sim::PlayerId{1});
    CHECK_FALSE(app::techs_to_choose(guest, copy, kAsks).has_value());
}

// The line breaks in front of the window: TURN sits him down anew, or he would never get past the request.
TEST_CASE("one door: TURN goes on after the line broke at a request of an empire (#2292)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-again");
    constexpr int kAsks = 2, kWish = 50, kTechState = 0x117, kKnown = 3;
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    t.play_seat(1, 7);
    t.end_seat(1);
    t.end_turn();  // the first turn has no windows
    t.sit(0);
    t.end_seat(0);
    change_both(t, [](sim::TurnState& state) {
        state.players.w8(1, kTechState + kWish, kKnown);
        state.players.w8(kAsks, kTechState + kWish, 0);
        state.players.w8(1, kTechState + 71, 0);
        state.players.w8(kAsks, kTechState + 71, kKnown);
        for (int e = 0; e < state.num_players; ++e) {
            state.players.w8_of(e, 0x657, 1, e == kAsks ? app::kExchangeRequest : 0);
        }
        state.players.w8_of(1, static_cast<int>(kTreaty), kAsks, 0);
        state.players.w8_of(kAsks, static_cast<int>(kTreaty), 1, 0);
        state.players.w8_of(kAsks, 0x7AF, 1, kWish);
        state.players.w32_of(kAsks, 0x78F, 1, 0x7FFFFFFF);
    });
    app::Session& guest = t.player(1);
    bool broken = false;
    guest.door = std::make_shared<app::Door>(
        [&](const app::Request& r) { return broken ? std::nullopt : std::optional{t.table.answer(1, r)}; },
        sim::PlayerId{1});
    auto map = app::take_far_seat(guest, "one door");
    REQUIRE(map.has_value());
    const auto turn = [](ui::Screen& screen) {
        auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(&screen);
        REQUIRE(shown != nullptr);
        shown->set_start_prompt({});  // the windows before are not what this is about
        return shown->press_turn();
    };
    broken = true;
    CHECK_FALSE(app::message_window(guest).has_value());
    CHECK(guest.windows_held);
    CHECK_FALSE(guest.data_notice.empty());
    // Still nobody there: he is told again and stays.
    guest.data_notice.clear();
    CHECK(turn(**map).kind == ui::Transition::Kind::stay);
    CHECK(guest.windows_held);
    CHECK_FALSE(guest.data_notice.empty());
    // The line is back: a new map, on which the windows come, and the list is there.
    broken = false;
    ui::Transition again = turn(**map);
    REQUIRE(again.kind == ui::Transition::Kind::replace);
    REQUIRE(again.next);
    CHECK_FALSE(guest.windows_held);
    CHECK_FALSE(guest.door->lost());
    sim::TurnState copy = state_of(*guest.save);
    CHECK_FALSE(app::techs_to_choose(guest, copy, kAsks).value_or(std::vector<std::uint16_t>{}).empty());
    SECTION("the other computer was loaded while the line was broken, and somebody else has the turn") {
        broken = true;
        CHECK_FALSE(app::message_window(guest).has_value());
        broken = false;
        t.table.take_back(1);
        CHECK(guest.windows_held);
    }
    SECTION("his chair was taken back while the line is whole: the answer is that it is not his turn") {
        t.table.take_back(1);
        CHECK_FALSE(app::message_window(guest).has_value());
        CHECK(guest.windows_held);
        CHECK(guest.door->lost());
    }
    SECTION("the other computer hears no more in this turn: nothing is held, and the turn can end") {
        constexpr int kMoreThanTaken = 10001;
        for (int n = 0; n < kMoreThanTaken; ++n) {
            (void)guest.door->back(guest, 0);
        }
        CHECK_FALSE(app::message_window(guest).has_value());
        CHECK_FALSE(guest.windows_held);
        CHECK_FALSE(guest.door->lost());
    }
    // The console, not the same box for ever.
    ui::Transition over = turn(*again.next);
    REQUIRE(over.kind == ui::Transition::Kind::replace);
    REQUIRE(over.next);
    CHECK(over.next->name() != "galaxy-map");
    CHECK_FALSE(guest.windows_held);
}

// The leader who speaks before an attack has no message in the game, and who attacks need not be somebody he has met.
TEST_CASE("one door: a question of the turn brings the names its window says (#2292)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-names");
    TwoTables t(data, 2, {1});
    constexpr int kStranger = 4, kThird = 3, kMessage = 0x657, kStarOfIt = 0x67F, kThirdOfIt = 0x787, kPrice = 0x78F,
                  kWanted = 0x7AF;
    constexpr std::size_t kRuler = 1, kHeardOf = 0x58D;
    // Nobody he knows is allied or at war with the last empire.
    auto next = std::make_shared<save::SaveFile>(*t.host->save);
    int star = 0;  // where he has a colony; 0 is what stands in a copy without the number
    for (const save::Colony& colony : next->colonies) {
        star = colony.used() && colony.owner == 1 ? int{next->planets[colony.planet].star} : star;
    }
    REQUIRE(star > 0);
    for (std::size_t e = 0; e < next->player_count; ++e) {
        auto& raw = next->players[e].raw;
        raw[kContact + kStranger] = raw[kTreaty + kStranger] = raw[kHeardOf + kStranger] = 0;
        next->players[kStranger].raw[kContact + e] = next->players[kStranger].raw[kTreaty + e] = 0;
    }
    // Nor does he see it: no ship of it is there, and he has not been where it lives.
    constexpr std::size_t kExplored = 0x33;
    for (save::Ship& ship : next->ships) {
        if (ship.owner == kStranger) {
            ship.mode = ship.raw[kShipMode] = save::kShipFreeMode;
        }
    }
    for (const save::Colony& colony : next->colonies) {
        if (colony.used() && colony.owner == kStranger) {
            next->stars[next->planets[colony.planet].star].raw[kExplored] &= static_cast<std::uint8_t>(0xFDU);
        }
    }
    sim::TurnState turn = state_of(*next);
    turn.players.w8_of(kStranger, kMessage, 1, 0);
    turn.players.w16_of(kStranger, kStarOfIt, 1, star);
    turn.players.w8_of(kStranger, kThirdOfIt, 1, kThird);
    turn.players.w32_of(kStranger, kPrice, 1, 4000);
    turn.players.w8_of(kStranger, kWanted, 1, 50);
    REQUIRE_FALSE(save::apply_turn_state(*next, turn, "one door").has_value());
    t.host->save = std::move(next);

    std::vector<save::SaveFile> copies;
    t.table.give_away(1, [&copies](const app::TurnQuestion& q) {
        auto copy = app::copy_from_bytes(q.copy);
        REQUIRE(copy.has_value());
        copies.push_back(std::move(copy->game));
        return std::pair{-1, -1};
    });
    auto tables = save::to_economy_state(*t.host->save, "one door");
    REQUIRE(tables.has_value());
    const auto known = [&](const save::SaveFile& copy) { return copy.players[kStranger].raw[kRuler] != 0; };
    const sim::TurnHooks hooks = t.table.hooks({});
    hooks.noncombat_lost(turn, *tables, 1);
    REQUIRE(copies.size() == 1);
    REQUIRE_FALSE(known(copies[0]));  // this window names nobody
    CHECK(state_of(copies[0]).players.i16_of(kStranger, kStarOfIt, 1) == 0);

    constexpr int kReason = 0x73;
    (void)hooks.battle_speech(turn, *tables, kStranger, 1, kReason);
    REQUIRE(copies.size() == 2);
    CHECK(known(copies[1]));
    const sim::TurnState said = state_of(copies[1]);
    CHECK(said.players.i16_of(kStranger, kStarOfIt, 1) == star);
    CHECK(said.players.u8_of(kStranger, kThirdOfIt, 1) == kThird);
    // Nothing of what the empire thinks or wants, and not that they have met.
    CHECK(said.players.u32_of(kStranger, kPrice, 1) == 0);
    CHECK(said.players.u8_of(kStranger, kWanted, 1) == 0);
    CHECK(said.players.u8_of(kStranger, kMessage, 1) == 0);
    CHECK(said.players.u8_of(1, static_cast<int>(kContact), kStranger) == 0);

    hooks.battle_attacked(turn, *tables, kStranger, 1, -1, 0);
    REQUIRE(copies.size() == 3);
    CHECK(known(copies[2]));
    CHECK(state_of(copies[2]).players.u8_of(kStranger, kThirdOfIt, 1) == 0);

    // A star he knows nothing of has its name only in words that say it, in a speech as in a message.
    int hidden = -1;
    for (int s = 1; s < copies[0].star_count; ++s) {
        hidden = copies[0].stars[static_cast<std::size_t>(s)].name.empty() ? s : hidden;
    }
    REQUIRE(hidden > 0);
    const auto name_of = [hidden](const save::SaveFile& game) {
        return game.stars[static_cast<std::size_t>(hidden)].name;
    };
    REQUIRE_FALSE(name_of(*t.host->save).empty());
    constexpr int kSaysStar = 0x92;
    tables->players.w16_of(kStranger, kStarOfIt, 1, hidden);
    (void)hooks.battle_speech(turn, *tables, kStranger, 1, kReason);
    (void)hooks.battle_speech(turn, *tables, kStranger, 1, kSaysStar);
    REQUIRE(copies.size() == 5);
    CHECK(name_of(copies[3]).empty());
    CHECK(name_of(copies[4]) == name_of(*t.host->save));
    for (const int message : {0x65, kSaysStar}) {
        tables->players.w8_of(kStranger, kMessage, 1, message);
        hooks.noncombat_lost(turn, *tables, 1);
        CHECK(name_of(copies.back()).empty() == (message != kSaysStar));
    }
}

namespace {

// The turn of a host whose person 1 sits elsewhere, answers `says` to everything, and whose questions are kept.
struct TurnAsks {
    explicit TurnAsks(const std::string& folder) : t(test::make_galaxy_data(folder), 2, {}) {
        t.table.give_away(1, [this](const app::TurnQuestion& q) {
            asked.push_back(*q.question);
            auto copy = app::copy_from_bytes(q.copy);
            REQUIRE(copy.has_value());
            copies.push_back(std::move(copy->game));
            return says;
        });
        first_is_done(*t.host);
        Asker ask(t.table);
        REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
        REQUIRE(ask(app::Request::Done{}).code == app::Answer::Code::ok);
        turn = state_of(*t.host->save);
        auto made = save::to_economy_state(*t.host->save, "one door");
        REQUIRE(made.has_value());
        tables = std::make_unique<sim::EconomyState>(std::move(*made));
    }
    [[nodiscard]] int colony_of(int empire) const {
        int found = -1;
        for (int c = 0; c < tables->num_colonies; ++c) {
            found = tables->colonies.i8(c, 0) == empire ? c : found;
        }
        REQUIRE(found >= 0);
        return found;
    }
    [[nodiscard]] int star_of(int colony) const { return tables->planets.u8(tables->colonies.i16(colony, 2), 2); }

    TwoTables t;
    std::pair<int, int> says{-1, -1};
    std::vector<app::BattleQuestion> asked{};
    std::vector<save::SaveFile> copies{};  // that came with them
    sim::TurnState turn{};
    std::unique_ptr<sim::EconomyState> tables{};
};

}  // namespace

// The box after the film names what one empire has gained. Everybody else sees the films without a box.
TEST_CASE("one door: what a person at another computer found is not shown at the host (#2378)", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-film");
    int shown = 0;
    sim::TurnHooks here;
    here.battle_film = [&shown](sim::TurnState&, sim::EconomyState&, const sim::BattleFilm&) { ++shown; };
    const sim::TurnHooks hooks = a.t.table.hooks(here);
    const auto plays = [&](int empire, std::vector<int> techs) {
        shown = 0;
        a.asked.clear();
        hooks.battle_film(a.turn, *a.tables, {.empire = empire, .techs = std::move(techs)});
        return std::pair{shown, a.asked.size()};
    };
    using Seen = std::pair<int, std::size_t>;
    CHECK(plays(1, {3, 4}) == Seen{0, 1});  // for him alone
    CHECK(a.asked.at(0).film.techs == std::vector{3, 4});
    CHECK(plays(0, {3, 4}) == Seen{1, 0});
    CHECK(plays(1, {}) == Seen{0, 1});  // also without a box: the host sees only what its own people took part in
}

TEST_CASE("one door: his report of a battle knows whether the notice came before (#2381)", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-notice");
    const sim::TurnHooks hooks = a.t.table.hooks({});
    REQUIRE(a.t.host->seats);
    const auto& views = a.t.host->seats->views;
    const auto before = views[0].log.size();
    const int colony = a.colony_of(1), star = a.star_of(colony);
    sim::CombatSummary battle;
    battle.attacker = 2;
    battle.defender = 1;
    battle.star = star;
    battle.colony = colony;
    hooks.battle_attacked(a.turn, *a.tables, 2, 1, colony, star);
    hooks.battle_summary(a.turn, *a.tables, battle);
    hooks.battle_summary(a.turn, *a.tables, battle);  // one that he began: no notice
    REQUIRE(a.asked.size() == 3);
    CHECK(a.asked[1].kind == app::BattleQuestion::Kind::report);
    CHECK(a.asked[1].after_notice);
    CHECK_FALSE(a.asked[2].after_notice);
    // Two fights with the same result are two lines, even when nobody here saw either window.
    CHECK(views[1].log.size() == 2);
    CHECK(views[0].log.size() == before);
    CHECK(a.t.host->log.empty());
    battle.attacker = 0;
    hooks.battle_summary(a.turn, *a.tables, battle);
    CHECK(views[1].log.size() == 3);  // no window here to write either line
    CHECK(views[0].log.size() == before + 1);
    int shown = 0;
    sim::TurnHooks here;
    here.battle_summary = [&](auto&, auto&, const auto&) { ++shown; };
    a.t.table.hooks(here).battle_summary(a.turn, *a.tables, battle);
    CHECK(shown == 1);
    CHECK(views[1].log.size() == 3);
    CHECK(views[0].log.size() == before + 1);
}

TEST_CASE("one door: a tactical attack leaves no notice for a guest's next battle", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-outline");
    int started = 0;
    sim::TurnHooks here;
    here.battle_begins = [&](const auto&, const auto&) { ++started; };
    const auto hooks = a.t.table.hooks(here);
    const int colony = a.colony_of(0), star = a.star_of(colony);
    hooks.battle_begins(a.turn, {});
    hooks.battle_attacked(a.turn, *a.tables, 2, 0, colony, star);
    hooks.battle_begins(a.turn, {});
    sim::CombatSummary battle;
    battle.attacker = 1;
    battle.defender = 2;
    battle.star = a.star_of(a.colony_of(1));
    hooks.battle_summary(a.turn, *a.tables, battle);
    CHECK(started == 2);
    REQUIRE(a.asked.size() == 1);
    CHECK_FALSE(a.asked.front().after_notice);
}

// A program that was changed can answer what its window does not offer.
TEST_CASE("one door: only a target and a choice that the window offers (#2379)", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-answers");
    const sim::TurnHooks hooks = a.t.table.hooks({});
    sim::EconomyState& st = *a.tables;
    constexpr int kEnemy = 2, kOther = 3, kPopulation = 0x0A, kMindPick = 0x8B8;
    const int colony = a.colony_of(kEnemy), star = a.star_of(colony);
    // A ship of the enemy stands at its own colony.
    int ship = 0;
    while (ship < st.num_ships && (st.ships.u8(ship, kShipOwner) != kEnemy || st.ships.u8(ship, kShipMode) != 0)) {
        ++ship;
    }
    REQUIRE(ship < st.num_ships);
    st.ships.w16(ship, kShipStar, star);
    const auto target = [&](int side) {
        a.says = {side, -1};
        return hooks.battle_target(a.turn, st, star, 1);
    };
    CHECK(target(kEnemy) == app::kNoBattleAnswer);
    for (int c = 0; c < st.num_colonies; ++c) {
        if (st.colonies.i8(c, 0) == kEnemy && a.star_of(c) == star) {
            st.colonies.w8(c, 0, kOther);  // now somebody else's: the fleet stands there alone
        }
    }
    CHECK(target(kEnemy) == std::pair{kEnemy, -1});
    CHECK(target(kOther) == app::kNoBattleAnswer);
    st.colonies.w8(colony, 0, kEnemy);

    // The answers that count, of all the numbers there are.
    const auto counts = [&](const sim::ColonyChoice& choice) {
        std::vector<int> out;
        for (int n = 0; n <= 5; ++n) {
            a.says = {n, -1};
            if (hooks.colony_choice(a.turn, st, choice) == n) {
                out.push_back(n);
            }
        }
        return out;
    };
    st.players.w8(1, kMindPick, 0);
    sim::ColonyChoice choice{.colony = colony, .attacker = 1};
    CHECK(counts(choice) == std::vector{2});
    choice.converter = true;
    choice.troops = choice.attackers[1] = 3;
    CHECK(counts(choice) == std::vector{1, 2, 3});
    st.players.w8(1, kMindPick, 1);
    choice.mind_control = sim::MindControlRefusal::none;
    CHECK(counts(choice) == std::vector{1, 2, 3, 4});
    choice.mind_control = sim::MindControlRefusal::officer;
    CHECK(counts(choice) == std::vector{1, 2, 3});
    // After the bombs his window has no button for more of them: pressed, it would have left the colony.
    choice.stage = 2;
    a.asked.clear();
    CHECK(counts(choice) == std::vector{1, 3});
    REQUIRE_FALSE(a.asked.empty());
    CHECK(a.asked[0].choice.bombs < 0);
    sim::ColonyChoice his = a.asked[0].choice;
    his.colony = colony;  // by the game's number
    const auto buttons = sim::colony_popup_buttons(sim::colony_popup_view(st, his), nullptr);
    CHECK(std::ranges::find(buttons.list, sim::ColonyPopupButton::bomb) == buttons.list.end());
    choice.stage = 1;
    st.colonies.w8(colony, kPopulation, 0);
    CHECK(counts(choice).empty());
}

// ---- what a window shows and a copy does not hold ----

TEST_CASE("one door: the box over an enemy colony counts its buildings and names none (#2386)", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-buildings");
    const sim::TurnHooks hooks = a.t.table.hooks({});
    sim::EconomyState& st = *a.tables;
    constexpr int kEnemy = 2, kBuildings = 0x136, kPeople = 0x0C, kBestTanks = 0x12F, kBestInfantry = 0x1A7, kKnown = 3;
    const int colony = a.colony_of(kEnemy), star = a.star_of(colony);
    const std::vector<int> stand{3, 5, 9, 12, 0x17, 26, 33};  // a shield and one that every visitor sees are among them
    for (int b = 1; b <= 48; ++b) {
        st.colonies.w8(colony, kBuildings + b, std::ranges::count(stand, b));
    }
    st.colonies.w32(colony, kPeople, (st.colonies.u32(colony, kPeople) & ~0x180U) | (2U << 7U));  // the third work
    st.players.w8(kEnemy, kBestTanks, kKnown);
    st.players.w8(kEnemy, kBestInfantry, kKnown);
    for (int s = 0; s < st.num_ships; ++s) {  // his fleet is there, and has been before
        if (st.ships.u8(s, kShipOwner) == 1 && st.ships.u8(s, kShipMode) == 0) {
            st.ships.w16(s, kShipStar, star);
        }
    }
    st.stars.w8(star, 0x33, st.stars.u8(star, 0x33) | 2);
    sim::ColonyChoice choice{
        .colony = colony, .attacker = 1, .bombs = 4, .troops = 2, .attackers = {0, 2, 0, 0}, .defenders = {1, 3, 2, 0}};
    (void)hooks.colony_choice(a.turn, st, choice);
    REQUIRE(a.asked.size() == 1);
    const app::BattleQuestion& q = a.asked[0];
    auto copy = save::to_economy_state(a.copies[0], "copy");
    REQUIRE(copy.has_value());
    REQUIRE(q.choice.colony >= 0);
    // The same box as at one computer, but for the numbers of the records.
    sim::ColonyPopupView here = sim::colony_popup_view(st, choice);
    const sim::ColonyPopupView there = app::shown_colony(*copy, q.choice, nullptr, q.colony_told);
    CHECK(here.buildings == static_cast<int>(stand.size()));
    CHECK(here.shield == 0x17);
    CHECK(here.colonist_job == 2);
    here.colony = there.colony;
    here.planet = there.planet;
    CHECK(there == here);
    // Which ones they are, he does not learn: his copy has only what the star's box names.
    for (const int b : stand) {
        CAPTURE(b);
        CHECK(copy->colonies.u8(q.choice.colony, kBuildings + b) == (b == 26 ? 1 : 0));
    }
    // Of troops and people that are not there the box shows nothing, so nothing is told of them.
    CHECK(q.colony_told->better_tanks);
    CHECK(q.colony_told->better_infantry);
    choice.defenders = {0, 3, 2, 0};
    (void)hooks.colony_choice(a.turn, st, choice);
    choice.defenders = {1, 0, 2, 0};
    (void)hooks.colony_choice(a.turn, st, choice);
    constexpr int kPopulation = 0x0A;
    st.colonies.w8(colony, kPopulation, 0);
    (void)hooks.colony_choice(a.turn, st, choice);
    REQUIRE(a.asked.size() == 4);
    CHECK_FALSE(a.asked[1].colony_told->better_tanks);
    CHECK(a.asked[1].colony_told->better_infantry);
    CHECK(a.asked[1].colony_told->job == 2);
    CHECK(a.asked[2].colony_told->better_tanks);
    CHECK_FALSE(a.asked[2].colony_told->better_infantry);
    CHECK(a.asked[3].colony_told->job == 0);
}

TEST_CASE("one door: a ground battle names the officers of both sides (#2387)", "[app][one-door]") {
    TurnAsks a("openmoo2-one-door-officer");
    const sim::TurnHooks hooks = a.t.table.hooks({});
    sim::EconomyState& st = *a.tables;
    constexpr int kEnemy = 2, kOfficer = 7, kKind = 0x23, kEmployer = 0x3A, kBestTanks = 0x12F, kBestInfantry = 0x1A7,
                  kKnown = 3;
    constexpr std::size_t kTanksThere = 0xA, kInfantryThere = 0xC;
    const std::string name = "Captain Test";
    for (int n = 0; n < 15; ++n) {
        st.leaders.w8(kOfficer, n, n < static_cast<int>(name.size()) ? name[static_cast<std::size_t>(n)] : 0);
    }
    st.leaders.w8(kOfficer, kKind, 0);
    st.leaders.w8(kOfficer, kEmployer, kEnemy);
    st.players.w8(kEnemy, kBestTanks, kKnown);
    st.players.w8(kEnemy, kBestInfantry, kKnown);
    st.players.w8(1, kBestTanks, 0);
    st.players.w8(1, kBestInfantry, kKnown);
    for (const std::size_t at : {std::size_t{0x584}, std::size_t{0x58D}}) {  // he has not met them
        st.players.w8(1, static_cast<int>(at) + kEnemy, 0);
    }
    sim::InvasionResult fight{.seed = 77, .planet = 0};
    fight.attacker[0] = kEnemy;
    fight.attacker[0x34] = 5;  // what the officer gives
    fight.attacker[0x36] = kOfficer;
    fight.attacker[kTanksThere] = 2;
    fight.attacker[kInfantryThere] = 4;
    fight.defender[0] = 1;
    fight.defender[0x36] = 0xFF;
    fight.defender[kInfantryThere] = 3;
    const int colony = a.colony_of(1);
    hooks.invasion_shown(a.turn, st, colony, kEnemy, false, fight);
    REQUIRE(a.asked.size() == 1);
    REQUIRE(a.asked[0].ground_told.has_value());
    const auto told = *a.asked[0].ground_told;
    const app::GroundTold &attacker = told[0], &defender = told[1];
    CHECK(attacker.officer == name);
    CHECK(attacker.ship_officer);
    CHECK(attacker.better_tanks);
    CHECK(attacker.better_infantry);
    CHECK(defender == app::GroundTold{.better_infantry = true});
    const app::BattleQuestion here{.kind = app::BattleQuestion::Kind::invasion, .tables = &st, .replay = fight};
    CHECK(*a.asked[0].ground_told == app::ground_told(*a.t.host, here));
    // Nothing of it is in his copy: only this window tells it.
    const auto copy = save::to_economy_state(a.copies[0], "copy");
    REQUIRE(copy.has_value());
    CHECK(app::leader_name(copy->leaders, kOfficer).empty());
    CHECK(copy->players.u8(kEnemy, kBestTanks) == 0);
    // Nothing of weapons whose troops are not there.
    fight.attacker[kTanksThere] = fight.attacker[kInfantryThere] = fight.defender[kInfantryThere] = 0;
    hooks.invasion_shown(a.turn, st, colony, kEnemy, false, fight);
    REQUIRE(a.asked.size() == 2);
    REQUIRE(a.asked[1].ground_told.has_value());
    CHECK((*a.asked[1].ground_told)[0] ==
          app::GroundTold{.officer = name, .ship_officer = true, .level = attacker.level});
    CHECK((*a.asked[1].ground_told)[1] == app::GroundTold{});
    // But for the defender's tanks: they set the pace of all troops in the window, also when none is there.
    std::swap(fight.attacker, fight.defender);
    hooks.invasion_shown(a.turn, st, colony, 1, false, fight);
    REQUIRE(a.asked.size() == 3);
    REQUIRE(a.asked[2].ground_told.has_value());
    CHECK((*a.asked[2].ground_told)[1].better_tanks);
    CHECK_FALSE((*a.asked[2].ground_told)[1].better_infantry);
}

namespace {

// A game that has come down to one person, who sits elsewhere, and a council in it: how many people each has.
struct LastPerson {
    LastPerson(const std::string& folder, const std::vector<int>& people) {
        host = program(test::make_galaxy_data(folder),
                       with_one_person(people.size() > 8 ? wide_game_of_two() : game_of(2)));
        host->viewer = 1;
        rules = app::play_rules(*host)->council;
        meeting = council_in(*host->save, rules, people);
    }
    // The hook of the turn with him at another computer, who says this.
    sim::CouncilPlan ask(std::pair<int, int> says, const sim::TurnHooks& here = {}) {
        app::HostTable table(*host);
        table.give_away(1, [&](const app::TurnQuestion& q) {
            question = *q.question;
            auto read = app::copy_from_bytes(q.copy);
            REQUIRE(read.has_value());
            copy = std::move(read->game);
            ++asked;
            return says;
        });
        const sim::TurnHooks hooks = table.hooks(here);
        REQUIRE(hooks.council_vote);
        const sim::CouncilPlan plan = hooks.council_vote(meeting, rules);
        table.take_back(1);
        return plan;
    }
    std::unique_ptr<app::Session> host{};
    sim::CouncilRules rules{};
    sim::CouncilState meeting{};
    app::BattleQuestion question{};
    save::SaveFile copy{};
    int asked = 0;
};

}  // namespace

TEST_CASE("one door: the council asks the last person at another computer (#2388)", "[app][one-door][council]") {
    using People = std::vector<int>;
    // He votes for others; he is a candidate and can win; he is one and cannot. And with thirteen empires: more voters
    // than the chamber has seats, he is one in the middle of them.
    for (const People& people : {People{0, 12, 40, 35, 9}, People{0, 90, 9, 10, 8}, People{0, 40, 60, 8, 21},
                                 People{0, 20, 60, 55, 48, 44, 36, 32, 16, 12, 8, 7, 4}}) {
        CAPTURE(people);
        LastPerson last("openmoo2-one-door-council", people);
        const sim::CouncilPlan plan = last.ask({1, 0});
        CHECK(plan.vote == 1);
        CHECK(plan.answer == 0);
        REQUIRE(last.asked == 1);
        CHECK(last.question.kind == app::BattleQuestion::Kind::council);
        const auto his = app::council_meeting(last.copy, last.question.council, last.question.human, last.rules);
        INFO((his ? std::string{} : his.error()));
        REQUIRE(his.has_value());
        // The chamber is the one of one computer: who stands, who has voted how, with how many votes, and the names.
        const sim::CouncilView here = sim::council_view(last.meeting, last.rules);
        CHECK(sim::council_view(*his, last.rules) == here);
        CHECK(here.human == 1);
        CHECK_FALSE(here.candidate_leader[0].empty());
        CHECK(std::ranges::none_of(here.voters, [](const sim::CouncilVoterView& v) { return v.leader.empty(); }));
        if (people.size() > 8) {
            REQUIRE(here.voters.size() == 10);
            CHECK(here.voters.back().empire == 1);  // the chamber seats him last, whatever his place in the order
            CHECK(here.voters.back().place > 2);
            CHECK(here.voters.back().place < 7);
        }
        for (int vote = 0; vote < 3; ++vote) {
            CAPTURE(vote);
            const sim::CouncilOutcome a = sim::council_outcome(last.meeting, last.rules, vote);
            const sim::CouncilOutcome b = sim::council_outcome(*his, last.rules, vote);
            CHECK(a.winner == b.winner);
            CHECK(a.tally == b.tally);
            CHECK(a.human_wins == b.human_wins);
            CHECK(a.ceremony.size() == b.ceremony.size());
        }
        // Not the luck of the game, nor what somebody thinks of the candidates.
        CHECK(his->rng.seed() == save::luck_for_show(save::full_stardate(*last.host->save), 1));
        CHECK(his->rng.seed() != last.meeting.rng.seed());
        constexpr int kOpinion = 0x7EE;
        for (int e = 2; e < 5; ++e) {
            CHECK(his->players.u16_of(e, kOpinion, 1) == 0);
        }
    }
}

TEST_CASE("one door: a vote that nobody has counts as none (#2388)", "[app][one-door][council]") {
    LastPerson last("openmoo2-one-door-no-vote", {0, 12, 40, 35, 9});
    const auto nobody = [](const sim::CouncilPlan& plan) {
        return plan.vote == sim::kCouncilNobody.vote && plan.answer == sim::kCouncilNobody.answer;
    };
    for (const auto& says : std::vector<std::pair<int, int>>{{-1, -1}, {3, 0}, {0, 2}, {1, -1}, {-1, 0}, {249, 249}}) {
        CAPTURE(says.first, says.second);
        CHECK(nobody(last.ask(says)));
    }
    CHECK(last.asked == 6);
    CHECK(last.ask({2, 0}).answer == 0);  // he abstains and accepts what comes
    // Whoever has lost everything in this turn is not asked.
    last.meeting.players.w8(1, 0x24, 1);
    CHECK(nobody(last.ask({1, 0})));
    CHECK(last.asked == 7);
    // A person at this computer is asked here, and without anybody at another one nothing changes.
    last.meeting.current = 2;
    sim::TurnHooks here;
    here.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) {
        return sim::CouncilPlan{.vote = 1, .answer = 1};
    };
    CHECK(last.ask({0, 0}, here).vote == 1);
    CHECK(last.asked == 7);
    app::HostTable table(*last.host);
    CHECK_FALSE(table.hooks({}).council_vote);
    table.give_away(0);  // his empire is gone
    CHECK_FALSE(table.hooks({}).council_vote);
}

// ---- the last person of a game ----

TEST_CASE("one door: no turn runs on a copy, also for the last person of the game (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-last");
    save::SaveFile game = game_of(2);
    constexpr std::size_t kEliminated = 0x24;
    game.players[0].raw[kEliminated] = 1;
    save::set_game_mode(game, save::GameMode::single);
    const auto host = program(data, std::move(game));
    REQUIRE(save::living_seats(*host->save).size() == 1);
    host->viewer = 1;  // the game goes on with him alone
    app::HostTable table(*host);
    table.give_away(1);
    const auto guest = program(data, std::nullopt);
    guest->door = std::make_shared<app::Door>(
        [&table](const app::Request& r) { return std::optional{table.answer(1, r)}; }, sim::PlayerId{1});
    auto map = app::take_far_seat(*guest, "one door");
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    CHECK_FALSE(app::hotseat_game(*guest));
    const auto date = [](const app::Session& s) { return save::full_stardate(*s.save); };
    const std::uint32_t before = date(*host);
    const auto copy = guest->save;
    CHECK_FALSE(app::end_turn(*guest, {}).empty());
    CHECK(guest->save == copy);
    auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(map->get());
    REQUIRE(shown != nullptr);
    (void)shown->press_turn();
    CHECK(date(*guest) == before);
    CHECK(date(*host) == before);                       // the other computer runs it when it wants to
    CHECK(save::living_seats(*host->save).at(0).done);  // and he is through
}

// Orders and turns run at the other computer: a recording of the copy would hold a single picture for ever.
TEST_CASE("one door: the replay begins no recording of a copy (#2201)", "[app][one-door][replay]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-replay");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    guest.in_game = true;  // as a menu for such a game will set it
    REQUIRE(guest.comforts.replays);
    (void)app::open_replay(guest);
    CHECK_FALSE(guest.replay.recording());
}

// Every place of the program that puts another game into the session: a new one has to go through the door, or say here
// why only the computer that decides gets there.
TEST_CASE("one door: no other place changes the game (#1722)", "[app][one-door]") {
    const std::map<std::string, int> known{
        {"app.cpp", 5},              // loading (3), issue_command(), end_turn()
        {"campaign_editor.cpp", 1},  // a goal of a test of the editor: a campaign has no other computer
        {"campaign_talk.cpp", 1},    // an answer in a talk: a copy at another computer has no campaign
        {"door_far.cpp", 2},         // the copy arrives
        {"home_star.cpp", 1},
        // Looking whether a map can be shown, sitting down, the end of a seat, and one person who is left, at another
        // computer: only the one that decides opens the seats.
        {"hotseat.cpp", 8},
        {"last_save.cpp", 2},  // the end of the program: a save is written, and there is none at another computer
        // A guest who has not sat down yet has no game: what a window of the turn shows, until he sits down.
        {"net_game.cpp", 1},
        {"net_luck.cpp", 1},         // the luck of a network game, only at the computer that decides (#2595)
        {"net_windows.cpp", 1},      // the copy that came with a question, while the map behind it is made
        {"new_game.cpp", 1},         // another game
        {"running_rules.cpp", 1},    // refused at another computer
        {"running_session.hpp", 1},  // a load or a new game that failed: the game of before comes back
        {"settings_effects.cpp", 2},
        {"turn_reports.cpp", 2},
        {"turn_run.cpp", 2},  // the turn, only here
        {"undo.cpp", 2},
    };
    std::map<std::string, int> found;
    const std::regex change{R"((\bs|\bsession_?)(\.|->)save = |exchange\((session|s)\.save)"};
    for (const auto& file : fs::directory_iterator(fs::path(OPENMOO2_SOURCE_DIR) / "src" / "app" / "src")) {
        std::ifstream in(file.path());
        for (std::string line; std::getline(in, line);) {
            if (std::regex_search(line, change)) {
                ++found[file.path().filename().string()];
            }
        }
    }
    for (const auto& [name, places] : found) {
        INFO(name << ": " << places << " places");
        CHECK((known.contains(name) && known.at(name) == places));
    }
    CHECK(found.size() == known.size());
}

// ---- a host that was changed ----

// The screens use the numbers of a copy as places in tables, and the turn's rules those of the mods.
TEST_CASE("one door: a copy with numbers that lead nowhere is not taken (#1971)", "[app][one-door][net]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-bad-copy"), 2, {1});
    first_is_done(*t.host);
    app::Session& guest = t.player(1);
    const app::Answer sat = t.table.answer(1, {.number = 1});
    REQUIRE(sat.code == app::Answer::Code::ok);
    const auto good = app::copy_from_bytes(sat.copy);
    REQUIRE(good.has_value());
    // The answer of a host that has changed something in it.
    const auto sits_with = [&](const save::SaveFile& game, const save::Sidecar& beside) {
        app::Answer answer = sat;
        const auto bytes = app::copy_to_bytes(game, beside);
        INFO((bytes ? std::string{} : bytes.error()));
        REQUIRE(bytes.has_value());
        answer.copy = *bytes;
        guest.door = std::make_shared<app::Door>(
            [answer](const app::Request& r) {
                app::Answer out = answer;
                out.number = r.number;
                return std::optional{out};
            },
            sim::PlayerId{1});
        return app::sit_down_far(guest);
    };
    CHECK(sits_with(good->game, good->beside).empty());
    const auto held = guest.save;
    save::SaveFile game = good->game;
    const auto colony = std::ranges::find(game.colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != game.colonies.end());
    colony->planet = 359;
    colony->raw[2] = 359 & 0xFF;
    colony->raw[3] = 359 >> 8;
    REQUIRE(game.planet_count < 359);
    const std::string links = sits_with(game, good->beside);
    INFO(links);
    CHECK_FALSE(links.empty());
    save::Sidecar beside = good->beside;
    beside.rule_changes = RuleChangeLines{{"economy.building_cost 0 7 -2000000000"}};
    const std::string rules = sits_with(good->game, beside);
    INFO(rules);
    CHECK_FALSE(rules.empty());
    CHECK(guest.save == held);  // he keeps what he had
}

TEST_CASE("one door: his seat is one of the game, and the game keeps its tables (#1971)", "[app][one-door][net]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-seat"), 2, {});
    first_is_done(*t.host);
    t.table.give_away(1);
    // Changes what comes back.
    std::function<void(app::Answer&)> change;
    const auto guest_of = [&](int person) {
        auto guest = program(t.data, std::nullopt);
        guest->door = std::make_shared<app::Door>(
            [&](const app::Request& r) {
                app::Answer a = t.table.answer(1, r);
                if (change) {
                    change(a);
                }
                return std::optional{std::move(a)};
            },
            static_cast<sim::PlayerId>(person));
        return guest;
    };
    for (const int person : {12, 7, 4}) {  // no such place, an empty one, a computer player
        INFO("empire " << person);
        const auto guest = guest_of(person);
        CHECK_FALSE(app::sit_down_far(*guest).empty());
        CHECK(guest->save == nullptr);
    }
    const auto guest = guest_of(1);
    REQUIRE(app::sit_down_far(*guest).empty());
    const auto tax = [&guest](std::uint8_t percent) {
        return app::issue_command(*guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
    };
    REQUIRE(tax(10));
    const auto cuts = std::vector<std::function<void(save::SaveFile&)>>{
        [](save::SaveFile& g) { g.star_count = static_cast<std::uint16_t>(g.star_count - 1); },
        [](save::SaveFile& g) { g.player_count = static_cast<std::uint16_t>(g.player_count - 1); },
        [](save::SaveFile& g) {  // a sound game, but another one: with room for 13 empires
            auto wide = save::widen_save(g);
            REQUIRE(wide.has_value());
            REQUIRE(app::copy_from_bytes(app::copy_to_bytes(*wide).value()).has_value());
            g = std::move(*wide);
        },
    };
    for (const auto& cut : cuts) {
        change = [&cut](app::Answer& a) {
            if (!a.copy.empty()) {
                auto copy = app::copy_from_bytes(a.copy);
                REQUIRE(copy.has_value());
                cut(copy->game);
                if (const auto bytes = app::copy_to_bytes(copy->game, copy->beside)) {
                    a.copy = *bytes;
                }
            }
        };
        const auto held = guest->save;
        CHECK_FALSE(tax(20));
        CHECK(guest->save == held);
        change = {};
        CHECK_FALSE(tax(30));  // nobody knows what holds until he has sat down again
        REQUIRE(app::sit_down_far(*guest).empty());
        CHECK(tax(10));
    }
}

TEST_CASE("one door: what the other computer says is no text for the player (#1971)", "[app][one-door][net]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-words"), 2, {});
    first_is_done(*t.host);
    t.table.give_away(1);
    std::function<void(app::Answer&)> change = [](app::Answer& a) {
        REQUIRE(a.news.has_value());
        a.news->reports = {"Read this.",
                           "\x01"
                           "1|2|Star|Race"};
    };
    const auto guest = program(t.data, std::nullopt);
    guest->door = std::make_shared<app::Door>(
        [&](const app::Request& r) {
            app::Answer a = t.table.answer(1, r);
            if (std::holds_alternative<app::Request::Sit>(r.what)) {
                change(a);
            }
            return std::optional{std::move(a)};
        },
        sim::PlayerId{1});
    REQUIRE(app::sit_down_far(*guest).empty());
    REQUIRE(guest->pending_reports.size() == 1);
    CHECK(guest->pending_reports[0].find("Race") != std::string::npos);
    // A copy that cannot be read: a sentence of this program, the values stand in the log.
    change = [](app::Answer& a) {
        const std::string key = "ruleset ";
        const auto at = std::ranges::search(a.copy, key);
        REQUIRE_FALSE(at.empty());
        std::ranges::copy(std::string_view{"zq\x1b!"}, at.end());
    };
    const std::string error = app::sit_down_far(*guest);
    INFO(error);
    CHECK(error == "the copy of the game cannot be read");
}

TEST_CASE("one door: the longest notes of 13 people can be saved and read (#1971)", "[app][one-door][save]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-notes"), 2, {});
    app::Session& host = *t.host;
    std::size_t bytes_of_notes = 0;
    for (std::uint16_t e = 0; e < host.notes.size(); ++e) {
        for (int star = 0; star < 255; ++star) {
            std::string line = std::format("{} defend x", star);
            for (int n = 0; n < 238; ++n) {
                line += "\xE2\x80\xA8";  // a line break, as a save writes it
            }
            REQUIRE(host.notes[e].add_line(line + "x"));
            bytes_of_notes += line.size();
        }
    }
    CHECK(bytes_of_notes > 2'000'000);
    const auto bytes = app::copy_to_bytes(*host.save, app::make_sidecar(host));
    INFO((bytes ? std::string{} : bytes.error()));
    REQUIRE(bytes.has_value());
    const auto read = app::copy_from_bytes(*bytes);
    INFO((read ? std::string{} : read.error()));
    REQUIRE(read.has_value());
    CHECK(read->beside.map_notes == app::make_sidecar(host).map_notes);
}

// ---- what an ambassador names ----

namespace {

constexpr int kMessageByte = 0x657, kGoodsMoney = 0x777, kTreasury = 0x32;
constexpr int kDemandsMoney = 0x69, kBringsMoney = 0x60;

// The host's game a few turns on: empire 2 has a message about `sum` BC for the person at the other computer, and the
// two have these treasuries.
void message_about_money(app::Session& host, int message, int sum, int of_empire, int of_person) {
    auto next = std::make_shared<save::SaveFile>(*host.save);
    sim::TurnState state = state_of(*next);
    state.stardate = 35060;
    state.reports_done = 0;
    state.players.w32(2, kTreasury, of_empire);
    state.players.w32(1, kTreasury, of_person);
    state.players.w8_of(2, kMessageByte, 1, message);
    state.players.w16_of(2, kGoodsMoney, 1, sum);
    if (message == kDemandsMoney) {
        state.players.w16_of(1, kGoodsMoney, 2, sum);
    }
    REQUIRE_FALSE(save::apply_turn_state(*next, state, "one door").has_value());
    host.save = std::move(next);
}

int treasury(const app::Session& s, int empire) {
    return static_cast<std::int32_t>(state_of(*s.save).players.u32(empire, kTreasury));
}
// What his copy says: the message of empire 2 and the sum in it.
std::pair<int, int> told(const app::Session& guest) {
    const sim::TurnState state = state_of(*guest.save);
    return {state.players.u8_of(2, kMessageByte, 1), state.players.i16_of(2, kGoodsMoney, 1)};
}

}  // namespace

TEST_CASE("one door: an ambassador names the sum that will be paid (#2135)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-terms");
    using Kind = sim::ReadReport::Kind;
    SECTION("a present larger than the treasury it comes from") {
        TwoTables t(data, 2, {1});
        message_about_money(*t.host, kBringsMoney, 500, 1000, 1000);
        first_is_done(*t.host);
        app::Session& guest = t.player(1);
        REQUIRE(app::sit_down_far(guest).empty());
        CHECK(told(guest) == std::pair{kBringsMoney, 500});
        // Sitting down has settled the terms, so they become old only now; an order brings him a new copy.
        message_about_money(*t.host, kBringsMoney, 500, 80, 1000);
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
        CHECK(told(guest) == std::pair{kBringsMoney, 80});
        const int before = treasury(*t.host, 1);
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::ReadReport{.kind = Kind::message, .number = 2}})
                    .ok());
        CHECK(treasury(*t.host, 1) == before + 80);
        CHECK(treasury(*t.host, 2) == 0);
        plays_again(*t.host);
    }
    SECTION("a demand, after he has spent money in this turn") {
        TwoTables t(data, 2, {1});
        message_about_money(*t.host, kDemandsMoney, 1900, 1000, 2000);
        first_is_done(*t.host);
        app::Session& guest = t.player(1);
        REQUIRE(app::sit_down_far(guest).empty());
        CHECK(told(guest) == std::pair{kDemandsMoney, 1900});
        const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
        REQUIRE(colony != guest.save->colonies.end());
        const auto place = static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
        // Four of the largest ships it can build, until he has less than is asked for.
        for (const std::int16_t item : std::array<std::int16_t, 5>{-53, -52, -51, -50, 7}) {
            sim::SetBuildQueue queue{.colony = place};
            queue.items.fill(-1);
            queue.items[0] = item;
            if (app::issue_command(guest, {.player = 1, .order = queue}).ok()) {
                break;
            }
        }
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::BuyProduction{.colony = place}}).ok());
        const int left = treasury(*t.host, 1);
        INFO("he has " << left << " BC left");
        REQUIRE(left < 1900);
        CHECK(told(guest) == std::pair{kDemandsMoney, left});
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::AnswerEmpire{.empire = 2, .accept = true}}).ok());
        CHECK(treasury(*t.host, 1) == 0);
        CHECK(treasury(*t.host, 2) == 1000 + left);
        plays_again(*t.host);
    }
    SECTION("a demand of which nothing is left when he sits down: nobody comes") {
        TwoTables t(data, 2, {1});
        message_about_money(*t.host, kDemandsMoney, 500, 1000, 0);
        first_is_done(*t.host);
        app::Session& guest = t.player(1);
        REQUIRE(app::sit_down_far(guest).empty());
        CHECK(told(guest).first == 0);
        CHECK(state_of(*t.host->save).players.u8_of(2, kMessageByte, 1) == 0);
    }
    SECTION("nothing is left of a demand while he sits there: the message is read as at one computer") {
        TwoTables t(data, 2, {1});
        first_is_done(*t.host);
        app::Session& guest = t.player(1);
        REQUIRE(app::sit_down_far(guest).empty());
        // As if his last money had gone in this turn: sitting down has settled what waited before.
        message_about_money(*t.host, kDemandsMoney, 500, 1000, 0);
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
        CHECK(told(guest).first == 0);
        CHECK(state_of(*t.host->save).players.u8_of(2, kMessageByte, 1) == 0);
        REQUIRE_FALSE(t.host->journal.empty());
        const sim::Command read{.player = 1, .order = sim::ReadReport{.kind = Kind::message, .number = 2}};
        CHECK(t.host->journal.back() == "35060 " + sim::to_text(read));
        CHECK(treasury(*t.host, 2) == 1000);
        plays_again(*t.host);
    }
}

// ---- the build screen's own design ----

namespace {

// Both tables with simple battles, begun the original's way: the build screen makes the design of the largest class.
void with_simple_battles(TwoTables& t) {
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        next->header.raw[save::kTacticalOffOffset] = 1;
        s->save = std::move(next);
        std::erase(s->sidecar->options, std::string{"fix.design.largest_class_simple"});
        s->sidecar->options.emplace_back(sim::kOriginalWays);
    }
}

// The person at the other computer sits, with a colony of his.
std::uint16_t sits_with_colony(TwoTables& t) {
    first_is_done(*t.host);
    app::Session& guest = t.player(1);
    REQUIRE(app::sit_down_far(guest).empty());
    const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != guest.save->colonies.end());
    guest.undo.observe(guest);
    return static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
}

std::vector<int> largest_design(const save::SaveFile& game) {
    constexpr int kFirst = 0x326 + 5 * 99;
    const sim::TurnState state = state_of(game);
    std::vector<int> out;
    for (int k = 0; k < 99; ++k) {
        out.push_back(state.players.u8(1, kFirst + k));
    }
    return out;
}

}  // namespace

TEST_CASE("one door: opening a build screen ends no undo (#2136)", "[app][one-door][undo]") {
    constexpr std::size_t kTax = 0x31;
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-build-screen"), 2, {1});
    with_simple_battles(t);
    const std::uint16_t colony = sits_with_colony(t);
    app::Session& guest = t.player(1);
    const auto tax = [&t] { return int{t.host->save->players[1].raw[kTax]}; };
    const auto start = largest_design(*t.host->save);
    const int first = tax();
    for (const std::uint8_t percent : {std::uint8_t{30}, std::uint8_t{40}}) {
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok());
        guest.undo.observe(guest);
    }
    REQUIRE(guest.undo.size() == 2);
    (void)app::open_build_screen(guest, colony);
    guest.undo.observe(guest);
    const auto shown = largest_design(*t.host->save);
    REQUIRE(shown != start);  // the screen has made its design
    CHECK(guest.undo.size() == 2);
    for (const int back : {30, first}) {
        REQUIRE(guest.undo.take_back(guest) == app::UndoWhat::tax);
        guest.undo.observe(guest);
        CHECK(tax() == back);
        CHECK(int{guest.save->players[1].raw[kTax]} == back);
        CHECK(largest_design(*t.host->save) == shown);  // the screen's own step stays
        CHECK(largest_design(*guest.save) == shown);
    }
    CHECK(guest.undo.size() == 0);
    plays_again(*t.host);
}

TEST_CASE("one door: looking through many build screens gives one order (#2137)", "[app][one-door][undo]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-many-screens"), 2, {1});
    with_simple_battles(t);
    const std::uint16_t colony = sits_with_colony(t);
    app::Session& guest = t.player(1);
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
    guest.undo.observe(guest);
    const std::size_t lines = t.host->journal.size();
    for (int n = 0; n < 2100; ++n) {  // more than the orders he has in a turn
        guest.shown_colony = static_cast<std::uint16_t>(n % 100);
        (void)app::open_build_screen(guest, colony);
        guest.undo.observe(guest);
    }
    CHECK(t.host->journal.size() == lines + 1);
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = 40}}).ok());
    guest.undo.observe(guest);
    const auto shown = largest_design(*t.host->save);
    CHECK(guest.undo.take_back(guest) == app::UndoWhat::tax);
    const std::uint32_t before = guest.door->number();
    CHECK(guest.undo.take_back(guest) == app::UndoWhat::tax);
    CHECK(guest.door->number() - before <= 2);  // back, and one design
    CHECK(largest_design(*t.host->save) == shown);
    plays_again(*t.host);
}

TEST_CASE("one door: a note of a new colony is used once, and a lost plan is forgotten there (#2083, #2085)",
          "[app][one-door][hotseat][build-lists]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-new-colony");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    t.end_seat(1);
    t.end_turn();
    app::Session& guest = t.player(1);
    guest.comforts.build_lists = true;
    guest.build_lists = {{.name = "all", .start = BuildListStart::every, .items = {kListHousing}}};
    // The one computer has the same list, or its colony would not get what the other computer's gets.
    t.one->comforts.build_lists = true;
    t.one->build_lists = guest.build_lists;
    const auto own = [](const app::Session& s) {
        return static_cast<std::uint16_t>(std::ranges::find(s.save->colonies, std::uint8_t{1}, &save::Colony::owner) -
                                          s.save->colonies.begin());
    };
    const std::uint16_t of_game = own(*t.host);
    REQUIRE(of_game < t.host->save->colonies.size());
    const BuildWait note{.empire = 1, .colony = of_game, .items = {}, .new_colony = true};
    const auto notes = [](const app::Session& s) {
        return std::ranges::count_if(s.build_waits, [](const BuildWait& w) { return w.new_colony; });
    };
    t.host->build_waits = {note};
    t.one->build_waits = {note};
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    CHECK(notes(guest) == 0);
    // His computer numbers the colonies its own way: the one of the note is looked for by the game's number.
    std::size_t at_his = 0;
    for (; at_his < guest.save->colonies.size(); ++at_his) {
        const auto game =
            save::colony_of_game(t.host->person_numbers.at(1), *t.host->save, static_cast<std::uint16_t>(at_his));
        if (guest.save->colonies[at_his].owner == 1 && game && *game == of_game) {
            break;
        }
    }
    REQUIRE(at_his < guest.save->colonies.size());
    const auto& queue = guest.save->colonies[at_his].queue;
    CHECK(std::ranges::find(queue, kListHousing) != queue.end());

    // An order taken back brings the note back to the computer that decides; he sits down again in the same turn.
    guest.undo.observe(guest);
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = 30}}).ok());
    guest.undo.observe(guest);
    REQUIRE(guest.undo.take_back(guest).has_value());
    // A plan of a colony that is not his is forgotten when he sits down, too.
    guest.build_waits.push_back({.empire = 1, .colony = 249, .items = {kListHousing}});
    REQUIRE(app::sit_down_far(guest).empty());
    CHECK(notes(guest) == 0);
    CHECK(std::ranges::none_of(guest.build_waits, [](const BuildWait& w) { return w.colony == 249; }));

    // At one computer a second sitting of the same turn drops it, too.
    t.end_seat(1);
    t.end_turn();
    t.sit(0);
    t.host->build_waits = {{.empire = 0, .colony = own(*t.host), .items = {}, .new_colony = true}};
    t.one->build_waits = t.host->build_waits;
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    CHECK(notes(*t.host) == 0);
}

// ---- looks and undo ----

TEST_CASE("one door: an undo asks for every look only once more (#2268)", "[app][one-door][undo]") {
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-looks"), 2, {1});
    const std::uint16_t colony = sits_with_colony(t);
    app::Session& guest = t.player(1);
    const auto look = [&] {
        app::note_colony_opened(guest, colony);
        app::clear_colony_notice(guest, colony);
    };
    look();
    const auto looked = bytes_of(*t.host->save);
    for (const std::uint8_t percent : {std::uint8_t{30}, std::uint8_t{40}}) {
        REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok());
        guest.undo.observe(guest);
        for (int n = 0; n < 100; ++n) {
            look();
        }
    }
    REQUIRE(guest.undo.size() == 2);
    for (int n = 0; n < 2; ++n) {
        const std::uint32_t before = guest.door->number();
        CHECK(guest.undo.take_back(guest) == app::UndoWhat::tax);
        const std::uint32_t asked = guest.door->number() - before;
        INFO("requests of one U: " << asked);
        CHECK(asked <= 3);  // back, the colony opened and its notice read
    }
    CHECK(bytes_of(*t.host->save) == looked);
}

TEST_CASE("one door: the colonists left in hand are found again after an undo (#2259)", "[app][one-door][undo]") {
    constexpr int kPeople = 0x0A, kPeopleList = 0x0C;
    TwoTables t(test::make_galaxy_data("openmoo2-one-door-hand"), 2, {1});
    auto next = std::make_shared<save::SaveFile>(*t.host->save);
    sim::TurnState state = state_of(*next);
    for (int colony = 0; colony < state.num_colonies; ++colony) {  // two farmers and a worker in each of his colonies
        const std::uint32_t kind = state.colonies.u32(colony, kPeopleList) & 0x7FU;
        for (int k = 0; k < 3 && state.colonies.i8(colony, 0) == 1; ++k) {
            state.colonies.w8(colony, kPeople, 3);
            state.colonies.w32(colony, kPeopleList + 4 * k, kind | 0x200U | (k == 2 ? 1U << 7 : 0U));
        }
    }
    REQUIRE_FALSE(save::apply_turn_state(*next, state, "one door").has_value());
    t.host->save = std::move(next);
    const std::uint16_t his = sits_with_colony(t);
    app::Session& guest = t.player(1);
    app::calculate_colony(guest, his);
    // The colony has another number in the game.
    const std::uint16_t place = save::colony_of_game(t.host->person_numbers.at(1), *t.host->save, his).value();
    const auto start = t.host->save;
    const auto left = save::with_colonists_put_back(*start, *app::play_rules(*t.host), 1, place, 2, "one door");
    REQUIRE(left.has_value());
    REQUIRE(left->colonies[place].raw != start->colonies[place].raw);
    REQUIRE(
        app::issue_command(guest, {.player = 1, .order = sim::MoveColonists{.colony = his, .pop = 0, .job = 1}}).ok());
    guest.undo.observe(guest);
    app::leave_colonists_in_hand(guest, his, 0);  // the workers
    guest.undo.observe(guest);
    REQUIRE(guest.undo.take_back(guest) == app::UndoWhat::colonists);
    CHECK(t.host->save->colonies[place].raw == left->colonies[place].raw);
    CHECK(t.host->save->players[1].raw == left->players[1].raw);
}
