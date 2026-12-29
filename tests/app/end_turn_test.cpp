// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Ending a turn in the program (issue #174): the TURN button runs the turn loop on the loaded save. Synthetic data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../stack_depth.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A program with a save file on disk, and its set-up.
struct Game {
    app::Options options;
    fs::path path;
    app::Session session;
};

void setup(Game& g, const std::string& name) {
    const auto data = test::make_galaxy_data(name + "-data");
    g.path = data / "SAVE1.GAM";
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    // The synthetic bytes are random: no colony may keep a random owner (the turn code indexes tables by it).
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    // The random bytes must not make this a multiplayer game (the auto-save and the end checks run in modes 0 and 1).
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.stardate_x10 = 35000;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    REQUIRE(save::write_original_save_file(g.path, *parsed).has_value());
    g.options.load = g.path.string();
    g.options.data_dir = data.string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;  // an original save plays on in Classic (#203)
}

}  // namespace

TEST_CASE("app: end_turn advances the stardate and replaces the session's save", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    const auto first = g.session.save;
    REQUIRE(first->header.stardate_x10 == 35000);
    const std::string err = app::end_turn(g.session);
    INFO(err);
    REQUIRE(err.empty());
    CHECK(g.session.save != first);
    CHECK(g.session.save->header.stardate_x10 == 35001);
    CHECK(first->header.stardate_x10 == 35000);  // the old save object stays as it was
}

// The original works out a monster's place in pixels of the map as the player left it. What is seen on the map decides
// nothing in the Remake.
TEST_CASE("app: only Classic tells the turn how far the map is zoomed (#1233)", "[app][turn][classic]") {
    Game g;
    setup(g, "openmoo2-end-turn-zoom");
    // The key + and, for Classic's frame, a click on the map: the screen notes the zoom, not this test.
    const auto open_and_zoom = [](Game& game) {
        auto map = app::open_galaxy_map(game.options, game.session);
        REQUIRE(map);
        CHECK(app::zoom_of_turn(game.session) == 0);  // after loading: the whole galaxy
        ui::ScreenStack stack;
        stack.push(std::move(*map));
        stack.handle({.type = ui::InputEvent::Type::key_down, .key = ui::Key::character, .character = '+'});
        if (stack.top()->name() == "map-zoom") {
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                stack.handle({.type = type, .pos = {200, 150}, .button = ui::MouseButton::left});
            }
        }
        CHECK(stack.top()->name() == "galaxy-map");
    };
    open_and_zoom(g);
    const auto block = save::read_galaxy_block(*g.session.save, "test");
    REQUIRE(block);
    const int zoom = app::zoom_of_turn(g.session);
    INFO("whole galaxy " << block->whole_galaxy_scale << ", zoomed " << zoom);
    CHECK(zoom >= 10);
    CHECK(zoom < block->whole_galaxy_scale);
    if (!g.session.sidecar) {
        g.session.sidecar.emplace();
    }
    g.session.sidecar->options = {"fix.events.arrival_without_zoom"};
    CHECK(app::zoom_of_turn(g.session) == 0);
    g.session.sidecar->options.clear();
    CHECK(app::zoom_of_turn(g.session) == zoom);

    Game remake;
    setup(remake, "openmoo2-end-turn-zoom-remake");
    remake.session.game_mode = save::SidecarMode::modern;
    open_and_zoom(remake);
    CHECK(remake.session.map_camera.scale != 0);  // it is zoomed, too
    CHECK(app::zoom_of_turn(remake.session) == 0);
}

// The turn runs on a worker thread with the program's default stack (1 MiB on Windows). The rule tables are about
// 27 KiB each, so they must not be copied onto that stack (issue #232).
TEST_CASE("app: ending a turn on a worker thread uses little stack (#232)", "[app][turn][stack]") {
    Game g;
    setup(g, "openmoo2-end-turn-stack");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    std::string err;
    std::size_t used = 0;
    std::size_t reserved = 0;
    std::thread worker([&] {
        err = app::end_turn(g.session);
        used = test::stack_used(&reserved);
    });
    worker.join();
    INFO(err);
    REQUIRE(err.empty());
    INFO("the worker thread used " << used / 1024 << " KiB of " << reserved / 1024 << " KiB");
    CHECK(used < 256U * 1024U);  // 0 where the stack is not measured
}

TEST_CASE("app: the TURN button ends the turn and shows a new map; --save-to writes the game", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-button");
    g.session.save_to = g.path.parent_path() / "AFTER.GAM";
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {580, 450};
    const ui::Transition t = (*map)->handle(click);
    CHECK(t.kind == ui::Transition::Kind::replace);
    CHECK(g.session.save->header.stardate_x10 == 35001);
    auto loaded = save::load_save_with_sidecar(g.session.save_to);
    REQUIRE(loaded.has_value());
    CHECK(loaded->save.header.stardate_x10 == 35001);
    CHECK(loaded->sidecar.has_value());
}

TEST_CASE("app: loading a game drops the reports the last one had still to show", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-reports");
    g.session.pending_reports = {"news of the last game"};
    g.session.pending_landing = std::uint16_t{3};
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    CHECK(g.session.pending_reports.empty());
    CHECK_FALSE(g.session.pending_landing.has_value());
}

// The boxes of the game have the codes of its fonts, not UTF-8.
TEST_CASE("app: the box about a failed auto-save has the letters of the game's fonts", "[app][turn][saves]") {
    Game g;
    setup(g, "openmoo2-end-turn-letters");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    const fs::path file = g.path.parent_path() / fs::path(u8"J\u00f6rg");
    std::ofstream(file) << "a file, no folder";
    g.session.auto_save_dir = file / "saves";
    const std::string err = app::end_turn(g.session);
    INFO(err);
    REQUIRE(err.empty());
    REQUIRE_FALSE(g.session.pending_reports.empty());
    const std::string& told = g.session.pending_reports.back();
    INFO(told);
    CHECK(told.find("J\xF6rg") != std::string::npos);
    CHECK(told.find("J\xC3\xB6rg") == std::string::npos);
}

TEST_CASE("app: end_turn without rule tables fails with a clear message", "[app][turn]") {
    app::Session none;
    CHECK(app::end_turn(none).find("no save or rule tables") != std::string::npos);
}

TEST_CASE("app: end_turn refuses a colony whose owner is not an empire", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-owner");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    auto bad = std::make_shared<save::SaveFile>(*g.session.save);
    bad->colonies[0].owner = 200;
    bad->colonies[0].raw[0] = 200;
    g.session.save = bad;
    const std::string err = app::end_turn(g.session);
    CHECK(err.find("colony slot 0: owner") != std::string::npos);
}

TEST_CASE("app: a colony owner byte above 127 is reported unsigned (#176)", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-owner-byte");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    auto bad = std::make_shared<save::SaveFile>(*g.session.save);
    bad->colonies[0].owner = 200;
    bad->colonies[0].raw[0] = 200;
    g.session.save = bad;
    const std::string err = app::end_turn(g.session);
    CHECK(err.find("owner 200 is neither") != std::string::npos);
    CHECK(err.find("owner -56") == std::string::npos);  // not "-56" alone: the message may name a temp path with digits
}

TEST_CASE("app: the auto-save is written before every turn end whose stardate x 10 is a multiple of 4", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-autosave");
    const fs::path dir = g.path.parent_path() / "auto";
    g.session.auto_save_dir = dir;  // the folder does not exist yet: the save creates it
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    REQUIRE(app::end_turn(g.session).empty());  // 35000: due
    auto first = save::load_save_with_sidecar(dir / "SAVE10.GAM");
    REQUIRE(first.has_value());
    CHECK(first->save.header.stardate_x10 == 35000);  // the game before the turn
    CHECK(first->save.header.description == "(Auto Save)");
    fs::remove(dir / "SAVE10.GAM");
    fs::remove(dir / "SAVE10.GAM.openmoo2");
    REQUIRE(app::end_turn(g.session).empty());  // 35001: not due
    CHECK_FALSE(fs::exists(dir / "SAVE10.GAM"));
}

TEST_CASE("app: the comfort setting writes AUTOSAVE.GAM before every turn end (#161)", "[app][turn][settings]") {
    Game g;
    setup(g, "openmoo2-end-turn-every-turn");
    const fs::path dir = g.path.parent_path() / "every";
    g.session.turn_save_dir = dir;  // the folder does not exist yet: the turn creates it
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    REQUIRE(app::end_turn(g.session).empty());  // 35000
    auto first = save::load_save_with_sidecar(dir / "AUTOSAVE.GAM");
    REQUIRE(first.has_value());
    CHECK(first->save.header.stardate_x10 == 35000);
    REQUIRE(app::end_turn(g.session).empty());  // 35001: not a cadence turn, the slot is written anyway
    auto second = save::load_save_with_sidecar(dir / "AUTOSAVE.GAM");
    REQUIRE(second.has_value());
    CHECK(second->save.header.stardate_x10 == 35001);
}

TEST_CASE("app: the end-of-game checks find a game without a human empire over (#178)", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-end-turn-over");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    bool hooked = false;
    g.session.game_over_hook = [&hooked](const app::GameEnd& end) { hooked = end.over; };
    // The synthetic empires are not human controlled: the first check hits.
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(hooked);
}

TEST_CASE("app: a game-ending turn leaves the outcome and the score numbers for the end screens (#207)",
          "[app][turn][endgame]") {
    Game g;
    setup(g, "openmoo2-end-turn-ending");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    CHECK_FALSE(g.session.game_end.has_value());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(g.session.game_end.has_value());
    const app::GameEnd& end = *g.session.game_end;
    CHECK(end.over);
    // No human left: the loser clip, the score of the empire whose turn it was.
    REQUIRE(end.ending.has_value());
    CHECK(*end.ending == ui::EndingCase::no_human_left);
    REQUIRE_FALSE(end.score_empires.empty());
    CHECK(end.score_empires.front() == end.score_empire);
    CHECK(g.session.end_scores.size() == end.score_empires.size());
    CHECK(g.session.end_scores.front().empire == end.score_empire);
    // The synthetic data folder lacks the end screens' pictures: an error naming the file, and the outcome stays for
    // the next try.
    auto flow = app::open_end_of_game(g.session, {});
    REQUIRE_FALSE(flow.has_value());
    CHECK(flow.error().find("SCORE.LBX") != std::string::npos);
    CHECK(g.session.game_end.has_value());
    CHECK_FALSE(g.session.end_scores.empty());
}

// The original gives the points to whoever has captured the planet of that star (its mark in the player's record). The
// option says they do not apply: also in an original game taken over, whose galaxy has the star.
TEST_CASE("app: without the Orion system the final score has no points for it (#1176)", "[app][turn][endgame]") {
    constexpr std::size_t kCaptured = 0x1EF;  // player record
    const auto score = [](save::SidecarMode mode, const std::vector<std::string>& options, bool captured) {
        Game g;
        setup(g, "openmoo2-end-turn-orion");
        g.session.game_mode = mode;
        REQUIRE(app::open_galaxy_map(g.options, g.session));
        if (!g.session.sidecar) {
            g.session.sidecar.emplace();
        }
        g.session.sidecar->mode = mode;
        g.session.sidecar->options = options;
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        for (save::Player& p : game->players) {
            p.raw[kCaptured] = captured ? 1 : 0;
        }
        g.session.save = game;
        REQUIRE(app::end_turn(g.session).empty());
        REQUIRE_FALSE(g.session.end_scores.empty());
        return g.session.end_scores.front().parts;
    };
    const std::vector<std::string> without{"opt.galaxy.no_orion"};
    const int points = score(save::SidecarMode::classic, {}, true).orion;
    CHECK(points > 0);
    CHECK(score(save::SidecarMode::modern, {}, true).orion == points);   // a game taken over, without the option
    CHECK(score(save::SidecarMode::modern, without, true).orion == 0);   // with it
    CHECK(score(save::SidecarMode::modern, without, false).orion == 0);  // a new game: nobody can have the mark
    CHECK(score(save::SidecarMode::modern, {}, false).orion == 0);
    // Nothing else of the score depends on the option.
    CHECK(score(save::SidecarMode::modern, {}, true).total - score(save::SidecarMode::modern, without, true).total ==
          points);
}

TEST_CASE("app: the final score of a game of the Remake counts the prices the game is played with (#1886, #2019)",
          "[app][turn][endgame]") {
    // The empires of the synthetic game have no picks but the first government, which these lines make dear or cheap.
    const auto percent = [](save::SidecarMode mode, const std::string& line) {
        Game g;
        setup(g, "openmoo2-end-turn-prices");
        g.session.game_mode = mode;
        REQUIRE(app::open_galaxy_map(g.options, g.session));
        if (!g.session.sidecar) {
            g.session.sidecar.emplace();
        }
        g.session.sidecar->mode = mode;
        if (!line.empty()) {
            g.session.sidecar->rule_changes = RuleChangeLines{{line}};
        }
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        for (save::Player& p : game->players) {
            std::fill_n(p.raw.begin() + 0x89F, 31, std::uint8_t{0});
            p.raw[0x155] = 0;
        }
        g.session.save = game;
        REQUIRE(app::end_turn(g.session).empty());
        REQUIRE_FALSE(g.session.end_scores.empty());
        return g.session.end_scores.front().parts.percent;
    };
    const std::string cheap = "race.government_cost 0 0 -10", dear = "race.government_cost 0 0 4";
    CHECK(percent(save::SidecarMode::modern, cheap) == 300);
    CHECK(percent(save::SidecarMode::modern, dear) == 160);
    CHECK(percent(save::SidecarMode::classic, "") == percent(save::SidecarMode::classic, cheap));
}

TEST_CASE("app: the end screens refuse a game that is not over", "[app][turn][endgame]") {
    app::Session session;
    auto flow = app::open_end_of_game(session, {});
    REQUIRE_FALSE(flow.has_value());
    CHECK(flow.error().find("not over") != std::string::npos);
}

TEST_CASE("app: behind the windows after a turn Classic draws no line of a fleet under way, the Remake does (#1780)",
          "[app][turn][classic]") {
    for (const bool classic : {true, false}) {
        INFO("classic " << classic);
        Game g;
        setup(g, classic ? "openmoo2-lines-classic" : "openmoo2-lines-remake");
        if (!classic) {
            g.session.game_mode = save::SidecarMode::modern;
        }
        auto map = app::open_galaxy_map(g.options, g.session);
        REQUIRE(map);
        ui::Transition turned = (*map)->handle(
            {.type = ui::InputEvent::Type::mouse_down, .pos = {580, 450}, .button = ui::MouseButton::left});
        REQUIRE(turned.next);
        ui::ScreenStack stack;
        stack.push(std::move(turned.next));
        const auto* shown = dynamic_cast<const ui::GalaxyMapScreen*>(stack.top());
        REQUIRE(shown != nullptr);
        // A window of this made-up turn waits: the map behind it has no line in Classic. That the lines come back
        // when the last window is closed is seen in the recorded games (the map after the turn).
        CHECK(shown->has_start_prompt());
        CHECK(shown->movement_shown() == !classic);
    }
}

// A new game of three empires; its human has nine spies at home and a debt that takes everything.
TEST_CASE("app: the Remake tells at the end of the turn that spies left in a debt, Classic does not (#2216)",
          "[app][turn][reports][classic]") {
    constexpr int kTreasury = 0x32, kSpies = 0xE57, kNine = 9;
    for (const bool classic : {false, true}) {
        INFO("Classic: " << classic);
        Game g;
        setup(g, classic ? "openmoo2-end-turn-spies-classic" : "openmoo2-end-turn-spies");
        g.session.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        g.session.program_mode = g.session.game_mode;
        REQUIRE(app::open_galaxy_map(g.options, g.session));
        auto built = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(built.has_value());
        auto state = save::to_turn_state(*built, "new");
        REQUIRE(state.has_value());
        state->players.w32(0, kTreasury, -2000);
        state->players.w8(0, kSpies, kNine);
        REQUIRE_FALSE(save::apply_turn_state(*built, *state, "new").has_value());
        g.session.save = std::make_shared<const save::SaveFile>(std::move(*built));
        g.session.pending_reports.clear();
        const std::string err = app::end_turn(g.session);
        INFO(err);
        REQUIRE(err.empty());
        CHECK((g.session.save->players[0].raw[kSpies] & 0x3F) == 0);  // both modes lose them
        const auto told =
            std::ranges::count(g.session.pending_reports, "The money has run out: 9 of your spies have left you.");
        CHECK(told == (classic ? 0 : 1));
    }
}
