// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: a game of the Remake without a mouse (#1412, #1420, docs/design/play-without-mouse.md): from the main
// menu to the map, a turn with its choice of research, a save with a name and loading it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace openmoo2;
using namespace new_game_walk;
using ui::Key;

namespace {

// Tab until the mark stands on a place.
void mark(ui::ScreenStack& stack, std::size_t place) {
    const std::size_t count = stack.top()->mark_fields().places.size();
    INFO("place " << place << " of " << count << " on " << stack.top()->name());
    REQUIRE(place < count);
    if (!stack.marked_place()) {
        press(stack, Key::tab);
    }
    for (std::size_t n = 0; n < count && stack.top()->marked() != place; ++n) {
        press(stack, Key::tab);
    }
    REQUIRE(stack.top()->marked() == place);
}

// Enter through whatever comes up, until the map is there; Escape leaves a colony, where Enter takes a colonist up.
void enter_to_map(ui::ScreenStack& stack, std::vector<std::string>& met) {
    for (int n = 0; n < 60 && stack.top()->name() != "galaxy-map"; ++n) {
        met.emplace_back(stack.top()->name());
        const bool shown = stack.top()->mark_fields().places.empty() || stack.marked_place();
        press(stack, met.back() == "colony" ? Key::escape : shown ? Key::enter : Key::tab);
    }
    INFO("stopped at " << stack.top()->name());
    REQUIRE(stack.top()->name() == "galaxy-map");
}

}  // namespace

TEST_CASE("play by keys: new game, a turn, a choice of research, save and load without a mouse (needs MOO2_LBX_DIR)",
          "[app][newgame][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto folder = test::unique_root("openmoo2-play-by-keys");
    Menu game(dir, save::SidecarMode::modern);
    game.options.headless = true;  // the page LOAD waits until every save is read
    game.session.save_dir = folder / "saves";
    std::filesystem::create_directories(game.session.save_dir);
    app::GameMenuHost host;
    game.session.game_menu = [&] {
        auto menu = app::open_game_menu(game.options, game.session, host);
        REQUIRE(menu.has_value());
        return ui::Transition::push(std::move(*menu));
    };
    const ComfortSettings settings;
    app::Comforts comforts(game.options, game.session, game.stack, settings);
    const auto end_turn = [&] {  // T goes the way of the program's own keys
        ui::InputEvent t;
        t.type = ui::InputEvent::Type::key_down;
        t.key = Key::character;
        t.character = 't';
        CHECK(comforts.key(t));
        settle(game.stack);
    };
    press(game.stack, Key::character, 'n');
    REQUIRE(game.stack.top()->name() == "new-game-options");
    mark(game.stack, 1);  // another size of the galaxy
    press(game.stack, Key::enter);
    mark(game.stack, 9);  // ACCEPT
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "rules");
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    mark(game.stack, 3);
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "ruler-name");
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "banner-select");
    mark(game.stack, 2);
    press(game.stack, Key::enter);
    std::vector<std::string> met;
    enter_to_map(game.stack, met);
    REQUIRE(game.session.save != nullptr);
    const auto start = game.session.save->header.stardate_x10;
    // Turns until the choice of research has come up and was answered.
    for (int turn = 0; turn < 60 && std::ranges::find(met, "research-advisor") == met.end(); ++turn) {
        end_turn();
        enter_to_map(game.stack, met);
    }
    CHECK(std::ranges::find(met, "research-advisor") != met.end());
    const auto played = game.session.save->header.stardate_x10;
    CHECK(played > start);
    // SAVE in the third slot with a name.
    press(game.stack, Key::escape);
    REQUIRE(game.stack.top()->name() == "game-menu");
    press(game.stack, Key::character, 's');
    mark(game.stack, 2);
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->takes_text());
    for (int n = 0; n < 40; ++n) {
        press(game.stack, Key::backspace);
    }
    for (const char c : std::string{"by keys"}) {
        press(game.stack, c == ' ' ? Key::space : Key::character, c == ' ' ? '\0' : c);
    }
    press(game.stack, Key::enter);
    enter_to_map(game.stack, met);
    CHECK_FALSE(std::filesystem::is_empty(game.session.save_dir));
    end_turn();
    enter_to_map(game.stack, met);
    REQUIRE(game.session.save->header.stardate_x10 > played);
    // LOAD: the mark begins on the slot used last; the question is answered with Enter.
    press(game.stack, Key::escape);
    press(game.stack, Key::character, 'l');
    const auto* page = dynamic_cast<const ui::LoadScreen*>(game.stack.top());
    REQUIRE(page != nullptr);
    const std::size_t first = page->mark_fields().first;
    CHECK(page->saves().lines.at(first).tag.ends_with(" 3"));
    CHECK(page->saves().lines.at(first).row.name == "by keys");
    mark(game.stack, first);
    press(game.stack, Key::enter);
    enter_to_map(game.stack, met);
    CHECK(game.session.save->header.stardate_x10 == played);
}

TEST_CASE("play by keys: Enter alone declares no war on the races screen (#2335, needs MOO2_LBX_DIR)",
          "[app][newgame][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Menu game(dir, save::SidecarMode::modern);
    game.options.headless = true;
    press(game.stack, Key::character, 'n');
    REQUIRE(game.stack.top()->name() == "new-game-options");
    mark(game.stack, 9);  // ACCEPT, the options as shown
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "rules");
    press(game.stack, Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    mark(game.stack, 3);
    press(game.stack, Key::enter);
    press(game.stack, Key::enter);  // the ruler's name as shown
    REQUIRE(game.stack.top()->name() == "banner-select");
    mark(game.stack, 2);
    press(game.stack, Key::enter);
    std::vector<std::string> met;
    enter_to_map(game.stack, met);
    REQUIRE(game.session.save != nullptr);
    // The viewer and another empire have met.
    constexpr std::size_t kMet = 0x584;
    auto edited = std::make_shared<save::SaveFile>(*game.session.save);
    const std::size_t me = game.session.viewer;
    const std::size_t other = me == 0 ? 1 : 0;
    edited->players[me].raw[kMet + other] = 1;
    edited->players[other].raw[kMet + me] = 1;
    game.session.save = std::move(edited);
    ++game.session.revision;
    auto races = app::open_diplomacy_screen(game.session);
    REQUIRE(races.has_value());
    game.stack.request(ui::Transition::push(std::move(*races)));
    settle(game.stack);
    REQUIRE(game.stack.top()->name() == "races");
    const auto record = [&] { return game.session.save->players[me].raw; };
    const auto before = record();
    const auto centre = [](const render::Rect& r) { return render::Point{r.x + r.w / 2, r.y + r.h / 2}; };
    const auto ask = [&] {
        click(game.stack, centre(ui::kRacesButtons[2]));  // DECLARE WAR
        click(game.stack, centre(ui::races_lit_field(0)));
        REQUIRE(game.stack.top()->name() == "confirm-box");
    };
    ask();
    press(game.stack, Key::enter);  // the mouse was used last: the first one only lights the mark
    REQUIRE(game.stack.top()->name() == "confirm-box");
    CHECK(record() == before);
    press(game.stack, Key::enter);  // and the mark begins on NO
    CHECK(game.stack.top()->name() == "races");
    CHECK(record() == before);
    ask();
    press(game.stack, Key::character, 'y');
    CHECK(game.stack.top()->name() == "races");
    CHECK_FALSE(record() == before);
}
