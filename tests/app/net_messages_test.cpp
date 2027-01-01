// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The messages of a network game as bytes (#1971, docs/design/network-messages.md section 3): each comes back as it
// was, nothing outside its limits is taken, and no change of a byte does more than end in an error.
#include "openmoo2/app/net_messages.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;
using app::NetKind;
using net::Bytes;

namespace {

const std::string kSum(64, 'a');

app::GameList some_list() {
    return {.version = "1.2.3",
            .build = "3f2a91c04d",
            .ruleset = "classic-1.31",
            .rules_hash = kSum,
            .mods = {{.id = "example.busy-yards", .version = "1.0.0", .sha256 = kSum}, {.id = "a.b", .version = "2"}},
            .campaign = app::ListedPart{.id = "example.story", .version = "1.1.0", .sha256 = kSum},
            .data_number = kSum,
            .options = {"fix.turn.order_of_people", "opt.newgame.room_for_ships"},
            .game_rules_hash = kSum};
}

std::vector<std::uint8_t> some_copy(std::uint8_t salt, std::size_t size = 40000) {
    std::vector<std::uint8_t> out(size);
    for (std::size_t n = 0; n < size; n += 37) {
        out[n] = static_cast<std::uint8_t>(n % 251 + 1);
    }
    out[100] = salt;
    return out;
}

std::pair<std::uint16_t, std::uint16_t> techs(std::uint16_t gets, std::uint16_t gives) {
    return {gets, gives};
}

// Every field has another value than a new one, so that one that is forgotten is seen.
app::Answer full_answer() {
    app::Answer a;
    a.number = 77;
    a.code = app::Answer::Code::refused;
    sim::CommandResult& r = a.result;
    r.refusal = sim::CommandRefusal::cannot_afford;
    r.message = "colony 3: 40 BC are missing";
    r.bc = -40;
    r.rest = sim::CommandRefusal::job_full;
    r.production = 5;
    r.answer = 1;
    r.reply = 301;
    r.offer_kind = 4;
    r.offer_bc = 100;
    r.offer_tech = 17;
    r.offer_star = 9;
    r.offer_tribute = 10;
    r.technologies = {{.ship = 0xFFFF, .app = 0}, {.ship = 12, .app = 44}};
    r.offer_heading = 1;
    r.reply_wording = 0xDEADBEEF;
    r.offer_wording = 2;
    r.farewell_wording = 3;
    r.exchange_lines = std::vector{techs(4, 5), techs(6, 0)};
    r.exchange_lines_gone = {8};
    r.treaty_kept = true;
    a.drew = a.all_done = a.first_time = true;
    a.copy = some_copy(1);
    app::SeatNews news{.first_look = true, .reports_open = true};
    news.news.invaders = sim::InvaderNotice{.room = true, .line = 4};
    app::NewsTold told;
    told.item.slot = told.item.kind = 9;
    told.item.intro_entry = 12;
    told.item.story_entry = 14;
    told.item.args = {.subject = 2,
                      .second = 3,
                      .colony = 4,
                      .n1 = -5,
                      .n2 = 6,
                      .field = 7,
                      .leader_empire = 1,
                      .leader_record = 8,
                      .star = 10,
                      .tech1 = 11,
                      .tech2 = 12};
    told.names = {.subject_race = "Some",
                  .second_race = "Others",
                  .leader_of_empire = "Ruler",
                  .leader_record = "Pilot",
                  .star = "Star",
                  .colony_star = "Home\xE4",
                  .colony_place = 3};
    told.ranking = {"First", "Second"};
    news.news.items = {told};
    news.reports = {
        "\x01"
        "1|2|Star|Race"};
    news.new_ships = {
        .command_points = -3, .command_used = 9, .income = 12, .leaving = {{.ship = 3, .star = 4, .order = 1005}}};
    a.news = news;
    app::TalkOffer talk{.talks = false, .dislikes = true, .refusal_message = 9, .entry_count = 3};
    talk.messages = {1, 2, 3, 4, 5, 6, 7, 8};
    talk.enabled = {true, false, true, false, true, false, true, true};
    talk.treaty_enabled = {true, false, false, true, true};
    talk.break_enabled = {false, true, false, false, true};
    talk.offers.demand[8] = talk.offers.gift[4] = true;
    talk.offers.demand_empires[1] = {3, 4};
    talk.offers.demand_techs = {5, 6};
    talk.offers.gift_techs = {7};
    talk.offers.gift_money = {50, 100};
    talk.offers.demand_systems = {8};
    talk.offers.gift_systems = {9, 10};
    talk.offers.exchange = {techs(11, 12)};
    talk.request_techs = {13, 14};
    a.talk = talk;
    return a;
}

void same_answer(const app::Answer& a, const app::Answer& b) {
    CHECK(a.number == b.number);
    CHECK(a.code == b.code);
    const sim::CommandResult &r = a.result, &s = b.result;
    CHECK(r.refusal == s.refusal);
    CHECK(r.message == s.message);
    CHECK(r.bc == s.bc);
    CHECK(r.rest == s.rest);
    CHECK(r.production == s.production);
    CHECK(r.answer == s.answer);
    CHECK(r.reply == s.reply);
    CHECK(r.offer_kind == s.offer_kind);
    CHECK(r.offer_bc == s.offer_bc);
    CHECK(r.offer_tech == s.offer_tech);
    CHECK(r.offer_star == s.offer_star);
    CHECK(r.offer_tribute == s.offer_tribute);
    CHECK(r.technologies == s.technologies);
    CHECK(r.offer_heading == s.offer_heading);
    CHECK(r.reply_wording == s.reply_wording);
    CHECK(r.offer_wording == s.offer_wording);
    CHECK(r.farewell_wording == s.farewell_wording);
    CHECK(r.exchange_lines == s.exchange_lines);
    CHECK(r.exchange_lines_gone == s.exchange_lines_gone);
    CHECK(r.treaty_kept == s.treaty_kept);
    CHECK(a.drew == b.drew);
    CHECK(a.all_done == b.all_done);
    CHECK(a.first_time == b.first_time);
    CHECK(a.copy == b.copy);
    CHECK(a.talk == b.talk);
    REQUIRE(a.news.has_value() == b.news.has_value());
    if (!a.news) {
        return;
    }
    const app::SeatNews &n = *a.news, &m = *b.news;
    CHECK(n.first_look == m.first_look);
    CHECK(n.reports_open == m.reports_open);
    CHECK(n.reports == m.reports);
    REQUIRE(n.news.invaders.has_value() == m.news.invaders.has_value());
    CHECK(n.news.invaders->room == m.news.invaders->room);
    CHECK(n.news.invaders->line == m.news.invaders->line);
    REQUIRE(n.news.items.size() == m.news.items.size());
    for (std::size_t k = 0; k < n.news.items.size(); ++k) {
        const app::NewsTold &x = n.news.items[k], &y = m.news.items[k];
        CHECK(x.item.slot == y.item.slot);
        CHECK(x.item.kind == y.item.kind);
        CHECK(x.item.intro_entry == y.item.intro_entry);
        CHECK(x.item.story_entry == y.item.story_entry);
        CHECK(x.item.args == y.item.args);
        CHECK(x.names == y.names);
        CHECK(x.ranking == y.ranking);
    }
    CHECK(n.new_ships.command_points == m.new_ships.command_points);
    CHECK(n.new_ships.command_used == m.new_ships.command_used);
    CHECK(n.new_ships.income == m.new_ships.income);
    REQUIRE(n.new_ships.leaving.size() == m.new_ships.leaving.size());
    CHECK(n.new_ships.leaving[0].ship == m.new_ships.leaving[0].ship);
    CHECK(n.new_ships.leaving[0].star == m.new_ships.leaving[0].star);
    CHECK(n.new_ships.leaving[0].order == m.new_ships.leaving[0].order);
}

// A question with a value in every field, also in those its window does not show.
app::BattleQuestion full_question(app::BattleQuestion::Kind kind) {
    app::BattleQuestion q;
    q.kind = kind;
    q.star = 3;
    q.human = 1;
    q.choice = {.colony = 5,
                .attacker = 1,
                .stage = 2,
                .bombs = 7,
                .troops = 8,
                .converter = true,
                .attackers = {1, 2, 3, 4},
                .defenders = {5, 6, 7, 8},
                .mind_control = sim::MindControlRefusal::officer};
    q.colony = 6;
    q.attacker = 2;
    q.won = true;
    q.defender = 1;
    q.summary = {.attacker = 12,
                 .defender = 1,
                 .star = 3,
                 .colony = 6,
                 .planet = 9,
                 .result = -1,
                 .extra_class = 6,
                 .extra_alive = false,
                 .flags_start = 3,
                 .flags_end = 1};
    q.summary.attacker_start[5] = 4;
    q.summary.defender_killed[0] = 2;
    q.after_notice = true;
    q.told = true;
    q.replay.attacker.fill(3);
    q.replay.defender.fill(4);
    q.replay.seed = 0x5EC2E7;
    q.replay.screen_seed = 0x5EC2E8;
    q.replay.techs = {1, 2, 3, 4};
    q.replay.tech_count = 4;
    q.replay.planet = 11;
    q.film = {.kind = sim::BattleFilm::Kind::colony_devoured, .empire = 1, .officer = true, .techs = {5}};
    q.message = 44;
    q.record.fill(6);
    q.techs = {21, 22};
    q.colony_told =
        app::ColonyTold{.buildings = 9, .shield = 0x17, .job = 2, .better_tanks = true, .better_infantry = false};
    q.ground_told = std::array<app::GroundTold, 2>{
        app::GroundTold{.officer = "Some Officer", .ship_officer = true, .level = 3, .better_infantry = true},
        app::GroundTold{.better_tanks = true}};
    q.council = {.candidate = {2, 4},
                 .candidate_votes = {9, 8},
                 .tally = {12, 8},
                 .total = 30,
                 .weight = 4,
                 .stardate = 35250,
                 .voters = {{.empire = 3, .votes = 3, .vote = 1}, {.empire = 1, .votes = 4}}};
    return q;
}

// Reads whatever this is as that kind of message.
std::string error_of(NetKind kind, const Bytes& bytes) {
    app::CopyMemory memory{.last = some_copy(0)};
    const auto of = [](const auto& read) { return read ? std::string{} : read.error(); };
    switch (kind) {
        case NetKind::hello:
            return of(app::read_hello(bytes));
        case NetKind::list:
            return of(app::read_list(bytes));
        case NetKind::seat:
            return of(app::read_seat(bytes));
        case NetKind::request:
        case NetKind::own_lines:
            return of(app::read_request(bytes, kind));
        case NetKind::answer:
            return of(app::read_answer(bytes, memory));
        case NetKind::question:
            return of(app::read_question(bytes, memory));
        case NetKind::reply:
            return of(app::read_reply(bytes));
        case NetKind::turn:
            return of(app::read_turn(bytes));
        case NetKind::room:
            return of(app::read_room(bytes));
        case NetKind::choice:
            return of(app::read_choice(bytes));
    }
    return "no such kind";
}

Bytes made(app::NetBytes bytes) {
    INFO((bytes ? std::string{} : bytes.error()));
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

// A room with every field, and a choice with a race of one's own.
app::RoomWord some_room() {
    using Who = app::RoomWord::Who;
    return {.seats = {{.number = 0, .who = Who::host, .chosen = true, .name = "ANNA", .race_picture = 4, .banner = 2},
                      {.number = 2,
                       .who = Who::gone,
                       .chosen = true,
                       .name = "BEN",
                       .race = "OWN",
                       .race_picture = 12,
                       .banner = 7},
                      {.number = 3, .who = Who::here}},
            .you = 3,
            .computers = 4,
            .game = app::RoomWord::Game{.settings = {.difficulty = 4,
                                                     .galaxy_size = 3,
                                                     .galaxy_age = 2,
                                                     .players = 13,
                                                     .tech_level = 2,
                                                     .random_events = false,
                                                     .antarans = false,
                                                     .random_players = true},
                                        .race_changes = {"race.stat_cost 0 1 3", "race.stat_cost 8 2 -4"}},
            .letters = DataLanguage::italian,
            .heard = 9,
            .verdict = app::GameToBe::Verdict::no_seat};
}
app::ChoiceWord some_choice() {
    app::ChoiceWord out{.number = 7,
                        .chosen = {.race = 12, .ruler_name = "BEN", .banner = 7, .custom_name = "OWN"},
                        .letters = DataLanguage::german};
    out.chosen.custom_picks.emplace();
    (*out.chosen.custom_picks)[0] = 6;
    (*out.chosen.custom_picks)[15] = -1;
    (*out.chosen.custom_picks)[30] = 1;
    return out;
}

// One message of each kind and form.
std::vector<std::pair<NetKind, Bytes>> all_messages() {
    std::vector<std::pair<NetKind, Bytes>> out;
    out.emplace_back(NetKind::hello, made(app::write_hello({.version = "1.2.3", .build = "3f2a91c04d"})));
    out.emplace_back(NetKind::list, made(app::write_list(some_list())));
    out.emplace_back(NetKind::seat, made(app::write_seat({.empire = sim::PlayerId{4},
                                                          .secret = {1, 2, 3},
                                                          .played = {35010, 35020},
                                                          .turn = app::TurnWord{.stardate = 35020, .heard = 7}})));
    out.emplace_back(NetKind::reply, made(app::write_reply({.number = 3, .answer = {-1, 249}})));
    out.emplace_back(NetKind::turn,
                     made(app::write_turn({.stardate = 35010, .running = true, .missing = {1, 2}, .seconds = 90})));
    out.emplace_back(NetKind::room, made(app::write_room(some_room())));
    out.emplace_back(NetKind::choice, made(app::write_choice(some_choice())));
    using Kind = app::ScreenMark::Kind;
    const app::OwnLines own{
        .log = {"3 event none 0 a line", ""}, .notes = {"@1"}, .waits = {"w"}, .scouts = {"s", "t"}};
    for (const app::Request& r : std::vector<app::Request>{
             {.number = 1, .what = app::Request::Sit{.game = 7, .stardate = 35010}},
             {.number = 2, .what = app::Request::Order{.text = "tax 1 20"}},
             {.number = 3, .what = app::Request::Preview{.text = "propose 1 2 7 0"}},
             {.number = 4, .what = app::Request::Talk{.other = 3}},
             {.number = 5,
              .what = app::Request::Mark{.mark = {.kind = Kind::home_star, .number = 6, .value = 7, .name = "Home"}}},
             {.number = 6, .what = app::Request::Back{.to = 4}},
             {.number = 7, .what = app::Request::Keep{.own = own}},
             {.number = 8, .what = app::Request::Done{.own = own}}}) {
        out.emplace_back(app::kind_of(r), made(app::write_request(r)));
    }
    app::CopyMemory memory;
    out.emplace_back(NetKind::answer, made(app::write_answer(full_answer(), memory)));
    out.emplace_back(NetKind::answer, made(app::write_answer({.number = 5}, memory)));
    for (int kind = 0; kind <= static_cast<int>(app::BattleQuestion::Kind::council); ++kind) {
        auto q = std::make_shared<app::BattleQuestion>(full_question(static_cast<app::BattleQuestion::Kind>(kind)));
        app::CopyMemory own_memory;
        out.emplace_back(
            NetKind::question,
            made(app::write_question({.number = 9, .asked = {.question = q, .copy = some_copy(3, 900)}}, own_memory)));
    }
    return out;
}

}  // namespace

TEST_CASE("network messages: what comes before the game comes back as it was (#1971)", "[app][net]") {
    const app::Hello hello{.version = "1.2.3", .build = "3f2a91c04d"};
    const auto said = app::read_hello(made(app::write_hello(hello)));
    REQUIRE(said.has_value());
    CHECK(*said == hello);
    const auto list = app::read_list(made(app::write_list(some_list())));
    REQUIRE(list.has_value());
    CHECK(*list == some_list());
    CHECK(app::read_list(made(app::write_list({}))).has_value());
    const app::SeatWord seat{.empire = sim::PlayerId{4},
                             .secret = {1, 2, 3},
                             .played = {35010, 35030},
                             .turn = app::TurnWord{.stardate = 35030, .heard = 9}};
    const auto sat = app::read_seat(made(app::write_seat(seat)));
    REQUIRE(sat.has_value());
    CHECK(*sat == seat);
    const app::TurnWord turn{.game = 7,
                             .stardate = 35010,
                             .running = true,
                             .missing = {1, 2},
                             .playing = std::uint8_t{1},
                             .asked = std::uint8_t{2},
                             .gone = {4},
                             .stand_in = {3},
                             .fallen = {5},
                             .seconds = 90,
                             .gathers = true};
    const auto told = app::read_turn(made(app::write_turn(turn)));
    REQUIRE(told.has_value());
    CHECK(*told == turn);
    const app::NetReply reply{.number = 3, .answer = {-1, 249}};
    const auto answered = app::read_reply(made(app::write_reply(reply)));
    REQUIRE(answered.has_value());
    CHECK(*answered == reply);
}

TEST_CASE(
    "network messages: the room and a choice come back as they were, and what no page could show is refused (#2877)",
    "[app][net]") {
    const auto room = app::read_room(made(app::write_room(some_room())));
    REQUIRE(room.has_value());
    CHECK(*room == some_room());
    app::RoomWord plain = some_room();
    plain.game.reset();
    const auto made_already = app::read_room(made(app::write_room(plain)));
    REQUIRE(made_already.has_value());
    CHECK(*made_already == plain);
    const auto choice = app::read_choice(made(app::write_choice(some_choice())));
    REQUIRE(choice.has_value());
    CHECK(choice->number == 7);
    CHECK(choice->letters == DataLanguage::german);
    CHECK(choice->chosen.race == 12);
    CHECK(choice->chosen.banner == 7);
    CHECK(choice->chosen.ruler_name == "BEN");
    CHECK(choice->chosen.custom_name == "OWN");
    CHECK(choice->chosen.custom_picks == some_choice().chosen.custom_picks);

    // A name is cut and cleaned where it is written, and refused where it is read.
    app::RoomWord odd = some_room();
    odd.seats[0].name = std::string(100, 'A');
    odd.seats[1].name = "B\nN";
    const auto cleaned = app::read_room(made(app::write_room(odd)));
    REQUIRE(cleaned.has_value());
    CHECK(cleaned->seats[0].name == std::string(64, 'A'));
    CHECK(cleaned->seats[1].name == "B?N");
    app::ChoiceWord bad = some_choice();
    bad.chosen.ruler_name = "B\x01";
    CHECK_FALSE(app::write_choice(bad).has_value());
    bad.chosen.ruler_name = std::string(65, 'A');
    CHECK_FALSE(app::write_choice(bad).has_value());

    // Numbers of other tables, and lines that are none, do not get into the sheet of a race.
    const auto refused = [](app::RoomWord word) { return !app::read_room(made(app::write_room(word))).has_value(); };
    for (const std::vector<std::string>& lines : {std::vector<std::string>{"economy.building_cost 0 7 45"},
                                                  {"race.stat_cost"},
                                                  {"race.stat_cost 0 1 3 4"},
                                                  {"race.stat_cost 1 1 3", "race.stat_cost 0 1 3"}}) {
        app::RoomWord other = some_room();
        other.game->race_changes = lines;
        CAPTURE(lines.front());
        CHECK(refused(other));
    }
    app::RoomWord without_him = some_room();
    without_him.you = 5;
    CHECK(refused(without_him));
}

TEST_CASE("network messages: a program of another version is understood as far as its name (#1971)", "[app][net]") {
    Bytes later = made(app::write_hello({.form = app::kNetForm + 1, .version = "9.0.0", .build = "ffff"}));
    later.push_back(17);  // what it says behind that, nobody here knows
    const auto hello = app::read_hello(later);
    REQUIRE(hello.has_value());
    CHECK(hello->version == "9.0.0");
    // Of this version nothing may follow.
    Bytes same = made(app::write_hello({.version = "1.0.0"}));
    same.push_back(17);
    CHECK_FALSE(app::read_hello(same).has_value());
    // No free text in it: it stands in a sentence for the player.
    for (const std::string& words : {std::string{"9.9. Update: here"}, std::string{"1.0/x"}, std::string{"a b"}}) {
        CHECK_FALSE(app::write_hello({.version = words}).has_value());
        CHECK_FALSE(app::write_hello({.version = "1.0.0", .build = words}).has_value());
        Bytes said = made(app::write_hello({.version = std::string(words.size(), 'x')}));
        std::ranges::copy(words, said.begin() + 14);
        CHECK_FALSE(app::read_hello(said).has_value());
    }
    CHECK_FALSE(app::read_hello(Bytes{'H', 'T', 'T', 'P', '/', '1', '.', '1', 0, 0, 0, 0}).has_value());
}

TEST_CASE("network messages: a list has nothing that could look like something else (#1971)", "[app][net]") {
    const auto refused = [](auto change) {
        app::GameList list = some_list();
        change(list);
        return !app::write_list(list).has_value();
    };
    CHECK(refused([](app::GameList& l) { l.version = "1.0 <b>"; }));
    CHECK(refused([](app::GameList& l) { l.mods[0].id = "C:\\Users\\somebody\\mod"; }));
    CHECK(refused([](app::GameList& l) { l.mods[0].id = "home/somebody"; }));
    CHECK(refused([](app::GameList& l) { l.data_number = "12"; }));
    CHECK(refused([](app::GameList& l) { l.rules_hash[3] = 'G'; }));
    CHECK(refused([](app::GameList& l) { l.mods.resize(201); }));
    // As many as the window lists are taken (#2157).
    app::GameList full = some_list();
    full.mods.resize(200, full.mods.front());
    const auto taken = app::write_list(full);
    REQUIRE(taken.has_value());
    CHECK(app::read_list(*taken).has_value());
    // The reader refuses the same: a sign in the version changed on its way.
    Bytes bytes = made(app::write_list(some_list()));
    REQUIRE(app::read_list(bytes).has_value());
    bytes[5] = ' ';
    CHECK_FALSE(app::read_list(bytes).has_value());
}

TEST_CASE("network messages: requests come back as they were (#1971)", "[app][net]") {
    const auto back = [](const app::Request& r) {
        auto read = app::read_request(made(app::write_request(r)), app::kind_of(r));
        INFO((read ? std::string{} : read.error()));
        REQUIRE(read.has_value());
        CHECK(read->number == r.number);
        CHECK(read->what.index() == r.what.index());
        return std::move(*read);
    };
    using R = app::Request;
    const auto sit = std::get<R::Sit>(back({.number = 1, .what = R::Sit{.game = 7, .stardate = 35010}}).what);
    CHECK(sit.game == 7);
    CHECK(sit.stardate == 35010);
    CHECK(std::get<R::Order>(back({.number = 2, .what = R::Order{.text = "tax 1 20"}}).what).text == "tax 1 20");
    CHECK(std::get<R::Preview>(back({.number = 2, .what = R::Preview{.text = "x"}}).what).text == "x");
    CHECK(std::get<R::Talk>(back({.number = 2, .what = R::Talk{.other = 200}}).what).other == 200);
    CHECK(std::get<R::Back>(back({.number = 2, .what = R::Back{.to = 0xFFFFFFFF}}).what).to == 0xFFFFFFFF);
    const app::ScreenMark mark{.kind = app::ScreenMark::Kind::home_star, .number = 6, .value = 7, .name = "Home\xE4"};
    CHECK(std::get<R::Mark>(back({.number = 2, .what = R::Mark{.mark = mark}}).what).mark == mark);
    app::OwnLines own{.log = {"3 event none 0 a\x02line", ""}, .notes = {"@1"}, .waits = {"w"}, .scouts = {"s", "t"}};
    CHECK(std::get<R::Keep>(back({.number = 2, .what = R::Keep{.own = own}}).what).own == own);
    CHECK(std::get<R::Done>(back({.number = 2, .what = R::Done{.own = own}}).what).own == own);

    // What no order and no name can be is refused by the computer that decides, as without a line: it goes empty.
    CHECK(std::get<R::Order>(back({.number = 2, .what = R::Order{.text = std::string(20000, 'x')}}).what).text.empty());
    CHECK(std::get<R::Order>(back({.number = 2, .what = R::Order{.text = "a\nb"}}).what).text.empty());
    CHECK(std::get<R::Mark>(back({.number = 2, .what = R::Mark{.mark = {.name = "\x01"}}}).what).mark.name.empty());
    // The largest order goes as it is.
    const std::string most(sim::kMostOrderText, 'y');
    CHECK(std::get<R::Order>(back({.number = 2, .what = R::Order{.text = most}}).what).text == most);
    // Too many lines: the oldest messages of the log go, everything else stays.
    own.log.assign(9000, std::string(300, 'l'));
    own.log.back() = "the last one";
    const app::OwnLines kept = std::get<R::Done>(back({.number = 2, .what = R::Done{.own = own}}).what).own;
    CHECK(kept.log.size() < 8192);
    CHECK(kept.log.size() > 5000);
    CHECK(kept.log.back() == "the last one");
    CHECK(kept.scouts == own.scouts);
    // A request in a message of the other kind: it would slip under the other limit.
    CHECK_FALSE(app::read_request(made(app::write_request({.what = R::Sit{}})), NetKind::own_lines).has_value());
    CHECK_FALSE(app::read_request(made(app::write_request({.what = R::Keep{}})), NetKind::request).has_value());
}

TEST_CASE("network messages: an answer comes back with every field (#1971)", "[app][net]") {
    app::CopyMemory here, there;
    const app::Answer first = full_answer();
    const Bytes bytes = made(app::write_answer(first, here));
    const auto read = app::read_answer(bytes, there);
    INFO((read ? std::string{} : read.error()));
    REQUIRE(read.has_value());
    same_answer(first, *read);
    // The next copy goes as what has changed.
    app::Answer second{.number = 78, .copy = some_copy(9)};
    const Bytes less = made(app::write_answer(second, here));
    CHECK(less.size() < 200);
    CHECK(less.size() < bytes.size() / 5);
    const auto next = app::read_answer(less, there);
    REQUIRE(next.has_value());
    CHECK(next->copy == second.copy);
    // An answer without a copy leaves the last one as it is, one of another size does not matter.
    CHECK(app::read_answer(made(app::write_answer({.number = 79}, here)), there)->copy.empty());
    for (const std::size_t size : {std::size_t{39000}, std::size_t{52000}, std::size_t{1}}) {
        const app::Answer other{.number = 80, .copy = size == 1 ? std::vector<std::uint8_t>{7} : some_copy(4, size)};
        const auto got = app::read_answer(made(app::write_answer(other, here)), there);
        REQUIRE(got.has_value());
        CHECK(got->copy == other.copy);
    }
    // Whoever does not have the last copy cannot be given a wrong game.
    app::CopyMemory nobody;
    const Bytes change = made(app::write_answer({.number = 81, .copy = {8}}, here));
    const auto unknown = app::read_answer(made(app::write_answer({.number = 82, .copy = some_copy(5)}, here)), nobody);
    CHECK((!unknown || unknown->copy == some_copy(5)));
    // One that is too large is not sent, and the memory stays.
    const auto before = here.last;
    CHECK_FALSE(app::write_answer({.copy = std::vector<std::uint8_t>(app::kMostCopy + 1, 1)}, here).has_value());
    CHECK(here.last == before);
}

TEST_CASE("network messages: a box of the turn is numbers and names, never a sentence (#1971)", "[app][net]") {
    const auto writes = [](const std::string& box) {
        app::CopyMemory memory;
        app::Answer a{.number = 1};
        a.news = app::SeatNews{.reports = {box}};
        return app::write_answer(a, memory).has_value();
    };
    CHECK(
        writes("\x01"
               "1|2|Star|Race"));
    CHECK(
        writes("\x01"
               "1|2|Espa|a_Race"));
    CHECK(
        writes("\x01"
               "2|2|Star_Leader"));
    CHECK(
        writes("\x01"
               "3|12"));  // spies who left (#2216)
    for (const std::string& box : {std::string{"Read this."}, std::string{"\x01Read this."},
                                   std::string{"\x01"
                                               "1|2|Star"},
                                   std::string{"\x01"
                                               "3|2|Star|Race"},
                                   std::string{"\x01"
                                               "3|"},
                                   std::string{"\x01"
                                               "3|1 Read this."},
                                   std::string{}}) {
        INFO(box);
        CHECK_FALSE(app::is_lost_planet_box(box));
        CHECK_FALSE(writes(box));
    }
}

// A question is sent field by field: what its window does not show stays at home, whatever stands in it.
TEST_CASE("network messages: a question has what its window shows and nothing else (#1971)", "[app][net]") {
    using Kind = app::BattleQuestion::Kind;
    for (int n = 0; n <= static_cast<int>(Kind::council); ++n) {
        const auto kind = static_cast<Kind>(n);
        INFO("kind " << n);
        const auto q = std::make_shared<app::BattleQuestion>(full_question(kind));
        app::CopyMemory here, there;
        const auto read = app::read_question(
            made(app::write_question({.number = 5, .asked = {.question = q, .copy = some_copy(2)}}, here)), there);
        INFO((read ? std::string{} : read.error()));
        REQUIRE(read.has_value());
        const app::BattleQuestion& got = *read->asked.question;
        CHECK(read->number == 5);
        CHECK(read->asked.copy == some_copy(2));
        CHECK(got.kind == kind);
        CHECK(got.told);
        // Never: what tells the luck, and what the defender must not hear.
        CHECK(got.turn == nullptr);
        CHECK(got.tables == nullptr);
        CHECK(got.replay.seed == 0);
        CHECK(got.replay.screen_seed == 0);
        CHECK(got.replay.tech_count == 0);
        CHECK(got.replay.techs == std::array<int, 4>{});
        const app::BattleQuestion none;
        const bool choice = kind == Kind::choice || kind == Kind::bombing;
        CHECK(got.choice.colony == (choice ? 5 : none.choice.colony));
        CHECK(got.choice.mind_control == (choice ? q->choice.mind_control : none.choice.mind_control));
        CHECK(got.choice.defenders == (choice ? q->choice.defenders : none.choice.defenders));
        const bool star =
            kind == Kind::target || kind == Kind::monster || kind == Kind::attacked || kind == Kind::report;
        CHECK(got.star == (star ? 3 : -1));
        CHECK(got.techs == (kind == Kind::captured ? q->techs : none.techs));
        CHECK(got.won == (kind == Kind::invasion));
        CHECK(got.replay.attacker == (kind == Kind::invasion ? q->replay.attacker : none.replay.attacker));
        CHECK(got.replay.planet == (kind == Kind::invasion ? 11 : -1));
        CHECK(got.record == (kind == Kind::bombed ? q->record : none.record));
        CHECK(got.film.techs == (kind == Kind::film ? q->film.techs : none.film.techs));
        CHECK(got.film.officer == (kind == Kind::film));
        CHECK(got.message == (kind == Kind::speech ? 44 : 0));
        CHECK(got.after_notice == (kind == Kind::report));
        CHECK(got.summary.attacker_start ==
              (kind == Kind::report ? q->summary.attacker_start : none.summary.attacker_start));
        CHECK(got.summary.flags_end == (kind == Kind::report ? 1 : 0));
        CHECK(got.summary.extra_alive == (kind != Kind::report));
        CHECK(got.colony_told == (choice ? q->colony_told : none.colony_told));
        CHECK(got.ground_told == (kind == Kind::invasion ? q->ground_told : none.ground_told));
        CHECK(got.council == (kind == Kind::council ? q->council : none.council));
    }
}

TEST_CASE("network messages: every kind has a limit, and no changed byte does harm (#1971)", "[app][net]") {
    CHECK(app::largest_message(static_cast<NetKind>(0)) == 0);
    CHECK(app::largest_message(static_cast<NetKind>(12)) == 0);
    std::uint32_t luck = 5;
    const auto roll = [&luck](std::size_t below) {
        luck = luck * 1664525U + 1013904223U;
        return static_cast<std::size_t>(luck >> 8U) % below;
    };
    int taken = 0, refused = 0;
    for (const auto& [kind, bytes] : all_messages()) {
        INFO("kind " << static_cast<int>(kind) << ", " << bytes.size() << " bytes");
        CHECK(bytes.size() <= app::largest_message(kind));
        CHECK(app::largest_message(kind) <= net::Channel::kMostBytes);
        CHECK(error_of(kind, bytes).empty());
        // Shorter: refused at every length. Longer as well.
        for (std::size_t size = 0; size < bytes.size(); size += 1 + bytes.size() / 400) {
            CHECK_FALSE(
                error_of(kind, Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size))).empty());
        }
        Bytes longer = bytes;
        longer.push_back(0);
        CHECK_FALSE(error_of(kind, longer).empty());
        // Any byte changed, one or a few at once.
        for (int n = 0; n < 600; ++n) {
            Bytes other = bytes;
            for (std::size_t k = 0; k <= roll(3); ++k) {
                other[n < 300 ? roll(std::min<std::size_t>(other.size(), 120)) : roll(other.size())] =
                    static_cast<std::uint8_t>(roll(256));
            }
            ++(error_of(kind, other).empty() ? taken : refused);
        }
    }
    CHECK(taken > 0);
    CHECK(refused > 1000);
}

// The seeds of the fuzz target are written by a script that knows the form from the document alone: when both agree,
// the document is right.
TEST_CASE("network messages: the form is the one of the document (#1971)", "[app][net]") {
    int read = 0;
    for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests" /
                                                                "fuzz" / "net-message-seeds")) {
        std::ifstream in(file.path(), std::ios::binary);
        const Bytes data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        REQUIRE(data.size() > 1);
        const std::string name = file.path().stem().string();
        const auto kind = static_cast<NetKind>(data[0]);
        const Bytes bytes(data.begin() + 1, data.end());
        app::CopyMemory memory{.last = std::vector<std::uint8_t>(500, 7)};
        const std::string error = kind == NetKind::answer ? [&] {
            const auto answer = app::read_answer(bytes, memory);
            return answer ? std::string{} : answer.error();
        }()
                                                          : error_of(kind, bytes);
        INFO(name << ": " << error);
        CHECK(error.empty() == !name.starts_with("huge"));
        ++read;
    }
    CHECK(read > 25);
}
