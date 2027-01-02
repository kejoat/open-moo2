// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What stands in the way of a save (#556, #1122, docs/design/kept-games.md): of each game the state played furthest
// stays, up to ten games. Synthetic games only; every folder is a temporary one.
#include "openmoo2/app/kept_games.hpp"

#include <algorithm>
#include <barrier>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "../held_file.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;

namespace {

constexpr auto kRemake = save::SidecarMode::modern;
constexpr auto kClassic = save::SidecarMode::classic;

// The orders of a way up to a date, one every fifth turn. A way is written as its branches: "a", or "a150b" for the way
// that leaves the first one at 3515.0.
std::vector<std::string> orders_of(const std::string& way, int date) {
    std::vector<std::string> out;
    for (int turn = 0; 35000 + turn < date; turn += 5) {
        char branch = way.front();
        for (std::size_t at = 1; at < way.size();) {
            std::size_t digits = 0;
            const int from = std::stoi(way.substr(at), &digits);
            at += digits;
            branch = turn >= from ? way.at(at) : branch;
            ++at;
        }
        out.push_back(std::to_string(35000 + turn) + " order " + branch);
    }
    return out;
}

// The running game at another date of a way, as a program that has just loaded that save.
void load_state(app::Session& session, int date, const std::string& way = "a") {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    game->header.stardate_x10 = static_cast<std::uint16_t>(date);
    session.save = game;
    session.journal = orders_of(way, date);
    session.own_files = std::make_shared<app::OwnFiles>();
}

// A state of the running game in a file, of which the session knows nothing afterwards.
void put_state(app::Session& session, const fs::path& file, int date, const std::string& way) {
    const auto journal = std::exchange(session.journal, orders_of(way, date));
    save::SaveFile game = *session.save;
    game.header.stardate_x10 = static_cast<std::uint16_t>(date);
    REQUIRE(app::write_game_save(session, game, file).empty());
    session.journal = journal;
    session.own_files->files.erase(file);
}

// Another game: its first star stands at `place`.
void other_game(app::Session& session, std::uint16_t place, int date, const std::string& way = "a") {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    game->stars[0].x = place;
    session.save = game;
    load_state(session, date, way);
}

void played(const fs::path& file, int hours_ago) {
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(hours_ago));
}

int date_of(const fs::path& file) {
    return static_cast<int>(app::read_save_slot(file, 1).stardate_x10);
}

// The dates of the kept games in a folder, in order; not the backups.
std::vector<int> kept_dates(const fs::path& dir) {
    std::vector<int> out;
    for (const fs::path& file : app::kept_files(dir)) {
        if (app::is_kept_game(file)) {
            out.push_back(date_of(file));
        }
    }
    std::ranges::sort(out);
    return out;
}

// Every file of a folder with its content.
std::map<std::string, std::string> contents(const fs::path& dir) {
    std::map<std::string, std::string> out;
    for (const auto& e : fs::directory_iterator(dir)) {
        out[e.path().filename().string()] = bytes_of(e.path());
    }
    return out;
}

using Dates = std::vector<int>;

}  // namespace

TEST_CASE("kept games: the end of every way stays, however often he looks back (#1122)", "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-ways-of", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    const auto leave = [&](int date, const std::string& way, const Dates& kept) {
        INFO("left at " << date << " on the way " << way);
        load_state(g.session, date, way);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(date_of(ten) == date);
        CHECK(kept_dates(g.root) == kept);
    };
    leave(35200, "a", {});
    played(ten, 9);
    const std::string furthest = bytes_of(ten);
    // One old save after the other, some with a few turns: all of them lie on the way to 200.
    for (const int date : {35100, 35050, 35103, 35020}) {
        leave(date, "a", {35200});
    }
    CHECK(bytes_of(app::kept_files(g.root).front()) == furthest);
    // (( )) here and below: the test framework cannot print a file's time on macOS (#2925).
    CHECK((fs::last_write_time(app::kept_files(g.root).front()) <
           fs::file_time_type::clock::now() - std::chrono::hours(8)));  // the day it was played
    // Tries from old saves are ways of their own.
    leave(35110, "a100b", {35200});
    leave(35108, "a100c", {35110, 35200});
    leave(35060, "a50d", {35108, 35110, 35200});
    leave(35058, "a50e", {35060, 35108, 35110, 35200});
    leave(35057, "a50f", {35058, 35060, 35108, 35110, 35200});
    // More than five: the one goes with which the fewest turns are lost, of two like that the older one.
    leave(35056, "a50g", {35057, 35058, 35060, 35110, 35200});
    leave(35055, "a50h", {35056, 35058, 35060, 35110, 35200});
    leave(35052, "a50i", {35055, 35058, 35060, 35110, 35200});
    // The one written last stays only when it is worth four turns.
    leave(35010, "a", {35055, 35058, 35060, 35110, 35200});
    // Played on past an end of a way: that one lies on the way now, and 200 does not.
    leave(35130, "a100b", {35055, 35058, 35060, 35110, 35200});
    leave(35010, "a", {35055, 35058, 35060, 35130, 35200});
}

TEST_CASE("kept games: when two have to go it is counted anew after the first (#1122)", "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-anew", kRemake);
    fs::create_directories(g.root);
    // Two ways that parted at 185 are worth five turns each, as long as the other one is there.
    const std::vector<std::pair<int, std::string>> ways{{35200, "a"},    {35190, "a150b"}, {35190, "a150b185c"},
                                                        {35060, "a50d"}, {35061, "a50e"},  {35062, "a50f"}};
    int number = 0;
    for (const auto& [date, way] : ways) {
        const fs::path file = g.root / ("KEPT" + std::to_string(++number) + ".omsave");
        put_state(g.session, file, date, way);
        played(file, 100 - number);
    }
    put_state(g.session, g.root / "SAVE10.omsave", 35063, "a50g");
    load_state(g.session, 35010);
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(kept_dates(g.root) == Dates{35061, 35062, 35063, 35190, 35200});
}

TEST_CASE("kept games: the way that is played now is kept, even if an older dead end was further (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-dead-end", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    // A lost war: its last turn but one in AUTOSAVE, and slot 10 when he left at 200.
    load_state(g.session, 35199);
    REQUIRE(app::write_turn_save(g.session, g.root, 1, *g.session.save).empty());
    load_state(g.session, 35200);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 30);
    // Back to 150 on purpose, over both places, and on to 190.
    load_state(g.session, 35150);
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(app::write_turn_save(g.session, g.root, 1, *g.session.save).empty());
    CHECK(kept_dates(g.root) == Dates{35200});  // 199 lies on the way to it
    fs::remove(g.root / "AUTOSAVE.omsave");
    load_state(g.session, 35190, "a150b");
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 5);
    // A turn of the running game with one more order.
    const auto play_on = [&](int date, const std::string& order) {
        g.session.journal.push_back(std::to_string(g.session.save->header.stardate_x10) + " " + order);
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        game->header.stardate_x10 = static_cast<std::uint16_t>(date);
        g.session.save = game;
        REQUIRE(app::write_auto_save(g.session).empty());
    };
    SECTION("another game takes slot 10") {
        other_game(g.session, 1002, 35300);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35190, 35200});
    }
    SECTION("short looks at old saves, one with a few turns played") {
        for (const int look : {35103, 35050, 35040}) {
            load_state(g.session, look);
            REQUIRE(app::write_auto_save(g.session).empty());
        }
        CHECK(kept_dates(g.root) == Dates{35190, 35200});
    }
    SECTION("the lost war is opened again and played on for a turn") {
        load_state(g.session, 35100);
        REQUIRE(app::write_auto_save(g.session).empty());
        for (const fs::path& file : app::kept_files(g.root)) {
            if (date_of(file) == 35200) {
                REQUIRE(app::load_into_session(g.options, g.session, file).has_value());
                break;
            }
        }
        REQUIRE(g.session.save->header.stardate_x10 == 35200);
        play_on(35201, "once more");
        other_game(g.session, 1002, 35300);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35190, 35201});
    }
    SECTION("an evening with the quick save and the quick load") {
        const fs::path three = g.root / "SAVE3.omsave";
        put_state(g.session, three, 35150, "a");
        played(three, 29);
        REQUIRE(app::load_into_session(g.options, g.session, three).has_value());
        const fs::path quick = app::quick_save_path(g.options, g.session);
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        play_on(35152, "one way");
        CHECK(kept_dates(g.root) == Dates{35190, 35200});
        REQUIRE(app::load_into_session(g.options, g.session, quick).has_value());
        play_on(35153, "another way");
        CHECK(kept_dates(g.root) == Dates{35152, 35190, 35200});
        // Continue offers the one written last, not the lost war.
        load_state(g.session, 35020);
        REQUIRE(app::write_auto_save(g.session).empty());
        const auto further = app::further_state(g.session, ten);
        REQUIRE(further);
        CHECK(further->progress.stardate == 35153);
    }
}

TEST_CASE("kept games: in a campaign the last state of a map stays, and maps count before turns (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-campaign", kRemake);
    fs::create_directories(g.root);
    const fs::path ten = g.root / "SAVE10.omsave";
    const auto run_of = [](int maps, int attempt) {
        campaign::Run run{
            .campaign = "story", .version = "1", .sha256 = std::string(64, 'a'), .seed = 5, .station = "map"};
        run.attempts = static_cast<decltype(run.attempts)>(attempt);
        for (int k = 0; k < maps; ++k) {
            run.results.push_back({.station = "before", .result = "won", .turns = 40});
        }
        return run;
    };
    const auto put = [&](const fs::path& file, int maps, int attempt, int date, const std::string& way, int hours_ago) {
        const save::SaveFile game =
            synthetic_game(static_cast<std::uint32_t>(70 + maps), static_cast<std::uint16_t>(date));
        save::Sidecar settings;
        settings.mode = kRemake;
        settings.journal = orders_of(way, date);
        settings.campaign_run = campaign::run_lines(run_of(maps, attempt));
        const std::string error = save::write_remake_game(file, game, settings, save::kOriginNewGame, {});
        INFO(error);
        REQUIRE(error.empty());
        played(file, hours_ago);
    };
    // The running game stands at the start of a map; only what is in its way is asked for here.
    const auto make_way = [&](int maps, int attempt, int date) {
        load_state(g.session, date);
        auto campaign = std::make_shared<app::CampaignGame>();
        campaign->run = run_of(maps, attempt);
        g.session.campaign = campaign;
        g.session.origin = std::string{save::kOriginNewGame};
        g.session.origin_sha256.clear();
        app::Keeping keeping(g.session, app::SaveWriter::automatic, *g.session.save);
        REQUIRE(keeping.make_way(ten));
        keeping.written();
        g.session.campaign.reset();
    };
    put(ten, 0, 1, 35060, "a", 50);
    make_way(1, 1, 35001);  // the first save of the second map
    CHECK(kept_dates(g.root) == Dates{35060});
    put(ten, 1, 1, 35040, "a", 40);
    make_way(1, 2, 35001);  // a new attempt at the map: nobody knows that the older one was lost (#1575)
    CHECK(kept_dates(g.root) == Dates{35040, 35060});
    // The third map at turn 5, and tries on the first one: these go first, although they are longer.
    put(ten, 2, 1, 35005, "a", 30);
    int hours = 20;
    const std::vector<std::pair<int, std::string>> tries{
        {35031, "a10b"}, {35032, "a10c"}, {35033, "a10d"}, {35034, "a10e"}, {35035, "a10f"}};
    for (const auto& [date, way] : tries) {
        make_way(0, 1, 35001);
        put(ten, 0, 1, date, way, hours--);
    }
    make_way(0, 1, 35001);
    const Dates kept = kept_dates(g.root);
    CHECK(kept.size() == app::kStatesOfGame);
    CHECK(std::ranges::count(kept, 35005) == 1);
    CHECK(std::ranges::count(kept, 35060) == 1);
    CHECK(std::ranges::count(kept, 35035) == 1);  // written last
    CHECK(std::ranges::count(kept, 35031) == 0);
}

TEST_CASE("kept games: who only looks at a save and leaves writes nothing (#1122)", "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-look-c" : "openmoo2-kept-look", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path ten = g.root / ("SAVE10" + suffix);
        const fs::path three = g.root / ("SAVE3" + suffix);
        REQUIRE(app::save_to_slot(g.session, 3, "old").empty());
        played(three, 50);
        load_state(g.session, 35100);
        REQUIRE(app::write_auto_save(g.session).empty());
        const std::string before = bytes_of(ten);
        for (const bool window : {true, false}) {
            INFO((window ? "the X of the window" : "the menu"));
            const auto leave = [&] {
                if (window) {
                    CHECK(app::close_program(g.options, g.session, true) == nullptr);
                } else {
                    CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
                }
            };
            REQUIRE(app::load_into_session(g.options, g.session, three).has_value());
            CHECK(app::nothing_played(g.session) == !classic);
            leave();
            CHECK((bytes_of(ten) == before) == !classic);  // Classic as the original
            if (classic) {
                continue;
            }
            CHECK(app::kept_files(g.root).empty());
            // The file he looked at is gone: his game is nowhere else.
            const std::string old = bytes_of(three);
            fs::remove(three);
            CHECK_FALSE(app::nothing_played(g.session));
            std::ofstream(three, std::ios::binary) << "put there by somebody else";
            CHECK_FALSE(app::nothing_played(g.session));
            std::ofstream(three, std::ios::binary) << old;
            CHECK(app::nothing_played(g.session));
            // An order, a note on the map, a turn: anything that a save holds.
            const auto loaded = g.session.save;
            g.session.save = std::make_shared<const save::SaveFile>(*loaded);
            CHECK_FALSE(app::nothing_played(g.session));
            g.session.save = loaded;
            g.session.journal.push_back("35001 something");
            CHECK_FALSE(app::nothing_played(g.session));
            leave();
            CHECK(bytes_of(ten) != before);
            fs::remove_all(g.root);
            REQUIRE(app::save_to_slot(g.session, 3, "old").empty());
            played(three, 50);
            load_state(g.session, 35100);
            std::ofstream(ten, std::ios::binary) << before;
        }
    }
}

TEST_CASE("kept games: a click and the quick save keep a further state, too; Classic does as the original (#1122)",
          "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        for (const int way : {0, 1, 2, 3}) {
            INFO("way " << way);
            Game g = running_game(classic ? "openmoo2-kept-ways-c" : "openmoo2-kept-ways", mode);
            const auto write = [&] {
                switch (way) {
                    case 0:
                        return app::write_auto_save(g.session);
                    case 1:
                        return app::save_to_slot(g.session, 3, "mine");
                    case 2:
                        return app::write_quick_save(g.session, app::quick_save_path(g.options, g.session));
                    default:
                        return app::write_turn_save(g.session, g.root, 1, *g.session.save);
                }
            };
            load_state(g.session, 35200);
            REQUIRE(write().empty());
            load_state(g.session, 35100);
            REQUIRE(write().empty());
            CHECK(kept_dates(g.root) == (classic ? Dates{} : Dates{35200}));
        }
    }
}

// Classic can load a game of the Remake. What is written over then is a file of the Remake (#1545).
TEST_CASE("kept games: a game of the Remake loses no state in Classic either (#1545)", "[app][saves][kept][classic]") {
    Game g = running_game("openmoo2-kept-remake-in-classic", kRemake);
    g.session.program_mode = kClassic;
    g.session.comforts = ComfortFeatures::none();
    const fs::path ten = g.root / "SAVE10.omsave";
    const fs::path three = g.root / "SAVE3.omsave";
    SECTION("whoever writes keeps the further state") {
        for (const int way : {0, 1, 2}) {
            INFO("way " << way);
            fs::remove_all(g.root);
            const auto write = [&] {
                switch (way) {
                    case 0:
                        return app::write_auto_save(g.session);
                    case 1:
                        return app::save_to_slot(g.session, 3, "mine");
                    default:
                        return app::write_closing_save(g.session);
                }
            };
            load_state(g.session, 35200);
            REQUIRE(write().empty());
            load_state(g.session, 35100);
            REQUIRE(write().empty());
            CHECK(date_of(way == 1 ? three : ten) == 35100);
            CHECK(kept_dates(g.root) == Dates{35200});
        }
    }
    SECTION("a second place for the closing of the window keeps it, too") {
        fs::create_directories(g.root);
        const fs::path closed = g.root / (std::string{app::kClosedSaveName} + ".omsave");
        put_state(g.session, closed, 35200, "a");
        load_state(g.session, 35200, "a100b");
        REQUIRE(app::write_auto_save(g.session).empty());
        load_state(g.session, 35100);
        const test::HeldFile held(ten);
        REQUIRE(app::write_closing_save(g.session).empty());
        CHECK(date_of(closed) == 35100);
        CHECK(kept_dates(g.root) == Dates{35200});
    }
    SECTION("a mere look writes nothing") {
        REQUIRE(app::save_to_slot(g.session, 3, "old").empty());
        load_state(g.session, 35100);
        REQUIRE(app::write_auto_save(g.session).empty());
        const std::string before = bytes_of(ten);
        REQUIRE(app::load_into_session(g.options, g.session, three).has_value());
        REQUIRE(g.session.game_mode == kRemake);
        CHECK(app::nothing_played(g.session));
        CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(bytes_of(ten) == before);
        CHECK(app::kept_files(g.root).empty());
    }
    SECTION("a slot whose game cannot be kept is not written over without a question") {
        load_state(g.session, 35200);
        REQUIRE(app::save_to_slot(g.session, 3, "further").empty());
        const std::string there = bytes_of(three);
        load_state(g.session, 35100);
        {
            // Room for the save itself, none for a kept copy.
            const DiskFullAfter disk(1000, app::next_kept_file(g.root).filename());
            CHECK_FALSE(app::save_to_slot(g.session, 3, "mine").empty());
        }
        CHECK(bytes_of(three) == there);
        CHECK_FALSE(app::kept_question(g.session, 3).empty());
    }
}

TEST_CASE("kept games: two ways of one game, both can always be found (#1122)", "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-lines", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    load_state(g.session, 35120);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 9);
    load_state(g.session, 35060);
    REQUIRE(app::write_auto_save(g.session).empty());
    load_state(g.session, 35080, "a60b");  // the other way, played on
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 2);
    REQUIRE(kept_dates(g.root) == Dates{35120});
    const auto load_kept = [&](int date) {
        for (const fs::path& file : app::kept_files(g.root)) {
            if (date_of(file) == date) {
                REQUIRE(app::load_into_session(g.options, g.session, file).has_value());
                return;
            }
        }
        FAIL("no kept state of " << date);
    };
    SECTION("he goes on with the kept state, by mistake or on purpose, and leaves") {
        for (int round = 0; round < 3; ++round) {
            INFO("round " << round);
            const int loaded = round % 2 == 0 ? 35120 : 35080;
            load_kept(loaded);
            REQUIRE(app::write_auto_save(g.session).empty());
            CHECK(date_of(ten) == loaded);
            const auto both = [&] {
                Dates all = kept_dates(g.root);
                all.push_back(date_of(ten));
                return std::ranges::count(all, 35120) > 0 && std::ranges::count(all, 35080) > 0;
            };
            CHECK(both());
            // Saved again and again: nothing more happens.
            const Dates kept = kept_dates(g.root);
            REQUIRE(app::write_auto_save(g.session).empty());
            REQUIRE(app::save_to_slot(g.session, 10, "again").empty());
            CHECK(kept_dates(g.root) == kept);
            CHECK(both());
        }
    }
    SECTION("an older state of the same way in another file does not take its place") {
        const fs::path quick = app::quick_save_path(g.options, g.session);
        put_state(g.session, quick, 35070, "a60b");
        played(quick, 1);  // whatever the clock says
        load_kept(35120);
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35080, 35120});
    }
    SECTION("the automatic save before the state he has loaded is the same way") {
        fs::remove_all(g.root);
        REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
        put_state(g.session, ten, 35076, "a60b");
        played(g.root / "SAVE3.omsave", 1);  // the older file, as after a copy: the orders tell it
        REQUIRE(app::load_into_session(g.options, g.session, g.root / "SAVE3.omsave").has_value());
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root).empty());
    }
    SECTION("saves without orders: the date and the time are all there is") {
        fs::remove_all(g.root);
        fs::create_directories(g.root);
        const auto put = [&](const fs::path& file, int date, int hours_ago) {
            save::SaveFile game = *g.session.save;
            game.header.stardate_x10 = static_cast<std::uint16_t>(date);
            save::Sidecar settings;
            settings.mode = kRemake;
            settings.journal.assign(300, "35001 " + std::string(4000, 'x'));  // longer than a save holds: cut
            const std::string error = save::write_remake_game(file, game, settings, save::kOriginNewGame, {});
            INFO(error);
            REQUIRE(error.empty());
            played(file, hours_ago);
        };
        put(g.root / "SAVE3.omsave", 35100, 5);
        put(ten, 35090, 6);
        REQUIRE(app::load_into_session(g.options, g.session, g.root / "SAVE3.omsave").has_value());
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root).empty());  // older than the state that was loaded: the same way
        put(ten, 35095, 4);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35095});  // written since: another one
        put(ten, 35091, 3);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35091, 35095});  // and nobody can say that 91 lies behind 95
        put(ten, 35095, 2);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35091, 35095});
    }
}

TEST_CASE("kept games: when times and orders say it in a circle, one of the states stays (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-circle", kRemake);
    fs::create_directories(g.root);
    // All of one date: many orders, saved first; none that can be compared, saved later; few orders, saved last.
    const fs::path many = g.root / "KEPT1.omsave";
    const fs::path unknown = g.root / "KEPT2.omsave";
    const fs::path few = g.root / "SAVE10.omsave";
    put_state(g.session, many, 35100, "a");
    save::SaveFile game = *g.session.save;
    game.header.stardate_x10 = 35100;
    save::Sidecar settings;
    settings.mode = kRemake;
    settings.options = g.session.sidecar->options;                    // other rules would be another way (#1094)
    settings.journal.assign(300, "35001 " + std::string(4000, 'x'));  // longer than a save holds: cut
    REQUIRE(save::write_remake_game(unknown, game, settings, save::kOriginNewGame, {}).empty());
    g.session.journal = orders_of("a", 35100);
    g.session.journal.pop_back();
    REQUIRE(app::write_game_save(g.session, game, few).empty());
    played(many, 6);
    played(unknown, 5);
    played(few, 4);
    const std::string furthest = bytes_of(many);
    load_state(g.session, 35040, "a10b");
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(date_of(few) == 35040);
    CHECK(bytes_of(many) == furthest);  // the way with the most orders is the end of it
    CHECK(kept_dates(g.root) == Dates{35100, 35100});
}

TEST_CASE("kept games: two programs that save into one folder at the same moments (#1122)", "[app][saves][kept]") {
    Game a = running_game("openmoo2-kept-both-a", kRemake);
    Game b = running_game("openmoo2-kept-both-b", kRemake);
    other_game(b.session, 1001, 35001);
    b.session.save_dir = a.root;
    fs::create_directories(a.root);
    constexpr int kTurns = 25;
    // Each turn of both begins at the same moment, so they meet at the folder every time, and neither saves again while
    // the other still waits: back to back, the waiting one could miss every gap until its patience was over (#1549).
    std::barrier turn_begins(2);
    // Each thread is a program with its own game; what one has written is another content for the other.
    const auto play = [&turn_begins](app::Session& session, int& faults) {
        for (int turn = 1; turn <= kTurns; ++turn) {
            turn_begins.arrive_and_wait();
            auto game = std::make_shared<save::SaveFile>(*session.save);
            game->header.stardate_x10 = static_cast<std::uint16_t>(35001 + turn);
            session.save = game;
            faults += app::write_auto_save(session).empty() ? 0 : 1;
        }
    };
    int faults_a = 0;
    int faults_b = 0;
    std::thread other([&] { play(b.session, faults_b); });
    play(a.session, faults_a);
    other.join();
    CHECK(faults_a == 0);
    CHECK(faults_b == 0);
    // The last turn of both games is there: one in slot 10, one kept.
    std::vector<fs::path> files = app::kept_files(a.root);
    files.push_back(a.root / "SAVE10.omsave");
    for (const app::Session* session : {&a.session, &b.session}) {
        CHECK(std::ranges::any_of(files, [session](const fs::path& file) {
            const auto save = save::load_save_with_sidecar(file);
            return save && save->save.stars[0].x == session->save->stars[0].x &&
                   save->save.header.stardate_x10 == 35001 + kTurns;
        }));
    }
}

TEST_CASE("kept games: each game has a place, and of eleven the one not played for the longest time goes (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-places", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    // Twelve games in turn; the one written over last is the eleventh to keep.
    for (int k = 1; k <= 12; ++k) {
        other_game(g.session, static_cast<std::uint16_t>(1000 + k), static_cast<std::uint16_t>(35100 + k));
        REQUIRE(app::write_auto_save(g.session).empty());
        played(ten, 100 - k);
    }
    CHECK(kept_dates(g.root) == Dates{35102, 35103, 35104, 35105, 35106, 35107, 35108, 35109, 35110, 35111});
    // Ten new races tried for a turn or two: they take one old place at most and then push out each other.
    for (int k = 1; k <= 10; ++k) {
        other_game(g.session, static_cast<std::uint16_t>(2000 + k), 35002);
        REQUIRE(app::write_auto_save(g.session).empty());
        played(ten, 50 - k);
    }
    const Dates after = kept_dates(g.root);
    CHECK(after.size() == app::kKeptGames);
    CHECK(std::ranges::count(after, 35002) == 1);
    CHECK(std::ranges::count(after, 35112) == 1);  // the last real game
    CHECK(std::ranges::count(after, 35104) == 1);
}

TEST_CASE("kept games: when a game was played last is told by all its saves, not by the kept one (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-when", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    const auto is_there = [&](int date) { return std::ranges::count(kept_dates(g.root), date) == 1; };
    // Ten kept games, all of the same time (a folder that was copied), and an eleventh in slot 10.
    for (int k = 1; k <= 11; ++k) {
        other_game(g.session, static_cast<std::uint16_t>(1000 + k), static_cast<std::uint16_t>(35120 - k));
        REQUIRE(app::write_auto_save(g.session).empty());
        played(ten, 100);
    }
    const auto same = fs::last_write_time(ten);
    for (const fs::path& file : app::kept_files(g.root)) {
        fs::last_write_time(file, same);
    }
    REQUIRE(kept_dates(g.root).size() == 10);
    SECTION("equal times: the lowest date goes") {
        other_game(g.session, 1012, 35200);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK_FALSE(is_there(35110));
        CHECK(is_there(35111));
        CHECK(is_there(35109));  // the one that has just come
        // It is not thrown away: a backup, which the page shows behind the kept games.
        const auto files = app::kept_files(g.root);
        REQUIRE(files.size() == 11);
        CHECK(date_of(files.back()) == 35110);
        CHECK(files.back().extension() == app::kBackupSuffix);
        CHECK(save::load_save_with_sidecar(files.back()).has_value());
    }
    SECTION("a save in another slot counts") {
        other_game(g.session, 1010, 35020);  // the game of 35110, begun again from an old save yesterday
        REQUIRE(app::save_to_slot(g.session, 5, "mine").empty());
        other_game(g.session, 1012, 35200);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(is_there(35110));
        CHECK_FALSE(is_there(35111));
    }
    SECTION("a file that is no save any more goes first") {
        const fs::path first = app::kept_files(g.root).front();
        std::ofstream(first, std::ios::binary | std::ios::trunc) << "rubbish";
        const auto lists = app::list_saves(g.session);
        CHECK(std::ranges::any_of(lists.back().slots, [&](const app::SaveSlot& slot) {
            return slot.file == first && slot.state == app::SlotState::damaged;
        }));
        const Dates whole = kept_dates(g.root);
        other_game(g.session, 1012, 35200);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK_FALSE(fs::exists(first));
        CHECK(kept_dates(g.root).size() == whole.size());
        CHECK(is_there(35109));
    }
    SECTION("a number that another program has used again meanwhile is left alone") {
        other_game(g.session, 1012, 35200);
        app::Keeping keeping(g.session, app::SaveWriter::automatic, *g.session.save);
        REQUIRE(keeping.make_way(ten));
        for (const fs::path& file : app::kept_files(g.root)) {
            fs::last_write_time(file, fs::file_time_type::clock::now());
        }
        const auto before = contents(g.root);
        keeping.written();
        CHECK(contents(g.root) == before);
    }
    SECTION("the running game never goes") {
        other_game(g.session, 1010, 35020);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(is_there(35110));
        CHECK_FALSE(is_there(35111));
    }
    SECTION("a kept file that is held counts for no game and stays") {
        const fs::path first = app::kept_files(g.root).back();
        const int date = date_of(first);
        other_game(g.session, 1012, 35200);
        {
            const test::HeldFile held(first);
            if (!held.holds()) {
                SKIP("this user may read everything");
            }
            REQUIRE(app::write_auto_save(g.session).empty());
        }
        CHECK(is_there(date));
        CHECK(is_there(35109));
        CHECK(kept_dates(g.root).size() == 11);
    }
}

TEST_CASE("kept games: what tells a game from another one, and how far it is (#1122)", "[app][saves][kept]") {
    const save::SaveFile a = synthetic_game(7, 35100);
    save::SaveFile b = a;
    b.header.stardate_x10 = 35200;
    CHECK(app::game_identity(a, nullptr) == app::game_identity(b, nullptr));
    CHECK(app::game_progress(b, nullptr) > app::game_progress(a, nullptr));
    b.stars[3].y = static_cast<std::uint16_t>(b.stars[3].y + 1);  // the same names in another galaxy
    CHECK_FALSE(app::game_identity(a, nullptr) == app::game_identity(b, nullptr));

    // A campaign is one game over its maps and attempts; another run of it is another one.
    campaign::Run run{.campaign = "story", .version = "1", .sha256 = std::string(64, 'a'), .seed = 5, .station = "one"};
    const auto sidecar_of = [](const campaign::Run& r) {
        save::Sidecar s;
        s.campaign_run = campaign::run_lines(r);
        return s;
    };
    const save::Sidecar first = sidecar_of(run);
    run.attempts = 2;
    const save::Sidecar second = sidecar_of(run);
    run.attempts = 1;
    run.station = "two";
    run.results.push_back({.station = "one", .result = "won", .turns = 40});
    const save::Sidecar third = sidecar_of(run);
    run.seed = 6;
    const save::Sidecar other = sidecar_of(run);
    CHECK(app::game_identity(a, &first) == app::game_identity(b, &third));
    CHECK(app::game_identity(a, &first) == app::game_identity(b, &second));
    CHECK_FALSE(app::game_identity(a, &third) == app::game_identity(a, &other));
    CHECK_FALSE(app::game_identity(a, &first) == app::game_identity(a, nullptr));
    // The new attempt of turn 20 is further than the lost one of turn 50, and the next map further than both.
    CHECK(app::game_progress(synthetic_game(7, 35020), &second) > app::game_progress(synthetic_game(7, 35050), &first));
    CHECK(app::game_progress(synthetic_game(7, 35001), &third) > app::game_progress(synthetic_game(7, 35050), &second));
}

TEST_CASE("kept games: a game nobody played, one that is over, and the two formats (#1122, #1130)",
          "[app][saves][kept][classic]") {
    Game g = running_game("openmoo2-kept-kinds", kClassic, 35000);
    const fs::path ten = g.root / "SAVE10.GAM";
    fs::create_directories(g.root);
    save::SaveFile there = synthetic_game(31, 35000);
    there.header.description.clear();  // as Classic writes it with every new game
    REQUIRE(save::write_original_save_file(ten, there).has_value());
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(app::kept_files(g.root).empty());
    // Its only person has lost: a finished game takes no place.
    there = synthetic_game(31, 35100);
    there.players[0].raw[save::kSeatControlOffset] = save::kHumanControl;
    there.players[0].raw[save::kSeatEliminatedOffset] = 1;
    REQUIRE(save::write_original_save_file(ten, there).has_value());
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(app::kept_files(g.root).empty());
    there.players[0].raw[save::kSeatEliminatedOffset] = 0;
    REQUIRE(save::write_original_save_file(ten, there).has_value());
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(kept_dates(g.root) == Dates{35100});
    // A later state of that game in the Remake's format does not throw out the one Classic can go on with.
    Game r = running_game("openmoo2-kept-kinds-r", kRemake);
    r.session.save_dir = g.root;
    there.header.stardate_x10 = 35300;
    r.session.save = std::make_shared<const save::SaveFile>(there);
    REQUIRE(app::write_auto_save(r.session).empty());
    other_game(r.session, 9000, 35010);
    REQUIRE(app::write_auto_save(r.session).empty());
    CHECK(kept_dates(g.root) == Dates{35100, 35300});
}

TEST_CASE("kept games: a full disk at any point, a held or protected kept file, and nothing is lost (#1122)",
          "[app][saves][kept]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-full-c" : "openmoo2-kept-full", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path ten = g.root / ("SAVE10" + suffix);
        other_game(g.session, 1001, 35100);
        REQUIRE(app::write_auto_save(g.session).empty());
        other_game(g.session, 1002, 35110);
        const std::size_t size = fs::file_size(ten);
        const std::size_t companion = classic ? static_cast<std::size_t>(fs::file_size(save::sidecar_path(ten))) : 0;
        const auto before = contents(g.root);
        // Room for nothing, for a part of the copy, for the copy but not for the new save.
        for (const std::size_t room :
             {std::size_t{0}, companion / 2, companion, companion + size / 2, companion + size * 3 / 4}) {
            INFO("room for " << room << " bytes");
            const DiskFullAfter disk(room);
            CHECK_FALSE(app::write_auto_save(g.session).empty());
            CHECK(contents(g.root) == before);
        }
        {
            const DiskFullAfter disk(companion + size + (companion + size) / 2);  // the copy, not the new save
            CHECK_FALSE(app::write_auto_save(g.session).empty());
            CHECK(bytes_of(ten) == before.at(ten.filename().string()));
            CHECK(kept_dates(g.root) == Dates{35100});
        }
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35100});  // the same state once
        if (classic) {
            CHECK(bytes_of(g.root / "KEPT1.GAM.openmoo2") == before.at("SAVE10.GAM.openmoo2"));
            continue;
        }
        // A further state of the first game, while the kept file of it is held: it gets another number, and the old one
        // goes the next time.
        other_game(g.session, 1001, 35200);
        g.session.save_dir = g.root;
        REQUIRE(app::write_auto_save(g.session).empty());
        other_game(g.session, 1003, 35120);
        {
            const test::HeldFile held(app::kept_files(g.root).front());
            if (!held.holds()) {
                WARN("this user may read everything: the save over a held file was not tried");
                continue;
            }
            REQUIRE(app::write_auto_save(g.session).empty());
        }
        const Dates now = kept_dates(g.root);
        CHECK(std::ranges::count(now, 35200) == 1);
        CHECK(std::ranges::count(now, 35110) == 1);
    }
}

TEST_CASE("kept games: a folder at any of the names stops no saving and is left alone (#1122, #992)",
          "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-folder-c" : "openmoo2-kept-folder", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path ten = g.root / ("SAVE10" + suffix);
        std::vector<fs::path> folders;
        for (int n = 0; n <= 10; ++n) {  // the save, its companion file, and the temporary names of both
            const std::string name = "KEPT" + std::to_string(n) + suffix;
            for (const std::string& way : {name, name + ".openmoo2", name + ".tmp", name + ".openmoo2.tmp"}) {
                folders.push_back(g.root / way);
                fs::create_directories(folders.back() / "x");
            }
        }
        other_game(g.session, 1001, 35100);
        REQUIRE(app::write_auto_save(g.session).empty());
        const std::string first = bytes_of(ten);
        other_game(g.session, 1002, 35110);
        const std::string err = app::write_auto_save(g.session);
        INFO(err);
        REQUIRE(err.empty());
        REQUIRE(kept_dates(g.root) == Dates{35100});
        CHECK(bytes_of(app::kept_files(g.root).front()) == first);
        CHECK(save::load_save_with_sidecar(app::kept_files(g.root).front()).has_value());
        for (const fs::path& folder : folders) {
            INFO(folder.filename().string());
            CHECK(fs::is_directory(folder / "x"));
        }
        // At the slot itself, and at its companion file, which only Classic needs.
        for (const std::string& name : {"SAVE10" + suffix, "SAVE10" + suffix + ".openmoo2"}) {
            INFO(name);
            fs::remove_all(g.root / name);
            fs::create_directories(g.root / name / "x");
            other_game(g.session, 1003, 35120);
            const bool written = app::write_auto_save(g.session).empty();
            CHECK(written == !classic);
            CHECK(app::close_program(g.options, g.session, true) == nullptr);  // the game is safe, no question
            CHECK(fs::is_directory(g.root / name / "x"));
            fs::remove_all(g.root / name);
        }
        CHECK(app::read_save_slot(g.root / ("CLOSED" + suffix), 1).state == app::SlotState::ready);
    }
}

TEST_CASE("kept games: a kept state has the time of its original, also one of a wrong clock (#1122, #1853)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-clock", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    other_game(g.session, 1001, 35100);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, -24 * 365);  // the clock was a year ahead
    const auto stamp = fs::last_write_time(ten);
    other_game(g.session, 1002, 35010);
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(kept_dates(g.root) == Dates{35100});
    CHECK((fs::last_write_time(app::kept_files(g.root).front()) == stamp));
    // The game goes on: the later state takes its place, not that of a year from now.
    other_game(g.session, 1001, 35120);
    REQUIRE(app::write_auto_save(g.session).empty());
    other_game(g.session, 1002, 35020);
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(kept_dates(g.root) == Dates{35010, 35120});
}

TEST_CASE("kept games: a save whose companion file is not settled is written over by nobody (#992, #1122)",
          "[app][saves][kept][classic]") {
    Game g = running_game("openmoo2-kept-settle", kClassic);
    fs::create_directories(g.root);
    const fs::path file = g.root / "SAVE10.GAM";
    save::Sidecar settings;
    settings.mode = kClassic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    REQUIRE(save::write_save_with_sidecar(file, synthetic_game(61, 35100), settings).empty());
    // The program ended in the middle of the next saving: the right companion waits as `.old`, and cannot be moved.
    const fs::path sidecar = save::sidecar_path(file);
    fs::path waiting = sidecar;
    waiting += ".old";
    fs::rename(sidecar, waiting);
    REQUIRE(save::write_save_with_sidecar(g.root / "OTHER.GAM", synthetic_game(62, 35104), settings).empty());
    fs::rename(save::sidecar_path(g.root / "OTHER.GAM"), sidecar);
    fs::remove(g.root / "OTHER.GAM");
    const auto before = contents(g.root);
    {
        const test::HeldFile held(waiting);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        CHECK_FALSE(app::write_auto_save(g.session).empty());
    }
    CHECK(contents(g.root) == before);
    REQUIRE(app::write_auto_save(g.session).empty());
    const auto kept = save::load_save_with_sidecar(g.root / "KEPT1.GAM");
    REQUIRE(kept.has_value());
    CHECK(kept->match == save::SidecarMatch::ok);
}

TEST_CASE("kept games: a slot that another program holds is waited for by the automatic save (#1113)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-waits", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    other_game(g.session, 1001, 35100);
    REQUIRE(app::write_auto_save(g.session).empty());
    other_game(g.session, 1002, 35110);
    {
        test::HeldFile held(ten);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const test::LetGoAtFirstWait let_go(held);
        CHECK(app::write_auto_save(g.session).empty());
        CHECK(let_go.waits() >= 1);
        CHECK(date_of(ten) == 35110);
        CHECK(kept_dates(g.root) == Dates{35100});
    }
    // Held to the end: the second place takes the game, and slot 10 stays.
    other_game(g.session, 1003, 35120);
    {
        const test::HeldFile held(ten);
        CHECK(app::write_auto_save(g.session).empty());
        CHECK(date_of(g.root / "CLOSED.omsave") == 35120);
    }
    CHECK(date_of(ten) == 35110);
    CHECK(app::continue_slot(g.session, app::read_save_slot(ten, app::kAutoSaveSlot)).slot.file ==
          g.root / "CLOSED.omsave");
    CHECK(g.session.own_files->second_place);
    CHECK(g.session.own_files->waited_for.contains(ten));  // no turn stands still for it again, until it is free
    // One line in the message list is enough for it, in a game for one person.
    g.session.comforts.message_log = true;
    g.session.language = Language::english;
    const std::size_t lines = g.session.log.size();
    if (app::human_empires(g.session) == 1) {
        app::tell_second_place(g.session);
        REQUIRE(g.session.log.size() == lines + 1);
        CHECK(g.session.log.events().back().text.starts_with("The automatic save is in the file CLOSED"));
        // The line sends the player to a button by the word that stands on it (#1373).
        const ui::Bilingual button = ui::menu_word(ui::MenuWord::continue_game);
        CHECK(g.session.log.events().back().text.find(button.en) != std::string::npos);
        g.session.language = Language::german;
        app::tell_second_place(g.session);
        CHECK(g.session.log.events().back().text.find(button.de) != std::string::npos);
        g.session.language = Language::english;
    }
    // The second place is looked after, too.
    other_game(g.session, 1004, 35130);
    {
        const test::HeldFile held(ten);
        CHECK(app::write_auto_save(g.session).empty());
    }
    CHECK(kept_dates(g.root) == Dates{35100, 35120});
}

TEST_CASE("kept games: before a named slot loses its game the Remake asks, Classic writes as the original (#1122)",
          "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-asks-c" : "openmoo2-kept-asks", mode);
        const fs::path three = g.root / (classic ? "SAVE3.GAM" : "SAVE3.omsave");
        auto theirs = std::make_shared<save::SaveFile>(*g.session.save);
        theirs->players[0].leader = "Somebody";
        g.session.save = theirs;
        other_game(g.session, 1001, 35170);
        REQUIRE(app::write_auto_save(g.session).empty());
        load_state(g.session, 35140);
        REQUIRE(app::save_to_slot(g.session, 3, "before the war").empty());
        const std::string there = bytes_of(three);
        other_game(g.session, 1002, 35010);
        // No room for a copy.
        {
            const DiskFullAfter disk(1000);
            const std::string error = app::save_to_slot(g.session, 3, "mine");
            CHECK_FALSE(error.empty());  // in Classic because the new save does not fit either
        }
        CHECK(bytes_of(three) == there);
        g.session.language = Language::english;
        const std::string no_room = app::kept_question(g.session, 3);
        g.session.language = Language::german;
        const std::string german = app::kept_question(g.session, 3);
        if (classic) {
            CHECK(no_room.empty());
        } else {
            CHECK(
                no_room ==
                "Slot 3 holds another game: Somebody, stardate 3514.0. A copy cannot be made now. If you save here, it "
                "is lost. Save here anyway?");
            CHECK(german.starts_with("Auf Platz 3 liegt eine andere Partie: Somebody, Sternzeit 3514"));
            CHECK(german.ends_with("Trotzdem hier speichern?"));
        }
        // A state on the way to a kept one: nobody is asked, and the file has a backup beside it.
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(kept_dates(g.root) == Dates{35170});
        REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
        CHECK(date_of(three) == 35010);
        CHECK(app::kept_question(g.session, 3).empty());
        fs::path backup = three;
        backup += app::kBackupSuffix;
        CHECK(bytes_of(backup) == there);
        CHECK(save::load_save_with_sidecar(backup).has_value());
        CHECK(kept_dates(g.root) == Dates{35170});
        // On another way it is a kept state of its own. The quick save asks nobody either.
        const fs::path quick = app::quick_save_path(g.options, g.session);
        other_game(g.session, 1001, 35140, "a120b");
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        other_game(g.session, 1002, 35010);
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        CHECK(kept_dates(g.root) == Dates{35140, 35170});
    }
}

TEST_CASE("kept games: a question about a game of several people names none of them (#572, #1951)",
          "[app][saves][kept]") {
    for (const auto& [mode, language] : {std::pair{kRemake, Language::english}, std::pair{kRemake, Language::german},
                                         std::pair{kClassic, Language::english}}) {
        const bool de = language == Language::german;
        const bool classic = mode == kClassic;
        const std::string people = de ? "3 Personen" : "3 people";
        INFO(people << (classic ? ", classic" : ", remake"));
        Game g = running_game(classic ? "openmoo2-kept-several-c"
                              : de    ? "openmoo2-kept-several-de"
                                      : "openmoo2-kept-several-en",
                              mode);
        g.session.language = language;
        auto theirs = std::make_shared<save::SaveFile>(*g.session.save);
        for (std::size_t i = 0; i < 3; ++i) {
            theirs->players[i].raw[save::kSeatControlOffset] = save::kHumanControl;
            theirs->players[i].leader = "Somebody";
            theirs->players[i].raw[save::kSeatEliminatedOffset] = 0;
        }
        g.session.save = theirs;
        const auto names_none = [&people](const std::string& text) {
            INFO(text);
            CHECK(text.find(people) != std::string::npos);
            CHECK(text.find("Somebody") == std::string::npos);
        };

        // What CONTINUE asks. Classic asks nothing.
        if (!classic) {
            fs::create_directories(g.root);
            REQUIRE(app::write_game_save(g.session, *g.session.save, g.root / "AUTOSAVE.omsave").empty());
            const app::NewerStates newer = app::newer_states(g.session, {});
            REQUIRE(newer.newest.has_value());
            names_none(app::newer_state_question(g.session, *newer.newest, {}));
        }

        // The box about a failed save and the question about a slot.
        other_game(g.session, 1001, 35170);
        REQUIRE(app::write_auto_save(g.session).empty());
        load_state(g.session, 35140);
        REQUIRE(app::save_to_slot(g.session, 3, "before the war").empty());
        other_game(g.session, 1002, 35010);
        {
            const DiskFullAfter disk(1000);
            CHECK_FALSE(app::save_to_slot(g.session, 3, "mine").empty());
        }
        if (classic) {  // as before: the name of the ruler, and no question
            const std::string box = app::slot_not_saved_text(g.session, 3);
            INFO(box);
            CHECK(box.find("Somebody") != std::string::npos);
            CHECK(box.find(people) == std::string::npos);
            CHECK(app::kept_question(g.session, 3).empty());
        } else {
            names_none(app::slot_not_saved_text(g.session, 3));
            names_none(app::kept_question(g.session, 3));
        }
    }
}

TEST_CASE("kept games: when no copy fits and the slot is written over all the same, the kept states stay (#1122)",
          "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-yes-c" : "openmoo2-kept-yes", mode);
        const fs::path three = g.root / (classic ? "SAVE3.GAM" : "SAVE3.omsave");
        other_game(g.session, 1001, 35100);
        REQUIRE(app::save_to_slot(g.session, 3, "theirs").empty());
        other_game(g.session, 1002, 35010);
        REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
        REQUIRE(kept_dates(g.root) == Dates{35100});
        // Later that game got further, and now there is no room for a copy: the older state is all that is left of it.
        other_game(g.session, 1001, 35120);
        REQUIRE(app::save_to_slot(g.session, 3, "theirs").empty());
        const Dates before = kept_dates(g.root);
        other_game(g.session, 1002, 35020);
        app::Keeping keeping(g.session, classic ? app::SaveWriter::player : app::SaveWriter::confirmed,
                             *g.session.save);
        {
            const DiskFullAfter disk(1000);
            CHECK(keeping.make_way(three));
        }
        keeping.written();
        CHECK(kept_dates(g.root) == before);
    }
}

TEST_CASE("kept games: ten copies of files that are no save are the most, and the first one stays (#574, #1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-rubbish", kRemake);
    fs::create_directories(g.root);
    const fs::path file = g.root / "SAVE2.omsave";
    for (int k = 1; k <= 12; ++k) {
        const std::string text = "no save, number " + std::to_string(k);
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        played(file, 100 - k);
        REQUIRE(app::save_to_slot(g.session, 2, "mine").empty());
        const auto all = contents(g.root);
        CHECK(std::ranges::count_if(all, [&](const auto& f) { return f.second == text; }) == 1);
    }
    CHECK(contents(g.root).size() == 11);
    CHECK(bytes_of(g.root / "SAVE2.omsave.backup") == "no save, number 1");
    CHECK(std::ranges::none_of(app::list_saves(g.session),
                               [](const app::SaveList& l) { return l.kind == app::SaveListKind::kept; }));
}

TEST_CASE("kept games: the backups of older versions are listed, load whole and stay as they are (#556, #1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-old", kRemake);
    fs::create_directories(g.root);
    // As a version before left them: one of the Remake, and one of Classic with the bug fixes chosen for it.
    other_game(g.session, 1001, 35100);
    REQUIRE(app::write_auto_save(g.session).empty());
    fs::rename(g.root / "SAVE10.omsave", g.root / "SAVE10.omsave.backup");
    save::Sidecar settings;
    settings.mode = kClassic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    settings.options = {"fix.popup.colony_ship_count"};
    REQUIRE(save::write_save_with_sidecar(g.root / "SAVE3.GAM", synthetic_game(41, 35110), settings).empty());
    fs::rename(g.root / "SAVE3.GAM", g.root / "SAVE3.GAM.backup");
    fs::rename(g.root / "SAVE3.GAM.openmoo2", g.root / "SAVE3.GAM.openmoo2.backup");
    // The same end in capital letters, as an old disk gives it back, is a backup, too; its companion is none (#2244).
    fs::copy_file(g.root / "SAVE3.GAM.backup", g.root / "SAVE5.GAM.BACKUP");
    fs::copy_file(g.root / "SAVE3.GAM.openmoo2.backup", g.root / "SAVE5.GAM.OPENMOO2.BACKUP");
    std::ofstream(g.root / "SAVE4.GAM.backup", std::ios::binary) << "no save";
    const auto old = contents(g.root);

    const auto back = save::load_save_with_sidecar(g.root / "SAVE3.GAM.backup");
    REQUIRE(back.has_value());
    CHECK(back->match == save::SidecarMatch::ok);
    REQUIRE(back->sidecar.has_value());
    CHECK(back->sidecar->options.size() == 1);
    for (int k = 1; k <= 12; ++k) {
        other_game(g.session, static_cast<std::uint16_t>(2000 + k), static_cast<std::uint16_t>(35120 + k));
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(app::save_to_slot(g.session, 3, "x").empty());
        played(g.root / "SAVE10.omsave", 50 - k);
        played(g.root / "SAVE3.omsave", 50 - k);
    }
    for (const auto& [name, content] : old) {
        INFO(name);
        CHECK(bytes_of(g.root / name) == content);
    }
    // The page: ten kept games, then the two backups that are saves.
    std::vector<std::string> names;
    for (const app::SaveList& list : app::list_saves(g.session)) {
        for (const app::SaveSlot& slot : list.slots) {
            if (list.kind == app::SaveListKind::kept && slot.state != app::SlotState::empty) {
                CHECK(slot.kept);
                CHECK_FALSE(slot.owner.empty());
                names.push_back(slot.file.filename().string());
            }
        }
    }
    REQUIRE(names.size() > app::kKeptGames + 2);  // the eleventh game is a backup now, too
    const auto is_backup = [](const std::string& name) { return save::is_backup(name); };
    CHECK(std::ranges::none_of(names.begin(), names.begin() + app::kKeptGames, is_backup));
    CHECK(std::ranges::all_of(names.begin() + app::kKeptGames, names.end(), is_backup));
    CHECK(std::ranges::count(names, "SAVE10.omsave.backup") == 1);
    CHECK(std::ranges::count(names, "SAVE3.GAM.backup") == 1);
    CHECK(std::ranges::count(names, "SAVE5.GAM.BACKUP") == 1);
    CHECK(std::ranges::count(names, "SAVE5.GAM.OPENMOO2.BACKUP") == 0);
}

TEST_CASE("kept games: Classic stays equal to the byte and shows no page (#1122)", "[app][saves][kept][classic]") {
    Game alone = running_game("openmoo2-kept-classic-a", kClassic);
    Game over = running_game("openmoo2-kept-classic-b", kClassic);
    over.session.save = alone.session.save;
    // The same game once into an empty folder, once over another game in every slot it writes.
    save::Sidecar settings;
    settings.mode = kClassic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    fs::create_directories(over.root);
    std::uint32_t seed = 50;
    for (const char* name : {"SAVE10.GAM", "SAVE3.GAM"}) {
        REQUIRE(save::write_save_with_sidecar(over.root / name, synthetic_game(++seed, 35100), settings).empty());
    }
    const auto before = contents(over.root);
    for (Game* g : {&alone, &over}) {
        REQUIRE(app::write_auto_save(g->session).empty());
        REQUIRE(app::save_to_slot(g->session, 3, "mine").empty());
    }
    const auto a = contents(alone.root);
    const auto b = contents(over.root);
    REQUIRE(a.size() == 4);
    for (const auto& [name, content] : a) {
        INFO(name);
        CHECK(b.at(name) == content);
    }
    CHECK(b.size() == 8);
    for (const auto& [name, content] : before) {
        INFO(name);
        CHECK(
            std::ranges::any_of(b, [&](const auto& f) { return f.first.starts_with("KEPT") && f.second == content; }));
    }
    // Its load list is the same with kept games and without them.
    const auto lists_a = app::list_saves(alone.session);
    const auto lists_b = app::list_saves(over.session);
    REQUIRE(lists_a.size() == lists_b.size());
    for (std::size_t i = 0; i < lists_a.size(); ++i) {
        CHECK(lists_a[i].kind == lists_b[i].kind);
        for (std::size_t row = 0; row < lists_a[i].slots.size(); ++row) {
            CHECK(lists_a[i].slots[row].file.filename() == lists_b[i].slots[row].file.filename());
        }
    }
}

TEST_CASE("kept games: a save that does not work is told once and again after ten turns, and tried every turn (#1122)",
          "[app][saves][kept][classic]") {
    for (const auto mode : {kRemake, kClassic}) {
        const bool classic = mode == kClassic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-kept-told-c" : "openmoo2-kept-told", mode, 35000);
        g.session.options.auto_save = true;
        const std::string suffix = classic ? ".GAM" : ".omsave";
        for (const char* name : {"SAVE10", "CLOSED"}) {
            fs::create_directories(g.root / (name + suffix) / "in-the-way");
        }
        std::vector<int> told;
        for (int turn = 0; turn < 25; ++turn) {
            const int date = g.session.save->header.stardate_x10;
            g.session.pending_reports.clear();
            REQUIRE(app::end_turn(g.session).empty());
            if (std::ranges::any_of(g.session.pending_reports, [](const std::string& text) {
                    return text.find("could not be saved") != std::string::npos ||
                           text.find("konnte nicht gespeichert") != std::string::npos;
                })) {
                told.push_back(date);
            }
        }
        if (classic) {  // as before: every fourth turn, each time
            CHECK(told == Dates{35000, 35004, 35008, 35012, 35016, 35020, 35024});
            continue;
        }
        CHECK(told == Dates{35000, 35010, 35020});
        // Free again: the next turn saves, not only the next fourth one.
        fs::remove_all(g.root / ("SAVE10" + suffix));
        REQUIRE(app::end_turn(g.session).empty());
        CHECK(date_of(g.root / "SAVE10.omsave") == 35025);
        fs::remove(g.root / "SAVE10.omsave");
        REQUIRE(app::end_turn(g.session).empty());
        CHECK_FALSE(fs::exists(g.root / "SAVE10.omsave"));  // it works again: every fourth turn
    }
}

TEST_CASE("continue: a further state of the same game is offered once, and a NO counts when he plays on (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-continue", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    CHECK_FALSE(app::further_state(g.session, ten));
    load_state(g.session, 35200);
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK_FALSE(app::further_state(g.session, ten));
    load_state(g.session, 35101);
    REQUIRE(app::write_auto_save(g.session).empty());
    const auto further = app::further_state(g.session, ten);
    REQUIRE(further);
    CHECK(further->file.filename() == "KEPT1.omsave");
    CHECK(further->progress.stardate == 35200);
    CHECK(further->chosen.stardate == 35101);
    CHECK_FALSE(further->campaign);
    // The words.
    g.session.language = Language::english;
    const std::string english = app::further_state_question(g.session, *further);
    CHECK(english.starts_with("You were already further in this game: stardate 3520.0, played on "));
    CHECK(english.ends_with(". Your last save: stardate 3510.1. Go on with the later one?"));
    g.session.language = Language::german;
    const std::string german = app::further_state_question(g.session, *further);
    CHECK(german.starts_with("Du warst in dieser Partie schon weiter: Sternzeit 3520"));
    CHECK(german.ends_with("Mit dem späteren weiterspielen?"));
    app::FurtherState map = *further;  // in a campaign a later map begins with the first date again
    map.campaign = true;
    map.progress = {.maps = 2, .attempt = 1, .stardate = 35005};
    map.chosen = {.maps = 1, .attempt = 3, .stardate = 35090};
    g.session.language = Language::english;
    CHECK(app::further_state_question(g.session, map)
              .starts_with("You were already further in this campaign: map 3, stardate 3500.5, played on "));
    map.chosen = {.maps = 2, .attempt = 0, .stardate = 35090};
    CHECK(app::further_state_question(g.session, map)
              .ends_with(". Your last save: map 3, attempt 0, stardate 3509.0. Go on with the later one?"));
    // NO, and the program is closed again: the question comes once more. NO and a turn: it does not.
    g.session.own_files->declined = app::no_to(further->file, ten);
    CHECK(app::further_state(g.session, ten));
    int remembered = 0;
    g.session.remember_options = [&](const GameOptions&) { ++remembered; };
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(remembered == 1);
    CHECK_FALSE(g.session.options.declined_states.empty());
    CHECK_FALSE(app::further_state(g.session, ten));
    // A state that lay there when he said NO is covered, too; one that comes later is a new question, whatever its
    // time.
    save::SaveFile state = *g.session.save;
    state.header.stardate_x10 = 35220;
    const fs::path every_turn = g.root / "AUTOSAVE.omsave";
    REQUIRE(app::write_game_save(g.session, state, every_turn).empty());
    played(every_turn, 100);
    REQUIRE(app::further_state(g.session, ten));
    CHECK(app::further_state(g.session, ten)->file == every_turn);
    const auto before = std::exchange(g.session.options.declined_states, app::no_to(further->file, ten));
    CHECK_FALSE(app::further_state(g.session, ten));
    g.session.options.declined_states = before;
    fs::remove(every_turn);
    // One that was written later is a new question, and it is that one, not the furthest.
    state.header.stardate_x10 = 35190;
    REQUIRE(app::write_game_save(g.session, state, g.root / "AUTOSAVE2.omsave").empty());
    REQUIRE(app::further_state(g.session, ten));
    CHECK(app::further_state(g.session, ten)->file.filename() == "AUTOSAVE2.omsave");
    // The state of another game is none of this one.
    fs::remove(g.root / "AUTOSAVE2.omsave");
    state.stars[0].x = 4321;
    REQUIRE(app::write_game_save(g.session, state, g.root / "CLOSED.omsave").empty());
    CHECK_FALSE(app::further_state(g.session, ten));
}

// Until batch 159 the mark of a game was made of the names as they stand in the save (#2149).
TEST_CASE("continue: a NO that an older version remembered counts after the update (#2149)", "[app][saves][kept]") {
    struct Case {
        std::string ruler;
        bool same_mark;  // today's mark is the old one: only `#` stands for the letters of every language
    };
    for (const auto& [ruler, same_mark] :
         {Case{"Mueller", true}, Case{"M#ller", true}, Case{"M\xFCller", false}, Case{"[a] & {b}", false}}) {
        CAPTURE(ruler);
        Game g = running_game("openmoo2-kept-continue-older", kRemake);
        const fs::path ten = g.root / "SAVE10.omsave";
        auto named = std::make_shared<save::SaveFile>(*g.session.save);
        for (std::size_t i = 0; i < named->players.size(); ++i) {  // the made-up game has names of any bytes
            named->players[i].leader = std::format("Ruler {}", i);
            named->players[i].race = std::format("Race {}", i);
        }
        named->players[0].leader = ruler;
        g.session.save = std::move(named);
        load_state(g.session, 35200);
        REQUIRE(app::write_auto_save(g.session).empty());
        load_state(g.session, 35101);
        REQUIRE(app::write_auto_save(g.session).empty());
        const auto further = app::further_state(g.session, ten);
        REQUIRE(further);
        // The answer as that version wrote it.
        const save::SaveFile& game = *g.session.save;
        Sha256 sha;
        for (std::size_t i = 0; i < game.star_count; ++i) {
            sha.update(std::format("{} {}\n", game.stars[i].x, game.stars[i].y));
        }
        for (std::size_t i = 0; i < game.player_count; ++i) {
            sha.update(std::format("{}\n{}\n", game.players[i].leader, game.players[i].race));
        }
        const std::string mark = to_hex(sha.finish()).substr(0, 16);
        const std::string now = app::no_to(further->file, ten);
        const std::string times = now.substr(now.find(':'));
        CHECK((mark == now.substr(0, now.find(':'))) == same_mark);
        g.session.options.declined_states = mark + times;
        CHECK_FALSE(app::further_state(g.session, ten));
        // Only for the state it was about, and only for this game.
        g.session.options.declined_states = mark + ":35-35200";
        CHECK(app::further_state(g.session, ten));
        g.session.options.declined_states = std::string(16, 'f') + times;
        CHECK(app::further_state(g.session, ten));
    }
}

TEST_CASE("continue: one remembered NO for each game, ten at most (#1122)", "[app][saves][kept]") {
    std::string marks;
    for (int k = 0; k < 12; ++k) {
        marks =
            app::with_declined(marks, std::string(16, static_cast<char>('a' + k % 6)) + std::to_string(k) + ":35-5");
    }
    CHECK(std::ranges::count(marks, ' ') == 9);
    CHECK(marks.find(std::string(16, 'a') + "0:") == std::string::npos);  // the oldest two are gone
    const std::string again = app::with_declined(marks, std::string(16, 'f') + "11:-36-5");
    CHECK(std::ranges::count(again, ' ') == 9);
    CHECK(again.ends_with("11:-36-5:35-5"));
    CHECK(app::with_declined("", "x:1") == "x:1");
    // The answers for one game add up, the new ones first, a hundred times at most; several games in one go.
    CHECK(app::with_declined("a:1-5:2-5 b:7-5", "a:3-5:1-5 c:-4-5:5-5") == "b:7-5 a:3-5:1-5:2-5 c:-4-5:5-5");
    std::string many;
    for (int k = 0; k < 130; ++k) {
        many = app::with_declined(many, "a:" + std::to_string(k) + "-5");
    }
    CHECK(std::ranges::count(many, ':') == 100);
    CHECK(many.starts_with("a:129-5:"));
}

TEST_CASE("continue: runs and games have places of their own in the answers (#2305)", "[app][saves][kept]") {
    const auto name = [](char kind, int k) { return std::format("{}{:015}", kind, k); };
    std::string marks;
    for (int k = 0; k < 10; ++k) {
        marks = app::with_declined(marks, name('a', k) + ":133795812000000000-35000");
    }
    const std::string games = marks;
    // Each run leaves its NO and what it goes before; also a damaged file, and a time before the clock's zero.
    for (int k = 0; k < 30; ++k) {
        marks = app::with_declined(
            marks, name('b', k) + ":133795812000000000 " + name('b', k) + "-:-12 0:" + std::to_string(k));
    }
    CHECK(marks.starts_with(games + " "));
    CHECK(std::ranges::count(marks, ' ') == 10 + 41 - 1);
    CHECK(marks.find(name('b', 9) + ":") == std::string::npos);  // the oldest runs are gone
    CHECK(marks.find(name('b', 29) + "-:-12") != std::string::npos);
    // With everything full it still fits into the settings file, and no entry goes for that.
    for (int k = 0; k < 10; ++k) {
        for (int t = 0; t < 100; ++t) {
            marks = app::with_declined(marks, name('a', k) + std::format(":{}-35000", 133795812000000000 + t));
        }
    }
    for (int k = 30; k < 50; ++k) {
        for (int t = 0; t < 20; ++t) {
            marks = app::with_declined(marks, name('b', k) + std::format("-:{}", 133795812000000000 + t));
        }
    }
    CHECK(marks.size() <= 30000);
    CHECK(std::ranges::count(marks, ' ') == 10 + 41 - 1);
    CHECK(marks.find(name('a', 9) + ":133795812000000099-35000") != std::string::npos);  // the newest time stays
    CHECK(parse_comfort_settings("game_declined_states = " + marks + "\n").warnings.empty());
    // A damaged value ends nothing: an entry without a time is left out, a too long one with one time goes whole.
    CHECK(app::with_declined("a:1 : b:2", "c:3") == "a:1 b:2 c:3");
    CHECK(app::with_declined(std::string(29999, 'a'), "c:3") == "c:3");
    CHECK(app::with_declined(std::string(29995, 'a') + ":1", "c:3-5") == "c:3-5");
}

TEST_CASE("kept games: a backup that cannot be made leaves the oldest one whole (#1532)", "[app][saves][kept]") {
    const fs::path root = test::unique_root("openmoo2-backup-whole");
    fs::remove_all(root);
    fs::create_directories(root);
    const fs::path file = root / "SAVE10.GAM";
    const auto put = [&](const std::string& tag) {
        std::ofstream(file, std::ios::binary | std::ios::trunc) << "save " << tag << std::string(1000, 's');
        std::ofstream(save::sidecar_path(file), std::ios::binary | std::ios::trunc) << "companion " << tag;
    };
    for (int n = 1; n <= 10; ++n) {
        put(std::to_string(n));
        played(file, 100 - n);
        REQUIRE(app::keep_as_backup(file));
    }
    put("11");
    const auto before = contents(root);
    REQUIRE(before.size() == 22);
    {
        const DiskFullAfter disk(100);  // room for the companion file, not for the save
        CHECK_FALSE(app::keep_as_backup(file));
    }
    CHECK(contents(root) == before);
    {
        const test::HeldFile held(root / "SAVE10.GAM.backup-2");  // the oldest that may go
        // Killed at this moment, the older backup would find its companion file again.
        std::string beside;
        const InsteadOfWaiting killed([&] {
            beside = bytes_of(root / "SAVE10.GAM.openmoo2.backup-2.old");
            return false;
        });
        if (!app::keep_as_backup(file)) {  // only Windows refuses then
            CHECK(beside == "companion 2");
            CHECK(bytes_of(root / "SAVE10.GAM.openmoo2.backup-2") == "companion 2");
            CHECK(contents(root).size() == 22);
        }
    }
    CHECK(app::keep_as_backup(file));
    CHECK(bytes_of(root / "SAVE10.GAM.openmoo2.backup-2") == "companion 11");
    CHECK(bytes_of(root / "SAVE10.GAM.openmoo2.backup") == "companion 1");
    CHECK(contents(root).size() == 22);
    // One without a companion file takes the older one's away.
    std::ofstream(file, std::ios::binary | std::ios::trunc) << "save 12";
    fs::remove(save::sidecar_path(file));
    REQUIRE(app::keep_as_backup(file));
    CHECK(bytes_of(root / "SAVE10.GAM.backup-3") == "save 12");
    CHECK_FALSE(fs::exists(root / "SAVE10.GAM.openmoo2.backup-3"));
    CHECK(contents(root).size() == 20);
}

TEST_CASE("kept games: the save that is loaded next is neither written over nor taken away (#1605)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-spared", kRemake);
    fs::create_directories(g.root);
    const fs::path ten = g.root / "SAVE10.omsave";
    const fs::path closed = g.root / "CLOSED.omsave";
    const fs::path kept = g.root / "KEPT1.omsave";
    SECTION("a kept game on the way to the one that is kept now") {
        for (const bool spared : {true, false}) {
            INFO("spared: " << spared);
            put_state(g.session, kept, 35100, "a");
            put_state(g.session, ten, 35200, "a");
            load_state(g.session, 35150, "a120b");
            const std::string before = bytes_of(kept);
            REQUIRE(app::write_auto_save(g.session, spared ? kept : fs::path{}).empty());
            CHECK(date_of(ten) == 35150);
            CHECK(kept_dates(g.root) == (spared ? Dates{35100, 35200} : Dates{35200}));
            CHECK((fs::exists(kept) && bytes_of(kept) == before) == spared);
            fs::remove_all(g.root);
            fs::create_directories(g.root);
        }
    }
    SECTION("slot 10 and the second place") {
        put_state(g.session, ten, 35100, "a");
        put_state(g.session, closed, 35110, "a");
        load_state(g.session, 35150, "a");
        const std::string in_ten = bytes_of(ten);
        REQUIRE(app::write_auto_save(g.session, ten).empty());
        CHECK(bytes_of(ten) == in_ten);
        CHECK(date_of(closed) == 35150);
        const std::string in_closed = bytes_of(closed);
        REQUIRE(app::write_auto_save(g.session, closed).empty());
        CHECK(date_of(ten) == 35150);
        CHECK(bytes_of(closed) == in_closed);
        CHECK(g.session.own_files->spared.empty());  // for one writing only
    }
    SECTION("the oldest backup") {
        for (int n = 1; n <= 11; ++n) {
            std::ofstream(ten, std::ios::binary | std::ios::trunc) << "no save " << n;
            played(ten, 100 - n);
            REQUIRE(app::keep_as_backup(ten, g.root / "SAVE10.omsave.backup-2"));
        }
        CHECK(bytes_of(g.root / "SAVE10.omsave.backup-2") == "no save 2");
        CHECK(bytes_of(g.root / "SAVE10.omsave.backup-3") == "no save 11");
    }
}

namespace {

// Every kind of order, empty as it is made: only the ones named here are given by a screen that opens.
template <std::size_t... N>
std::vector<sim::Command> every_order(std::index_sequence<N...> /*all*/) {
    using Order = decltype(sim::Command::order);
    return {sim::Command{.player = 0, .order = Order{std::in_place_index<N>}}...};
}

}  // namespace

TEST_CASE("a look at a save: every order counts as playing but those a screen gives when it opens (#1684)",
          "[app][saves][kept][look]") {
    using Order = decltype(sim::Command::order);
    static_assert(std::variant_size_v<Order> == 41, "a new order: does a screen give it by itself (given_by_opening)?");
    const auto all = every_order(std::make_index_sequence<std::variant_size_v<Order>>{});
    int by_opening = 0;
    for (const sim::Command& command : all) {
        INFO(sim::to_text(command));
        const bool screen = std::holds_alternative<sim::OpenBuildScreen>(command.order) ||
                            std::holds_alternative<sim::SeeColoniesList>(command.order) ||
                            std::holds_alternative<sim::LeaderOrders>(command.order);
        CHECK(app::given_by_opening(command) == screen);
        by_opening += screen ? 1 : 0;
    }
    CHECK(by_opening == 3);
    // With a step it is the player's visit.
    CHECK_FALSE(app::given_by_opening(
        {.player = 0, .order = sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::pool, .leader = 3}}}}));
}

// Ten cases share the rows (#2397).
TEMPLATE_TEST_CASE_SIG("kept games: an ended map and a running one never take each other's place (#2002)",
                       "[app][saves][kept]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9) {
    Game g = running_game("openmoo2-kept-ended", kRemake);
    const std::string kinds[]{"", "won", "lost", "fled"};
    const auto run_of = [](int maps) {
        campaign::Run run{
            .campaign = "story", .version = "1", .sha256 = std::string(64, 'a'), .seed = 5, .station = "map"};
        for (int k = 0; k < maps; ++k) {
            run.results.push_back({.station = "before", .result = "won", .turns = 40});
        }
        return run;
    };
    // `none`: the journal has lost its oldest orders, so nobody can compare two of them.
    const auto journal = [](const std::string& way, int date, bool none) {
        std::vector<std::string> out = orders_of(way, date);
        if (none) {
            out.insert(out.begin(), 300, "35000 " + std::string(4000, 'x'));
        }
        return out;
    };
    const auto mission = [](const std::string& result) {
        sim::MissionState state;
        state.result = result;
        return state;
    };
    int row = 0;
    for (const std::string& there : kinds) {
        for (const std::string& running : kinds) {
            for (const int offset : {-2, 0, 2}) {
                for (const bool none : {false, true}) {
                    for (int kept = 0; kept <= 6; ++kept) {
                        for (const int date : {35002, 35030}) {  // also a map of two turns
                            if ((there.empty()) == (running.empty())) {
                                continue;  // one of the two has ended its map, the other runs
                            }
                            INFO("there '" << there << "' running '" << running << "' offset " << offset << " none "
                                           << none << " kept " << kept << " date " << date);
                            if (++row % 10 != Part) {
                                continue;
                            }
                            const fs::path dir = g.root / std::to_string(row);
                            fs::create_directories(dir);
                            const auto put = [&](const fs::path& file, int maps, const std::string& result, int at,
                                                 const std::string& way, int hours_ago) {
                                const save::SaveFile game = synthetic_game(70, static_cast<std::uint16_t>(at));
                                save::Sidecar settings;
                                settings.mode = kRemake;
                                settings.journal = journal(way, at, none);
                                settings.campaign_run = campaign::run_lines(run_of(maps));
                                settings.campaign_map = campaign::mission_lines(mission(result));
                                REQUIRE(
                                    save::write_remake_game(file, game, settings, save::kOriginNewGame, {}).empty());
                                played(file, hours_ago);
                            };
                            for (int n = 0; n < kept; ++n) {  // ends of earlier maps
                                put(dir / ("KEPT" + std::to_string(n + 1) + ".omsave"), n, "won", 35040 + n, "a",
                                    20 + n);
                            }
                            const fs::path ten = dir / "SAVE10.omsave";
                            put(ten, 6, there, date, "a", 1);
                            const std::string before = bytes_of(ten);
                            load_state(g.session, date - offset);
                            g.session.journal = journal("a", date - offset, none);
                            auto campaign = std::make_shared<app::CampaignGame>();
                            campaign->run = run_of(6);
                            campaign->state = mission(running);
                            g.session.campaign = campaign;
                            g.session.origin = std::string{save::kOriginNewGame};
                            g.session.origin_sha256.clear();
                            app::Keeping keeping(g.session, app::SaveWriter::automatic, *g.session.save);
                            REQUIRE(keeping.make_way(ten));
                            keeping.written();
                            g.session.campaign.reset();
                            const bool found = std::ranges::any_of(
                                app::kept_files(dir), [&](const fs::path& file) { return bytes_of(file) == before; });
                            CHECK(found);
                        }
                    }
                }
            }
        }
    }
}
