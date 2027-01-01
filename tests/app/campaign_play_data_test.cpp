// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small example campaign with the player's own data (#620): from the list to the briefing, over the goals window
// and the turns to the result, the epilogue and the main menu. Needs MOO2_LBX_DIR, the data folder; writes no file.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../test_tmp.hpp"
#include "goals_window.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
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
            stack.next_key_counts();  // no player: the test does not wait
            stack.handle(press(ui::Key::enter));
        } else if (const auto* page = dynamic_cast<const ui::CampaignPage*>(stack.top())) {
            const std::string words = page->words();
            titles.push_back(words.substr(0, words.find('\n')));
            if (page->buttons().count() > 1) {
                break;  // it asks something
            }
            stack.next_key_counts();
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
    // The check number of the chosen campaign (#1713): D opens the box with the whole one, the list stays behind it.
    ui::InputEvent number = press(ui::Key::character);
    number.character = 'd';
    stack.handle(number);
    CHECK(read_boxes(stack) == std::vector<std::string>{"Check number"});
    REQUIRE(stack.top()->name() == "campaign-list");
    stack.next_key_counts();  // no player: the test does not wait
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
    stack.next_key_counts();                     // no player: the test does not wait
    stack.handle(press(ui::Key::enter));
    REQUIRE(stack.top()->name() == "galaxy-map");
    stack.request(app::open_campaign_goals(session));
    CHECK(test::goals_words(stack.top()).find("To win:") != std::string::npos);
    stack.next_key_counts();
    stack.handle(press(ui::Key::enter));
    REQUIRE(stack.top()->name() == "galaxy-map");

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
    REQUIRE(stack.top()->name() == "campaign-result");
    stack.next_key_counts();              // no player: the test does not wait
    stack.handle(press(ui::Key::enter));  // the first button: the same map again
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
    CHECK(end.back() == "Campaign won");
    CHECK(menus == 1);
    CHECK(stack.top()->name() == "main-menu");
    CHECK_FALSE(session.campaign);
    CHECK_FALSE(session.in_game);
}

TEST_CASE("campaign: a save made during the briefing loads with the briefing (#1490, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-briefing");
    fs::create_directories(root / "saves");
    app::Options options;
    options.headless = true;
    options.data_dir = dir;
    options.campaign = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map");
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.language_chosen = true;
    session.save_dir = root / "saves";
    app::install_campaigns(options, session);

    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    auto menu = app::open_main_menu(options, session);
    REQUIRE(menu.has_value());
    stack.push(std::move(*menu));  // where the player starts a campaign from
    auto started = app::start_campaign_folder(options, session);
    INFO((started ? std::string{} : started.error()));
    REQUIRE(started.has_value());
    stack.request(std::move(*started));
    REQUIRE(stack.top()->name() == "galaxy-map");
    stack.tick();  // the first window of the story
    REQUIRE(dynamic_cast<const ui::TitledBoxScreen*>(stack.top()) != nullptr);
    REQUIRE(app::save_to_slot(session, 3, "story").empty());
    const std::vector<std::string> story = read_boxes(stack);
    REQUIRE(story.size() >= 3);

    const auto load = [&] {
        auto game = app::load_game(options, session, app::game_save_path(session, session.save_dir, "SAVE3"));
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        stack.request(std::move(*game).transition());
        REQUIRE(stack.top()->name() == "galaxy-map");
        return read_boxes(stack);
    };
    CHECK(load() == story);
    for (int i = 0; i < 5 && stack.top()->name() == "galaxy-map"; ++i) {
        stack.tick();
    }
    REQUIRE(stack.top()->name() != "galaxy-map");  // then the name of the home star, as before
    stack.next_key_counts();                       // no player: the test does not wait
    stack.handle(press(ui::Key::enter));
    REQUIRE(stack.top()->name() == "galaxy-map");

    // A turn later the story is not told again.
    session.pending_reports.clear();
    REQUIRE(app::end_turn(session).empty());
    REQUIRE(app::save_to_slot(session, 3, "later").empty());
    CHECK(load().empty());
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
        // In the language of the game, which follows its data here (#1744).
        const bool german = other.language == Language::german;
        CHECK(refused.error().find(german ? "text/en.json, Zeile " : "text/en.json, line ") != std::string::npos);
        CHECK(refused.error().find(german ? "Station watch: der Name des Ortes gate"
                                          : "station watch: the name of the place gate") != std::string::npos);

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
        CHECK(session.campaign->state.groups == std::vector<std::int64_t>{2, 2, 1});
        // The beast came after turn 1 and went with the escorts; the roads have one of their three turns left (#2928).
        const auto end = save::to_turn_state(*session.save, "end");
        REQUIRE(end.has_value());
        CHECK(std::ranges::none_of(session.save->campaign_marks.ships,
                                   [](std::uint32_t mark) { return (mark & sim::kShipRaidBit) != 0; }));
        CHECK(sim::closed_turns(end->players) == 2);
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

namespace {
// The player's data open for a campaign, without a window; empty without MOO2_LBX_DIR.
struct Opened {
    app::Options options{};
    app::Session session{};
    explicit Opened(const std::string& dir) {
        options.headless = true;
        options.data_dir = dir;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language_chosen = true;
        session.main_menu = [this]() -> ui::Transition {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        app::install_campaigns(options, session);
    }
};
// The example campaign with `player` added to what it says of the player.
std::shared_ptr<const campaign::Package> example_with(const std::string& player) {
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map");
    REQUIRE(files.has_value());
    for (auto& [name, text] : files->files) {
        if (name == "campaign.json" && !player.empty()) {
            const std::string from = "\"banner\": 2";
            text.replace(text.find(from), from.size(), from + ", " + player);
            // The screens of a new game need a guide; this one speaks on the map only, so it locks none of them.
            const std::string goals = "\"goals\": [";
            text.replace(text.find(goals), goals.size(),
                         R"("guide": { "steps": [{ "id": "one", "pages": [{ "text": "title" }], )"
                         R"("way": [{ "on": "galaxy-map" }] }] }, )" +
                             goals);
        }
    }
    auto package = campaign::open_package(std::move(*files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}
}  // namespace

TEST_CASE("campaign: the questions before the first map can be left with Escape (#1213, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Opened o{dir};
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    auto menu = app::open_main_menu(o.options, o.session);
    REQUIRE(menu.has_value());
    stack.push(std::move(*menu));
    const auto start = [&](const std::string& player) {
        auto next = app::start_campaign(o.options, o.session, example_with(player), campaign::Level::normal);
        INFO((next ? std::string{} : next.error()));
        REQUIRE(next.has_value());
        stack.request(std::move(*next));
    };
    start("\"ruler\": \"ask\"");
    REQUIRE(stack.top()->name() == "ruler-name");
    stack.handle(press(ui::Key::escape));
    CHECK(stack.top()->name() == "main-menu");
    CHECK_FALSE(o.session.campaign);

    // With the screens of a new game Escape goes back one by one, as it does there.
    start("\"screens\": \"new_game\"");
    REQUIRE(stack.top()->name() == "new-game-options");
    // Clicks every place of a grid until another screen is there.
    const auto click_through = [&](const std::string& here) {
        for (int y = 460; y > 20 && stack.top()->name() == here; y -= 12) {
            for (int x = 620; x > 20 && stack.top()->name() == here; x -= 20) {
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    if (stack.top()->name() == here) {
                        ui::InputEvent e;
                        e.type = type;
                        e.pos = {x, y};
                        e.button = ui::MouseButton::left;
                        stack.handle(e);
                    }
                }
            }
        }
    };
    click_through("new-game-options");
    REQUIRE(stack.top()->name() == "rules");
    click_through("rules");
    REQUIRE(stack.top()->name() == "race-select");
    stack.tick();
    click_through("race-select");
    REQUIRE(stack.top()->name() == "ruler-name");
    stack.next_key_counts();  // no player: the test does not wait
    stack.handle(press(ui::Key::enter));
    REQUIRE(stack.top()->name() == "banner-select");
    stack.handle(press(ui::Key::escape));
    REQUIRE(stack.top()->name() == "ruler-name");
    stack.handle(press(ui::Key::escape));
    REQUIRE(stack.top()->name() == "race-select");
    stack.handle(press(ui::Key::escape));
    CHECK(stack.top()->name() == "new-game-options");
    CHECK(o.session.campaign_start);
}

TEST_CASE("campaign: a text names a star of the game's own list (#1208, needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Opened o{dir};
    REQUIRE(app::open_main_menu(o.options, o.session).has_value());
    campaign::Package changed = *example_with({});
    const auto names = content::load_star_names(*o.session.files);
    REQUIRE(names.has_value());
    REQUIRE(names->size() == 829);  // the highest number the checks allow is 828
    changed.texts.set("en", "title", "To {star:12} and {star:828}");
    const campaign::Run run = campaign::start_run(changed, campaign::Level::normal, 5);
    const std::string text = app::campaign_say(o.session, changed, run, run.variables, "title");
    CHECK(text == "To " + (*names)[12] + " and " + (*names)[828]);
}

// A campaign of one's own whose only goal is one the player "may" reach: the list keeps its title and says it in plain
// words, what is wrong for who writes the files stands behind DETAILS (#2035).
TEST_CASE("campaign: an unfinished campaign keeps its title in the list (#2035, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-unfinished", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path folder = editor::work_folder(root) / "wer_klaut_die_sonne";
    fs::create_directories(folder / "text");
    std::ofstream(folder / "campaign.json") << R"({
  "format_version": "1.0",
  "package": {"id": "sun", "version": "1.0.0", "title": "title", "authors": [{"name": "A", "role": "author"}],
              "licence": "CC0-1.0", "languages": ["en"], "default_language": "en"},
  "start": "map", "player": {"race": 0}, "rules": {"preset": "recommended"},
  "nodes": [
    {"id": "map", "kind": "map", "title": "title",
     "galaxy": {"source": "generated", "seed": 0, "size": 0, "age": 1, "tech_level": 1},
     "empires": [{"id": "player", "control": "human"}], "places": [], "designs": [], "at_start": [],
     "briefing": {"pages": [{"text": "map.briefing"}]}, "goals": [], "links": [{"on": "won", "to": "end"}]},
    {"id": "end", "kind": "ending", "title": "end.title", "result": "victory", "epilogue": [{"text": "end.text"}]}
  ]})";
    std::ofstream(folder / "text" / "en.json")
        << R"({"title": "Who steals the sun", "map.briefing": "Go.", "end.title": "End", "end.text": "Done."})";

    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared = std::make_shared<content::GameRules>(std::move(*rules));
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        CAPTURE(german);
        app::Options options;
        options.headless = true;
        options.data_dir = dir;
        options.campaign_dir = content::to_utf8(root);
        app::Session session;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.rules = shared;
        session.language = language;
        session.language_chosen = true;
        auto list = app::open_campaign_list(options, session);
        INFO((list ? std::string{} : list.error()));
        REQUIRE(list.has_value());
        const auto* screen = dynamic_cast<const ui::CampaignListScreen*>(list->get());
        REQUIRE(screen != nullptr);
        REQUIRE(screen->rows().size() == 1);
        const ui::CampaignRow& row = screen->rows().front();
        CHECK(row.title == "Who steals the sun");
        CHECK_FALSE(row.playable);
        CHECK(row.summary.find(german ? "Noch nicht fertig" : "Not finished yet") == 0);
        CHECK(row.summary.find("campaign.json") == std::string::npos);
        CHECK(row.details.find("campaign.json") != std::string::npos);
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.push(std::move(*list));
        ui::InputEvent d = press(ui::Key::character);
        d.character = 'd';
        stack.handle(d);
        CHECK(read_boxes(stack) == std::vector<std::string>{"Details"});
    }
}
