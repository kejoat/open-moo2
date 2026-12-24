// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small example campaign with the player's own data (#620): from the list to the briefing, over the goals window
// and the turns to the result, the epilogue and the main menu. Needs MOO2_LBX_DIR, the data folder; writes no file.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

ui::InputEvent press(ui::Key key) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    return e;
}

// Closes boxes with Enter until another screen is on top; gives their titles.
std::vector<std::string> read_boxes(ui::ScreenStack& stack) {
    std::vector<std::string> titles;
    for (int guard = 0; guard < 400; ++guard) {
        const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(stack.top());
        if (box != nullptr) {
            titles.push_back(box->title());
            stack.handle(press(ui::Key::enter));
        } else if (stack.top()->name() == "galaxy-map" && titles.empty()) {
            stack.tick();  // the map asks for its prompt
        } else {
            break;
        }
    }
    return titles;
}

}  // namespace

TEST_CASE("campaign: the example from the list to the main menu (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-play");
    fs::create_directories(root);
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map", root / "one-map",
             fs::copy_options::recursive);
    fs::create_directories(root / "zz-broken");
    std::ofstream(root / "zz-broken" / "campaign.json") << "{ \"format\": 1 }";

    app::Options options;
    options.headless = true;
    options.data_dir = dir;
    options.campaign_dir = content::to_utf8(root);
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.language_chosen = true;
    int menus = 0;
    session.main_menu = [&]() -> ui::Transition {
        ++menus;
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        return ui::Transition::restart(std::move(*menu));
    };
    app::install_campaigns(options, session);

    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    auto menu = app::open_main_menu(options, session);
    INFO((menu ? std::string{} : menu.error()));
    REQUIRE(menu.has_value());
    stack.push(std::move(*menu));
    auto list = app::open_campaign_list(options, session);
    INFO((list ? std::string{} : list.error()));
    REQUIRE(list.has_value());
    stack.push(std::move(*list));
    CHECK(stack.top()->name() == "campaign-list");
    stack.handle(press(ui::Key::enter));

    // The briefing, then the name of the home star, then the map is the player's.
    REQUIRE(stack.top()->name() == "galaxy-map");
    REQUIRE(session.campaign);
    const std::vector<std::string> briefing = read_boxes(stack);
    CHECK(briefing.size() >= 3);
    CHECK(briefing.back() == "Goals");
    for (int i = 0; i < 5 && stack.top()->name() == "galaxy-map"; ++i) {
        stack.tick();
    }
    CHECK(stack.top()->name() != "galaxy-map");  // the prompt for the home star
    stack.handle(press(ui::Key::enter));
    REQUIRE(stack.top()->name() == "galaxy-map");
    stack.request(app::open_campaign_goals(session));
    CHECK(read_boxes(stack).front() == "Goals");

    // Nobody settles anything: the event comes, and the map is lost when the time is up.
    bool reminded = false;
    for (int turn = 0; turn < 60 && !app::campaign_map_ended(session); ++turn) {
        session.pending_reports.clear();
        const std::string err = app::end_turn(session);
        INFO(err);
        REQUIRE(err.empty());
        reminded = reminded || session.campaign->state.variables.front() == 1;
    }
    CHECK(reminded);
    REQUIRE(app::campaign_map_ended(session));
    CHECK(session.campaign->state.result == "lost");
    CHECK_FALSE(session.game_end.has_value());
    const auto show_end = [&] {
        auto map = app::build_galaxy_map(session, "test");
        REQUIRE(map.has_value());
        app::arm_campaign_end(session, **map);
        stack.reset(std::move(*map));
        return read_boxes(stack);
    };
    session.pending_reports.clear();
    session.pending_news.clear();
    CHECK(show_end() == std::vector<std::string>{"Defeat"});
    REQUIRE(stack.top()->name() == "confirm-box");
    stack.handle(press(ui::Key::enter));  // yes: the same map again
    REQUIRE(stack.top()->name() == "galaxy-map");
    CHECK(session.campaign->run.attempts == 2);
    CHECK(session.save->header.stardate_x10 == 35000);

    // The same map won: epilogue, the sum, the main menu.
    auto won = std::make_shared<app::CampaignGame>(*session.campaign);
    won->state.goals[0].state = sim::GoalState::reached;
    won->state.result = "won";
    session.campaign = won;
    const std::vector<std::string> end = show_end();
    REQUIRE(end.size() == 3);
    CHECK(end.front() == "Victory");
    CHECK(end.back() == "The campaign is over");
    CHECK(menus == 1);
    CHECK(stack.top()->name() == "main-menu");
    CHECK_FALSE(session.campaign);
    CHECK_FALSE(session.in_game);
}

TEST_CASE("campaign: a new game without one is the same as before (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // The same seed and settings, once as an ordinary game and once through a campaign whose start changes nothing.
    const auto start = [&](bool campaign) {
        app::Options options;
        options.headless = true;
        options.data_dir = dir;
        options.seed = 1207;
        app::Session session;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        REQUIRE(app::open_main_menu(options, session).has_value());
        sim::NewGameSettings settings;
        settings.players = 2;
        settings.galaxy_size = 0;
        const app::NewGameChoices human{.race = 3, .ruler_name = "Ada", .banner = 2};
        app::PrepareCampaign prepare;
        if (campaign) {
            prepare = [](save::SaveFile&) { return std::shared_ptr<const app::CampaignGame>{}; };
        }
        REQUIRE(app::start_new_game(options, session, settings, std::span{&human, 1}, prepare).has_value());
        const auto bytes = save::serialize_save(*session.save, "new");
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    CHECK(start(false) == start(true));
}

TEST_CASE("campaign: the example with held ships is won twice in the same way (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Ends every turn, attacks when asked and leaves the battle to AUTO; the game at the end.
    const auto play = [&] {
        app::Options options;
        options.headless = true;
        options.data_dir = dir;
        options.campaign = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/the-watch");
        app::Session session;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language_chosen = true;
        app::install_campaigns(options, session);
        const auto started = app::start_campaign_folder(options, session);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        REQUIRE(session.campaign);
        // Everything the author gave is there: a colony, a treaty, a war, the ship that waits.
        const auto start = save::to_turn_state(*session.save, "start");
        REQUIRE(start.has_value());
        CHECK(session.journal.size() == 11);
        CHECK(start->players.u8_of(0, 0x627, 1) >= 4);
        CHECK(start->players.u8_of(0, 0x627, 2) == 1);
        CHECK(sim::owns_star(*start, 0, 6));
        CHECK(start->players.u8(1, 0x25) == 8);  // race
        CHECK(session.save->stars[4].name == "Hearth");
        CHECK(session.save->stars[10].name == "Needle Eye");
        // A name that is too wide for the fonts of the data stops the campaign with file, line and station (#807).
        campaign::PackageFiles wide = session.campaign->package->files;
        for (auto& [name, text] : wide.files) {
            if (const auto at = text.find("Needle Eye\","); name == "text/en.json" && at != std::string::npos) {
                text.replace(at, 10, "WWWWWWWWWWWWWW");
            }
        }
        const auto broad = campaign::open_package(std::move(wide));
        REQUIRE(broad.has_value());
        app::Session other;
        other.program_mode = other.game_mode = save::SidecarMode::modern;
        other.rules = session.rules;
        const auto refused = app::start_campaign(options, other, *broad, campaign::Level::normal);
        REQUIRE_FALSE(refused.has_value());
        INFO(refused.error());
        CHECK(refused.error().find("text/en.json, line ") != std::string::npos);
        CHECK(refused.error().find("station watch: the name of the place gate") != std::string::npos);

        sim::TurnHooks hooks;
        hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{1, -1}; };
        for (int turn = 1; turn <= 4; ++turn) {
            INFO("turn " << turn);
            CHECK(session.campaign->state.result.empty());
            const std::string error = app::end_turn(session, hooks);
            INFO(error);
            REQUIRE(error.empty());
        }
        CHECK(session.campaign->state.result == "won");
        CHECK(session.campaign->state.groups == std::vector<std::int64_t>{2, 2});
        const auto bytes = save::serialize_save(*session.save, "end");
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    CHECK(play() == play());
}

TEST_CASE("campaign: a map with a fixed seed is the same on every level (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // The small example, whose rival is drawn by lot, with some seeds; the levels stand for 0, 1 and 3 of the game.
    const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / "one-map");
    REQUIRE(files.has_value());
    int other = 0, maps = 0;
    for (const int seed : {5, 77, 1207, 4242, 90001, 123456}) {
        campaign::PackageFiles own = *files;
        std::string& json = own.files.front().second;
        const std::string_view old = "\"seed\": 1207";
        REQUIRE(json.find(old) != std::string::npos);
        json.replace(json.find(old), old.size(), "\"seed\": " + std::to_string(seed));
        const auto package = campaign::open_package(own);
        REQUIRE(package.has_value());
        std::vector<std::string> prints;
        for (const auto level : {campaign::Level::easy, campaign::Level::normal, campaign::Level::hard}) {
            app::Options options;
            options.headless = true;
            options.data_dir = dir;
            app::Session session;
            session.program_mode = session.game_mode = save::SidecarMode::modern;
            auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
            REQUIRE(rules.has_value());
            session.rules = std::make_shared<content::GameRules>(std::move(*rules));
            session.language_chosen = true;
            app::install_campaigns(options, session);
            const auto started = app::start_campaign(options, session, *package, level);
            INFO((started ? std::string{} : started.error()));
            REQUIRE(started.has_value());
            const auto state = save::to_turn_state(*session.save, "level");
            REQUIRE(state.has_value());
            prints.push_back(campaign::map_fingerprint(*state));
        }
        ++maps;
        other += prints[0] != prints[1] || prints[2] != prints[1] ? 1 : 0;
    }
    WARN(other << " of " << maps << " maps are not the same on every level");
    CHECK(other == 0);
}
