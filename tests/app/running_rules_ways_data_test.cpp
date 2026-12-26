// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ways on which a player comes to the rules of his running game (#1094), with keys and clicks from the main menu
// on: a new game, after a turn, after loading, after a map of a campaign, several people at one computer. The windows
// are the program's own, so what they leave open under the map is there, too. Data-gated: MOO2_LBX_DIR names the
// folder.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/rules_screen.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403};  // on the page of a new game
constexpr render::Point kRulesRow{200, 86};        // on the settings page Gameplay
constexpr render::Point kFirstBanner{140, 180};
constexpr render::Point kTurn{576, 453};  // the button of the map

// The program at its main menu, with the pages of the settings and a folder for the saves.
struct Program : Menu {
    app::GameMenuHost game{};
    app::SettingsHost settings{};
    fs::path root;

    Program(const std::string& dir, const std::string& name)
        : Menu(dir, save::SidecarMode::modern), root(test::unique_root(name)) {
        fs::remove_all(root);
        fs::create_directories(root / "saves");
        fs::create_directories(root / "campaigns");
        fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map", root / "campaigns" / "one-map",
                 fs::copy_options::recursive);
        options.headless = true;
        options.campaign_dir = content::to_utf8(root / "campaigns");
        session.language_chosen = true;
        session.language = Language::english;  // our own words, whatever the data speaks
        session.save_dir = root / "saves";
        settings.over_map = [this] { return app::only_map_open(stack); };  // as the program does it
        app::install_settings_pages(session, settings, game, false);
        app::install_campaigns(options, session);
        session.game_menu = [this] {
            auto menu = app::open_game_menu(options, session, game);
            REQUIRE(menu.has_value());
            return ui::Transition::push(std::move(*menu));
        };
        session.main_menu = [this] {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        stack.reset(std::move(session.main_menu().next));
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void letter(char c) { press(stack, ui::Key::character, c); }
    void main_menu() {
        stack.request(session.main_menu());
        settle(stack);
        REQUIRE(top() == "main-menu");
    }
    // Reads away what opens over the map, until the player stands on it.
    void to_the_map() {
        std::string way;
        for (int n = 0; n < 60; ++n) {
            settle(stack);
            if (top() == "galaxy-map") {
                settle(stack);
                if (top() == "galaxy-map") {
                    return;
                }
            }
            way += top() + " ";
            const std::size_t depth = stack.size();
            const std::string was = top();
            // Two windows want a click: the next player his name, the choice of research a field.
            if (was == "next-player" || was == "research-advisor") {
                for (std::int32_t y = 60; y < 420 && top() == was; y += 12) {
                    click(stack, {was == "next-player" ? 350 : 230, y});
                }
                continue;
            }
            press(stack, ui::Key::enter);
            if (top() == was && stack.size() == depth) {
                press(stack, ui::Key::escape);
            }
        }
        FAIL("the map was never reached: " << way);
    }
    // NEW GAME with an own race, up to the map.
    void new_game() {
        REQUIRE(top() == "main-menu");
        letter('n');
        click(stack, kAcceptOptions);
        REQUIRE(top() == "rules");
        press(stack, ui::Key::enter);
        choose_custom_race(stack, {530, 206}, nullptr, kFirstBanner);
        to_the_map();
    }
    void turn() {
        const auto before = session.save->header.stardate_x10;
        std::string way;
        for (int n = 0; n < 5 && session.save->header.stardate_x10 == before; ++n) {
            to_the_map();
            click(stack, kTurn);
            way += top() + " ";
            to_the_map();
        }
        INFO("after TURN: " << way);
        REQUIRE(session.save->header.stardate_x10 > before);
    }
    // F10, the page Gameplay, "Rules of this game".
    const ui::RulesScreen& open_rules() {
        REQUIRE(top() == "galaxy-map");
        REQUIRE(app::settings_may_open(stack));
        stack.request(app::open_menu_of_settings(session, *stack.top()));
        settle(stack);
        REQUIRE(app::is_menu_of_settings(*stack.top()));
        letter('p');
        REQUIRE(top() == "settings");
        click(stack, kRulesRow);
        const auto* const rules = dynamic_cast<const ui::RulesScreen*>(stack.top());
        REQUIRE(rules != nullptr);
        return *rules;
    }
    void back_to_map() {
        for (int n = 0; n < 6 && top() != "galaxy-map"; ++n) {
            press(stack, ui::Key::escape);
        }
        REQUIRE(top() == "galaxy-map");
    }
    // The reason the window gives when the rules can only be read; nothing = they can be changed.
    std::optional<std::string> locked() {
        const ui::RulesScreen& rules = open_rules();
        std::optional<std::string> why;
        if (rules.use() != ui::RulesUse::running) {
            REQUIRE_FALSE(rules.side_notes().empty());
            why = rules.side_notes().front();
        }
        back_to_map();
        return why;
    }
    // The player switches the first open rule he sees, accepts and says yes to the warning; the game goes by it.
    void change_a_rule() {
        const ui::RulesScreen& rules = open_rules();
        INFO((rules.side_notes().empty() ? std::string{} : rules.side_notes().front()));
        REQUIRE(rules.use() == ui::RulesUse::running);
        std::size_t line = 0;
        const auto open = [&](const ui::RulesLine* at) {
            return at != nullptr && !at->heading &&
                   sim::running_mark(rules.page_rows()[at->row]->id) == sim::RunningMark::open;
        };
        while (line < 20 && !open(rules.line_at(line))) {
            ++line;
        }
        REQUIRE(open(rules.line_at(line)));
        const std::string id{rules.page_rows()[rules.line_at(line)->row]->id};
        const bool on = app::rule_option_on(session, id);
        const std::size_t kept = app::kept_files(session.save_dir).size();
        const render::Rect place = ui::rules_line_rect(line);
        click(stack, {place.x + 20, place.y + place.h / 2});
        press(stack, ui::Key::enter);
        REQUIRE(top() == "rules-change");
        press(stack, ui::Key::enter);
        CHECK(app::rule_option_on(session, id) != on);
        CHECK(app::kept_files(session.save_dir).size() == kept + 1);
        back_to_map();
    }
};

std::string data_folder() {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    return dir;
}

}  // namespace

TEST_CASE("running rules: a new game from the main menu can change them, also after a turn and after loading (#1094)",
          "[app][rules][running][data]") {
    Program p(data_folder(), "rules-way-new");
    p.new_game();
    CHECK(p.stack.has("main-menu"));  // it still lies under the map: that is what this test is about
    p.change_a_rule();
    p.turn();
    p.change_a_rule();
    p.turn();
    CHECK_FALSE(p.locked());
    // Saved, back in the main menu, loaded there with a click on the first row.
    REQUIRE(app::write_game_save(p.session, *p.session.save, p.session.save_dir / "SAVE1.omsave").empty());
    p.main_menu();
    p.letter('l');
    click(p.stack, {320, 89});
    p.to_the_map();
    p.change_a_rule();
    // Another game in the same run of the program (the same seed would make the same one again).
    p.options.seed = 8;
    p.main_menu();
    p.new_game();
    p.change_a_rule();
}

TEST_CASE("running rules: another screen over the map of a new game, and they can only be read (#1094)",
          "[app][rules][running][data]") {
    Program p(data_folder(), "rules-way-over");
    p.new_game();
    CHECK(app::only_map_open(p.stack));
    for (auto* const open : {&app::open_colonies_list, &app::open_planets_list, &app::open_fleets_screen}) {
        auto screen = open(p.session);
        REQUIRE(screen.has_value());
        INFO((*screen)->name());
        p.stack.push(std::move(*screen));
        CHECK_FALSE(app::only_map_open(p.stack));
        p.stack.request(app::open_menu_of_settings(p.session, *p.stack.top()));
        settle(p.stack);
        CHECK_FALSE(app::only_map_open(p.stack));
        p.back_to_map();
        CHECK(app::only_map_open(p.stack));
    }
}

TEST_CASE("running rules: a campaign keeps its author's, the new game after it can change them (#1094)",
          "[app][rules][running][campaign][data]") {
    Program p(data_folder(), "rules-way-campaign");
    p.letter('a');
    REQUIRE(p.top() == "campaign-list");
    press(p.stack, ui::Key::enter);
    p.to_the_map();
    REQUIRE(p.session.campaign);
    const auto why = p.locked();
    REQUIRE(why);
    CHECK(why->find("campaign") != std::string::npos);
    p.session.campaign.reset();  // as the button that leaves a campaign does it
    p.main_menu();
    p.new_game();
    REQUIRE_FALSE(p.session.campaign);
    p.change_a_rule();
}

TEST_CASE("running rules: several people at one computer, begun from the main menu (#1094)",
          "[app][rules][running][hotseat][data]") {
    Program p(data_folder(), "rules-way-several");
    p.letter('m');
    REQUIRE(p.top() == "multiplayer-setup");
    p.letter('s');
    click(p.stack, kAcceptOptions);
    REQUIRE(p.top() == "rules");
    press(p.stack, ui::Key::enter);
    choose_custom_race(p.stack, {530, 206}, nullptr, kFirstBanner);
    REQUIRE(p.top() == "hotseat-setup");
    click(p.stack, {251, 226});  // another human
    choose_custom_race(p.stack, {530, 100}, nullptr, {kFirstBanner.x + 100, kFirstBanner.y});
    REQUIRE(p.top() == "hotseat-setup");
    click(p.stack, {251, 263});  // begin
    p.to_the_map();
    REQUIRE(app::hotseat_game(p.session));
    p.change_a_rule();
    // The first one ends his turn: the second one can only read, until everybody has a new turn.
    click(p.stack, kTurn);
    p.to_the_map();
    const auto why = p.locked();
    REQUIRE(why);
    CHECK(why->find("nobody has ended") != std::string::npos);
    p.turn();
    p.change_a_rule();
}
