// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chain of windows after a turn when something goes wrong (#1471): a turn that has happened always shows its
// windows, whoever is not at the computer sees nothing, an error speaks and the chain goes on. Made-up data without the
// pictures of the windows, so every window that is asked for fails here; with the player's data:
// tests/app/window_chain_data_test.cpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../../src/app/src/turn_run.hpp"
#include "../../src/app/src/turn_windows.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;

namespace {

constexpr int kPopList = 0x0C, kIntegration = 0x12F;
constexpr std::uint32_t kConquered = 0x400;
constexpr int kQueue = 0x115, kArrived = 0x34, kTarget = 0x321, kFirstField = 0xC4;

// The running game becomes a new one of three empires, of which the first `humans` are played by people, at `stardate`.
Game played_game(const std::string& name, save::SidecarMode mode, std::uint16_t stardate, int humans = 1) {
    Game g = running_game(name, mode);
    auto built = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "new");
    REQUIRE(state);
    state->stardate = stardate;
    REQUIRE_FALSE(save::apply_turn_state(*built, *state));
    for (int p = 0; p < humans; ++p) {
        built->players[static_cast<std::size_t>(p)].raw[save::kSeatControlOffset] = save::kHumanControl;
    }
    save::set_game_mode(*built, humans > 1 ? save::GameMode::hotseat : save::GameMode::single);
    g.session.save = std::make_shared<const save::SaveFile>(std::move(*built));
    g.session.viewer = 0;
    return g;
}

// Changes the tables of the running game as the end of a turn does; the reports of the turn are unread again.
void change(app::Session& s, const std::function<void(sim::TurnState&)>& what) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "chain");
    REQUIRE(state);
    what(*state);
    state->reports_done = 0;
    REQUIRE_FALSE(save::apply_turn_state(*next, *state));
    s.save = next;
}

// A place where nothing can be written.
fs::path blocked(const Game& g) {
    const fs::path file = g.root.parent_path() / "a-file";
    std::ofstream(file) << "in the way";
    return file / "saves";
}

ui::GalaxyMapScreen& map_of(ui::Screen& screen) {
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(&screen);
    REQUIRE(map != nullptr);
    return *map;
}

// The data folder opened anew without the file.
void lose(Game& g, const std::string& file) {
    test::rename_when_free(g.data / file, g.data / (file + ".away"));
    g.session.assets.reset();
    g.session.files = std::make_unique<content::DataFiles>(g.data);
    app::open_assets(g.session);
}
void find_again(const Game& g, const std::string& file) {
    test::rename_when_free(g.data / (file + ".away"), g.data / file);
}

void run(ui::ScreenStack& stack, int ticks) {
    for (int n = 0; n < ticks; ++n) {
        stack.tick();
    }
}

// Enter, after the moment in which a call to the computer takes none.
void press_enter(ui::ScreenStack& stack) {
    run(stack, 2 * ui::kCallDeafTicks);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::enter;
    stack.handle(e);
    run(stack, 60);
}

}  // namespace

TEST_CASE("window chain: a file that cannot be written after a turn takes no window of it away (#1534)",
          "[app][chain][turn][reports]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        // Every write of a turn one after the other, then all of them.
        for (int broken = 0; broken <= 4; ++broken) {
            CAPTURE(classic, broken);
            Game g = played_game("openmoo2-chain-write", mode, 35004);
            fs::create_directories(g.root);
            const bool all = broken == 4;
            const std::string suffix = classic ? ".GAM" : ".omsave";
            g.session.auto_save_dir = broken == 1 || all ? blocked(g) : g.root;
            g.session.turn_save_dir = broken == 2 || all ? blocked(g) : g.root;
            g.session.save_to = (broken == 3 || all ? blocked(g) : g.root) / ("game" + suffix);
            const ui::Transition t = app::turn_button(g.session, "game");
            CHECK(g.session.save->header.stardate_x10 == 35005);
            REQUIRE_FALSE(g.session.game_end);
            REQUIRE(t.kind == ui::Transition::Kind::replace);
            REQUIRE(t.next);
            auto& map = map_of(*t.next);
            CHECK(map.view().stardate_x10 == 35005);
            CHECK(map.has_start_prompt());
            CHECK_FALSE(g.session.windows_held);
            CHECK(g.session.data_notice.empty());
            const auto told = std::ranges::count_if(g.session.pending_reports, [&](const std::string& r) {
                return r == render::utf8_to_font_text(app::auto_not_saved_text(g.session)) ||
                       r == render::utf8_to_font_text(app::turn_not_saved_text(g.session)) ||
                       r.starts_with("Something failed after the turn");
            });
            CHECK(told == (all ? 3 : broken == 0 ? 0 : 1));
            // TURN comes again at once: the windows come first.
            CHECK(map.press_turn().kind == ui::Transition::Kind::stay);
            CHECK(g.session.save->header.stardate_x10 == 35005);
        }
    }
}

TEST_CASE("window chain: each person sees the map behind the windows of the turn without lines in Classic (#1780)",
          "[app][chain][turn][classic][hotseat]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO("classic " << classic);
        Game g = played_game(classic ? "openmoo2-chain-lines-c" : "openmoo2-chain-lines-r", mode, 35004, 2);
        REQUIRE(app::hotseat_game(g.session));
        REQUIRE(app::take_seat(g.session, 0, "game"));
        REQUIRE(app::end_turn(g.session).empty());
        for (const std::uint16_t person : {std::uint16_t{0}, std::uint16_t{1}}) {
            INFO("person " << person);
            auto screen = app::take_seat(g.session, person, "game");
            REQUIRE(screen);
            const auto& map = map_of(**screen);
            CHECK(map.has_start_prompt());
            CHECK(map.movement_shown() == !classic);
        }
    }
}

TEST_CASE("window chain: every failed save is told to the next person, also after a load (#1540)",
          "[app][chain][turn][reports][hotseat]") {
    Game g = played_game("openmoo2-chain-notices", save::SidecarMode::modern, 35004, 2);
    fs::create_directories(g.root);
    REQUIRE(app::take_seat(g.session, 0, "game"));
    g.session.pending_reports = {"a secret of the first one"};  // whatever is left of his: nobody else reads it
    g.session.auto_save_dir = g.session.turn_save_dir = blocked(g);
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(g.session.seats);
    const std::vector<std::string> notices = g.session.seats->notices;
    REQUIRE(notices.size() == 2);
    CHECK(notices[0] != notices[1]);
    CHECK(std::ranges::none_of(notices, [](const std::string& n) { return n.find("secret") != std::string::npos; }));
    // Saved between the two turns and loaded: they still wait, for whoever comes.
    g.session.auto_save_dir.clear();
    g.session.turn_save_dir.clear();
    REQUIRE(app::write_auto_save(g.session).empty());
    g.options.load = (g.root / "SAVE10.omsave").string();
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    REQUIRE(g.session.seats);
    CHECK(g.session.seats->notices == notices);
    REQUIRE(app::take_seat(g.session, 1, "game"));
    CHECK(g.session.seats->notices.empty());
    for (const std::string& notice : notices) {
        CHECK(std::ranges::count(g.session.pending_reports, notice) == 1);
    }
}

TEST_CASE("window chain: without the pictures of the console nobody's map is shown (#1533)",
          "[app][chain][turn][hotseat]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        CAPTURE(mode == save::SidecarMode::classic);
        Game g = played_game("openmoo2-chain-console", mode, 35005, 3);
        REQUIRE_FALSE(fs::exists(g.data / "MULTIGM.LBX"));
        for (const int empire : {-1, 0, 1, 2}) {
            const auto call = app::hand_over_screen(g.session, empire);
            REQUIRE(call);
            ui::Surface surface;
            surface.fill(9);
            call->draw(surface);
            CHECK(surface.pixels().at({0, 0}) == 0);  // black, nothing of what was there before
        }
        // The first of them is called, his map comes only after his click.
        ui::ScreenStack stack;
        auto first = app::open_next_player(g.session, "game");
        REQUIRE(first);
        stack.push(std::move(*first));
        CHECK(stack.top()->name() == "hand-over");
        CHECK_FALSE(app::human_at_computer(g.session));
        press_enter(stack);
        CHECK(stack.top()->name() == "galaxy-map");
        CHECK(app::human_at_computer(g.session) == 0);
        // After his turn the next one is called; no map stands there for him.
        stack.request(app::end_seat(g.session, "game"));
        run(stack, 60);
        CHECK(stack.top()->name() == "hand-over");
        CHECK_FALSE(app::human_at_computer(g.session));
        if (mode == save::SidecarMode::modern) {
            // Who has lost his empire is told, and stays on the list until he has clicked.
            g.session.seats->fallen = {2};
            auto word = app::open_next_player(g.session, "game");
            REQUIRE(word);
            CHECK((*word)->name() == "hand-over");
            CHECK(g.session.seats->fallen == std::vector<std::uint16_t>{2});
        }
    }
}

TEST_CASE("window chain: a map that cannot be shown keeps the windows of the turn waiting (#1534)",
          "[app][chain][turn]") {
    const std::string file = "STARBG.LBX";
    SECTION("the turn asked nothing: the old map stays, TURN brings the new one") {
        Game g = played_game("openmoo2-chain-map", save::SidecarMode::modern, 35005);
        auto old = app::build_galaxy_map(g.session, "game");
        REQUIRE(old);
        auto& map = map_of(**old);
        ui::ScreenStack stack;
        stack.push(std::move(*old));
        lose(g, file);
        CHECK(map.press_turn().kind == ui::Transition::Kind::stay);
        CHECK(g.session.save->header.stardate_x10 == 35006);
        CHECK(g.session.data_notice.find(file) != std::string::npos);
        CHECK(g.session.data_notice.starts_with("The turn has run"));
        CHECK(g.session.data_notice.find("Press TURN") != std::string::npos);
        // The program goes on behind the notice: the old map takes over the new game, and is still not the new map.
        run(stack, 3);
        CHECK(map.view().stardate_x10 == 35006);
        // Still away: no further turn, the notice again.
        g.session.data_notice.clear();
        CHECK(map.press_turn().kind == ui::Transition::Kind::stay);
        CHECK(g.session.save->header.stardate_x10 == 35006);
        CHECK(g.session.data_notice.find(file) != std::string::npos);
        find_again(g, file);
        const ui::Transition t = map.press_turn();
        REQUIRE(t.next);
        CHECK(map_of(*t.next).view().stardate_x10 == 35006);
        CHECK(map_of(*t.next).has_start_prompt());
        CHECK(g.session.save->header.stardate_x10 == 35006);
        CHECK_FALSE(g.session.windows_held);
    }
    SECTION("Classic draws no line of a fleet under way behind those windows either (#1780)") {
        Game g = played_game("openmoo2-chain-map-classic", save::SidecarMode::classic, 35005);
        auto old = app::build_galaxy_map(g.session, "game");
        REQUIRE(old);
        auto& map = map_of(**old);
        ui::ScreenStack stack;
        stack.push(std::move(*old));
        CHECK(map.movement_shown());
        lose(g, file);
        CHECK(map.press_turn().kind == ui::Transition::Kind::stay);
        CHECK(g.session.map_owed);
        find_again(g, file);
        const ui::Transition t = map.press_turn();
        REQUIRE(t.next);
        CHECK(map_of(*t.next).has_start_prompt());
        CHECK_FALSE(map_of(*t.next).movement_shown());
    }
    SECTION("a run of turns brings the new map and ends") {
        Game g = played_game("openmoo2-chain-map-run", save::SidecarMode::modern, 35005);
        g.session.comforts.run_turns = true;
        g.session.comforts.turn_warning = false;
        auto old = app::build_galaxy_map(g.session, "game");
        REQUIRE(old);
        ui::ScreenStack stack;
        stack.push(std::move(*old));
        lose(g, file);
        CHECK(map_of(*stack.top()).press_turn().kind == ui::Transition::Kind::stay);
        run(stack, 3);
        g.session.data_notice.clear();
        find_again(g, file);
        stack.request(app::start_run(g.session, map_of(*stack.top())));
        REQUIRE(g.session.run.active);
        for (int n = 0; n < 200 && g.session.map_owed; ++n) {
            stack.tick();
        }
        CHECK_FALSE(g.session.map_owed);
        CHECK_FALSE(g.session.run.active);
        CHECK(g.session.run.done == 0);
        CHECK(g.session.save->header.stardate_x10 == 35006);
    }
    SECTION("behind a turn with questions there is no old map: it is tried again after each notice") {
        Game g = played_game("openmoo2-chain-map-2", save::SidecarMode::modern, 35005);
        lose(g, file);
        ui::ScreenStack stack;
        stack.push(app::turn_screen(g.session, "game"));
        CHECK(stack.top()->only_works());  // Classic keeps a key for the window after it (#2473)
        for (int n = 0; n < 3; ++n) {
            stack.tick();
            REQUIRE_FALSE(stack.finished());
            CHECK(stack.top()->name() == "turn-battles");
            CHECK(g.session.data_notice.find(file) != std::string::npos);
            CHECK(g.session.data_notice.find("TURN") == std::string::npos);  // no map, no button
            g.session.data_notice.clear();                                   // shown and closed
        }
        CHECK(g.session.save->header.stardate_x10 == 35006);
        find_again(g, file);
        stack.tick();
        CHECK(map_of(*stack.top()).view().stardate_x10 == 35006);
        CHECK(map_of(*stack.top()).has_start_prompt());
        CHECK_FALSE(g.session.windows_held);
    }
}

TEST_CASE("window chain: the notice about a map that is missing says what is true (#1534)", "[app][chain][turn]") {
    Game g = played_game("openmoo2-chain-no-map", save::SidecarMode::modern, 35005);
    const std::string error = "archive 'STARBG.LBX' is not in the data folder";
    const auto text = [&](Language language, bool ran, bool turn_button) {
        g.session.language = language;
        app::tell_no_map(g.session, error, ran, turn_button);
        return g.session.data_notice;
    };
    const auto has = [](const std::string& all, std::string_view part) { return all.find(part) != std::string::npos; };
    for (const Language language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        for (const bool ran : {false, true}) {
            for (const bool button : {false, true}) {
                CAPTURE(de, ran, button);
                const std::string t = text(language, ran, button);
                CHECK(has(t, "STARBG.LBX"));
                CHECK_FALSE(has(t, de ? "Frage" : "question"));
                CHECK_FALSE(has(t, de ? "unver" : "unchanged"));
                CHECK(t.starts_with(de ? (ran ? "Der Spielzug ist gelaufen" : "Die Karte")
                                       : (ran ? "The turn has run" : "The map")));
                CHECK(has(t, de ? "Beende den Spielzug" : "Press TURN") == button);
                CHECK(has(t, de ? "gespeichert" : "is saved") == (ran && !button));
            }
        }
    }
    // Nothing is promised where closing the window writes nothing.
    g.session.in_game = false;
    CHECK_FALSE(has(text(Language::english, true, false), "saved"));
}

TEST_CASE("window chain: windows left out inside a turn are told after it, to each person only his own (#1612)",
          "[app][chain][turn][hotseat]") {
    const std::vector<app::LeftOut> windows{
        {.empire = 1, .error = "archive 'AAA.LBX' is not in the data folder"},
        {.empire = 1, .error = "AAA.LBX: cut off"},
        {.empire = -1, .error = "BBB.LBX: cut off"},
        {.empire = 0, .error = "no game is loaded"}};  // about no file: the log only
    const auto of = [](const std::vector<std::string>& reports, std::string_view file) {
        return std::ranges::count_if(reports, [&](const std::string& r) { return r.find(file) != std::string::npos; });
    };
    Game alone = played_game("openmoo2-chain-left-out", save::SidecarMode::modern, 35005);
    app::tell_left_out(alone.session, windows);
    CHECK(alone.session.pending_reports.size() == 2);
    CHECK(of(alone.session.pending_reports, "AAA.LBX") == 1);
    CHECK(of(alone.session.pending_reports, "BBB.LBX") == 1);

    Game three = played_game("openmoo2-chain-left-out-3", save::SidecarMode::modern, 35005, 3);
    app::tell_left_out(three.session, windows);
    CHECK(three.session.pending_reports.empty());  // nobody sits there
    for (const std::uint16_t empire : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{2}}) {
        CAPTURE(empire);
        REQUIRE(app::take_seat(three.session, empire, "game"));
        CHECK(of(three.session.pending_reports, "AAA.LBX") == (empire == 1 ? 1 : 0));
        CHECK(of(three.session.pending_reports, "BBB.LBX") == 1);
    }
}

TEST_CASE("window chain: a film that cannot be played names its file (#1611)", "[app][chain][films]") {
    Game g = played_game("openmoo2-chain-film", save::SidecarMode::modern, 35005);
    audio::NullSink silent;
    const auto load = app::make_video_loader(*g.session.files, silent);
    const auto missing = load("ANATKFIN", false);
    REQUIRE_FALSE(missing);
    CHECK(app::data_file_of(missing.error()) == "ANATKFIN.LBX");
    std::ofstream(g.data / "ANATKFIN.LBX", std::ios::binary) << "no film at all";
    content::DataFiles files(g.data);
    const auto damaged = app::make_video_loader(files, silent)("ANATKFIN", false);
    REQUIRE_FALSE(damaged);
    CHECK(app::data_file_of(damaged.error()) == "ANATKFIN.LBX");
}

TEST_CASE("window chain: a report that cannot be shown does not hide the next one of its kind (#1539)",
          "[app][chain][reports]") {
    for (const Language language : {Language::english, Language::german}) {
        Game g = played_game("openmoo2-chain-arrivals", save::SidecarMode::modern, 35010);
        g.session.language = language;
        g.session.language_chosen = true;  // else the data decide it when they are opened anew
        change(g.session, [](sim::TurnState& t) {
            for (int s = 0; s < t.num_stars; ++s) {
                t.stars.w8(s, 0x28, 0);
                t.stars.w8(s, kArrived, s < 2 ? 1 : 0);
            }
            t.players.w8(0, 0x8BA, 0);  // does not see the whole galaxy
        });
        lose(g, "BUFFER0.LBX");  // the frame of the box and the suns
        for (int n = 0; n < 2; ++n) {
            const auto window = app::arrival_window(g.session);
            REQUIRE(window);  // read, and something may follow
            CHECK(window->kind == ui::Transition::Kind::stay);
        }
        CHECK_FALSE(app::arrival_window(g.session));
        // One word about the file, not one per report.
        REQUIRE(g.session.pending_reports.size() == 1);
        CHECK(g.session.pending_reports[0].find("BUFFER0.LBX") != std::string::npos);
        CHECK(g.session.pending_reports[0].starts_with(language == Language::german ? "Ein Fenster" : "A window"));
    }
}

TEST_CASE("window chain: a colony without orders is asked for again when its screen can be shown (#1538, #1803)",
          "[app][chain][reports]") {
    Game g = played_game("openmoo2-chain-idle", save::SidecarMode::modern, 35010);
    change(g.session, [](sim::TurnState& t) {
        t.players.w8(0, kTarget, 29);
        t.players.w8(0, kFirstField, 3);
        for (int c = 0; c < t.num_colonies; ++c) {
            if (t.colonies.i8(c, 0) == 0) {
                t.colonies.w16(c, kQueue, 0xFFFF);
            }
        }
    });
    // The Remake: the colony does not hold the turn, one box names the file and what helps (#1803).
    for (int n = 0; n < 2; ++n) {
        CHECK_FALSE(app::idle_colony_window(g.session));
        CHECK_FALSE(g.session.windows_held);
        CHECK(g.session.data_notice.empty());
    }
    REQUIRE_FALSE(g.session.pending_reports.empty());
    for (const std::string& box : g.session.pending_reports) {
        CHECK(box.find(".LBX") != std::string::npos);
        CHECK(box.find("builds nothing") != std::string::npos);
        // No import made this folder, so only the file can come back.
        CHECK(box.find("Put the file back into the data folder") != std::string::npos);
        CHECK(box.find("import") == std::string::npos);
    }
}

TEST_CASE("window chain: every colony without a project is named, not only the first one asked (#1803)",
          "[app][chain][reports]") {
    Game g = played_game("openmoo2-chain-idle-two", save::SidecarMode::modern, 35010);
    change(g.session, [](sim::TurnState& t) {
        t.players.w8(0, kTarget, 29);
        t.players.w8(0, kFirstField, 3);
        // A second colony of the player: a copy of the first one on the next planet.
        int home = -1;
        for (int c = 0; c < t.num_colonies && home < 0; ++c) {
            home = t.colonies.i8(c, 0) == 0 ? c : -1;
        }
        REQUIRE(home >= 0);
        const int second = t.num_colonies++;
        for (int at = 0; at < static_cast<int>(save::kColonySize); ++at) {
            t.colonies.w8(second, at, t.colonies.u8(home, at));
        }
        t.colonies.w16(second, 2, t.colonies.u16(home, 2) + 1);
        for (const int c : {home, second}) {
            t.colonies.w16(c, kQueue, 0xFFFF);
        }
    });
    CHECK_FALSE(app::idle_colony_window(g.session));
    CHECK_FALSE(g.session.windows_held);
    REQUIRE(g.session.pending_reports.size() == 2);
    CHECK(g.session.pending_reports[0] != g.session.pending_reports[1]);  // each names its colony
    CHECK_FALSE(app::idle_colony_window(g.session));                      // and each is told once
    CHECK(g.session.pending_reports.size() == 2);
}

TEST_CASE("window chain: the question about conquered people holds the turn without the colony screen (#1803)",
          "[app][chain][reports]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        CAPTURE(mode == save::SidecarMode::classic);
        Game g = played_game("openmoo2-chain-conquered", mode, 35010);
        change(g.session, [](sim::TurnState& t) {
            t.players.w8(0, kTarget, 29);
            t.players.w8(0, kFirstField, 3);
            for (int c = 0; c < t.num_colonies; ++c) {
                if (t.colonies.i8(c, 0) == 0) {  // nothing to build, and its people wait for a decision
                    t.colonies.w16(c, kQueue, 0xFFFF);
                    t.colonies.w8(c, kIntegration, 4);
                    t.colonies.w32(c, kPopList, t.colonies.u32(c, kPopList) | kConquered);
                }
            }
        });
        CHECK_FALSE(app::idle_colony_window(g.session));
        if (mode == save::SidecarMode::modern) {
            CHECK_FALSE(g.session.windows_held);
            CHECK_FALSE(app::conquered_window(g.session));
        }
        CHECK(g.session.windows_held);
        CHECK_FALSE(g.session.data_notice.empty());
    }
}

TEST_CASE("window chain: the research figures are named only where their box can be shown (#1803)",
          "[app][chain][reports]") {
    for (const Language language : {Language::english, Language::german}) {
        const char* figures = language == Language::german ? "Forschungsanzeige" : "research figures";
        for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
            for (const char* file : {"SR_R1_SC.LBX", "SCIENCE.LBX", "TECHSEL.LBX"}) {
                CAPTURE(mode == save::SidecarMode::classic, file);
                Game g = played_game("openmoo2-chain-figures", mode, 35010);
                g.session.language = language;
                REQUIRE(app::hold_question(g.session, "archive '" + std::string{file} + "' is not in the data folder",
                                           true));
                const bool named = mode == save::SidecarMode::classic && std::string_view{file} != "TECHSEL.LBX";
                CHECK((g.session.data_notice.find(figures) != std::string::npos) == named);
                // Nothing is advised after that: a key that does not help stood there once.
                const bool german = language == Language::german;
                const char* end = named ? (german ? "Forschungsanzeige der Karte und w\xC3\xA4hle dort."
                                                  : "research figures on the map and choose there.")
                                        : (german ? "und beende dann den Spielzug." : "then press TURN.");
                INFO(g.session.data_notice);
                CHECK(g.session.data_notice.ends_with(render::utf8_to_font_text(end)));
            }
        }
    }
}

TEST_CASE("window chain: Classic keeps a colony without orders waiting for its screen (#1538, #1803)",
          "[app][chain][reports]") {
    Game g = played_game("openmoo2-chain-idle-classic", save::SidecarMode::classic, 35010);
    change(g.session, [](sim::TurnState& t) {
        t.players.w8(0, kTarget, 29);
        t.players.w8(0, kFirstField, 3);
        for (int c = 0; c < t.num_colonies; ++c) {
            if (t.colonies.i8(c, 0) == 0) {
                t.colonies.w16(c, kQueue, 0xFFFF);
            }
        }
    });
    for (int n = 0; n < 2; ++n) {
        CHECK_FALSE(app::idle_colony_window(g.session));
        CHECK(g.session.windows_held);  // TURN asks again, no turn runs
        CHECK_FALSE(g.session.idle_colony_shown);
        CHECK(g.session.data_notice.find(".LBX") != std::string::npos);
        g.session.windows_held = false;
        g.session.data_notice.clear();
    }
}

TEST_CASE("window chain: a landing without its pictures leaves the map where it is (#1535)", "[app][chain][reports]") {
    for (const bool animations : {true, false}) {
        for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
            CAPTURE(animations, mode == save::SidecarMode::classic);
            Game g = played_game("openmoo2-chain-landing", mode, 35010);
            g.session.options.animations = animations;
            const auto& colonies = g.session.save->colonies;
            const auto own =
                std::ranges::find_if(colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; });
            REQUIRE(own != colonies.end());
            g.session.pending_landing = own->planet;
            auto map = app::build_galaxy_map(g.session, "game");
            REQUIRE(map);
            app::arm_research_prompt(g.session, **map);
            ui::ScreenStack stack;
            stack.push(std::move(*map));
            for (int n = 0; n < 5; ++n) {
                stack.tick();
                REQUIRE_FALSE(stack.finished());
                CHECK(stack.top()->name() == "galaxy-map");
            }
            CHECK_FALSE(g.session.pending_landing);
        }
    }
}
