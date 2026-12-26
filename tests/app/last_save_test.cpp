// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game saved after an error that ends the program (#1179, docs/design/save-games.md "An error ends the program"):
// which state it is, that no other save is touched, and what Continue asks. Made-up games and errors.
#include "openmoo2/app/last_save.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "../held_file.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/screen.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
using After = app::AfterError::Game;
namespace fs = std::filesystem;

namespace {

// Where a round of the main loop fails: with the game (input, ticks), or later (sound, drawing, window).
enum class Part : std::uint8_t { game, picture };

// Two rounds of the main loop, the second one ends with an error; `work` is what it has done to the game before.
After fails(Game& g, Part part, const std::function<void()>& work = {},
            app::LastSave::Save save = app::write_error_save) {
    const auto loop = [&] {
        app::LastSave net(g.session, std::move(save));
        net.game_is_whole();
        if (work) {
            work();
        }
        if (part == Part::picture) {
            net.game_is_whole();
        }
        throw std::runtime_error("made up");
    };
    CHECK_THROWS_AS(loop(), std::runtime_error);
    return app::after_error().game;
}

// An order: every change puts another save into the session.
void change_game(Game& g, std::uint16_t stardate) {
    auto next = std::make_shared<save::SaveFile>(*g.session.save);
    next->header.stardate_x10 = stardate;
    g.session.save = std::move(next);
    g.session.journal.emplace_back("an order");
}

std::string suffix_of(const Game& g) {
    return g.session.game_mode == save::SidecarMode::classic ? ".GAM" : ".omsave";
}

// Every file of the folder but those of the save after an error, with their contents.
std::string others_in(const Game& g) {
    std::string all;
    for (const auto& e : fs::directory_iterator(g.root)) {
        const std::string name = e.path().filename().string();
        if (!name.starts_with(app::kErrorSaveName)) {
            all += name + "\n" + bytes_of(e.path()) + "\n";
        }
    }
    return all;
}

}  // namespace

TEST_CASE("an error ends the program: the last whole game goes to a file of its own (#1179)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    INFO((classic ? "classic" : "remake"));
    Game g = running_game(classic ? "openmoo2-error-c" : "openmoo2-error", mode);
    const fs::path ten = g.root / ("SAVE10" + suffix_of(g));
    const fs::path rescued = g.root / ("RESCUED" + suffix_of(g));
    REQUIRE(app::write_auto_save(g.session).empty());
    fs::copy_file(ten, g.root / ("CLOSED" + suffix_of(g)));
    const std::string good = others_in(g);
    const auto played = g.session.save;
    change_game(g, 35002);  // since the automatic save
    const std::size_t orders = g.session.journal.size();
    // The file holds a readable game of this date, and nothing else in the folder has changed.
    const auto saved = [&](std::uint16_t stardate) {
        CHECK(app::after_error().file == rescued);
        const app::SaveSlot slot = app::read_save_slot(rescued, 1);
        CHECK(slot.state == app::SlotState::ready);
        CHECK(slot.stardate_x10 == stardate);
        CHECK(slot.name == "Saved after an error");
        CHECK(others_in(g) == good);
    };
    SECTION("the picture, the sound or the window") {
        CHECK(fails(g, Part::picture) == After::saved);
        saved(35002);
    }
    SECTION("the picture right after an order: the order counts") {
        CHECK(fails(g, Part::picture, [&] { change_game(g, 35003); }) == After::saved);
        saved(35003);
    }
    SECTION("input that has changed nothing") {
        CHECK(fails(g, Part::game) == After::saved);
        saved(35002);
    }
    SECTION("after an order in the same round: the game before it, with what belongs to it") {
        g.session.council_winner = 3;
        CHECK(fails(g, Part::game, [&] {
                  change_game(g, 35003);
                  g.session.build_waits.emplace_back();
                  g.session.council_winner = -1;
              }) == After::saved);
        saved(35002);
        CHECK(g.session.journal.size() == orders);
        CHECK(g.session.build_waits.empty());
        CHECK(g.session.council_winner == 3);
    }
    SECTION("after the end of a turn in the same round: the game before it, also when it was the last turn") {
        g.session.save = played;
        CHECK(fails(g, Part::game, [&] {  // the made-up game has no human: every turn ends it
                  const std::string error = app::end_turn(g.session);
                  INFO(error);
                  REQUIRE(error.empty());
                  REQUIRE(g.session.game_end.has_value());
                  REQUIRE(g.session.save->header.stardate_x10 == 35002);
              }) == After::saved);
        saved(35001);
        CHECK(std::ranges::none_of(g.session.log.events(), [](const TurnEvent& e) { return e.turn > 1; }));
    }
    SECTION("no game: nothing is written") {
        // Another one was loaded or begun: it has not been drawn yet.
        CHECK(fails(g, Part::game, [&] { g.session.own_files = std::make_shared<app::OwnFiles>(); }) == After::none);
        // The game is over, its end is shown.
        g.session.game_end = app::GameEnd{};
        CHECK(fails(g, Part::picture) == After::none);
        g.session.game_end.reset();
        // The main menu.
        g.session.in_game = false;
        CHECK(fails(g, Part::picture) == After::none);
        g.session.in_game = true;
        // A run that saves nothing by itself.
        CHECK(fails(g, Part::picture, {}, {}) == After::none);
        CHECK_FALSE(fs::exists(rescued));
        CHECK(others_in(g) == good);
    }
    SECTION("nothing was played since the game was loaded: its file has it (Remake)") {
        const auto loaded = app::load_game(g.options, g.session, ten);
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        CHECK(fails(g, Part::picture) == (classic ? After::saved : After::unchanged));
        CHECK(app::after_error().file == (classic ? rescued : ten));
        CHECK(fs::exists(rescued) == classic);
        CHECK(others_in(g) == good);
    }
}

TEST_CASE("an error ends the program: a save that fails, too, is told and the first error goes on (#1179)",
          "[app][saves]") {
    Game g = running_game("openmoo2-error-again", save::SidecarMode::modern);
    REQUIRE(app::write_auto_save(g.session).empty());
    const std::string good = others_in(g);
    const auto throws = [](const app::Session&) -> std::string { throw std::logic_error("another error"); };
    CHECK(fails(g, Part::picture, {}, throws) == After::lost);
    // The place is taken by a folder, as when nobody may write there.
    fs::create_directories(g.root / "RESCUED.omsave" / "in-the-way");
    CHECK(fails(g, Part::picture) == After::lost);
    CHECK_FALSE(app::after_error().why.empty());
    fs::remove_all(g.root / "RESCUED.omsave");
    CHECK(others_in(g) == good);
    // Another program holds the file of an earlier error: it stays, and the program ends in a moment all the same.
    REQUIRE(app::write_error_save(g.session).empty());
    {
        const test::HeldFile held(g.root / "RESCUED.omsave");
        if (held.holds()) {
            const auto from = std::chrono::steady_clock::now();
            CHECK(fails(g, Part::picture) == After::lost);
            CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(10));
        }
    }
    // A loop that ends as it should has saved already, also when something after it fails.
    int calls = 0;
    const auto count = [&calls](const app::Session&) {
        ++calls;
        return std::string{};
    };
    const auto over = [&] {
        app::LastSave net(g.session, count);
        net.loop_ended();
        throw std::logic_error("after the loop");
    };
    CHECK_THROWS_AS(over(), std::logic_error);
    {
        const app::LastSave net(g.session, count);
    }
    CHECK(calls == 0);
    CHECK(app::after_error().game == After::none);
}

TEST_CASE("an error ends the program: another game in the file is kept, the same one is written over (#1179)",
          "[app][saves]") {
    Game g = running_game("openmoo2-error-kept", save::SidecarMode::modern);
    CHECK(fails(g, Part::picture) == After::saved);
    CHECK(fails(g, Part::picture, [&] { change_game(g, 35002); }) == After::saved);
    CHECK(app::kept_files(g.root).empty());
    const std::string first = bytes_of(g.root / "RESCUED.omsave");
    become_another_game(g.session);
    CHECK(fails(g, Part::picture) == After::saved);
    REQUIRE(app::kept_files(g.root).size() == 1);
    CHECK(bytes_of(app::kept_files(g.root).front()) == first);
}

TEST_CASE("an error ends the program: with several people everybody keeps his own log (#1179)", "[app][saves]") {
    Game g = running_game("openmoo2-error-seats", save::SidecarMode::modern);
    g.session.seats = std::make_shared<app::SeatMemory>();
    g.session.seats->at_computer = std::uint16_t{0};
    g.session.viewer = 0;
    g.session.log.add({.turn = 1, .text = "of the first"});
    CHECK(fails(g, Part::game, [&] {  // the next one sits down
              g.session.seats->views[0].log = std::exchange(g.session.log, MessageLog{});
              g.session.log.add({.turn = 1, .text = "of the second"});
              g.session.seats->at_computer = std::uint16_t{1};
              g.session.viewer = 1;
          }) == After::saved);
    CHECK(g.session.viewer == 0);
    CHECK(g.session.seats->at_computer == std::uint16_t{0});
    REQUIRE(g.session.log.size() == 1);
    CHECK(g.session.log.events().front().text == "of the first");
}

// The whole program: the turn of the made-up game ends at the first tick, the error comes after the first picture.
TEST_CASE("an error ends the program: the main loop saves the game, and the error goes on (#1179)", "[app][saves]") {
    const bool classic = GENERATE(false, true);
    const Game g = running_game(classic ? "openmoo2-error-program-c" : "openmoo2-error-program",
                                classic ? save::SidecarMode::classic : save::SidecarMode::modern);
    app::Options o;
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.frames = 20;
    o.presentation = classic ? app::Presentation::classic : app::Presentation::modern;
    o.data_dir = g.options.data_dir;
    o.load = g.options.load;
    o.rules_dir = (fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
    o.test_error = true;
    CHECK_THROWS_AS(app::run(o), std::runtime_error);  // without a folder of its own a test run saves nothing
    CHECK(app::after_error().game == After::none);
    o.save_dir = g.root.string();
    CHECK_THROWS_AS(app::run(o), std::runtime_error);
    CHECK(app::after_error().game == After::saved);
    const app::SaveSlot slot = app::read_save_slot(g.root / (classic ? "RESCUED.GAM" : "RESCUED.omsave"), 1);
    CHECK(slot.state == app::SlotState::ready);
    CHECK_FALSE(fs::exists(g.root / (classic ? "SAVE10.GAM" : "SAVE10.omsave")));
}

TEST_CASE("Continue asks before it opens a game that was saved after an error (#1179)", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-error-continue-c" : "openmoo2-error-continue", mode);
        const fs::path ten = g.root / ("SAVE10" + suffix_of(g));
        const fs::path rescued = g.root / ("RESCUED" + suffix_of(g));
        const auto found = [&] { return app::continue_slot(g.session, app::read_save_slot(ten, app::kAutoSaveSlot)); };
        // It alone.
        change_game(g, 35012);
        REQUIRE(app::write_error_save(g.session).empty());
        CHECK(app::main_menu_saves(g.session).can_continue == !classic);  // the original knows slot 10 only
        CHECK(app::main_menu_saves(g.session).can_load);
        const auto alone = app::newer_error_save(g.session, found());
        REQUIRE(alone.has_value() == !classic);
        if (alone) {
            CHECK(app::error_save_question(g.session, *alone, found()) ==
                  "An error ended OpenMOO2. The game was saved then: stardate 3501.2. The error may come back. Go on "
                  "with this game?");
        }
        // Beside an older automatic save, which NO opens.
        change_game(g, 35008);
        REQUIRE(app::write_auto_save(g.session).empty());
        fs::last_write_time(rescued, fs::last_write_time(ten) + std::chrono::hours(1));
        const auto beside = app::newer_error_save(g.session, found());
        CHECK(beside.has_value() == !classic);
        CHECK(found().slot.file == ten);
        if (beside) {
            g.session.language = Language::german;
            CHECK(app::error_save_question(g.session, *beside, found()).ends_with("Sternzeit 3500.8."));
            g.session.language = Language::english;
        }
        // The player has played on: no question any more.
        fs::last_write_time(rescued, fs::last_write_time(ten) - std::chrono::hours(1));
        CHECK_FALSE(app::newer_error_save(g.session, found()).has_value());
        CHECK(app::main_menu_saves(g.session).can_continue);
        // A damaged one is no offer.
        fs::remove_all(rescued);
        std::ofstream(rescued, std::ios::binary) << "half a save";
        fs::last_write_time(rescued, fs::last_write_time(ten) + std::chrono::hours(1));
        CHECK_FALSE(app::newer_error_save(g.session, found()).has_value());
    }
}
