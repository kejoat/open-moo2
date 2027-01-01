// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Joining a network game (#2877, docs/design/network-step-5.md): the mods in the comparison (#2878). Whole programs
// with a made-up line between them, made-up data and mods.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../../src/app/src/net_start.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/content/paths.hpp"

using namespace net_programs;
using What = app::ListDifference::What;

// ---- the mods (#2878) ----

namespace {

// The mods of one person: their folder, the options of their program and what its start gives the session.
struct Mods {
    explicit Mods(const std::string& name) : folder(test::unique_root(name)), start(options) {
        fs::remove_all(folder);
        fs::create_directories(folder);
        options.mods_dir = content::to_utf8(folder);
    }
    // As at the start of a program without any option of a network game.
    void begin(app::Session& session) {
        ui::ScreenStack none;
        REQUIRE(start.begin(session, none, {}).empty());
    }
    // Puts the mod `id` into the folder and gives what the window Mods remembers when it is switched on.
    std::string has(const app::Session& session, const std::string& id, const std::string& version = "1.0.0") {
        test::write_mod(folder / (id + ".ommod"), test::mod_files(id, R"("council.interval": 20)", {}, version));
        const app::ModShelf shelf = app::look_at_mods(options, session);
        const auto file = std::ranges::find(shelf.files, id, [](const app::ModFile& f) { return f.id(); });
        REQUIRE(file != shelf.files.end());
        return id + ":" + file->digits();
    }
    fs::path folder;
    app::Options options{};
    app::NetStart start;
};

std::vector<What> kinds(const std::vector<app::ListDifference>& differences) {
    std::vector<What> out;
    std::ranges::transform(differences, std::back_inserter(out), &app::ListDifference::what);
    return out;
}
app::JoinedGame& joined(Program& guest) {
    return dynamic_cast<app::JoinedGame&>(*guest.session->net_game);
}

}  // namespace

TEST_CASE("network mods: whoever has other mods switched on than the host is refused by name (#2878, S51)",
          "[app][net][mods]") {
    Opened o("openmoo2-net-mods", 3);
    Mods hosts("openmoo2-net-mods-host"), guests("openmoo2-net-mods-guest");
    hosts.begin(*o.session);
    o.session->mods = {hosts.has(*o.session, "test.yards")};
    o.open();
    std::vector<std::string> his;
    o.dress_guest = [&](app::Session& session) {
        guests.begin(session);
        session.mods = his;
    };
    Program& guest = o.joins();
    CHECK(Opened::line_of(guest).ended() == net::Ended::other_parts);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_missing});
    CHECK(Opened::line_of(guest).differences()[0].id == "test.yards");
    CHECK(o.who(1) == Who::free);
    REQUIRE(o.game().waiting_room().refused.size() == 1);
    CHECK(kinds(o.game().waiting_room().refused[0].differences) == std::vector{What::mod_missing});
    // An older one is another one.
    guest.session->mods = {guests.has(*guest.session, "test.yards", "0.9.0")};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_other});
    // With the same mod and a second one, then with the same alone: he gets in without a new start of his program.
    const std::string same = guests.has(*guest.session, "test.yards");
    guest.session->mods = {same, guests.has(*guest.session, "test.looks")};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_extra});
    guest.session->mods = {same};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(Opened::line_of(guest).here());
    CHECK(o.who(1) == Who::here);

    // The host switches it off while the room is open: whoever is there stays, the next one is compared with that.
    o.session->mods = {"-" + same};
    o.rounds(5);
    CHECK(Opened::line_of(guest).here());
    his = {same};
    Program& late = o.joins();
    CHECK(kinds(Opened::line_of(late).differences()) == std::vector{What::mod_extra});
    his = {};
    CHECK(Opened::line_of(o.joins()).here());
}

TEST_CASE("network mods: another game at the host is compared by its own switches (#2878, S51)", "[app][net]") {
    Opened o("openmoo2-net-other-rules", 3);
    o.open();
    REQUIRE(Opened::line_of(o.joins()).here());
    // As after a load: a game in which a switch is off that every network game needs.
    const std::string needed{app::needed_switches().front()};
    REQUIRE(std::erase(o.session->sidecar->options, needed) == 1);
    const auto elsewhere = o.session->seats_elsewhere;
    o.session->own_files = std::make_shared<app::OwnFiles>();
    o.game().game_changed();
    o.rounds(20);
    Program& late = o.joins();
    CHECK(Opened::line_of(late).ended() == net::Ended::other_parts);
    REQUIRE(Opened::line_of(late).differences().size() == 1);
    CHECK(Opened::line_of(late).differences()[0].what == What::needed_switch);
    CHECK(Opened::line_of(late).differences()[0].id == needed);
}

// ---- a new game that is made with the choices of all (#2877) ----

namespace {

using Verdict = app::GameToBe::Verdict;
using Fails = Opened::Fails;

app::NewGameChoices choice(std::uint8_t race, std::uint8_t banner, const std::string& name = "PERSON") {
    return {.race = race, .ruler_name = name, .banner = banner};
}

}  // namespace

TEST_CASE("network new game: a choice is taken only as a new game at one computer could have it (#2877)",
          "[app][net]") {
    Opened o("openmoo2-net-choices", 0);
    const auto game = o.to_be(5);
    REQUIRE(game->seats() == std::vector<sim::PlayerId>{0, 1});
    CHECK(game->computers() == 3);
    CHECK(game->choose(0, choice(4, 2, "ANNA")) == Verdict::taken);
    CHECK_FALSE(game->all_chosen());
    // Nobody has the race or the banner of somebody else; his own he can keep and change.
    CHECK(game->choose(1, choice(4, 3)) == Verdict::race_gone);
    CHECK(game->choose(1, choice(5, 2)) == Verdict::banner_gone);
    CHECK(game->choice(1) == nullptr);
    CHECK(game->choose(1, choice(5, 3, "BEN")) == Verdict::taken);
    CHECK(game->choose(1, choice(5, 1, "BEN")) == Verdict::taken);
    CHECK(game->all_chosen());
    CHECK(game->choose(2, choice(6, 6)) == Verdict::no_seat);
    REQUIRE(game->others(0).size() == 1);
    CHECK(game->others(0)[0].ruler_name == "BEN");
    // What no page of a new game gives changes nothing.
    std::vector<app::NewGameChoices> wrong;
    wrong.push_back(choice(13, 3));
    wrong.push_back(choice(5, 8));
    wrong.push_back(choice(5, 3, ""));
    wrong.push_back(choice(5, 3, std::string(20, 'A')));
    wrong.push_back(choice(5, 3, "A\x01"));
    wrong.push_back(choice(5, 3));
    wrong.back().custom_name = "OWN";  // without picks of its own
    wrong.push_back(choice(5, 3));
    wrong.back().names_unknown = true;
    const auto with = [&](std::initializer_list<std::pair<std::size_t, std::int8_t>> picks) {
        wrong.push_back(choice(5, 3));
        wrong.back().custom_picks.emplace();
        for (const auto& [pick, value] : picks) {
            (*wrong.back().custom_picks)[pick] = value;
        }
    };
    with({{1, 4}});  // an option that the group does not have
    with({{0, 1}});  // a government between two
    for (std::size_t a = 0; a < sim::kAbilityOptions; ++a) {
        if (const std::size_t other = sim::CustomRace::opposite(a); other < sim::kAbilityOptions && other > a) {
            sim::CustomRace both;
            both.ability[a] = both.ability[other] = true;
            if (both.to_picks() != sim::CustomRace::from_picks(both.to_picks()).to_picks()) {
                continue;  // the two homes share one place
            }
            wrong.push_back(choice(5, 3));
            wrong.back().custom_picks = both.to_picks();
        }
    }
    {
        sim::CustomRace rich;  // the best of everything
        rich.stat.fill(3);
        wrong.push_back(choice(5, 3));
        wrong.back().custom_picks = rich.to_picks();
    }
    for (std::size_t n = 0; n < wrong.size(); ++n) {
        CAPTURE(n);
        CHECK(game->choose(1, wrong[n]) == Verdict::impossible);
        REQUIRE(game->choice(1) != nullptr);
        CHECK(game->choice(1)->banner == 1);
    }
    // More seats, at most as many as the game has empires; the first one stays, and two people.
    CHECK_FALSE(game->can_remove(0));
    CHECK_FALSE(game->can_remove(1));
    CHECK(game->add() == sim::PlayerId{2});
    CHECK(game->add() == sim::PlayerId{3});
    CHECK(game->add() == sim::PlayerId{4});
    CHECK_FALSE(game->add().has_value());
    CHECK(game->computers() == 0);
    CHECK(game->remove(2));
    CHECK(game->empires() == std::map<sim::PlayerId, sim::PlayerId>{{0, 0}, {1, 1}, {3, 2}, {4, 3}});
    CHECK(game->add() == sim::PlayerId{2});
    game->forget(1);
    CHECK(game->choice(1) == nullptr);
    CHECK_FALSE(game->make().has_value());  // not before everybody has chosen
}

TEST_CASE(
    "network new game: every race that clicks on the sheet can give is taken, and nothing beyond its limits (#2877)",
    "[app][net][sim]") {
    Opened o("openmoo2-net-sheets", 0);
    const sim::RaceRules& rules = app::new_game_race_rules(*o.session);
    const auto races = test::plain_picks();
    std::mt19937 luck(2877);  // the same numbers with every compiler
    const auto roll = [&luck](std::size_t below) { return static_cast<std::size_t>(luck() % below); };
    int accepted = 0, refused = 0;
    for (int n = 0; n < 4000; ++n) {
        const auto& start = races[roll(races.size())];
        sim::CustomRace race = sim::CustomRace::from_picks(start);
        race.limits.picks = static_cast<int>(roll(7)) * 5;
        for (std::size_t clicks = roll(40); clicks > 0; --clicks) {
            switch (roll(3)) {
                case 0:
                    (void)race.click_stat(rules, roll(sim::kStatGroups), roll(3));
                    break;
                case 1:
                    (void)race.click_government(rules, roll(sim::kGovernments));
                    break;
                default:
                    (void)race.click_ability(rules, roll(sim::kAbilityOptions));
            }
        }
        const bool can = sim::race_can_be_made(rules, race.limits, race.to_picks(), start);
        CHECK(can == race.acceptable(rules));  // what the button ACCEPT of the sheet says
        ++(can ? accepted : refused);
    }
    CHECK(accepted > 500);
    CHECK(refused > 500);
    // Given back more than the limit: no click leads there.
    sim::CustomRace weak;
    for (std::size_t g = 0; g < sim::kStatGroups && weak.penalties(rules) <= sim::kCustomRacePenaltyLimit; ++g) {
        weak.stat[g] = 1;
    }
    REQUIRE(weak.penalties(rules) > sim::kCustomRacePenaltyLimit);
    CHECK_FALSE(sim::race_can_be_made(rules, weak.limits, weak.to_picks(), sim::CustomRace{}.to_picks()));
}

TEST_CASE("network new game: the game is made with BEGIN, and everybody keeps seat and secret (#2877)",
          "[app][net][hotseat]") {
    Opened o("openmoo2-net-new", 0);
    o.gather(choice(4, 2, "ANNA"));
    REQUIRE(o.host.shown() == "net-room");
    CHECK_FALSE(o.session->in_game);
    CHECK_FALSE(o.session->save);
    CHECK(o.game().waiting_room().to_be);
    CHECK(o.game().waiting_room().computers == 3);
    CHECK(o.game().waiting_room().begin == Block::free);
    o.press(Action::add);
    o.round();
    REQUIRE(o.game().waiting_room().seats.size() == 3);
    Program& ben = o.joins();
    Program& cleo = o.joins();
    REQUIRE(o.who(1) == Who::here);
    REQUIRE(o.who(2) == Who::here);
    // They have a seat, and nobody knows yet of which empire.
    CHECK_FALSE(Opened::line_of(ben).empire().has_value());
    CHECK_FALSE(ben.session->door);
    CHECK(Opened::line_of(ben).turn()->gathers);
    CHECK_FALSE(Opened::line_of(ben).turn()->over);
    CHECK(says(ben).line == "The game begins when everybody is here");
    const auto secrets = o.game().host()->secrets();
    REQUIRE(secrets.size() == 2);
    CHECK(o.game().waiting_room().begin == Block::choice);
    o.press(Action::begin);  // dark
    o.round();
    CHECK(o.host.shown() == "net-room");
    REQUIRE(o.game().next_game()->choose(2, choice(7, 5, "CLEO")) == Verdict::taken);
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "BEN")) == Verdict::taken);
    CHECK(o.game().waiting_room().begin == Block::none);
    o.press(Action::begin);
    o.rounds(5);
    REQUIRE(o.made.size() == 3);
    CHECK(o.made[0].ruler_name == "ANNA");
    CHECK(o.made[1].ruler_name == "BEN");
    CHECK(o.made[2].ruler_name == "CLEO");
    CHECK(o.game().next_game() == nullptr);
    CHECK(o.session->in_game);
    CHECK(o.session->seats_elsewhere == std::set<std::uint16_t>{1, 2});
    CHECK(o.session->far_people == std::set<std::uint16_t>{1, 2});
    // The seats and their secrets are those of the room, also in the file for the next start.
    CHECK(o.game().host()->secrets() == secrets);
    REQUIRE_FALSE(o.session->net_game_id.empty());
    CHECK(o.store->seats_of(o.session->net_game_id) == secrets);
    CHECK(Opened::line_of(ben).empire() == sim::PlayerId{1});
    CHECK(Opened::line_of(cleo).empire() == sim::PlayerId{2});
    CHECK(Opened::line_of(ben).secret() == secrets.at(1));
    CHECK_FALSE(Opened::line_of(ben).turn()->gathers);
    // And it is played.
    o.host_sits_down();
    CHECK(o.session->viewer == 0);
    o.ends(o.host);
    o.until("the map of the first guest", [&] { return ben.shown() == "galaxy-map"; });
    o.ends(ben);
    o.until("the map of the second guest", [&] { return cleo.shown() == "galaxy-map"; });
    const auto before = save::full_stardate(*o.session->save);
    o.ends(cleo);
    o.until("the turn", [&] { return save::full_stardate(*o.session->save) != before; });
}

TEST_CASE("network new game: a seat in the middle goes to a computer player, and nobody behind it is lost (#2877)",
          "[app][net][hotseat]") {
    Opened o("openmoo2-net-new-middle", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    Program& ben = o.joins();
    Program& cleo = o.joins();
    REQUIRE(o.who(2) == Who::here);
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "BEN")) == Verdict::taken);
    REQUIRE(o.game().next_game()->choose(2, choice(7, 5, "CLEO")) == Verdict::taken);
    o.press(Action::remove, 1);
    REQUIRE(o.host.shown() == "choice-box");
    o.answers(1);  // a computer player
    o.rounds(20);
    CHECK(o.kept_saves() == 0);  // there is nothing to save
    REQUIRE(o.game().waiting_room().seats.size() == 2);
    CHECK(o.game().waiting_room().computers == 3);
    CHECK(Opened::line_of(ben).ended() == net::Ended::no_seat);
    REQUIRE(Opened::line_of(cleo).here());
    const app::SeatSecret hers = Opened::line_of(cleo).secret();
    // Her line breaks just before the game begins: she comes back with her secret and is the second empire.
    Opened::line_of(cleo).leave();
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    CHECK(o.game().waiting_room().begin == Block::none);  // she has chosen, so nobody waits for her
    o.press(Action::begin);
    o.rounds(5);
    REQUIRE(o.made.size() == 2);
    CHECK(o.made[1].ruler_name == "CLEO");
    CHECK(o.session->seats_elsewhere == std::set<std::uint16_t>{1});
    Program& back = o.joins(hers);
    REQUIRE(Opened::line_of(back).here());
    CHECK(Opened::line_of(back).empire() == sim::PlayerId{1});
    o.host_sits_down();
    o.ends(o.host);
    o.until("her map", [&] { return back.shown() == "galaxy-map"; });
}

TEST_CASE("network new game: when the game cannot be made the room stays with everybody in it (#2877)",
          "[app][net][hotseat]") {
    Opened o("openmoo2-net-new-fails", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    Program& ben = o.joins();
    Program& cleo = o.joins();
    // The seat in the middle goes, so that the numbers of seats and empires differ.
    o.press(Action::remove, 1);
    o.answers(1);
    o.rounds(20);
    CHECK(Opened::line_of(ben).ended() == net::Ended::no_seat);
    REQUIRE(o.game().next_game()->choose(2, choice(7, 5, "CLEO")) == Verdict::taken);
    const auto room = o.game().waiting_room();
    const auto secrets = o.game().host()->secrets();
    const auto word = Opened::line_of(cleo).turn();
    for (const Fails how : {Fails::at_once, Fails::late}) {
        CAPTURE(static_cast<int>(how));
        o.fails = how;
        o.press(Action::begin);
        o.rounds(60);
        while (o.host.shown() == "notice-box") {  // why
            click_at(*o.host.screens, kSomewhere);
            o.rounds(60);
        }
        CHECK(o.host.shown() == "net-room");
        CHECK_FALSE(o.session->in_game);
        CHECK_FALSE(o.session->save);
        CHECK(o.session->seats_elsewhere.empty());
        CHECK(o.session->far_people.empty());
        CHECK(o.game().waiting_room() == room);
        CHECK(o.game().host()->secrets() == secrets);
        // She has heard nothing of it.
        CHECK(Opened::line_of(cleo).here());
        CHECK_FALSE(Opened::line_of(cleo).empire().has_value());
        CHECK(Opened::line_of(cleo).turn() == word);
    }
    o.fails = Fails::no;
    o.press(Action::begin);
    o.rounds(20);
    CHECK(Opened::line_of(cleo).empire() == sim::PlayerId{1});
    CHECK(o.game().host()->secrets().at(1) == secrets.at(2));
    o.host_sits_down();
}

TEST_CASE("network new game: whoever gets a seat anew chooses anew, and the room is closed without a save (#2877)",
          "[app][net]") {
    Opened o("openmoo2-net-new-seats", 0);
    o.gather(choice(4, 2, "ANNA"));
    // Two people stay: the only other seat cannot go, but somebody at this computer can play it.
    CHECK(o.game().waiting_room().seats[1].buttons.remove == Block::two_people);
    Program& ben = o.joins();
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "BEN")) == Verdict::taken);
    o.press(Action::remove, 1);
    REQUIRE(o.host.shown() == "choice-box");
    CHECK(dynamic_cast<const ui::ChoiceBoxScreen*>(o.host.screens->top())->options().size() == 1);
    o.answers(0);
    o.rounds(20);
    CHECK(Opened::line_of(ben).ended() == net::Ended::no_seat);
    CHECK(o.who(1) == Who::free);
    CHECK(o.game().next_game()->choice(1) == nullptr);
    Program& cleo = o.joins();
    REQUIRE(o.who(1) == Who::here);
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "CLEO")) == Verdict::taken);
    Opened::line_of(cleo).leave();
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    o.press(Action::new_code, 1);
    o.round();
    CHECK(o.who(1) == Who::free);
    CHECK(o.game().next_game()->choice(1) == nullptr);

    Program& last = o.joins();
    REQUIRE(Opened::line_of(last).here());
    o.press(Action::close);
    o.answers(0);
    o.rounds(20);
    CHECK(o.host.shown() == "menu");
    CHECK_FALSE(o.session->net_game);
    CHECK_FALSE(o.session->guests);
    CHECK_FALSE(o.saved);
    CHECK(Opened::line_of(last).closed());
    CHECK(o.line->connect("the next room") == nullptr);
}
