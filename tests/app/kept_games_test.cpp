// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What stands in the way of a save (#556, #1122, docs/design/kept-games.md): of each game the state played furthest
// stays, up to ten games. Synthetic games only; every folder is a temporary one.
#include "openmoo2/app/kept_games.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../held_file.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

constexpr auto kRemake = save::SidecarMode::modern;
constexpr auto kClassic = save::SidecarMode::classic;

// The running game at another date, as a program that has just loaded that save.
void load_state(app::Session& session, int date) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    game->header.stardate_x10 = static_cast<std::uint16_t>(date);
    session.save = game;
    session.own_files = std::make_shared<app::OwnFiles>();
}

// Another game: its first star stands at `place`.
void other_game(app::Session& session, std::uint16_t place, std::uint16_t date) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    game->stars[0].x = place;
    game->header.stardate_x10 = date;
    session.save = game;
    session.own_files = std::make_shared<app::OwnFiles>();
}

void played(const fs::path& file, int hours_ago) {
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(hours_ago));
}

std::uint16_t date_of(const fs::path& file) {
    return app::read_save_slot(file, 1).stardate_x10;
}

// The dates of the kept games in a folder, in order.
std::vector<int> kept_dates(const fs::path& dir) {
    std::vector<int> out;
    for (const fs::path& file : app::kept_files(dir)) {
        out.push_back(date_of(file));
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

TEST_CASE("kept games: a state goes only when a later one has got as far, however often he looks back (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-looks", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    load_state(g.session, 35200);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 9);
    const std::string furthest = bytes_of(ten);
    // One old save after the other, each left again.
    const auto look_at = [&](int date, const Dates& kept) {
        INFO("a look at " << date);
        load_state(g.session, date);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(date_of(ten) == date);
        CHECK(kept_dates(g.root) == kept);
    };
    look_at(35100, {35200});
    look_at(35050, {35100, 35200});
    look_at(35030, {35050, 35100, 35200});
    look_at(35020, {35030, 35050, 35100, 35200});
    look_at(35010, {35020, 35030, 35050, 35100, 35200});
    look_at(35005, {35010, 35030, 35050, 35100, 35200});  // five at most: the least far goes, not the latest
    // On from there, the same way: nothing to keep. And back once more: 70 is later than 10, 30 and 50, and further.
    load_state(g.session, 35070);
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(kept_dates(g.root) == Dates{35010, 35030, 35050, 35100, 35200});
    look_at(35060, {35070, 35100, 35200});
    const auto files = app::kept_files(g.root);  // the one played last first
    CHECK(bytes_of(files.back()) == furthest);
    CHECK(fs::last_write_time(files.back()) <
          fs::file_time_type::clock::now() - std::chrono::hours(8));  // the day it was played
    // Later and further than all of them. On the same date the one written last.
    for (int round = 1; round <= 2; ++round) {
        load_state(g.session, 35210);
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        game->players[0].treasury_bc += round;
        g.session.save = game;
        REQUIRE(app::write_auto_save(g.session).empty());
        const std::string now = bytes_of(ten);
        load_state(g.session, 35020);
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(kept_dates(g.root) == Dates{35210});
        CHECK(bytes_of(app::kept_files(g.root).front()) == now);
    }
}

TEST_CASE("kept games: the way that is played now is kept, even if an older dead end was further (#1122)",
          "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-dead-end", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    // A lost war: its last turn but one in AUTOSAVE, and slot 10 when he left at 200.
    other_game(g.session, 1001, 35199);
    REQUIRE(app::write_turn_save(g.session, g.root, 1, *g.session.save).empty());
    played(g.root / "AUTOSAVE.omsave", 31);
    load_state(g.session, 35200);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 30);
    // Back to 150 on purpose, over both places, and on to 190.
    load_state(g.session, 35150);
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(app::write_turn_save(g.session, g.root, 1, *g.session.save).empty());
    CHECK(kept_dates(g.root) == Dates{35200});  // 199 is behind it
    fs::remove(g.root / "AUTOSAVE.omsave");
    load_state(g.session, 35190);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 5);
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
        CHECK(kept_dates(g.root) == Dates{35050, 35103, 35190, 35200});
    }
    SECTION("an evening with the quick save and the quick load") {
        save::SaveFile old = *g.session.save;
        old.header.stardate_x10 = 35150;
        const fs::path three = g.root / "SAVE3.omsave";
        REQUIRE(app::write_game_save(g.session, old, three).empty());
        played(three, 29);
        REQUIRE(app::load_into_session(g.options, g.session, three).has_value());
        const auto play_on = [&](int date) {
            auto game = std::make_shared<save::SaveFile>(*g.session.save);
            game->header.stardate_x10 = static_cast<std::uint16_t>(date);
            g.session.save = game;
            REQUIRE(app::write_auto_save(g.session).empty());
        };
        const fs::path quick = app::quick_save_path(g.options, g.session);
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        play_on(35152);
        CHECK(kept_dates(g.root) == Dates{35190, 35200});
        REQUIRE(app::load_into_session(g.options, g.session, quick).has_value());
        play_on(35152);
        CHECK(kept_dates(g.root) == Dates{35152, 35190, 35200});
        // The next load finds 153 in slot 10: later than 152, and further.
        play_on(35153);
        load_state(g.session, 35020);
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35153, 35190, 35200});
        // Continue offers the one written last, not the lost war.
        const auto further = app::further_state(g.session, ten);
        REQUIRE(further);
        CHECK(further->progress.stardate == 35153);
    }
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

TEST_CASE("kept games: two ways of one game, both can always be found (#1122)", "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-lines", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    load_state(g.session, 35120);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, 9);
    load_state(g.session, 35060);
    REQUIRE(app::write_auto_save(g.session).empty());
    load_state(g.session, 35080);  // the other way, played on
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
        save::SaveFile earlier = *g.session.save;
        earlier.header.stardate_x10 = 35070;
        const fs::path quick = app::quick_save_path(g.options, g.session);
        REQUIRE(app::write_game_save(g.session, earlier, quick).empty());
        played(quick, 3);
        load_kept(35120);
        REQUIRE(app::write_quick_save(g.session, quick).empty());
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root) == Dates{35080, 35120});
    }
    SECTION("the automatic save before the state he has loaded is the same way") {
        fs::remove_all(g.root);
        REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
        save::SaveFile earlier = *g.session.save;
        earlier.header.stardate_x10 = 35076;
        REQUIRE(app::write_game_save(g.session, earlier, ten).empty());
        played(ten, 1);
        REQUIRE(app::load_into_session(g.options, g.session, g.root / "SAVE3.omsave").has_value());
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(kept_dates(g.root).empty());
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

TEST_CASE("kept games: a save with a time in the future counts as written now (#1122)", "[app][saves][kept]") {
    Game g = running_game("openmoo2-kept-clock", kRemake);
    const fs::path ten = g.root / "SAVE10.omsave";
    other_game(g.session, 1001, 35100);
    REQUIRE(app::write_auto_save(g.session).empty());
    played(ten, -24 * 365);  // the clock was a year ahead
    other_game(g.session, 1002, 35010);
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(kept_dates(g.root) == Dates{35100});
    CHECK(fs::last_write_time(app::kept_files(g.root).front()) <= fs::file_time_type::clock::now());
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
        std::thread other([&held] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            held.release();
        });
        CHECK(app::write_auto_save(g.session).empty());
        other.join();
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
        // A further and later state of that game is kept: this one would go without a trace.
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(kept_dates(g.root) == Dates{35170});
        played(three, 50);
        g.session.language = Language::english;
        const std::string error = app::save_to_slot(g.session, 3, "mine");
        CHECK(error.empty() == classic);
        CHECK((bytes_of(three) == there) == !classic);
        if (!classic) {
            CHECK(app::kept_question(g.session, 3).find("A later state of it is kept (stardate 3517.0)") !=
                  std::string::npos);
            REQUIRE(app::save_to_slot(g.session, 3, "mine", true).empty());  // YES
            CHECK(date_of(three) == 35010);
            CHECK(app::kept_question(g.session, 3).empty());
        }
        CHECK(kept_dates(g.root) == Dates{35170});
        // Played later than the kept one: it is the latest state, and nobody has to be asked.
        other_game(g.session, 1001, 35140);
        REQUIRE(app::write_quick_save(g.session, app::quick_save_path(g.options, g.session)).empty());
        other_game(g.session, 1002, 35010);
        REQUIRE(app::write_quick_save(g.session, app::quick_save_path(g.options, g.session)).empty());
        CHECK(kept_dates(g.root) == Dates{35140, 35170});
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
    REQUIRE(names.size() == app::kKeptGames + 2);
    CHECK(names[0].starts_with("KEPT"));
    CHECK(names[9].starts_with("KEPT"));
    CHECK(std::ranges::is_permutation(std::vector{names[10], names[11]},
                                      std::vector<std::string>{"SAVE10.omsave.backup", "SAVE3.GAM.backup"}));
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
    g.session.own_files->declined = further->mark;
    CHECK(app::further_state(g.session, ten));
    int remembered = 0;
    g.session.remember_options = [&](const GameOptions&) { ++remembered; };
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(remembered == 1);
    CHECK_FALSE(g.session.options.declined_states.empty());
    CHECK_FALSE(app::further_state(g.session, ten));
    // Neither for a state that was written before the declined one, wherever it lies and however far it is.
    save::SaveFile state = *g.session.save;
    state.header.stardate_x10 = 35220;
    REQUIRE(app::write_game_save(g.session, state, g.root / "AUTOSAVE.omsave").empty());
    played(g.root / "AUTOSAVE.omsave", 100);
    CHECK_FALSE(app::further_state(g.session, ten));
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

TEST_CASE("continue: one remembered NO for each game, ten at most (#1122)", "[app][saves][kept]") {
    std::string marks;
    for (int k = 0; k < 12; ++k) {
        marks = app::with_declined(marks, std::string(16, static_cast<char>('a' + k % 6)) + std::to_string(k) + ":35");
    }
    CHECK(std::ranges::count(marks, ' ') == 9);
    CHECK(marks.find(std::string(16, 'a') + "0:") == std::string::npos);  // the oldest two are gone
    const std::string again = app::with_declined(marks, std::string(16, 'f') + "11:-36");
    CHECK(std::ranges::count(again, ' ') == 9);
    CHECK(again.ends_with(":-36"));
    CHECK(app::with_declined("", "x:1") == "x:1");
}
