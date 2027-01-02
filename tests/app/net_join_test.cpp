// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Joining a network game (#2877, docs/design/network-step-5.md): the mods in the comparison (#2878). Whole programs
// with a made-up line between them, made-up data and mods.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/app/src/net_join_flow.hpp"
#include "../../src/app/src/net_start.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "../ui/lost_press.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/private_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/library_line.hpp"
#include "openmoo2/ui/net_join_screen.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "seat_keys.hpp"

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
app::NewGameChoices choice(std::uint8_t race, std::uint8_t banner, const std::string& name = "PERSON") {
    return {.race = race, .ruler_name = name, .banner = banner};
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
    CHECK(o.who(1) == Who::gone);  // the seat is his, only his mods do not fit
    CHECK(o.game().host()->secrets().at(1) == Opened::line_of(guest).secret());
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
    o.press(Action::new_code, 2);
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

// The rules of the settings, opened over the room of a new game: its mods were lost then, without a word (#2595).
TEST_CASE("network new game: the mods it was set up with stay, also after a look at the rules in the settings (#2595)",
          "[app][net][settings]") {
    ui::ScreenStack stack;
    app::Session session;
    CHECK_FALSE(app::sets_up_new_game(stack, session));
    Opened o("openmoo2-net-room-rules", 0);
    o.gather({.race = 1, .ruler_name = "HOST", .banner = 1});
    REQUIRE(o.host.shown() == "net-room");
    CHECK(app::sets_up_new_game(*o.host.screens, *o.session));
    // A game that runs has no new one behind the settings.
    o.session->in_game = true;
    CHECK_FALSE(app::sets_up_new_game(*o.host.screens, *o.session));
    o.session->in_game = false;
    o.session->net_game.reset();
    CHECK_FALSE(app::sets_up_new_game(*o.host.screens, *o.session));
}

TEST_CASE("network mods: a new game keeps the mods it was set up with, whatever is switched in the room (#2595)",
          "[app][net]") {
    Opened o("openmoo2-net-room-mods", 0);
    std::vector<app::ListedPart> mine{{.id = "test.worlds", .version = "1.0.0", .sha256 = std::string(64, 'a')}},
        his = mine;
    o.session->mods_on = [&mine] { return mine; };
    o.dress_guest = [&his](app::Session& s) { s.mods_on = [&his] { return his; }; };
    o.gather({.race = 1, .ruler_name = "HOST", .banner = 1});
    // Switched off here, in the window over the room: the game has it all the same.
    mine.clear();
    o.session->mods = {"-test.worlds"};
    o.rounds(20);
    Program& guest = o.joins();
    INFO(net::to_string(Opened::line_of(guest).ended()));
    CHECK(Opened::line_of(guest).here());
}

TEST_CASE("network mods: a room asks for the mods its game was set up with, not for those switched on since (#3026)",
          "[app][net][mods]") {
    Opened o("openmoo2-net-frozen", 0);
    Mods hosts("openmoo2-net-frozen-host"), guests("openmoo2-net-frozen-guest");
    hosts.begin(*o.session);
    const std::string first = hosts.has(*o.session, "test.first"), second = hosts.has(*o.session, "test.second");
    // The window with the rules takes the first one; over the next page F10 switches to the second one.
    o.session->mods = {first};
    REQUIRE(app::take_mods(hosts.options, *o.session).empty());
    o.session->mods = {"-" + first, second};
    o.gather({.race = 1, .ruler_name = "HOST", .banner = 1});
    std::string his;
    o.dress_guest = [&](app::Session& session) {
        guests.begin(session);
        session.mods = {his};
    };
    his = guests.has(*o.session, "test.second");
    Program& guest = o.joins();
    CHECK(Opened::line_of(guest).ended() == net::Ended::other_parts);
    guest.session->mods = {guests.has(*guest.session, "test.first")};
    joined(guest).try_again();
    o.rounds(60);
    REQUIRE(Opened::line_of(guest).here());
    // The game begins, his line breaks, and he comes back: it still asks for the mods it was made with (#2942).
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "GUEST")) == app::GameToBe::Verdict::taken);
    o.round();
    o.press(Action::begin);
    o.rounds(5);
    REQUIRE(o.session->in_game);
    REQUIRE(Opened::line_of(guest).here());
    const app::SeatKey secret = Opened::line_of(guest).secret();
    o.ends_program(guest);
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    his = guests.has(*o.session, "test.first");
    Program& back = o.joins(secret);
    INFO(net::to_string(Opened::line_of(back).ended()));
    CHECK(Opened::line_of(back).here());
}

TEST_CASE("network mods: the switches of a mod are compared as its numbers and as those of a player (#2942)",
          "[app][net][mods]") {
    Opened o("openmoo2-net-switches", 3);
    Mods hosts("openmoo2-net-switches-host"), guests("openmoo2-net-switches-guest");
    const auto has = [&o](Mods& mods, std::string_view value) {
        auto files = test::mod_files("test.borders", {});
        files.back().second = std::format("{{\"switches\": {{\"opt.galaxy.no_wormholes\": {}}}}}", value);
        test::write_mod(mods.folder / "borders.ommod", files);
        const app::ModShelf shelf = app::look_at_mods(mods.options, *o.session);
        REQUIRE(shelf.files.size() == 1);
        return "test.borders:" + shelf.files[0].digits();
    };
    hosts.begin(*o.session);
    o.session->mods = {has(hosts, "true")};
    o.open();
    std::string his = has(guests, "false");  // the same id and version, another word in it
    o.dress_guest = [&](app::Session& session) {
        guests.begin(session);
        session.mods = {his};
    };
    Program& guest = o.joins();
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_other});
    guest.session->mods = {has(guests, "true")};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(Opened::line_of(guest).here());
}

// ---- a new game that is made with the choices of all (#2877) ----

namespace {

using Verdict = app::GameToBe::Verdict;
using Fails = Opened::Fails;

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
    wrong.push_back(choice(5, 3, "   "));  // the box of the name takes the blanks at its ends away
    wrong.push_back(choice(5, 3, "A "));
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
            if (!sim::CustomRace::from_picks(both.to_picks()).ability[a] ||
                !sim::CustomRace::from_picks(both.to_picks()).ability[other]) {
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

TEST_CASE("network new game: of all values of a pick only those of the sheet are taken (#2877)", "[app][net][sim]") {
    Opened o("openmoo2-net-pick-values", 0);
    const sim::RaceRules& rules = app::new_game_race_rules(*o.session);
    const auto plain = sim::CustomRace{}.to_picks();
    const auto game = o.to_be(5);
    int taken = 0;
    for (std::size_t pick = 0; pick < sim::kPickBytes; ++pick) {
        // What the sheet can give there, said without the code that reads it.
        const std::set<int> offered = pick == 0    ? std::set<int>{0, 2, 4, 6}
                                      : pick <= 9  ? std::set<int>{0, 1, 2, 3}
                                      : pick == 15 ? std::set<int>{-1, 0, 1}
                                                   : std::set<int>{0, 1};
        for (int value = -128; value <= 127; ++value) {
            CAPTURE(pick, value);
            auto picks = plain;
            picks[pick] = static_cast<std::int8_t>(value);
            app::NewGameChoices own = choice(5, 3);
            own.custom_picks = picks;
            const sim::CustomRace race = sim::CustomRace::from_picks(picks);
            CHECK(race.government < sim::kGovernments);
            const bool possible = offered.contains(value) && race.acceptable(rules) &&
                                  race.penalties(rules) <= sim::kCustomRacePenaltyLimit;
            const bool is_taken = game->choose(1, own) == Verdict::taken;
            CHECK(is_taken == possible);
            taken += is_taken ? 1 : 0;
        }
    }
    CHECK(taken > 40);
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
    CHECK(ben.shown() == "net-room");
    const auto secrets = o.game().host()->secrets();
    REQUIRE(secrets.size() == 2);
    CHECK(o.game().waiting_room().begin == Block::choice);
    o.press(Action::begin);  // dark
    o.round();
    CHECK(o.host.shown() == "net-room");
    REQUIRE(o.game().next_game()->choose(2, choice(7, 5, "CLEO")) == Verdict::taken);
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "BEN")) == Verdict::taken);
    CHECK(o.game().waiting_room().begin == Block::none);
    o.round();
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
    const app::SeatKey hers = Opened::line_of(cleo).secret();
    // Her line breaks just before the game begins: she comes back with her secret and is the second empire.
    o.ends_program(cleo);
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

TEST_CASE("network new game: MINE is taken back with NEW CODE, and the seat waits for somebody elsewhere again (#2595)",
          "[app][net]") {
    Opened o("openmoo2-net-new-mine-back", 0);
    o.gather(choice(4, 2, "ANNA"));
    REQUIRE(o.game().next_game()->choose(1, choice(3, 0, "HERE")) == Verdict::taken);
    o.game().host()->take_back(1);
    o.game().host()->look_anew();
    o.rounds(3);
    REQUIRE(o.who(1) == Who::mine);
    const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top());
    REQUIRE(room != nullptr);
    CHECK_FALSE(room->place_of(Action::new_code, std::uint16_t{0}).has_value());  // the seat of this computer
    o.press(Action::new_code, 1);
    o.rounds(3);
    CHECK(o.who(1) == Who::free);
    CHECK(o.game().next_game()->choice(1) == nullptr);
    Program& ben = o.joins();
    CHECK(Opened::line_of(ben).here());
    CHECK(o.who(1) == Who::here);
}

TEST_CASE("network new game: BEGIN right behind REMOVE, before the line of that guest has gone (#2877)", "[app][net]") {
    Opened o("openmoo2-net-new-at-once", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    (void)o.joins();
    Program& cleo = o.joins();
    REQUIRE(o.who(2) == Who::here);
    REQUIRE(o.game().next_game()->choose(2, choice(7, 5, "CLEO")) == Verdict::taken);
    o.game().remove_seat(1);
    const auto first = o.game().make();
    INFO((first ? std::string{} : first.error()));
    REQUIRE(first.has_value());
    o.rounds(40);
    CHECK(Opened::line_of(cleo).empire() == sim::PlayerId{1});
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
        for (int n = 0; n < 60; ++n) {
            o.round();
            CHECK(Opened::line_of(cleo).turn() == word);  // at no moment
        }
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

TEST_CASE("network new game: REMOVE works in every state of a seat that somebody holds (#2877)",
          "[app][net][hotseat]") {
    const bool made = GENERATE(false, true);
    CAPTURE(made);
    Opened o("openmoo2-net-remove-states", made ? 3 : 0);
    if (made) {
        o.open();
    } else {
        o.gather(choice(4, 2, "ANNA"));
        o.press(Action::add);
    }
    o.round();
    // Somebody takes the seat and never says that it has arrived.
    app::NetGuest silent([&] { return o.line->connect("the next room"); }, app::make_game_list(*o.session, {}, false),
                         [&] { return o.now; }, o.free_code());
    REQUIRE(silent.start());
    for (int n = 0; n < 200 && o.who(1) != Who::joining; ++n) {
        o.round();
        if (o.who(1) != Who::joining) {
            silent.pump(o.now);
        }
    }
    REQUIRE(o.who(1) == Who::joining);
    o.round();
    o.press(Action::remove, 1);
    REQUIRE(o.host.shown() == "choice-box");
    o.answers(0);
    o.rounds(5);
    CHECK(o.who(1) == Who::free);
    for (int n = 0; n < 200 && silent.ended() == net::Ended::no; ++n) {
        o.round();
        silent.pump(o.now);
    }
    CHECK(silent.ended() == net::Ended::no_seat);
    if (!made) {
        return;
    }
    // Somebody here plays for a guest who is gone: the seat can go all the same.
    Program& first = o.joins();
    Program& second = o.joins();
    REQUIRE(o.who(2) == Who::here);
    o.press(Action::begin);
    o.host_sits_down();
    o.ends(o.host);
    o.until("the first guest's map", [&] { return first.shown() == "galaxy-map"; });
    o.ends_program(second);
    o.rounds(20);
    o.press(ConsoleAction::play_for);
    o.answers(0);
    o.rounds(20);
    REQUIRE(o.who(2) == Who::stand_in);
    o.press(ConsoleAction::room);
    o.rounds(5);
    o.press(Action::remove, 2);
    REQUIRE(o.host.shown() == "choice-box");
    o.answers(0);
    o.rounds(20);
    CHECK(o.who(2) == Who::free);
    CHECK_FALSE(o.game().host()->guests().at(2).stand_in);
    CHECK(o.game().host()->secrets().size() == 1);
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
    o.ends_program(cleo);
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
    CHECK(o.saves_asked == 0);
    CHECK(Opened::line_of(last).closed());
    CHECK(o.line->connect("the next room") == nullptr);
}

// ---- what goes over the line while the people gather (#2877) ----

namespace {

const app::RoomWord& room_of(Program& guest) {
    REQUIRE(Opened::line_of(guest).room().has_value());
    return *Opened::line_of(guest).room();
}
// He chooses, and waits for what comes of it. His room takes the word about it, so it is read where it came from.
Verdict chooses(Opened& o, Program& guest, const app::NewGameChoices& chosen) {
    Opened::line_of(guest).choose(chosen, DataLanguage::english);
    o.until("what comes of his choice", [&] { return !Opened::line_of(guest).choice_waits(); });
    const Verdict verdict = room_of(guest).verdict;
    o.rounds(60);
    CHECK(box_open(guest) == (verdict != Verdict::taken));  // and he is told
    while (guest.shown() != "net-room") {
        click_at(*guest.screens, kSomewhere);
        o.rounds(60);
    }
    return verdict;
}

}  // namespace

TEST_CASE("network choice: everybody chooses at their own computer, and all see who has what (#2877)", "[app][net]") {
    Opened o("openmoo2-net-choose", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    Program& ben = o.joins();
    Program& cleo = o.joins();
    using Sits = app::RoomWord::Who;
    REQUIRE(room_of(ben).seats.size() == 3);
    CHECK(room_of(ben).you == 1);
    CHECK(room_of(cleo).you == 2);
    CHECK(room_of(ben).computers == 2);
    REQUIRE(room_of(ben).game.has_value());
    CHECK(room_of(ben).game->settings.players == 5);
    CHECK(room_of(ben).seats[0].who == Sits::host);
    CHECK(room_of(ben).seats[0].name == "ANNA");
    CHECK(room_of(ben).seats[0].race_picture == 4);
    CHECK(room_of(ben).seats[0].banner == 2);
    CHECK(room_of(ben).seats[1].who == Sits::here);
    CHECK_FALSE(room_of(ben).seats[1].chosen);
    CHECK(room_of(ben).seats[1].name.empty());

    CHECK(chooses(o, ben, choice(4, 0, "BEN")) == Verdict::race_gone);
    CHECK(chooses(o, ben, choice(3, 2, "BEN")) == Verdict::banner_gone);
    CHECK_FALSE(room_of(cleo).seats[1].chosen);
    app::NewGameChoices own = choice(3, 0, "BEN");
    own.custom_name = "OWN";
    own.custom_picks = sim::CustomRace{}.to_picks();
    CHECK(chooses(o, ben, own) == Verdict::taken);
    o.rounds(20);
    CHECK(room_of(cleo).seats[1].chosen);
    CHECK(room_of(cleo).seats[1].name == "BEN");
    CHECK(room_of(cleo).seats[1].race == "OWN");
    CHECK(room_of(cleo).seats[1].race_picture == 3);
    CHECK(room_of(cleo).seats[1].banner == 0);
    REQUIRE(o.game().next_game()->choice(1) != nullptr);
    CHECK(o.game().next_game()->choice(1)->custom_picks == own.custom_picks);
    // The other one reads that it is taken; a choice that no game could have ends nothing but itself.
    CHECK(chooses(o, cleo, choice(3, 1, "CLEO")) == Verdict::race_gone);
    CHECK(chooses(o, cleo, choice(200, 1, "CLEO")) == Verdict::impossible);
    CHECK(chooses(o, cleo, choice(6, 1, std::string(40, 'C'))) == Verdict::impossible);
    CHECK(Opened::line_of(cleo).here());
    CHECK(chooses(o, cleo, choice(6, 1, "CLEO")) == Verdict::taken);
    // Until BEGIN everybody may choose anew, and what they had is free again.
    CHECK(chooses(o, ben, choice(8, 5, "BEN")) == Verdict::taken);
    CHECK(chooses(o, cleo, choice(3, 0, "CLEO")) == Verdict::taken);
    CHECK(o.game().waiting_room().begin == Block::none);
    o.round();
    o.press(Action::begin);
    o.rounds(20);
    REQUIRE(o.made.size() == 3);
    CHECK(o.made[1].race == 8);
    CHECK(o.made[2].race == 3);
    CHECK_FALSE(Opened::line_of(ben).room().has_value());
    // What comes now is too late and changes nothing.
    Opened::line_of(ben).choose(choice(9, 6, "BEN"), DataLanguage::english);
    o.rounds(60);
    CHECK(Opened::line_of(ben).here());
    CHECK_FALSE(Opened::line_of(ben).take_verdict().has_value());
}

TEST_CASE("network choice: a choice whose line breaks is looked at over the next one (#2877)", "[app][net]") {
    Opened o("openmoo2-net-choose-cut", 0);
    o.gather(choice(4, 2, "ANNA"));
    Program& ben = o.joins();
    REQUIRE(Opened::line_of(ben).here());
    o.line->weather().cut = 10'000;  // whatever goes out now is lost, and the line breaks
    Opened::line_of(ben).choose(choice(3, 0, "BEN"), DataLanguage::english);
    o.rounds(3);
    o.line->weather().cut = 0;
    CHECK(Opened::line_of(ben).choice_waits());
    CHECK(o.game().next_game()->choice(1) == nullptr);
    o.until("he is back and has his race", [&] { return o.game().next_game()->choice(1) != nullptr; });
    o.rounds(60);
    CHECK_FALSE(Opened::line_of(ben).choice_waits());
    CHECK(room_of(ben).verdict == Verdict::taken);
    CHECK(room_of(ben).seats.at(1).name == "BEN");
}

TEST_CASE("network choice: somebody who chooses without end or never at all holds up nobody (#2877)", "[app][net]") {
    Opened o("openmoo2-net-choose-flood", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    Program& ben = o.joins();
    Program& cleo = o.joins();
    int looked_at = 0;
    const Millis begin = o.now;
    std::string last;
    for (int n = 0; n < 400; ++n) {
        Opened::line_of(ben).choose(choice(3, 0, "B" + std::to_string(n)), DataLanguage::english);
        o.round();
        if (const auto* const his = o.game().next_game()->choice(1); his != nullptr && his->ruler_name != last) {
            last = his->ruler_name;
            ++looked_at;
        }
    }
    const auto seconds = static_cast<int>((o.now - begin) / 1000) + 1;
    CHECK(looked_at > 0);
    CHECK(looked_at <= seconds * app::NetHost::kMostRequestsPerSecond / 10);
    CHECK(chooses(o, cleo, choice(7, 5, "CLEO")) == Verdict::taken);
    // The person at the host can take the seat back at any moment.
    o.press(Action::remove, 1);
    o.answers(1);
    o.rounds(20);
    CHECK(Opened::line_of(ben).ended() == net::Ended::no_seat);
    CHECK(o.game().waiting_room().begin == Block::none);
}

TEST_CASE("network choice: whoever has a slow line keeps it while somebody else chooses again and again (#2877)",
          "[app][net]") {
    Opened o("openmoo2-net-choose-slow", 0);
    o.gather(choice(4, 2, "ANNA"));
    o.press(Action::add);
    o.round();
    Program& ben = o.joins();
    // His program gets and says nothing for ten seconds.
    app::NetGuest slow([&] { return o.line->connect("the next room"); }, app::make_game_list(*o.session, {}, false),
                       [&] { return o.now; }, o.free_code());
    REQUIRE(slow.start());
    for (int n = 0; n < 200 && !slow.room(); ++n) {
        o.round();
        slow.pump(o.now);
    }
    REQUIRE(slow.room().has_value());
    const Millis since = o.now;
    int changes = 0;
    while (o.now - since < 10'000) {
        if (!Opened::line_of(ben).choice_waits()) {
            Opened::line_of(ben).choose(choice(3, static_cast<std::uint8_t>(changes % 2), "BEN"),
                                        DataLanguage::english);
            ++changes;
        }
        o.round();
    }
    CHECK(changes > 40);
    for (int n = 0; n < 200; ++n) {
        o.round();
        slow.pump(o.now);
    }
    CHECK(slow.here());
    CHECK(slow.ended() == net::Ended::no);
    REQUIRE(slow.room().has_value());
    CHECK(slow.room()->seats.at(1).banner == o.game().next_game()->choice(1)->banner);  // the newest
}

TEST_CASE("network choice: in a loaded game nobody chooses, and the room says who has which seat (#2877)",
          "[app][net]") {
    Opened o("openmoo2-net-choose-loaded", 3);
    o.open();
    Program& guest = o.joins();
    REQUIRE(Opened::line_of(guest).empire() == sim::PlayerId{1});
    REQUIRE(room_of(guest).seats.size() == 3);
    CHECK_FALSE(room_of(guest).game.has_value());
    CHECK(room_of(guest).you == 1);
    // Nobody knows any more whether the number of computer players was to stay a secret: neither side reads one.
    CHECK(room_of(guest).computers == 0);
    CHECK(dynamic_cast<const ui::NetRoomScreen&>(*guest.screens->top()).view().players.empty());
    CHECK(dynamic_cast<const ui::NetRoomScreen&>(*o.host.screens->top()).view().players.empty());
    for (std::size_t n = 0; n < 3; ++n) {
        CHECK(room_of(guest).seats[n].chosen);
        CHECK(room_of(guest).seats[n].name == o.session->save->players[n].leader);
    }
    CHECK(room_of(guest).seats[2].who == app::RoomWord::Who::free);
    Program& other = o.joins();
    o.rounds(20);
    CHECK(room_of(guest).seats[2].who == app::RoomWord::Who::here);
    o.ends_program(other);
    o.rounds(20);
    CHECK(room_of(guest).seats[2].who == app::RoomWord::Who::gone);
    CHECK(guest.shown() == "net-room");
    o.press(Action::begin);
    o.rounds(20);
    CHECK_FALSE(Opened::line_of(guest).room().has_value());
    CHECK(guest.shown() == "hand-over");
}

// ---- the page to join, the room of a guest, and coming back (#2877) ----

namespace {

constexpr const char* kHere = "127.0.0.1:47624";

// The made-up line under the address that somebody types; no other place answers.
class ByAddress final : public net::Connector {
public:
    explicit ByAddress(std::shared_ptr<net::Connector> line) : line_(std::move(line)) {}
    Expected<std::string, std::string> listen() override { return Unexpected<std::string>{"a guest listens nowhere"}; }
    void stop_listening() override {}
    std::unique_ptr<net::Connection> accept() override { return nullptr; }
    std::unique_ptr<net::Connection> connect(const std::string& place) override {
        return place == kHere ? line_->connect("the next room") : nullptr;
    }

private:
    std::shared_ptr<net::Connector> line_;
};

// A computer whose person joins by the page, out of the menu.
struct AtPage {
    AtPage(Opened& world, const std::string& name) : o(world), store(seats_file(name.c_str())) { starts(); }
    ~AtPage() { ends(); }
    AtPage(const AtPage&) = delete;
    AtPage& operator=(const AtPage&) = delete;

    void ends() {
        program.screens.reset();
        if (session) {
            session->net_game.reset();
        }
    }
    // The program is started (anew): its menu, and over it the page.
    void starts() {
        ends();
        session = two_tables::program(o.data, std::nullopt);
        session->seats_file = store;
        session->new_game_options = &o.options;
        if (o.dress_guest) {
            o.dress_guest(*session);
        }
        session->main_menu = [] { return ui::Transition::restart(std::make_unique<Menu>()); };
        session->join_net_game = [this](const std::string& place, const app::SeatKey& secret) {
            called.push_back(place);
            return std::make_shared<app::JoinedGame>(
                *session, std::make_shared<ByAddress>(o.line), place,
                [this] {
                    o.now += 5;
                    o.host.round();
                },
                [this] { return o.now; }, secret);
        };
        program = {.session = session.get()};
        program.screens->push(std::make_unique<Menu>());
        auto page = app::open_join_page(*session);
        INFO((page ? std::string{} : page.error()));
        REQUIRE(page.has_value());
        program.screens->push(std::move(*page));
        round();
    }
    void round() {
        o.round();
        program.round();
    }
    void rounds(int count) {
        for (int n = 0; n < count; ++n) {
            round();
        }
    }
    [[nodiscard]] ui::NetJoinScreen& page() {
        auto* const shown = dynamic_cast<ui::NetJoinScreen*>(program.screens->top());
        REQUIRE(shown != nullptr);
        return *shown;
    }
    void click(const render::Rect& at) { click_at(*program.screens, {at.x + at.w / 2, at.y + at.h / 2}); }
    // The code that the host reads out; a wrong one as long as there is none.
    [[nodiscard]] std::string code() {
        auto* const game = dynamic_cast<app::HostedGame*>(o.session->net_game.get());
        for (const Room::Seat& seat : game != nullptr ? game->waiting_room().seats : std::vector<Room::Seat>{}) {
            if (seat.code) {
                return *seat.code;
            }
        }
        return "ABCDEFGH";
    }
    // Types an address and a code and presses JOIN, then waits until the page knows what came of it.
    void joins(const std::string& address, const std::string& typed_code) {
        page().type(address);
        page().type_code(typed_code);
        click(ui::NetJoinScreen::join_rect());
        waits();
    }
    void joins(const std::string& address) { joins(address, code()); }
    void waits() {
        for (int n = 0; n < 4000; ++n) {
            round();
            if (program.shown() != "net-join" || !page().view().busy) {
                rounds(10);
                return;
            }
        }
        FAIL("the page waits for ever");
    }
    [[nodiscard]] std::string message() { return page().view().message; }
    [[nodiscard]] app::NetGuest& line() { return Opened::line_of(program); }

    Opened& o;
    fs::path store;
    std::unique_ptr<app::Session> session{};
    Program program{};
    std::vector<std::string> called{};
};

}  // namespace

TEST_CASE("network page: an address is four numbers and a port, and nobody is called for anything else (#2877)",
          "[app][net]") {
    CHECK(app::typed_address("192.168.1.20") == app::NetAddress{.host = 0xC0A80114});
    CHECK(app::typed_address(" 192.168.1.20 : 24000 ") == app::NetAddress{.host = 0xC0A80114, .port = 24000});
    CHECK(app::typed_address("127.0.0.1")->text() == "127.0.0.1:47624");
    CHECK(app::typed_address("127.0.0.1")->reach() == net::Reach::here);
    CHECK(app::typed_address("128.0.0.1")->reach() == net::Reach::others);
    CHECK(app::typed_address("192.168.1.20")->reach() == net::Reach::home);
    for (const char* none : {"", " ", "anna", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4:", "1.2.3.4:0",
                             "1.2.3.4:65536", "1.2.3.4:80x", "1.2.3.4/a", "-1.2.3.4", "+1.2.3.4", "1..2.3", "0.0.0.0",
                             "1.2.3.0004444", "http://1.2.3.4", "[::1]:80", "999999999999.1.1.1"}) {
        CAPTURE(none);
        CHECK_FALSE(app::typed_address(none).has_value());
    }
    Opened o("openmoo2-net-page-nobody", 0);
    AtPage p(o, "openmoo2-net-page-nobody-seats");
    REQUIRE(p.program.shown() == "net-join");
    p.rounds(200);
    CHECK(p.called.empty());          // never before somebody presses a button
    CHECK(crash::StacksOnly::now());  // the page knows the secrets of his seats
    CHECK(p.page().typed().empty());
    p.joins("anna's computer");
    CHECK(p.message().find("This is no address") == 0);
    // This one was started for games on this computer alone.
    for (const char* other : {"192.168.1.20", "203.0.113.7"}) {
        p.joins(other);
        CHECK(p.program.shown() == "net-join");
        CHECK(p.message().find("This program was started only for games on this computer") == 0);
    }
    // Without a code, or with something that can be none, nobody is called either, and the code's field waits for it.
    p.joins(kHere, "");
    CHECK(p.message().find("Please type your code, too") == 0);
    CHECK(p.page().types_code());
    for (const char* none : {"ABCD", "ABCDEFGHJ", "ABCD EFG1", "ABCD EFGI", "OBCD EFGH"}) {
        CAPTURE(none);
        p.joins(kHere, none);
        CHECK(p.message().find("This is no code") == 0);
        CHECK(p.page().typed_code() == none);  // it can be corrected
    }
    CHECK(p.called.empty());
    CHECK_FALSE(p.session->net_game);
    // CANCEL leads back to the menu.
    p.click(ui::NetJoinScreen::cancel_rect());
    p.rounds(40);
    CHECK(p.program.shown() == "menu");
}

TEST_CASE("network page: an address at home is called at once, one outside only after a question, each time (#2595)",
          "[app][net]") {
    Opened o("openmoo2-net-page-reach", 0);
    AtPage p(o, "openmoo2-net-page-reach-seats");
    const auto press = [&](const std::string& address, const std::string& code) {
        p.page().type(address);
        p.page().type_code(code);
        p.click(ui::NetJoinScreen::join_rect());
    };
    const auto answer = [&](bool join) {
        p.rounds(60);
        const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.program.screens->top());
        REQUIRE(box != nullptr);
        if (join) {
            p.click(*box->option_rect(0));
        } else {
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            p.program.screens->handle(escape);
        }
        p.waits();
        REQUIRE(p.program.shown() == "net-join");
    };
    p.session->join_reach = net::Reach::home;
    p.joins("203.0.113.7", "ABCDEFGH");
    CHECK(p.called.empty());
    p.session->join_reach = net::Reach::others;
    p.joins("192.168.1.20", "ABCDEFGH");
    CHECK(p.called == std::vector<std::string>{"192.168.1.20:47624"});
    p.called.clear();
    for (const char* outside : {"203.0.113.7", "100.64.1.2"}) {
        for (int n = 0; n < 2; ++n) {
            CAPTURE(outside, n);
            press(outside, "ABCDEFGH");
            answer(false);
            CHECK(p.called.empty());
            CHECK_FALSE(p.session->net_game);
            press(outside, "ABCDEFGH");
            answer(true);
            CHECK(p.called == std::vector<std::string>{std::string{outside} + ":47624"});
            p.called.clear();
        }
    }
    // An address for many at once belongs to nobody.
    p.joins("224.0.0.1", "ABCDEFGH");
    CHECK(p.message().find("This is no address") == 0);
    CHECK(p.called.empty());

    // A seat of before in another home is asked for as well.
    REQUIRE(app::SeatStore(p.store).keep_seat_at({.place = "203.0.113.7:47624", .secret = test::seat_key(7)}));
    p.starts();
    p.session->join_reach = net::Reach::others;
    p.click(ui::NetJoinScreen::place_rect(0));
    answer(false);
    CHECK(p.called.empty());
    p.click(ui::NetJoinScreen::place_rect(0));
    answer(true);
    CHECK(p.called == std::vector<std::string>{"203.0.113.7:47624"});
}

TEST_CASE("network page: each reason has its sentence, and the page stays for another try (#2877)",
          "[app][net][mods]") {
    Opened o("openmoo2-net-page-reasons", 0);
    Mods guests("openmoo2-net-page-reasons-mods");
    o.dress_guest = [&](app::Session& session) { guests.begin(session); };
    AtPage p(o, "openmoo2-net-page-reasons-seats");
    const auto stays = [&] {
        CHECK(p.program.shown() == "net-join");
        CHECK_FALSE(p.session->net_game);
        CHECK(p.page().typed() == kHere);
        CHECK_FALSE(p.page().view().busy);
        CHECK(p.session->data_notice.empty());
    };
    // Nobody listens.
    p.joins(kHere);
    CHECK(p.message().find("Nobody answers at this address") == 0);
    stays();
    // Somebody takes the call and never says a word: at most fifteen seconds, and CANCEL ends it at once.
    o.gather(choice(4, 2, "ANNA"));
    o.line->weather().lost = 10'000;
    const Millis since = o.now;
    p.joins(kHere);
    CHECK(o.now - since <= 16'000);
    CHECK(p.message().find("Nobody answers at this address") == 0);
    stays();
    p.click(ui::NetJoinScreen::join_rect());
    p.rounds(20);
    CHECK(p.page().view().busy);
    CHECK(p.page().view().message == "Connecting ...");
    p.click(ui::NetJoinScreen::cancel_rect());
    p.rounds(2);
    CHECK(p.message().empty());
    stays();
    o.line->weather().lost = 0;
    o.rounds(1200);  // the host lets go of what came halfway
    // Other mods: each part that differs is named.
    p.session->mods = {guests.has(*p.session, "test.looks")};
    p.joins(kHere);
    CHECK(p.message() == "The guest has the mod test.looks 1.0.0 (" +
                             p.session->mods.front().substr(std::string{"test.looks:"}.size()) +
                             ") on, the host has not.");
    stays();
    CHECK(p.page().typed_code().empty());  // it has done its work: the seat is his, and needs none any more
    CHECK(o.who(1) == Who::gone);
    p.session->mods.clear();
    // He has lost the seat: somebody else has got a new code for it.
    o.press(Action::new_code, 1);
    o.round();
    Program& ben = o.joins();
    REQUIRE(Opened::line_of(ben).here());
    p.joins(kHere, "");
    CHECK(
        p.message() ==
        "There is no seat for you in this game, or the line was disturbed. Whoever opened it can give you a new code.");
    stays();
    // German has a sentence of its own for it.
    p.session->language = Language::german;
    p.joins(kHere, "");
    CHECK(p.message() ==
          "In diesem Spiel ist kein Platz f\xC3\xBCr dich, oder die Verbindung wurde gest\xC3\xB6rt. Wer es ge\xC3\xB6"
          "ffnet hat, kann dir einen neuen Code geben.");
    p.session->language = Language::english;
    // And when there is room he gets in by the same button, after a wrong code with the right one.
    o.press(Action::add);
    o.round();
    const std::string right = p.code(), wrong = right.substr(0, 7) + (right[7] == 'A' ? "B" : "A");
    p.joins(kHere, wrong);
    CHECK(p.message() == "The code is not right, or the line broke. Please type it again.");
    stays();
    CHECK(p.page().typed_code() == wrong);
    CHECK(p.page().types_code());
    CHECK(o.game().waiting_room().seats.at(2).wrong_codes == 1);
    CHECK(p.code() == right);
    p.joins(kHere, right.substr(0, 4) + "-" + right.substr(4, 2) + " " + right.substr(6));
    CHECK(p.program.shown() == "net-room");
    CHECK(o.who(2) == Who::here);
}

TEST_CASE("network page: the room of a guest, and back to it with one click after a new start (#2877)", "[app][net]") {
    Opened o("openmoo2-net-page-back", 0);
    o.gather(choice(4, 2, "ANNA"));
    AtPage p(o, "openmoo2-net-page-back-seats");
    p.joins(" 127.0.0.1 ");
    CHECK(p.called == std::vector<std::string>{kHere});
    REQUIRE(p.program.shown() == "net-room");
    CHECK(p.program.screens->names().size() == 1);
    const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(p.program.screens->top());
    REQUIRE(room->view().seats.size() == 2);
    CHECK(room->view().seats[0].name == "ANNA");
    CHECK(room->view().seats[1].state == "you");
    CHECK(room->view().seats[1].no_banner);
    // No button of the other computer: his own race, the settings, and leaving.
    CHECK(room->view().seats[0].buttons.empty());
    REQUIRE(room->view().seats[1].buttons.size() == 1);
    CHECK(room->view().seats[1].buttons[0].action == Action::choose);
    REQUIRE(room->view().buttons.size() == 2);
    dynamic_cast<app::JoinedGame&>(*p.session->net_game).choose(choice(7, 5, "CLEO"));
    p.rounds(40);
    CHECK(room->view().seats[1].name == "CLEO");
    CHECK_FALSE(room->view().seats[1].no_banner);
    const app::SeatKey secret = p.line().secret();

    // His program ends before the game has begun, and he comes back by the list.
    p.starts();
    o.rounds(20);
    REQUIRE(o.who(1) == Who::gone);
    REQUIRE(p.page().view().places.size() == 1);
    CHECK(p.page().view().places[0].address == kHere);
    CHECK(p.page().view().places[0].more == "ANNA, not begun yet");
    CHECK(p.page().typed() == kHere);
    p.click(ui::NetJoinScreen::place_rect(0));
    p.waits();
    REQUIRE(p.program.shown() == "net-room");
    CHECK(p.line().secret() == secret);
    CHECK(o.who(1) == Who::here);
    CHECK(o.game().next_game()->choice(1)->ruler_name == "CLEO");  // her race is still hers

    // The same in the middle of her turn.
    o.press(Action::begin);
    o.host_sits_down();
    p.rounds(40);
    CHECK(p.program.shown() == "hand-over");
    o.ends(o.host);
    for (int n = 0; n < 4000 && p.program.shown() != "galaxy-map"; ++n) {
        p.round();
    }
    REQUIRE(p.program.shown() == "galaxy-map");
    p.rounds(400);  // the date is written at most every five seconds
    const auto date = app::stardate_text(*o.session, save::full_stardate(*o.session->save), 0);
    p.starts();
    o.rounds(20);
    CHECK(o.who(1) == Who::gone);
    REQUIRE(p.page().view().places.size() == 1);
    CHECK(p.page().view().places[0].more == "ANNA, stardate " + date);
    p.click(ui::NetJoinScreen::place_rect(0));
    p.waits();
    CHECK(p.line().secret() == secret);
    for (int n = 0; n < 4000 && p.program.shown() != "galaxy-map"; ++n) {
        p.round();
    }
    CHECK(p.program.shown() == "galaxy-map");
    CHECK(app::human_at_computer(*o.session) == std::uint16_t{1});
}

TEST_CASE("network page: another game at the same address keeps the seat of the one before (#2877)", "[app][net]") {
    Opened o("openmoo2-net-page-games", 0);
    AtPage p(o, "openmoo2-net-page-games-seats");
    app::SeatStore store(p.store);
    const app::SeatKey first = test::seat_key(1), second = test::seat_key(2);
    REQUIRE(store.keep_seat_at({.place = kHere, .secret = first, .host = "ANNA", .stardate = 35120}));
    REQUIRE(store.keep_seat_at({.place = kHere, .secret = second, .host = "BEN", .stardate = 35010}));
    // What is no address is not shown, whoever has written it into the file.
    REQUIRE(store.keep_seat_at({.place = "call me now", .secret = second, .host = "X", .stardate = 35010}));
    p.starts();
    REQUIRE(p.page().view().places.size() == 2);
    CHECK(p.page().view().places[0].more.starts_with("BEN"));
    // The game that is open there is the older of the two: he types the address and gets its seat.
    o.gather(choice(4, 2, "ANNA"));
    o.game().host()->give_away(1, first);
    p.joins(kHere, "");
    REQUIRE(p.program.shown() == "net-room");
    CHECK(p.line().secret() == first);
    CHECK(store.guest_seats().size() == 3);
    // In one that he does not know he needs a code, and both seats stay his.
    p.starts();
    o.rounds(20);
    REQUIRE(p.page().view().places.size() == 2);
    o.game().host()->give_away(1);
    p.click(ui::NetJoinScreen::place_rect(1));
    p.waits();
    REQUIRE(p.program.shown() == "net-join");
    CHECK(p.message().starts_with("There is no seat for you in this game, or the line was disturbed."));
    CHECK(o.game().waiting_room().seats.at(1).wrong_codes == 0);  // nobody has guessed
    p.joins(kHere);
    REQUIRE(p.program.shown() == "net-room");
    CHECK(p.line().secret() != first);
    CHECK(p.line().secret() != second);
    CHECK(store.guest_seats().size() == 4);
}

TEST_CASE("network page: whoever loses the seat reads why, and can go to another address (#2877)", "[app][net]") {
    Opened o("openmoo2-net-page-lost", 0);
    o.gather(choice(4, 2, "ANNA"));
    AtPage p(o, "openmoo2-net-page-lost-seats");
    p.joins(kHere);
    REQUIRE(p.program.shown() == "net-room");
    o.press(Action::remove, 1);
    o.answers(0);
    for (int n = 0; n < 200 && p.program.shown() != "choice-box"; ++n) {
        p.round();
    }
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.program.screens->top());
    REQUIRE(box != nullptr);
    CHECK(box->words().text == "There is no seat for you in this game. Whoever opened it can give you a new code.");
    REQUIRE(box->options().size() == 2);
    CHECK(box->options()[0].text == "Another address");
    p.rounds(60);
    const auto other = box->option_rect(0);
    REQUIRE(other.has_value());
    p.click(*other);
    p.rounds(40);
    REQUIRE(p.program.shown() == "net-join");
    CHECK(p.program.screens->names().size() == 2);
    CHECK_FALSE(p.session->net_game);
    CHECK(p.page().typed() == kHere);
    // The seat is free: he joins as somebody new, and leaves the room by its button.
    p.joins(kHere);
    REQUIRE(p.program.shown() == "net-room");
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    p.program.screens->handle(escape);
    p.rounds(60);
    const auto* const question = dynamic_cast<const ui::ChoiceBoxScreen*>(p.program.screens->top());
    REQUIRE(question != nullptr);
    p.click(*question->option_rect(0));
    p.rounds(20);
    CHECK(p.program.shown() == "menu");
    CHECK_FALSE(p.session->net_game);
    CHECK(o.who(1) == Who::gone);  // it stays his
}

TEST_CASE("network page: a guest can leave, however often the other computer changes its mind (#2877)", "[app][net]") {
    Opened o("openmoo2-net-page-flips", 2);
    o.open();
    AtPage p(o, "openmoo2-net-page-flips-seats");
    p.joins(kHere);
    REQUIRE(p.program.shown() == "net-room");
    const int every = GENERATE(0, 1, 2, 5, 15, 35, 50, 70, 100);  // rounds between two words, 0 = none
    CAPTURE(every);
    const bool flips = every != 0;
    bool gathers = false;
    if (!flips) {
        o.game().host()->gather(false);  // the console: nobody has called him to a map yet
        p.rounds(100);
        REQUIRE(p.program.shown() == "hand-over");
    }
    // He presses what leads out as soon as he sees it, once in a second.
    const Millis since = o.now;
    int press = 0;
    while (p.program.shown() != "menu" && o.now - since < 60'000) {
        if (flips && press % every == 0) {
            o.game().host()->gather(std::exchange(gathers, !gathers));
        }
        p.round();
        if (++press % 60 != 0 || p.program.screens->fading()) {
            continue;
        }
        const std::string shown = p.program.shown();
        if (shown == "net-room") {
            const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(p.program.screens->top());
            p.click(*room->place_of(Action::close));
        } else if (shown == "hand-over") {
            p.click(ui::HandOverScreen::button_rect(0));
        } else if (const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.program.screens->top())) {
            p.click(*box->option_rect(0));
        }
    }
    CHECK(p.program.shown() == "menu");
    CHECK(o.now - since < 30'000);
    p.rounds(5);
    CHECK_FALSE(p.session->net_game);
}

TEST_CASE("lost press: the page to join a network game (#1507, #2877)", "[ui][lost-press][net]") {
    int acts = 0;
    const auto make = [&acts] {
        const auto act = [&acts] {
            ++acts;
            return ui::Transition::pop();
        };
        return std::make_unique<ui::NetJoinScreen>(
            std::make_shared<ui::NetRoomArt>(), kHere,
            [] { return ui::NetJoinView{.places = {{.address = kHere}}, .join = "Join", .cancel = "Cancel"}; },
            ui::NetJoinScreen::Acts{.join = [act](const std::string&, const std::string&) { return act(); },
                                    .again = [act](std::size_t) { return act(); },
                                    .cancel = act});
    };
    const auto middle = [](const render::Rect& r) { return render::Point{r.x + r.w / 2, r.y + r.h / 2}; };
    lost_press::check<ui::NetJoinScreen>(
        make, {.points = {middle(ui::NetJoinScreen::join_rect()), middle(ui::NetJoinScreen::cancel_rect()),
                          middle(ui::NetJoinScreen::place_rect(0)), middle(ui::NetJoinScreen::field()),
                          middle(ui::NetJoinScreen::code_field())},
               .acts = [&acts] { return acts; },
               .shows = lost_press::nothing});
}

TEST_CASE("network page: the keyboard types the address, Enter joins and Escape cancels (#2877)", "[ui][net]") {
    std::string joined, with;
    int cancelled = 0;
    bool busy = false;
    ui::NetJoinScreen screen(std::make_shared<ui::NetRoomArt>(), {},
                             [&busy] { return ui::NetJoinView{.join = "Join", .busy = busy}; },
                             {.join =
                                  [&joined, &with](const std::string& address, const std::string& code) {
                                      joined = address;
                                      with = code;
                                      return ui::Transition::stay();
                                  },
                              .cancel =
                                  [&cancelled] {
                                      ++cancelled;
                                      return ui::Transition::stay();
                                  }});
    ui::TextTools tools;
    screen.set_text_tools(&tools);
    const auto key = [&screen](ui::Key which, char character = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = which;
        e.character = character;
        (void)screen.handle(e);
    };
    key(ui::Key::enter);
    CHECK(joined.empty());  // nothing is typed: JOIN is dark
    CHECK(screen.takes_text());
    CHECK(screen.mark_fields().places.size() == 1);
    screen.type("127.0.0.1");
    (void)screen.tick();
    CHECK(screen.mark_fields().places.size() == 2);
    key(ui::Key::backspace);
    CHECK(screen.typed() == "127.0.0.");
    screen.type("127.0.0.1");
    key(ui::Key::enter);
    CHECK(joined == "127.0.0.1");
    CHECK(with.empty());
    // Tab goes to the code and back; small letters are the same as capital ones.
    key(ui::Key::tab);
    CHECK(screen.types_code());
    for (const char c : std::string{"krtm abcd"}) {
        key(c == ' ' ? ui::Key::space : ui::Key::character, c);
    }
    CHECK(screen.typed_code() == "KRTM ABCD");
    CHECK(screen.typed() == "127.0.0.1");
    key(ui::Key::enter);
    CHECK(with == "KRTM ABCD");
    key(ui::Key::tab);
    CHECK_FALSE(screen.types_code());
    // And so does a click.
    ui::InputEvent press;
    press.type = ui::InputEvent::Type::mouse_down;
    press.button = ui::MouseButton::left;
    press.pos = {ui::NetJoinScreen::code_field().x + 5, ui::NetJoinScreen::code_field().y + 5};
    (void)screen.handle(press);
    press.type = ui::InputEvent::Type::mouse_up;
    (void)screen.handle(press);
    CHECK(screen.types_code());
    key(ui::Key::tab);
    busy = true;
    joined.clear();
    (void)screen.tick();
    CHECK_FALSE(screen.takes_text());
    key(ui::Key::enter);
    key(ui::Key::backspace);
    CHECK(joined.empty());
    CHECK(screen.typed() == "127.0.0.1");
    key(ui::Key::escape);
    CHECK(cancelled == 1);
}

// A player has the ways of NETWORK, and until somebody uses one the library of the line does not even run. A program
// without a window never gets to another computer: with --network it stays on this one (options.cpp takes that option
// with --headless alone), without it there is no way at all. What NETWORK says then: net_join_data_test.cpp.
TEST_CASE("network start: who has a way to a network game, and how far it leads (#2595)", "[app][net]") {
    const auto begins = [](const app::Options& options, app::Session& session) {
        app::NetStart start(options);
        ui::ScreenStack none;
        const std::string error = start.begin(session, none, [] {});
        if (options.network_port == 0) {  // only the program itself hands out the way to the network
            CHECK_FALSE(session.new_net_game);
            CHECK_FALSE(session.join_net_game);
        }
        start.offer_network(session, [] {});
        return error;
    };
    {
        app::Session session;
        CHECK(begins({}, session).empty());
        CHECK(session.new_net_game);
        CHECK(session.join_net_game);
        CHECK(session.join_reach == net::Reach::others);
        CHECK_FALSE(session.net_game);
        CHECK_FALSE(net::LineLibrary::started());
    }
    {
        app::Options headless;
        headless.headless = true;
        app::Session session;
        CHECK(begins(headless, session).empty());
        CHECK_FALSE(session.new_net_game);
        CHECK_FALSE(session.join_net_game);
        CHECK(session.join_reach == net::Reach::here);
        CHECK_FALSE(net::LineLibrary::started());
        // Whatever asks for a line in such a program gets none that leads away from it. 10.254.253.252: not its own.
        net::LibraryConnector door({.port = 41999, .address = 0x0AFEFDFC, .reach = net::Reach::others});
        const auto place = door.listen();
        REQUIRE_FALSE(place.has_value());
        CHECK(place.error().find("may not open a port there") != std::string::npos);
    }
    if (content::environment_variable("OPENMOO2_LINE_TESTS").empty()) {
        return;  // the other half starts the library of the line
    }
    app::Options hidden;
    hidden.headless = true;
    hidden.network_port = 24000;
    app::Session session;
    CHECK(begins(hidden, session).empty());
    CHECK(session.new_net_game);
    CHECK(session.join_net_game);
    CHECK(session.join_reach == net::Reach::here);
}

// The file with the codes for the tests with two real programs: only one of this account alone is believed.
TEST_CASE("network start: no code is taken out of a file that others can write (#2595)", "[app][net]") {
    if (content::environment_variable("OPENMOO2_LINE_TESTS").empty()) {
        SKIP("starts the library of the line: only with OPENMOO2_LINE_TESTS, see tests/CMakeLists.txt");
    }
    const fs::path file = seats_file("openmoo2-net-start-codes").parent_path() / "codes.txt";
    const auto begins = [&file] {
        app::Options options;
        options.headless = true;
        options.net_place = kHere;
        options.net_code = "@" + content::to_utf8(file);
        app::NetStart start(options);
        const auto session = two_tables::program(data_with_room("openmoo2-net-start"), std::nullopt);
        ui::ScreenStack stack;
        const std::string error = start.begin(*session, stack, [] {});
        session->net_game.reset();
        return error;
    };
    REQUIRE_FALSE(replace_private_file(file, bytes_of("1 KRTMABCD\n")).has_value());
    CHECK(begins().empty());
    REQUIRE(fs::remove(file));
    std::ofstream(file) << "1 KRTMABCD\n";  // with the rights of its folder
#ifndef _WIN32
    fs::permissions(file, fs::perms::group_read | fs::perms::others_read, fs::perm_options::add);
#endif
    CHECK(begins().find("--join needs the code") == 0);
}

// ---- the walk (#2877) ----

namespace {

// Three people with the page and a host who opens one new game after the other: they join by the address or by a click,
// want the same races and banners, change them, leave, start their programs anew, and their lines break; the host adds
// seats, takes them back and begins when he can. Nobody waits for ever, nobody has the race, the banner or the seat of
// somebody else, everybody sees the room as it is, and the game is made with exactly what was chosen.
// Adds to `done` how often each thing was done.
void page_walk(std::uint32_t seed, int games, std::map<std::string, int>& done) {
    CAPTURE(seed);
    Opened o(std::format("openmoo2-net-page-walk-{}", seed), 0);
    std::mt19937 luck(seed);  // the same numbers with every compiler
    const auto roll = [&luck](int below) { return static_cast<int>(luck() % static_cast<unsigned>(below)); };
    std::deque<AtPage> people;
    for (int n = 0; n < 3; ++n) {
        people.emplace_back(o, std::format("openmoo2-net-page-walk-{}-{}", seed, n));
    }
    const auto rounds = [&](int count) {
        for (int n = 0; n < count; ++n) {
            o.round();
            for (AtPage& person : people) {
                person.program.round();
            }
        }
    };
    const auto some_choice = [&](const std::string& name) {
        return choice(static_cast<std::uint8_t>(roll(5)), static_cast<std::uint8_t>(roll(5)), name);
    };
    const auto escape = [](Program& program) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::escape;
        program.screens->handle(e);
    };
    for (int game = 0; game < games; ++game) {
        // Out of the menu, with one seat or two for the others.
        o.made.clear();
        o.gather(choice(static_cast<std::uint8_t>(roll(5)), static_cast<std::uint8_t>(roll(5)), "HOST"));
        const Millis since = o.now;
        while (o.session->net_game && o.game().next_game()) {
            std::string story;
            for (const auto& [what, count] : done) {
                story += std::format("{} {}, ", count, what);
            }
            for (const auto& seat : o.game().waiting_room().seats) {
                story += std::format("seat {}:{}{} ", seat.person.empire, static_cast<int>(seat.who),
                                     seat.person.chosen ? "+" : "");
            }
            for (AtPage& person : people) {
                story += " " + person.program.shown();
            }
            INFO("game " << game << ": " << story << "; the host shows " << o.host.shown()
                         << (o.host.screens->fading() ? " (fades)" : "") << ", notice: " << o.session->data_notice);
            REQUIRE(o.now - since < 3'000'000);
            rounds(1);
            // What holds at every moment.
            const auto& next = *o.game().next_game();
            std::set<int> races, banners, seats_taken;
            int chosen = 0;
            for (const sim::PlayerId seat : next.seats()) {
                if (const auto* const his = next.choice(seat)) {
                    races.insert(his->race);
                    banners.insert(his->banner);
                    ++chosen;
                }
            }
            REQUIRE(static_cast<int>(races.size()) == chosen);
            REQUIRE(static_cast<int>(banners.size()) == chosen);
            for (AtPage& person : people) {
                if (!person.session->net_game || !person.line().here() || !person.line().room()) {
                    continue;
                }
                const app::RoomWord& room = *person.line().room();
                CHECK_FALSE(person.line().empire().has_value());
                // Two lines on one seat only while the older one has not noticed its end yet.
                if (o.game().host()->secrets().contains(room.you) &&
                    o.game().host()->secrets().at(room.you) == person.line().secret()) {
                    CHECK(seats_taken.insert(room.you).second);
                }
            }
            if (roll(500) == 0) {  // the lines of all break, or nothing comes through for a while
                o.line->weather().cut = roll(2) == 0 ? 3'000 : 0;
                o.line->weather().lost = roll(3) == 0 ? 2'000 : 0;
                ++done["bad lines"];
            } else if (roll(60) == 0) {
                o.line->weather().cut = o.line->weather().lost = 0;
            }
            for (AtPage& person : people) {
                if (roll(40) != 0 || person.program.screens->fading()) {
                    continue;
                }
                const std::string shown = person.program.shown();
                if (shown == "net-join") {
                    if (person.page().view().busy) {
                        if (roll(8) == 0) {
                            person.click(ui::NetJoinScreen::cancel_rect());
                            ++done["cancelled"];
                        }
                    } else if (!person.page().view().places.empty() && roll(3) != 0) {
                        person.click(ui::NetJoinScreen::place_rect(
                            static_cast<std::size_t>(roll(static_cast<int>(person.page().view().places.size())))));
                        ++done["clicks on a place"];
                    } else {
                        // The code of a free seat, one that is nearly right, or none at all.
                        std::string code = person.code();
                        const int how = roll(8);
                        if (how == 0) {
                            code.back() = code.back() == 'A' ? 'B' : 'A';
                            ++done["wrong codes"];
                        }
                        person.page().type(kHere);
                        person.page().type_code(how == 1 ? std::string{} : code);
                        person.click(ui::NetJoinScreen::join_rect());
                        ++done["typed addresses"];
                    }
                } else if (shown == "net-room" && person.session->net_game) {
                    auto& joins = dynamic_cast<app::JoinedGame&>(*person.session->net_game);
                    if (const int what = roll(30); what == 0) {
                        escape(person.program);
                    } else if (what == 1) {
                        person.starts();
                        ++done["new starts"];
                    } else if (!joins.guest().choice_waits() && joins.room()) {
                        const auto his =
                            std::ranges::find(joins.room()->seats, joins.room()->you, &app::RoomWord::Seat::number);
                        if (his != joins.room()->seats.end() && (!his->chosen || what == 2)) {
                            joins.choose(some_choice("PERSON"));
                            ++done[his->chosen ? "changed races" : "races"];
                        }
                    }
                } else if (shown == "choice-box") {
                    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(person.program.screens->top());
                    const int option = roll(static_cast<int>(box->options().size()));
                    if (const auto place = box->option_rect(static_cast<std::size_t>(option))) {
                        person.click(*place);
                        ++done["boxes"];
                    }
                } else if (shown == "menu") {
                    auto page = app::open_join_page(*person.session);
                    REQUIRE(page.has_value());
                    person.program.screens->push(std::move(*page));
                } else if (box_open(person.program)) {
                    click_at(*person.program.screens, kSomewhere);
                    done["taken by others"] +=
                        person.program.shown() == "notice-box" ? 0 : 1;  // the words about a race that is gone
                }
            }
            if (roll(120) != 0 || o.host.screens->fading()) {
                continue;
            }
            const std::string shown = o.host.shown();
            if (shown == "choice-box") {
                const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(o.host.screens->top());
                const int option = roll(static_cast<int>(box->options().size()));
                if (const auto place = box->option_rect(static_cast<std::size_t>(option))) {
                    click_at(*o.host.screens, {place->x + place->w / 2, place->y + place->h / 2});
                    ++done["removed"];
                }
            } else if (shown != "net-room") {
                click_at(*o.host.screens, kSomewhere);
            } else if (dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top())->view().buttons.front().enabled &&
                       o.game().waiting_room().begin == Block::none) {  // he sees it lit
                // What BEGIN makes is what stood in the room.
                std::vector<app::NewGameChoices> expected;
                for (const sim::PlayerId seat : next.seats()) {
                    expected.push_back(*next.choice(seat));
                }
                const auto before = o.game().host()->secrets();
                std::set<net::KnownName> kept;
                for (const auto& [seat, secret] : before) {
                    kept.insert(secret.name);
                }
                o.fails = roll(3) == 0 ? (roll(2) == 0 ? Fails::at_once : Fails::late) : Fails::no;
                o.press(Action::begin);
                if (o.fails != Fails::no) {
                    REQUIRE(o.game().next_game());
                    CHECK(o.game().host()->secrets() == before);
                    ++done["failed games"];
                } else {
                    REQUIRE(o.made.size() == expected.size());
                    for (std::size_t n = 0; n < expected.size(); ++n) {
                        CHECK(o.made[n].race == expected[n].race);
                        CHECK(o.made[n].banner == expected[n].banner);
                        CHECK(o.made[n].ruler_name == expected[n].ruler_name);
                    }
                    std::set<net::KnownName> now;
                    for (const auto& [empire, secret] : o.game().host()->secrets()) {
                        CHECK(empire < expected.size());
                        now.insert(secret.name);
                    }
                    CHECK(now == kept);
                    ++done["games"];
                }
                o.fails = Fails::no;
            } else {
                const auto fields = o.host.screens->top()->mark_fields().places;
                const render::Rect at = fields[static_cast<std::size_t>(roll(static_cast<int>(fields.size())))];
                const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top());
                const bool not_now = at == *room->place_of(Action::close) || at == *room->place_of(Action::settings) ||
                                     std::ranges::any_of(o.game().waiting_room().seats, [&](const auto& seat) {
                                         return room->place_of(Action::mine, seat.person.empire) == at ||
                                                room->place_of(Action::choose, seat.person.empire) == at;
                                     });
                // Made with three people at most, as the small galaxy of the tests has homes for them.
                if (!not_now && !(at == *room->place_of(Action::add) && next.seats().size() >= 3)) {
                    click_at(*o.host.screens, {at.x + at.w / 2, at.y + at.h / 2});
                    ++done["buttons of the host"];
                }
            }
        }
        // The game runs: everybody who is there gets an empire of their own. Then it is closed.
        o.line->weather().cut = o.line->weather().lost = 0;
        rounds(200);
        std::set<int> empires;
        for (AtPage& person : people) {
            if (person.session->net_game && person.line().here()) {
                REQUIRE(person.line().empire().has_value());
                CHECK(empires.insert(int{*person.line().empire()}).second);
                CHECK_FALSE(person.line().room().has_value());
            }
        }
        o.session->net_game.reset();
        o.session->forget_game();
        o.session->save.reset();
        o.session->in_game = false;
        o.host.screens = std::make_unique<ui::ScreenStack>();  // the room stands alone, as in the program
    }
}

}  // namespace

TEST_CASE("network page: three people walk through the page, the room and the games of one host (#2877)",
          "[app][net][hotseat]") {
    std::map<std::string, int> done;
    for (std::uint32_t seed = 1; seed <= 4; ++seed) {
        page_walk(seed, 4, done);
    }
    std::string story;
    for (const auto& [what, count] : done) {
        story += std::format("{} {}, ", count, what);
    }
    INFO(story);
    for (const char* what :
         {"bad lines", "cancelled", "clicks on a place", "typed addresses", "wrong codes", "new starts", "races",
          "changed races", "boxes", "taken by others", "removed", "games", "failed games", "buttons of the host"}) {
        CAPTURE(what);
        CHECK(done[what] > 0);
    }
}

TEST_CASE("network page: as many walks of three people as somebody wants to wait for", "[.][net-walk]") {
    std::istringstream seeds(content::environment_variable("OPENMOO2_WALK_SEEDS"));  // "1 200"
    std::uint32_t first = 0, last = 0;
    REQUIRE((seeds >> first >> last));
    std::map<std::string, int> done;
    for (std::uint32_t seed = first; seed < last; ++seed) {
        page_walk(seed, 6, done);
    }
}
