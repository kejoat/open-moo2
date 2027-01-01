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
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/start_box.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/mods/script.hpp"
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
        CHECK(slot.stardate_x10 == std::uint32_t{stardate});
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
        const auto scripts = std::make_shared<const std::vector<mods::GameScript>>();
        const auto news = std::make_shared<const app::SeatNews>();
        g.session.mod_scripts = scripts;
        g.session.far_news[1] = news;
        g.session.seats_elsewhere = {1};
        CHECK(fails(g, Part::game, [&] {
                  change_game(g, 35003);
                  g.session.mod_scripts = std::make_shared<const std::vector<mods::GameScript>>();
                  g.session.far_news.clear();
                  g.session.seats_elsewhere.clear();
                  g.session.build_waits.emplace_back();
                  g.session.council_winner = -1;
              }) == After::saved);
        saved(35002);
        CHECK(g.session.journal.size() == orders);
        CHECK(g.session.build_waits.empty());
        CHECK(g.session.council_winner == 3);
        CHECK(g.session.mod_scripts == scripts);  // not as a turn left them that did not happen (#2801)
        REQUIRE(g.session.far_news.contains(1));
        CHECK(g.session.far_news.at(1) == news);
        CHECK(g.session.seats_elsewhere == std::set<std::uint16_t>{1});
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

// The Windows session ends while a turn is being worked out (#2121): what the save of the closed window holds.
TEST_CASE("the end of the session during a turn: a turn that has happened is kept, no other one (#2121)",
          "[app][saves]") {
    using Stands = app::TurnStands;
    Game g = running_game("openmoo2-session-end", save::SidecarMode::modern);
    app::LastSave net(g.session, app::write_error_save);
    net.game_is_whole();
    const auto whole = g.session.save;
    change_game(g, 35003);  // the turn
    const auto after = g.session.save;
    std::uint32_t saved = 35001;
    SECTION("it has happened") {
        g.session.turn = std::make_shared<app::TurnRecord>();
        g.session.pending_reports = {"a report"};
        net.take_for_closing(Stands::happened);
        CHECK(g.session.save == after);
        CHECK(g.session.turn == nullptr);
        CHECK(app::waiting_windows(g.session));  // opens after loading
        saved = 35003;
    }
    SECTION("it has failed") {
        net.take_for_closing(Stands::failed);
        CHECK(g.session.save == whole);
    }
    SECTION("it has ended the game: no score for a turn that comes again") {
        g.session.game_end = app::GameEnd{.over = true};
        g.session.end_scores.emplace_back();
        net.take_for_closing(Stands::happened);
        CHECK(g.session.save == whole);
        CHECK_FALSE(g.session.game_end);
        CHECK(g.session.end_scores.empty());
    }
    SECTION("it waits at a question: the session stays as it is") {
        g.session.turn = std::make_shared<app::TurnRecord>();
        const auto turn = g.session.turn;
        net.take_for_closing(Stands::paused);
        CHECK(g.session.save == after);
        CHECK(g.session.turn == turn);
        saved = 35003;
    }
    CHECK(app::close_program(g.options, g.session, false) == nullptr);
    CHECK(app::read_save_slot(g.root / "SAVE10.omsave", 10).stardate_x10 == saved);
    CHECK_FALSE(fs::exists(g.root / "RESCUED.omsave"));
}

TEST_CASE("the end of the session during a turn: several people go on before it (#2121)", "[app][saves]") {
    Game g = running_game("openmoo2-session-end-seats", save::SidecarMode::modern);
    auto game = std::make_shared<save::SaveFile>(*g.session.save);
    game->header.raw[save::kGameModeOffset] = 1;  // several at one computer
    g.session.save = std::move(game);
    REQUIRE(app::hotseat_game(g.session));
    app::LastSave net(g.session, app::write_error_save);
    net.game_is_whole();
    change_game(g, 35003);
    net.take_for_closing(app::TurnStands::happened);
    CHECK(g.session.save->header.stardate_x10 == 35001);
}

TEST_CASE("an error ends the program: the last person sits elsewhere and can end his turn again (#2482)",
          "[app][saves][net]") {
    Game g = running_game("openmoo2-error-last-elsewhere", save::SidecarMode::modern);
    auto game = std::make_shared<save::SaveFile>(*g.session.save);
    REQUIRE_FALSE(game->players.empty());
    game->player_count = 1;  // the made-up game has nobody, and random bytes in its records
    game->players[0].raw[save::kSeatControlOffset] = save::kHumanControl;
    game->players[0].raw[save::kSeatEliminatedOffset] = 0;
    g.session.save = std::move(game);
    const std::vector<save::Seat> people = save::living_seats(*g.session.save);
    REQUIRE(people.size() == 1);
    app::send_elsewhere(g.session, people.front().empire);
    auto done = std::make_shared<save::SaveFile>(*g.session.save);
    save::set_turn_done(*done, people.front().empire, true);
    g.session.save = std::move(done);
    CHECK(fails(g, Part::game, [&] { change_game(g, 35003); }) == After::saved);
    CHECK_FALSE(save::living_seats(*g.session.save).front().done);  // else a load would run the turn at once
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
            CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(120));  // wide, for a busy machine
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

TEST_CASE("an error ends the program: a campaign that forbids saving gets no promise (#1179)", "[app][saves]") {
    Game g = running_game("openmoo2-error-campaign", save::SidecarMode::modern);
    campaign::Package package;
    package.campaign.saving = campaign::Saving::never;
    auto running = std::make_shared<app::CampaignGame>();
    running->package = std::make_shared<const campaign::Package>(std::move(package));
    g.session.campaign = running;
    REQUIRE(app::campaign_forbids_saving(g.session));
    (void)fails(g, Part::picture);
    CHECK_FALSE(fs::exists(g.root));
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = app::start_box(app::StartFault::running, "x", {}, language, app::after_error()).text;
        INFO(text);
        CHECK(text.find(language == Language::german ? "letzte" : "last saved") == std::string::npos);
        CHECK(text.find(language == Language::german ? "Kampagne" : "campaign") != std::string::npos);
    }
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

TEST_CASE("an error ends the program: a turn that is kept keeps the lines of its battles (#2633)",
          "[app][saves][log]") {
    for (const bool kept : {true, false}) {
        CAPTURE(kept);
        Game g = running_game("openmoo2-error-kept-turn", save::SidecarMode::modern);
        g.session.log.clear();
        g.session.log.add({.turn = 1, .text = "today"});
        g.session.log.add({.turn = 2, .text = "a battle of the turn"});
        if (kept) {  // it came with a save and waits for a file
            g.session.turn = std::make_shared<app::TurnRecord>();
            g.session.turn->again = g.session.turn->kept = g.session.turn->told = true;
        }
        CHECK(fails(g, Part::picture) == After::saved);
        CHECK((g.session.turn != nullptr) == kept);
        CHECK(g.session.log.size() == (kept ? 2U : 1U));
    }
}

TEST_CASE("a start with --turns over a save from the middle of a turn: its battle lines go with the turn (#2633)",
          "[app][saves][log]") {
    Game g = running_game("openmoo2-turns-over-turn", save::SidecarMode::modern);
    g.session.log.clear();
    g.session.log.add({.turn = 2, .text = "a battle that comes again"});
    g.session.turn = std::make_shared<app::TurnRecord>();
    g.session.turn->again = g.session.turn->kept = g.session.turn->told = true;
    REQUIRE(app::save_to_slot(g.session, 3, "turn").empty());
    const fs::path file = app::game_save_path(g.session, g.session.save_dir, "SAVE3");
    const auto lines_in = [](const fs::path& at) {
        const auto read = save::load_save_with_sidecar(at);
        REQUIRE(read.has_value());
        REQUIRE(read->sidecar.has_value());
        return std::ranges::count_if(read->sidecar->message_log, [](const std::string& line) {
            return line.find("a battle that comes again") != std::string::npos;
        });
    };
    REQUIRE(lines_in(file) == 1);
    app::Options o;
    o.headless = o.mute = o.skip_intro = true;
    o.window_size = {640, 480};
    o.frames = 5;
    o.data_dir = g.options.data_dir;
    o.load = file.string();
    o.turns = 1;
    o.save_dir = (g.root / "unused").string();
    o.save_to = (g.root / "OTHER.omsave").string();
    o.settings_file = (g.root / "settings.ini").string();
    o.rules_dir = (fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
    CHECK(app::run(o) == 0);
    REQUIRE(fs::exists(g.root / "OTHER.omsave"));
    CHECK(lines_in(g.root / "OTHER.omsave") == 0);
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

TEST_CASE("Continue: whatever was written last is found, and nothing else is asked about (#1179)",
          "[app][saves][kept]") {
    using Kind = app::NewerState::Kind;
    Game g = running_game("openmoo2-error-continue", save::SidecarMode::modern);
    const fs::path ten = g.root / "SAVE10.omsave";
    const auto put = [&](const std::string& name, int date, const std::vector<std::string>& orders, int minutes_ago) {
        const auto journal = std::exchange(g.session.journal, orders);
        save::SaveFile game = *g.session.save;
        game.header.stardate_x10 = static_cast<std::uint16_t>(date);
        const std::string error = app::write_game_save(g.session, game, g.root / name);
        INFO(error);
        REQUIRE(error.empty());
        g.session.journal = journal;
        fs::last_write_time(g.root / name, fs::file_time_type::clock::now() - std::chrono::minutes(minutes_ago));
    };
    // The kind and the file; empty = nothing newer.
    const auto newest = [&](const fs::path& chosen) {
        const app::NewerStates found = app::newer_states(g.session, chosen);
        return found.newest ? std::to_string(static_cast<int>(found.newest->kind)) + " " +
                                  found.newest->state.file.filename().string()
                            : std::string{};
    };
    const auto is = [](Kind kind, const std::string& file) {
        return std::to_string(static_cast<int>(kind)) + " " + file;
    };
    fs::create_directories(g.root);
    const std::vector<std::string> way{"35005 a", "35010 b"};
    put("SAVE10.omsave", 35012, way, 60);
    CHECK(newest(ten).empty());
    // On the way to slot 10, though written later; and the save of the same TURN.
    put("SAVE3.omsave", 35007, {"35005 a"}, 20);
    put("AUTOSAVE.omsave", 35012, way, 59);
    CHECK(newest(ten).empty());
    // One more order on the same date is something new.
    put("AUTOSAVE.omsave", 35012, {"35005 a", "35010 b", "35012 c"}, 40);
    CHECK(newest(ten) == is(Kind::same_game, "AUTOSAVE.omsave"));
    put("RESCUED.omsave", 35012, way, 30);  // saved after an error it is always asked about
    CHECK(newest(ten) == is(Kind::after_error, "RESCUED.omsave"));
    put("AUTOSAVE.omsave", 35014, {"35005 a", "35010 b", "35012 c"}, 10);
    CHECK(newest(ten) == is(Kind::further, "AUTOSAVE.omsave"));
    put("QUICKSAVE.omsave", 35009, {"35005 x"}, 5);  // back, and on another way
    CHECK(newest(ten) == is(Kind::same_game, "QUICKSAVE.omsave"));
    CHECK(newest({}) == is(Kind::alone, "AUTOSAVE.omsave"));  // of what is not slot 10 only the program's own ones
    // The last one cannot be loaded: it is named, and the next one is offered.
    std::ofstream(g.root / "AUTOSAVE2.omsave", std::ios::binary) << "half a save";
    CHECK(app::newer_states(g.session, ten).unreadable.filename() == "AUTOSAVE2.omsave");
    CHECK(newest(ten) == is(Kind::same_game, "QUICKSAVE.omsave"));
    fs::remove(g.root / "AUTOSAVE2.omsave");
    // NO, and played on: nothing written up to then comes again.
    const app::NewerStates found = app::newer_states(g.session, ten);
    REQUIRE(found.newest);
    g.session.options.declined_states = app::with_declined({}, app::no_to(found.newest->state.file, ten));
    CHECK(newest(ten).empty());
    CHECK_FALSE(app::further_state(g.session, ten));
    // Slot 10 is the newest: the rescued game counts only when it is further.
    g.session.options.declined_states.clear();
    put("SAVE10.omsave", 35011, {"35005 y"}, 1);
    CHECK(newest(ten).empty());
    fs::remove(g.root / "AUTOSAVE.omsave");
    REQUIRE(app::further_state(g.session, ten));
    CHECK(app::further_state(g.session, ten)->file.filename() == "RESCUED.omsave");
}

TEST_CASE("Continue: slot 10 alone is damaged, a save of every turn is there (#1179)", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-error-damaged-c" : "openmoo2-error-damaged", mode);
        const std::string suffix = suffix_of(g);
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(app::write_turn_save(g.session, g.root, 1, *g.session.save).empty());
        std::ofstream(g.root / ("SAVE10" + suffix), std::ios::binary) << "half a save";
        CHECK(app::main_menu_saves(g.session).can_continue == !classic);  // the original knows slot 10 only
        fs::remove(g.root / ("AUTOSAVE" + suffix));
        CHECK_FALSE(app::main_menu_saves(g.session).can_continue);
    }
}
