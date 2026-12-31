// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows before the first map of a campaign (#994) with the player's own data: the sample "three ways" from the
// first window to the map, the way back, an own race, the save, and a campaign with nothing open. Needs MOO2_LBX_DIR,
// the data folder; writes into a folder of its own only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_runs.hpp"
#include "../log_to_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using campaign::StartOption;

namespace {

// The program with the player's data, without a window.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    explicit Program(const std::string& dir) {
        options.headless = true;
        options.data_dir = dir;
        options.seed = 4242;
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
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    // Starts a sample with some places of its file changed; the error of the start, empty = its first window is there.
    std::string start_with(const std::string& folder, const std::vector<std::pair<std::string, std::string>>& changes,
                           const std::string& answers = {}, campaign::Level level = campaign::Level::normal) {
        auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / folder);
        REQUIRE(files.has_value());
        for (auto& [name, text] : files->files) {
            if (name != "campaign.json" || changes.empty()) {
                continue;
            }
            std::erase(text, '\r');
            for (const auto& [from, to] : changes) {
                const std::size_t at = text.find(from);
                INFO("not in the file: " << from);
                REQUIRE(at != std::string::npos);
                text.replace(at, from.size(), to);
            }
        }
        auto package = campaign::open_package(std::move(*files));
        INFO((package ? std::string{} : campaign::sentences_of(package.error())));
        REQUIRE(package.has_value());
        auto next = app::start_campaign(options, session, *package, level, answers);
        if (!next) {
            return next.error();
        }
        stack.request(std::move(*next));
        return {};
    }
    void start(const std::string& folder, campaign::Level level = campaign::Level::normal,
               const std::vector<std::pair<std::string, std::string>>& changes = {}, const std::string& answers = {}) {
        const std::string error = start_with(folder, changes, answers, level);
        INFO(error);
        REQUIRE(error.empty());
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    // Enter and Space as somebody presses them who has seen the window (#1420).
    void press(ui::Key k, char character = 0) {
        for (int n = 0; (k == ui::Key::enter || k == ui::Key::space) && n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = character;
        stack.handle(e);
    }
    void click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        const std::string before = top();
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = at;
            e.button = button;
            if (top() == before) {
                stack.handle(e);
            }
        }
    }
    void click_race(std::size_t button) {
        const render::Point at = ui::race_button_origin(button);
        click({at.x + 20, at.y + 20});
    }
    void click_option(sim::OptionKind kind) {
        const render::Point at = ui::kOptionPictureAt[static_cast<std::size_t>(kind)];
        click({at.x + 20, at.y + 20});
    }
    template <class Screen>
    const Screen& screen() {
        const auto* found = dynamic_cast<const Screen*>(stack.top());
        INFO("on top: " << top());
        REQUIRE(found != nullptr);
        return *found;
    }
};

constexpr render::Point kAcceptOptions{470, 402}, kCancelOptions{150, 402};

std::string data_folder() {
    return content::environment_variable("MOO2_LBX_DIR");
}

}  // namespace

TEST_CASE("campaign start: the windows of the sample, there and back (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("three-ways");
    REQUIRE(p.top() == "new-game-options");
    const auto settings = [&] { return p.screen<ui::NewGameOptionsScreen>().state().settings; };
    CHECK(settings().galaxy_size == 0);
    CHECK(settings().players == 4);
    CHECK(settings().difficulty == 2);  // the level normal of this campaign
    // Open: the size goes round 0 and 1, the empires 3, 4, 5 and by lot.
    p.click_option(sim::OptionKind::galaxy_size);
    CHECK(settings().galaxy_size == 1);
    p.click_option(sim::OptionKind::galaxy_size);
    CHECK(settings().galaxy_size == 0);
    p.click_option(sim::OptionKind::players);
    CHECK(settings().players == 5);
    p.click_option(sim::OptionKind::players);
    CHECK(settings().random_players);
    p.click_option(sim::OptionKind::players);
    CHECK_FALSE(settings().random_players);
    CHECK(settings().players == 3);
    // Set by the campaign: nothing changes, a box says who has set it.
    for (const auto kind : {sim::OptionKind::difficulty, sim::OptionKind::galaxy_age, sim::OptionKind::tech_level}) {
        const sim::NewGameSettings before = settings();
        p.click_option(kind);
        CHECK(p.top() == "help-box");
        p.press(ui::Key::escape);
        REQUIRE(p.top() == "new-game-options");
        CHECK(settings() == before);
    }
    const render::Point events{ui::kOptionSwitchAt[1].x + 10, ui::kOptionSwitchAt[1].y + 10};
    p.click(events);
    CHECK(p.top() == "help-box");
    p.press(ui::Key::escape);
    CHECK_FALSE(settings().random_events);
    CHECK(p.screen<ui::NewGameOptionsScreen>().tooltip(events) == "Set by the campaign");
    const bool battles = settings().tactical_combat;
    p.click({ui::kOptionSwitchAt[0].x + 10, ui::kOptionSwitchAt[0].y + 10});
    CHECK(settings().tactical_combat != battles);
    p.click(kAcceptOptions);

    // The rules: two are open, a preset leaves the others alone.
    REQUIRE(p.top() == "rules");
    const auto rules = [&] { return p.screen<ui::RulesScreen>().state(); };
    const auto on = [&](std::string_view id) { return std::ranges::count(rules().enabled, id) != 0; };
    const std::vector<std::string> before = rules().enabled;
    REQUIRE(rules().cursor.has_value());  // the first open one is shown at once
    p.press(ui::Key::space);
    CHECK(rules().enabled.size() == before.size() + 1);
    p.press(ui::Key::home);
    p.press(ui::Key::tab);
    p.press(ui::Key::down);
    p.press(ui::Key::space);  // a repair the campaign has set
    CHECK(rules().enabled.size() == before.size() + 1);
    CHECK(rules().note == "Set by the campaign");
    // The steps of one setting of the galaxy are open together.
    CHECK((on("opt.galaxy.more_space_monsters") || on("opt.galaxy.no_space_monsters")));
    p.press(ui::Key::enter);

    // The race: 2, 4, 9 and an own one.
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(5);
    CHECK(p.top() == "race-select");
    CHECK_FALSE(p.screen<ui::RaceSelectScreen>().state().lit);
    p.click_race(9);
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "race-select");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "new-game-options");
    CHECK(settings().players == 3);
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    CHECK(rules().enabled.size() == before.size() + 1);  // what was chosen is still there
    p.press(ui::Key::enter);
    p.stack.tick();
    p.click_race(9);
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "banner-select");
    p.click({ui::kBannerAt[4].x + 20, ui::kBannerAt[4].y + 20});

    REQUIRE(p.top() == "galaxy-map");
    REQUIRE(p.session.campaign);
    const app::CampaignGame& game = *p.session.campaign;
    CHECK(game.run.station == "market");
    CHECK(game.package->campaign.race == 9);
    CHECK(game.station().map.empires.size() == 3);
    CHECK(p.session.save->player_count == 3);
    CHECK(p.session.save->players[1].raw[0x25] == 4);  // the rival is race 4 now
    CHECK(p.session.save->players[0].raw[0x26] == 4);
    CHECK_FALSE(p.session.campaign_start);
    CHECK(game.run.choices.at(StartOption::banner) == 4);
    CHECK(game.run.choices.rules_on.size() == 1);

    // Saved and loaded: the same run, the same answers.
    const fs::path root = test::unique_root("campaign-start");
    fs::create_directories(root);
    const fs::path file = root / "SAVE1.GAM";
    REQUIRE(app::write_game_save(p.session, *p.session.save, file).empty());
    app::Options load = p.options;
    load.load = content::to_utf8(file);
    app::Session again;
    again.program_mode = again.game_mode = save::SidecarMode::modern;
    again.rules = p.session.rules;
    again.language_chosen = true;
    const auto map = app::open_galaxy_map(load, again);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(again.campaign);
    CHECK(again.campaign->run == game.run);
    CHECK(again.campaign->package->campaign.race == 9);
    CHECK(again.campaign->mission.goals.size() == game.mission.goals.size());
    for (app::Session* session : {&p.session, &again}) {
        const std::string error = app::end_turn(*session);
        INFO(error);
        CHECK(error.empty());
    }
    CHECK(again.campaign->state == p.session.campaign->state);
}

// The two windows of a campaign with the peoples on buttons get the German names as those of a new game do (#1439).
TEST_CASE("campaign start: German data has German names on the buttons of both race windows (needs MOO2_LBX_DIR)",
          "[app][campaign][race_words][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    const bool german = p.session.assets->language() == static_cast<unsigned>(formats::Language::german);
    CAPTURE(german);
    const auto art = ui::load_race_select_art(*p.session.assets, app::new_game_race_rules(p.session));
    REQUIRE(art);
    // How many pixels of the first people's button are not the painted ones.
    const auto other = [&] {
        ui::Surface shown;
        p.stack.draw(shown);
        ui::Surface painted;
        ui::draw_race_select(painted, **art, p.screen<ui::RaceSelectScreen>().state());
        const render::Point at = ui::race_button_origin(4);
        int n = 0;
        for (std::int32_t y = at.y; y < at.y + 45; ++y) {
            for (std::int32_t x = at.x; x < at.x + 123; ++x) {
                n += shown.pixels().at({x, y}) != painted.pixels().at({x, y}) ? 1 : 0;
            }
        }
        return n;
    };
    p.start("three-ways", campaign::Level::easy);
    p.click(kAcceptOptions);
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    CHECK((other() > 0) == german);
    p.click_race(13);
    REQUIRE(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.stack.tick();
    CHECK((other() > 0) == german);
}

TEST_CASE("campaign start: an own race within the limits of the sample (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("three-ways", campaign::Level::easy);
    p.click(kAcceptOptions);
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(13);
    REQUIRE(p.top() == "race-select");
    CHECK(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.click_race(2);  // not one of its pictures
    CHECK(p.top() == "race-select");
    p.click_race(6);
    REQUIRE(p.top() == "custom-race");
    const auto race = [&] { return p.screen<ui::CustomRaceScreen>().state().race; };
    CHECK(race().limits.picks == 6);
    ui::InputEvent clear;
    clear.type = ui::InputEvent::Type::key_down;
    clear.key = ui::Key::character;
    clear.character = 'c';
    p.stack.handle(clear);
    CHECK(race().picks_left(app::new_game_race_rules(p.session)) == 6);
    // Pick 17 is the ability 8 of the sheet, and the third step of the industry is pick 3.
    for (const ui::CustomOption& o : ui::custom_options()) {
        const bool closed = (o.kind == ui::CustomOptionKind::ability && o.index == 8) ||
                            (o.kind == ui::CustomOptionKind::stat && o.group == 2 && o.index == 2);
        if (closed) {
            p.click({o.box.x + 5, o.box.y + 5});
            CHECK_FALSE(p.screen<ui::CustomRaceScreen>().state().warning.empty());
            p.press(ui::Key::escape);
            REQUIRE(p.top() == "custom-race");
        }
    }
    CHECK(race().picks_left(app::new_game_race_rules(p.session)) == 6);
    // Escape keeps the sheet for the same picture (#1784).
    const int left = race().picks_left(app::new_game_race_rules(p.session));
    const auto picks = race().to_picks();
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "race-select");
    p.click_race(6);
    REQUIRE(p.top() == "custom-race");
    CHECK(race().to_picks() == picks);
    CHECK(race().picks_left(app::new_game_race_rules(p.session)) == left);
    p.press(ui::Key::escape);  // back to the pictures, then to the races
    REQUIRE(p.top() == "race-select");
    CHECK(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.press(ui::Key::escape);
    CHECK_FALSE(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.click_race(13);
    p.click_race(6);
    p.stack.handle(clear);
    p.click({ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8});
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "banner-select");
    p.click({ui::kBannerAt[1].x + 20, ui::kBannerAt[1].y + 20});
    REQUIRE(p.session.campaign);
    const campaign::Campaign& c = p.session.campaign->package->campaign;
    CHECK(p.session.campaign->run.station == "market");
    CHECK(c.race == 6);
    REQUIRE(c.own_picks.has_value());
    const auto& player = p.session.save->players.front();
    constexpr std::size_t kPicks = 0x89F;
    for (std::size_t k = 0; k < c.own_picks->size(); ++k) {
        CHECK(static_cast<std::int8_t>(player.raw[kPicks + k]) == (*c.own_picks)[k]);
    }
    CHECK_FALSE(player.race.empty());
}

TEST_CASE("campaign start: the name of an own race goes with it when another one is taken (#2375, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool own : {true, false}) {
        CAPTURE(own);
        Program p{dir};
        p.session.save_dir = test::unique_root("campaign-start-race-name") / "saves";
        p.start("three-ways", campaign::Level::easy);
        p.click(kAcceptOptions);
        p.press(ui::Key::enter);
        REQUIRE(p.top() == "race-select");
        p.stack.tick();
        p.click_race(13);
        p.click_race(6);
        REQUIRE(p.top() == "custom-race");
        p.press(ui::Key::character, 'c');
        p.click({ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8});
        REQUIRE(p.top() == "ruler-name");
        if (!own) {  // back over the sheet and the pictures
            for (int n = 0; n < 3; ++n) {
                p.press(ui::Key::escape);
            }
            REQUIRE(p.top() == "race-select");
            REQUIRE_FALSE(p.screen<ui::RaceSelectScreen>().state().picture_mode);
            p.stack.tick();
            p.click_race(4);
            REQUIRE(p.top() == "ruler-name");
        }
        p.press(ui::Key::enter);
        REQUIRE(p.top() == "banner-select");
        p.click({ui::kBannerAt[1].x + 20, ui::kBannerAt[1].y + 20});
        REQUIRE(p.session.campaign);
        REQUIRE(p.session.campaign_way);  // what the story before a map would be told with
        CHECK(p.session.campaign_way->file.race_name.empty() == !own);
    }
}

// With one picture only no window asks for it, so nothing but the other race forgets the name.
TEST_CASE("campaign start: an own race with one picture forgets its name with its picks (#2638, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("three-ways", campaign::Level::easy, {{R"("pictures": [1, 4, 6])", R"("pictures": [4])"}});
    p.click(kAcceptOptions);
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    const auto name = [&] { return p.screen<ui::CustomRaceScreen>().state().name; };
    p.click_race(13);
    REQUIRE(p.top() == "custom-race");
    const std::string proposed = name();
    p.press(ui::Key::character, 'c');  // no pick is left over
    p.click({320, 22});
    p.press(ui::Key::character, 'q');
    p.press(ui::Key::enter);
    const std::string typed = name();
    REQUIRE(typed != proposed);
    p.click({ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8});
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "custom-race");
    CHECK(name() == typed);  // the same race keeps it (#1784)
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(2);
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(13);
    REQUIRE(p.top() == "custom-race");
    CHECK(name() == proposed);
}

TEST_CASE("campaign start: what the command line answers, and what it must not (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Every race of the sample begins on its way, and the same answers give the same galaxy.
    for (const auto& [race, station] :
         {std::pair{"2", "shelter"}, {"4", "market"}, {"9", "market"}, {"own", "market"}}) {
        std::string prints[2];
        for (std::string& print : prints) {
            Program p{dir};
            p.start("three-ways", campaign::Level::easy, {}, std::string{"players=5,race="} + race);
            REQUIRE(p.session.campaign);
            CHECK(p.session.campaign->run.station == station);
            print = std::to_string(p.session.save->stars.size());
            for (const auto& star : p.session.save->stars) {
                print += star.name + std::to_string(star.x) + "," + std::to_string(star.y) + ";";
            }
        }
        CHECK(prints[0] == prints[1]);
    }
    Program p{dir};
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/three-ways");
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(std::move(*files));
    REQUIRE(package.has_value());
    const auto refused = app::start_campaign(p.options, p.session, *package, campaign::Level::easy, "race=7");
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().find("race cannot be 7") != std::string::npos);
    const auto hard = app::start_campaign(p.options, p.session, *package, campaign::Level::hard);
    REQUIRE_FALSE(hard.has_value());
    CHECK(hard.error().find("does not have this difficulty") != std::string::npos);
    // Classic has no campaigns, whatever they ask.
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::start_campaign(p.options, p.session, *package, campaign::Level::easy).has_value());
}

TEST_CASE("campaign start: a campaign with nothing open starts as before (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("one-map");
    REQUIRE(p.top() == "galaxy-map");  // no window at all
    CHECK(p.session.campaign->run.choices == campaign::Choices{});
    // With "screens" every window is there; what is set says so, the name and the banner are the player's.
    p.start("one-map", campaign::Level::normal, {{"\"banner\": 2", "\"banner\": 2, \"screens\": \"new_game\""}});
    REQUIRE(p.top() == "new-game-options");
    p.click_option(sim::OptionKind::galaxy_size);
    CHECK(p.top() == "help-box");
    p.press(ui::Key::escape);
    p.click(kCancelOptions);
    CHECK(p.top() == "main-menu");
    p.start("one-map", campaign::Level::normal, {{"\"banner\": 2", "\"banner\": 2, \"screens\": \"new_game\""}});
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(4);
    CHECK(p.top() == "race-select");
    p.click_race(3);
    REQUIRE(p.top() == "ruler-name");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "banner-select");
    p.click({ui::kBannerAt[6].x + 20, ui::kBannerAt[6].y + 20});
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.save->players.front().raw[0x26] == 6);
}

namespace {
using Changes = std::vector<std::pair<std::string, std::string>>;

// The sample "one-map" with everything open that a map without a seed may leave open.
const Changes& all_open() {
    static const Changes changes{
        {R"("player": { "race": 3, "banner": 2 })", R"("player": { "race": "ask", "banner": "ask", "ruler": "ask" })"},
        {R"("difficulty": { "game_levels": { "easy": 0, "normal": 1, "hard": 3 } })",
         R"("difficulty": { "game_levels": "ask" })"},
        {R"("rules": { "preset": "recommended" })",
         R"("rules": { "preset": "recommended", "open": "ask" },
            "choices": { "size": "ask", "age": "ask", "tech_level": "ask", "players": "ask", "tactical_combat": "ask",
                         "random_events": "ask", "invaders": "ask" })"},
        {R"("seed": 1207, "size": 0, "age": 1, "tech_level": 1)",
         R"("seed": "random", "size": "as_chosen", "age": "as_chosen", "tech_level": "as_chosen")"},
        {R"("tactical_combat": true, "random_events": false, "invaders": false)",
         R"("tactical_combat": "as_chosen", "random_events": "as_chosen", "invaders": "as_chosen")"},
        {R"("briefing": {)", R"("others": "as_chosen", "briefing": {)"}};
    return changes;
}
// The same sample with its own stars and six empires; the rules are open.
Changes fixed_stars() {
    return {{R"("rules": { "preset": "recommended" })", R"("rules": { "preset": "recommended", "open": "ask" })"},
            {R"("briefing": {)", R"("others": 6, "briefing": {)"}};
}

// Saves the game of the program and loads it as another one would; empty = it is the same campaign, else what is wrong.
std::string saved_and_loaded(Program& p, const fs::path& root) {
    const fs::path file = root / "SAVE1.GAM";
    if (std::string error = app::write_game_save(p.session, *p.session.save, file); !error.empty()) {
        return "not saved: " + error;
    }
    app::Options load = p.options;
    load.load = content::to_utf8(file);
    app::Session again;
    again.program_mode = again.game_mode = save::SidecarMode::modern;
    again.rules = p.session.rules;
    again.language_chosen = true;
    const auto map = app::open_galaxy_map(load, again);
    if (!map) {
        return map.error();
    }
    return again.campaign && again.campaign->run == p.session.campaign->run ? std::string{} : "another run";
}
fs::path new_folder(const std::string& name) {
    const fs::path root = test::unique_root(name);
    fs::create_directories(root);
    return root;
}
// Marks a rule in the window with the arrows and switches it. A step of a setting of the galaxy: its row is switched on
// until it shows that step (#1693).
void switch_rule(Program& p, std::string_view id) {
    const auto rules = [&]() -> const ui::RulesScreen& { return p.screen<ui::RulesScreen>(); };
    for (int page = 0; page < 2; ++page) {
        const auto rows = rules().page_rows();
        const sim::GalaxySetting* const setting = sim::galaxy_setting_of(id);
        const auto at = std::ranges::find_if(rows, [&](const sim::RuleOptionDef* d) {
            return d->id == id || (setting != nullptr && sim::galaxy_setting_of(d->id) == setting);
        });
        if (at != rows.end()) {
            const auto wanted = static_cast<std::size_t>(at - rows.begin());
            for (std::size_t n = 0; n < 2 * rows.size() && rules().state().cursor != wanted; ++n) {
                const auto now = rules().state().cursor;
                p.press(now && *now > wanted ? ui::Key::up : ui::Key::down);
            }
            REQUIRE(rules().state().cursor == wanted);
            p.press(ui::Key::space);
            for (std::size_t n = 0;
                 setting != nullptr && n < setting->count && std::ranges::count(rules().state().enabled, id) == 0;
                 ++n) {
                p.press(ui::Key::space);
            }
            return;
        }
        p.press(ui::Key::tab);
    }
    FAIL("no line of the window has the rule " << id);
}
}  // namespace

TEST_CASE("campaign start: every kind of answer begins, is saved and loaded (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = new_folder("campaign-start-kinds");
    const std::vector<std::string> good{
        "race=0",
        "race=12,banner=7",
        "race=own,picture=4,picks=2/0/0/0/2/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0",
        "game_level=0",
        "game_level=4",
        "size=3,players=13,banner=12",
        "size=0,players=lot",
        "size=0,age=2,tech_level=2",
        "age=0,tech_level=0",
        "tactical_combat=false,random_events=false,invaders=false",
        "rule=+opt.galaxy.wide,players=5",
        "rule=+opt.galaxy.shape_32_9,players=5",
        "rule=+opt.galaxy.triple_stars,size=0,players=13",
        "rule=+opt.galaxy.more_planets,rule=-fix.ui.queue_moves"};
    for (const std::string& answers : good) {
        INFO(answers);
        Program p{dir};
        const std::string error = p.start_with("one-map", all_open(), answers);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(p.top() == "galaxy-map");
        const std::string loaded = saved_and_loaded(p, root);
        INFO(loaded);
        CHECK(loaded.empty());
    }
    // What a save would refuse does not begin.
    const Changes bad{{"rule=+opt.galaxy.fit_window", "no rule option"},
                      {"rule=+opt.no.such", "no rule option"},
                      {"players=13,size=0", "do not fit"},
                      {"picks=2/0", "is no choice"},
                      {"rule=+opt.galaxy.more_planets,rule=+opt.galaxy.fewer_planets", "exclude each other"}};
    for (const auto& [answers, why] : bad) {
        INFO(answers);
        Program p{dir};
        const std::string error = p.start_with("one-map", all_open(), answers);
        INFO(error);
        CHECK(error.find(why) != std::string::npos);
        CHECK_FALSE(p.session.campaign);
    }
}

TEST_CASE("campaign start: the shape of the galaxy with and without stars of the author (needs MOO2_LBX_DIR)",
          "[app][campaign][data][rules]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = new_folder("campaign-start-shape");
    // Six empires on the author's stars: the shape does not react, and the save is taken again.
    {
        Program p{dir};
        REQUIRE(p.start_with("one-map", fixed_stars()).empty());
        REQUIRE(p.top() == "rules");
        const std::vector<std::string> before = p.screen<ui::RulesScreen>().state().enabled;
        switch_rule(p, "opt.galaxy.shape_16_9");
        CHECK(p.screen<ui::RulesScreen>().state().enabled == before);
        CHECK(p.screen<ui::RulesScreen>().state().note == "Set by the campaign");
        p.press(ui::Key::enter);
        REQUIRE(p.top() == "galaxy-map");
        CHECK(p.session.campaign->run.choices.rules_on.empty());
        CHECK(saved_and_loaded(p, root).empty());
    }
    // Free stars: the run has the chosen shape.
    Program p{dir};
    REQUIRE(p.start_with("one-map", all_open()).empty());
    REQUIRE(p.top() == "new-game-options");
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    switch_rule(p, "opt.galaxy.shape_16_9");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(3);
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "banner-select");
    p.click({ui::kBannerAt[1].x + 20, ui::kBannerAt[1].y + 20});
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.campaign->run.choices.rules_on == std::vector<std::string>{"opt.galaxy.shape_16_9"});
    CHECK(saved_and_loaded(p, root).empty());
}

TEST_CASE("campaign start: ACCEPT in the window of the rules always leads on (needs MOO2_LBX_DIR)",
          "[app][campaign][data][rules]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Two rules that exclude each other are only a warning where nothing is open: the window must not hold anybody.
    Program p{dir};
    const Changes two{
        {R"("preset": "recommended")",
         R"("preset": "recommended", "options": ["opt.galaxy.fewer_planets", "opt.galaxy.more_planets"])"},
        {R"("banner": 2)", R"("banner": 2, "screens": "new_game")"}};
    REQUIRE(p.start_with("one-map", two).empty());
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    p.press(ui::Key::enter);
    CHECK(p.top() == "race-select");
}

TEST_CASE(
    "campaign start: a preset of the player's own is kept only when the rules are taken (#1687, needs MOO2_LBX_DIR)",
    "[app][campaign][data][rules]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    int written = 0;
    p.session.remember_own_rules = [&written](const OwnRuleSets&) { ++written; };
    Changes more = all_open();
    more.emplace_back(R"("open": "ask" })", R"("options": ["opt.galaxy.half_more_stars"], "open": "ask" })");
    REQUIRE(p.start_with("one-map", more).empty());
    REQUIRE(p.top() == "new-game-options");
    // Thirteen empires in a small galaxy: only with more stars.
    const auto settings = [&] { return p.screen<ui::NewGameOptionsScreen>().state().settings; };
    for (int n = 0; n < 9 && settings().galaxy_size != 0; ++n) {
        p.click_option(sim::OptionKind::galaxy_size);
    }
    for (int n = 0; n < 20 && settings().players != 13; ++n) {
        p.click_option(sim::OptionKind::players);
    }
    REQUIRE(settings().galaxy_size == 0);
    REQUIRE(settings().players == 13);
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    const auto rest = [&p] {
        for (int n = 0; n < 60; ++n) {
            p.stack.tick();
        }
    };
    rest();
    const render::Rect place = ui::rules_place_rect(0);
    p.click({place.x + place.w / 2, place.y + place.h / 2});
    REQUIRE(p.screen<ui::RulesScreen>().own_place(0));
    p.press(ui::Key::character, 'g');
    REQUIRE(p.top() == "galaxy-settings");
    p.press(ui::Key::character, 'o');
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "help-box");  // not enough room
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "galaxy-settings");
    CHECK(written == 0);
    CHECK(p.session.own_rules == OwnRuleSets{});
    // Taken: with the stars again.
    p.press(ui::Key::character, 'r');
    REQUIRE(p.top() == "rules");
    rest();
    p.click({place.x + place.w / 2, place.y + place.h / 2});
    p.press(ui::Key::enter);
    CHECK(p.top() == "race-select");
    CHECK(written == 1);
    CHECK(p.session.own_rules.places[0]);
    CHECK_FALSE(p.session.own_rules.custom);  // the campaign's rules are no choice of the player's
}

TEST_CASE("campaign start: --campaign-choices answers one start only (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string samples = std::string{OPENMOO2_SOURCE_DIR} + "/docs/design/campaign-format";
    Program p{dir};
    p.options.campaign = samples + "/three-ways";
    p.options.campaign_choices = "race=9";
    p.options.campaign_level = "easy";
    p.options.campaign_dir = samples;
    auto first = app::start_campaign_folder(p.options, p.session);
    INFO((first ? std::string{} : first.error()));
    REQUIRE(first.has_value());
    p.stack.request(std::move(*first));
    REQUIRE(p.top() == "galaxy-map");
    // The tutorial does not ask for a race; its own windows are there and no box about it.
    p.options.campaign_dir = std::string{OPENMOO2_SOURCE_DIR} + "/data/campaigns";
    p.stack.request(app::open_tutorial(p.options, p.session));
    p.options.campaign_dir = samples;
    CHECK(p.session.campaign_start);
    CHECK(p.top() == "new-game-options");
    // The list: the same campaign asks again. The samples stand by name, this one is the last but one.
    const auto found = app::campaigns_in(content::from_utf8(samples));
    const auto place = std::ranges::find_if(found, [](const fs::path& f) { return f.filename() == "three-ways"; });
    REQUIRE(place != found.end());
    auto list = app::open_campaign_list(p.options, p.session);
    REQUIRE(list.has_value());
    p.stack.request(ui::Transition::restart(std::move(*list)));
    for (std::size_t n = 0; n < found.size(); ++n) {
        const auto chosen = p.screen<ui::CampaignListScreen>().chosen();
        if (chosen && *chosen == static_cast<std::size_t>(place - found.begin())) {
            break;
        }
        p.press(ui::Key::down);
    }
    p.press(ui::Key::enter);
    CHECK(p.top() == "new-game-options");
    // A level the campaign does not have is refused with answers, too.
    p.options.campaign_level = "hard";
    const auto hard = app::start_campaign_folder(p.options, p.session);
    REQUIRE_FALSE(hard.has_value());
    CHECK(hard.error().find("does not have this difficulty") != std::string::npos);
}

TEST_CASE("campaign start: an own race gives back no more than the campaign says (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Changes none{{R"("race": 3)", R"("race": "own", "own_race": { "picks": 50, "give_back": 0 })"}};
    // The first race of the game that has a weak side.
    Program p{dir};
    const sim::RaceRules rules = app::new_game_race_rules(p.session);
    int weak = -1;
    REQUIRE(p.start_with("one-map", none).empty());
    for (int race = 0; race < 13 && weak < 0; ++race) {
        REQUIRE(p.top() == "race-select");
        p.stack.tick();
        p.click_race(static_cast<std::size_t>(race));
        REQUIRE(p.top() == "custom-race");
        if (p.screen<ui::CustomRaceScreen>().state().race.penalties(rules) > 0) {
            weak = race;
        } else {
            p.press(ui::Key::escape);
        }
    }
    REQUIRE(weak >= 0);
    const render::Point accept{ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8};
    p.click(accept);
    REQUIRE(p.top() == "custom-race");
    CHECK(p.screen<ui::CustomRaceScreen>().state().warning.find("0 picks at most") != std::string::npos);
    p.press(ui::Key::escape);
    p.press(ui::Key::character, 'c');
    p.click(accept);
    CHECK(p.top() == "galaxy-map");
    // The command line keeps to it, too: the lowest step of a group gives picks back, the highest one costs some.
    const std::string rest = "/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0";
    Program q{dir};
    CHECK(q.start_with("one-map", none, "picks=2/1" + rest).find("give back") != std::string::npos);
    const Changes poor{{R"("race": 3)", R"("race": "own", "own_race": { "picks": 0 })"}};
    CHECK(q.start_with("one-map", poor, "picks=2/3" + rest).find("0 are allowed") != std::string::npos);
    CHECK(q.start_with("one-map", none, "picks=2/0" + rest).empty());
}

TEST_CASE("campaign start: the number of empires follows the room of the galaxy (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Changes many = all_open();
    std::string& choices = many[2].second;
    const auto put = [&](const std::string& from, const std::string& to) {
        REQUIRE(choices.find(from) != std::string::npos);
        choices.replace(choices.find(from), from.size(), to);
    };
    put(R"("size": "ask")", R"("size": [0, 1])");
    put(R"("players": "ask")", R"("players": { "from": 2, "to": 13, "begins_with": 12 })");
    Program p{dir};
    REQUIRE(p.start_with("one-map", many).empty());
    const auto settings = [&] { return p.screen<ui::NewGameOptionsScreen>().state().settings; };
    CHECK(settings().players == 8);  // the page shows what is played
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    switch_rule(p, "opt.galaxy.double_stars");
    p.press(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "new-game-options");
    p.stack.tick();
    CHECK(settings().players == 12);  // there is room now for the number the campaign begins with
    p.click_option(sim::OptionKind::players);
    CHECK(settings().players == 13);
    p.click(kAcceptOptions);
    p.press(ui::Key::enter);
    p.stack.tick();
    p.click_race(3);
    p.press(ui::Key::enter);
    p.click({ui::kBannerAt[1].x + 20, ui::kBannerAt[1].y + 20});
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.save->player_count == 13);
}

TEST_CASE("campaign start: a later map with other stars is told before the first one (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map");
    REQUIRE(files.has_value());
    std::string text = *files->find("campaign.json");
    std::erase(text, '\r');
    // The map a second time behind the first one, with a fingerprint of its own.
    const std::string first_id = "    {\n      \"id\": \"colony\"", home_id = "    {\n      \"id\": \"home\"";
    const std::string link = R"("links": [{ "on": "won", "to": "home" }])";
    const std::size_t begin = text.find(first_id), end = text.find(home_id);
    REQUIRE(begin != std::string::npos);
    REQUIRE(end != std::string::npos);
    const Changes race{{R"("race": 3)", R"("race": [3, 5])"}};
    const auto two_maps = [&](const std::string& print) {
        std::string later = text.substr(begin, end - begin);
        for (const auto& [from, to] :
             Changes{{R"("id": "colony")", R"("id": "later")"},
                     {R"("seed": 1207)", R"("seed": 1207, "fingerprint": ")" + print + "\""}}) {
            REQUIRE(later.find(from) != std::string::npos);
            later.replace(later.find(from), from.size(), to);
        }
        return Changes{
            race.front(), {link, R"("links": [{ "on": "won", "to": "later" }])"}, {home_id, later + home_id}};
    };
    // The one it has with this race.
    std::string print;
    {
        Program p{dir};
        REQUIRE(p.start_with("one-map", race, "race=5").empty());
        const auto state = save::to_turn_state(*p.session.save, "test");
        REQUIRE(state.has_value());
        print = campaign::map_fingerprint(*state, campaign::FingerprintKind::without_homes);
    }
    {
        Program p{dir};
        const std::string error = p.start_with("one-map", two_maps(print), "race=5");
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(p.top() == "galaxy-map");
        CHECK(p.session.campaign->run.station == "colony");
    }
    Program p{dir};
    REQUIRE(p.start_with("one-map", two_maps("3-" + std::string(64, 'a')), "race=5").empty());
    CHECK_FALSE(p.session.campaign);
    CHECK(p.top() != "galaxy-map");  // the box that says so
}

TEST_CASE("campaign start: values by race, and the typed name stays (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("three-ways");
    const auto at = [](sim::OptionKind kind) {
        const render::Point o = ui::kOptionPictureAt[static_cast<std::size_t>(kind)];
        return render::Point{o.x + 20, o.y + 20};
    };
    const auto& page = p.screen<ui::NewGameOptionsScreen>();
    CHECK(page.tooltip(at(sim::OptionKind::tech_level)) == "Depends on your other choices");
    CHECK(page.tooltip(at(sim::OptionKind::galaxy_age)) == "Set by the campaign");
    p.click(kAcceptOptions);
    p.press(ui::Key::enter);
    p.stack.tick();
    p.click_race(9);
    REQUIRE(p.top() == "ruler-name");
    const auto name = [&] { return p.screen<ui::RulerNameScreen>().state().name; };
    const std::string proposed = name();
    p.press(ui::Key::character, 'Q');
    p.press(ui::Key::character, 'x');
    const std::string typed = name();
    REQUIRE(typed != proposed);
    p.press(ui::Key::enter);
    if (p.top() == "ruler-name") {
        p.press(ui::Key::enter);  // the first one ends the typing
    }
    REQUIRE(p.top() == "banner-select");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "ruler-name");
    CHECK(name() == typed);
    // The same race again keeps it, another one has names of its own.
    p.press(ui::Key::escape);
    p.stack.tick();
    p.click_race(9);
    CHECK(name() == typed);
    p.press(ui::Key::escape);
    p.stack.tick();
    p.click_race(4);
    REQUIRE(p.top() == "ruler-name");
    CHECK(name() != typed);

    // Typed and not accepted: Escape back to the races keeps it too (#1784).
    const std::string other = name();
    p.press(ui::Key::character, 'Z');
    const std::string unaccepted = name();
    REQUIRE(unaccepted != other);
    p.press(ui::Key::escape);
    p.stack.tick();
    p.click_race(4);
    REQUIRE(p.top() == "ruler-name");
    CHECK(name() == unaccepted);
}

TEST_CASE("campaign start: a choice that cannot win leads back to the race (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string goal = R"("when": { "is": "owns_systems", "who": "player", "count": 2 })";
    const Changes pick{{R"("race": 3)", R"("race": "own", "own_race": { "picks": 50 })"},
                       {goal, R"("when": { "all": [{ "is": "race_pick", "pick": 17 }, )" + goal.substr(8) + "] }"}};
    Program p{dir};
    REQUIRE(p.start_with("one-map", pick).empty());
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(3);
    REQUIRE(p.top() == "custom-race");
    p.press(ui::Key::character, 'c');
    const render::Point accept{ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8};
    p.click(accept);
    REQUIRE(p.top() == "help-box");
    CHECK(p.screen<ui::HelpBoxScreen>().title() == "No way to win");
    p.press(ui::Key::escape);
    REQUIRE(p.top() == "custom-race");
    for (const ui::CustomOption& o : ui::custom_options()) {
        if (o.kind == ui::CustomOptionKind::ability && o.index == 8) {  // pick 17
            p.click({o.box.x + 5, o.box.y + 5});
        }
    }
    p.click(accept);
    CHECK(p.top() == "galaxy-map");
    // The command line says the same.
    const std::string rest = "/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0";
    Program q{dir};
    CHECK(q.start_with("one-map", pick, "picks=2" + rest).find("cannot be won") != std::string::npos);
}

TEST_CASE("campaign start: an own race that nobody can make is not offered (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string own =
        R"(, "own_race": { "picks": 5, "give_back": 0, "closed": [{ "pick": 0, "options": [0, 1] }] })";
    Program p{dir};
    CHECK(p.start_with("one-map", {{R"("race": 3)", R"("race": "own")" + own}}).find("no race fits") !=
          std::string::npos);
    REQUIRE(p.start_with("one-map", {{R"("race": 3)", R"("race": [3, 5, "own"])" + own}}).empty());
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(13);
    CHECK_FALSE(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.click_race(5);
    CHECK(p.top() == "galaxy-map");
}

TEST_CASE("campaign start: many later maps are counted while they are checked (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map");
    REQUIRE(files.has_value());
    std::string text = *files->find("campaign.json");
    std::erase(text, '\r');
    const std::string home = "    {\n      \"id\": \"home\"";
    const std::string link = R"("links": [{ "on": "won", "to": "home" }])";
    const std::size_t begin = text.find("    {\n      \"id\": \"colony\""), end = text.find(home);
    REQUIRE((begin != std::string::npos && end != std::string::npos));
    // Eleven more maps, each behind the one before; the last one may have a fingerprint.
    const auto many = [&](const std::string& last) {
        std::string later;
        for (int n = 1; n <= 11; ++n) {
            std::string one = text.substr(begin, end - begin);
            const std::string next = n == 11 ? "home" : "map" + std::to_string(n + 1);
            const std::string print = n == 11 ? last : "";
            for (const auto& [from, to] : Changes{{R"("id": "colony")", "\"id\": \"map" + std::to_string(n) + "\""},
                                                  {R"("seed": 1207)", "\"seed\": " + std::to_string(1207 + n) + print},
                                                  {link, R"("links": [{ "on": "won", "to": ")" + next + "\" }]"}}) {
                REQUIRE(one.find(from) != std::string::npos);
                one.replace(one.find(from), from.size(), to);
            }
            later += one;
        }
        return Changes{{link, R"("links": [{ "on": "won", "to": "map1" }])"}, {home, later + home}};
    };
    const auto wait = [](Program& p) {
        for (int n = 0; n < 100 && p.top() == "campaign-maps"; ++n) {
            p.stack.tick();
        }
    };
    Program p{dir};
    REQUIRE(p.start_with("one-map", many("")).empty());
    CHECK(p.top() == "campaign-maps");
    wait(p);
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.campaign->run.station == "colony");
    // Escape and its button leave it, and a wrong map is told.
    REQUIRE(p.start_with("one-map", many("")).empty());
    p.press(ui::Key::escape);
    CHECK(p.top() == "main-menu");
    REQUIRE(p.start_with("one-map", many("")).empty());
    p.click({320, 230});  // beside the button
    CHECK(p.top() == "campaign-maps");
    p.click({320, 270});
    CHECK(p.top() == "main-menu");
    REQUIRE(p.start_with("one-map", many(", \"fingerprint\": \"2-" + std::string(64, 'a') + "\"")).empty());
    wait(p);
    CHECK(p.top() == "titled-box");
    p.press(ui::Key::escape);
    CHECK(p.top() == "main-menu");
}

TEST_CASE("campaign start: --campaign-choices with a drawn number of empires (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Changes drawn = all_open();
    const std::string ask = R"("players": "ask")";
    REQUIRE(drawn[2].second.find(ask) != std::string::npos);
    drawn[2].second.replace(drawn[2].second.find(ask), ask.size(),
                            R"("players": { "from": 3, "to": 6, "drawn": true })");
    Program p{dir};
    const std::string error = p.start_with("one-map", drawn, "race=5");
    INFO(error);
    REQUIRE(error.empty());
    CHECK(p.top() == "galaxy-map");
    CHECK(saved_and_loaded(p, new_folder("campaign-start-drawn")).empty());
}

// A campaign that draws between three and six empires: neither the page of the options nor the usual log names the
// number, as in every new game (#1263).
TEST_CASE("campaign start: nothing names the number of empires that was drawn (#2636, #2637, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path folder = new_folder("campaign-start-secret");
    fs::create_directories(folder);
    Changes drawn = all_open();
    const std::string ask = R"("players": "ask")";
    REQUIRE(drawn[2].second.find(ask) != std::string::npos);
    drawn[2].second.replace(drawn[2].second.find(ask), ask.size(),
                            R"("players": { "from": 3, "to": 6, "drawn": true })");
    std::size_t least = 99, most = 0;
    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
        CAPTURE(seed);
        {
            Program p{dir};
            p.options.seed = seed;
            const std::string error = p.start_with("one-map", drawn);
            INFO(error);
            REQUIRE(error.empty());
            const auto& state = p.screen<ui::NewGameOptionsScreen>().state();
            CHECK(state.settings.random_players);
            CHECK(state.settings.players == 6);
            const auto art = ui::load_new_game_options_art(*p.session.assets);
            REQUIRE(art.has_value());
            const std::string plate = (*art)->texts.value_text(state.settings, sim::OptionKind::players, state.by_lot);
            INFO(plate);
            CHECK(plate.starts_with("3-6 "));
        }
        test::log_to(folder / "x.log");
        Program p{dir};
        p.options.seed = seed;
        const std::string error = p.start_with("one-map", drawn, "race=5");
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(p.top() == "galaxy-map");
        const auto players = static_cast<std::size_t>(p.session.save->player_count);
        least = std::min(least, players);
        most = std::max(most, players);
        int secret = 0;
        std::vector<std::string> told;
        for (const std::string& line : test::end_log(folder / "x.log")) {
            const auto has = [&line](const std::string& words) { return line.find(words) != std::string::npos; };
            if (has("DEBUG") || has("TRACE")) {
                continue;
            }
            secret += has("a secret number of players") ? 1 : 0;
            if (has(std::format("{} players", players)) || has(std::format("{} empires", players)) ||
                has(std::format("players {}", players))) {
                told.push_back(line);
            }
        }
        CAPTURE(told);
        CHECK(told.empty());
        CHECK(secret == 2);
    }
    CHECK(least < most);  // they are drawn
    fs::remove_all(folder);
}

// The same page with a guide that locks it and nothing to choose: its plate has the campaign's numbers, too.
TEST_CASE("campaign start: a guided page shows the limits of a drawn number (#2636, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Changes guided{
        {R"("banner": 2)", R"("banner": 2, "screens": "new_game")"},
        {R"("rules": { "preset": "recommended" })",
         R"("rules": { "preset": "recommended" }, "choices": { "players": { "from": 3, "to": 10, "drawn": true } })"},
        {R"("seed": 1207)", R"("seed": "random")"},
        {R"("briefing": {)", R"("others": "as_chosen", "guide": { "steps": [
            { "id": "look", "pages": [{ "text": "colony.reminder" }], "way": [{ "on": "new-game-options" }] }] },
            "briefing": {)"}};
    Program p{dir};
    const std::string error = p.start_with("one-map", guided);
    INFO(error);
    REQUIRE(error.empty());
    const auto& page = p.screen<ui::NewGameOptionsScreen>();
    CHECK(page.state().settings.random_players);
    CHECK(page.tooltip({ui::kOptionPictureAt[3].x + 20, ui::kOptionPictureAt[3].y + 20}).empty());  // guided: no limits
    CHECK(page.state().by_lot == std::pair<int, int>{3, 8});  // the smallest galaxy holds eight
}

// The sample "one-map" with a choice before two first maps, a huge one and a small one. `rules` and `players`: what
// the campaign says about them.
Changes two_first_maps(const std::string& rules, const std::string& players) {
    return {{R"("banner": 2)", R"("banner": 2, "screens": "new_game")"},
            {R"("rules": { "preset": "recommended" })",
             R"("rules": { "preset": "recommended")" + rules + R"( }, "choices": { "players": { )" + players + " } }"},
            {R"("seed": 1207, "size": 0)", R"("seed": "random", "size": 3)"},
            {R"("briefing": {)", R"("others": "as_chosen", "briefing": {)"},
            {R"("start": "colony")", R"("start": "way")"},
            {R"("nodes": [)", R"("nodes": [
            { "id": "way", "kind": "choice", "title": "colony.title", "text": "colony.reminder",
              "options": [{ "id": "large", "text": "colony.title", "to": "colony" },
                          { "id": "little", "text": "home.title", "to": "small" }] },
            { "id": "small", "kind": "map", "title": "colony.title",
              "galaxy": { "source": "generated", "seed": "random", "size": 0, "age": 1, "tech_level": 1 },
              "game": { "tactical_combat": true, "random_events": false, "invaders": false },
              "empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
              "others": "as_chosen", "briefing": { "pages": [{ "text": "colony.briefing.1" }] },
              "goals": [{ "id": "systems", "need": "required", "points": 100,
                          "when": { "is": "owns_systems", "who": "player", "count": 2 } }],
              "links": [{ "on": "won", "to": "home" }] },)"}};
}

// A choice stands before two first maps, a huge one and a small one: only as many empires are drawn as fit into both.
TEST_CASE("campaign start: the limits of a drawn number hold for every first map (#2636, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    const std::string error = p.start_with("one-map", two_first_maps("", R"("from": 3, "to": 13, "drawn": true)"));
    INFO(error);
    REQUIRE(error.empty());
    const auto& page = p.screen<ui::NewGameOptionsScreen>();
    CHECK(page.state().settings.galaxy_size == 3);
    CHECK(page.state().by_lot == std::pair<int, int>{3, 8});
}

// Rules that leave too little room on the small one, too: the player is told and keeps the choice, no number is made
// smaller without a word.
TEST_CASE(
    "campaign start: rules are refused that leave too little room on another first map (#2686, needs MOO2_LBX_DIR)",
    "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool german : {false, true}) {
        CAPTURE(german);
        Program p{dir};
        p.session.language = german ? Language::german : Language::english;
        const std::string error =
            p.start_with("one-map", two_first_maps(R"(, "open": ["opt.galaxy.half_stars"])", R"("from": 2, "to": 13)"));
        INFO(error);
        REQUIRE(error.empty());
        const auto settings = [&] { return p.screen<ui::NewGameOptionsScreen>().state().settings; };
        const auto take = [&](int players) {
            for (int n = 0; n < 20 && (settings().random_players || settings().players != players); ++n) {
                p.click_option(sim::OptionKind::players);
            }
            REQUIRE(settings().players == players);
            p.click(kAcceptOptions);
            REQUIRE(p.top() == "rules");
        };
        take(8);
        switch_rule(p, "opt.galaxy.half_stars");  // fewer stars are open only where a campaign names them
        REQUIRE(std::ranges::count(p.screen<ui::RulesScreen>().state().enabled, "opt.galaxy.half_stars") == 1);
        p.press(ui::Key::enter);
        REQUIRE(p.top() == "help-box");
        const std::string told = p.screen<ui::HelpBoxScreen>().text();
        INFO(told);
        CHECK(told.find(german ? "nur 3 Reiche, es sollen aber 8 sein" : "only 3 empires, but there are to be 8") !=
              std::string::npos);
        CHECK(told.find(german ? "verschiedenen Galaxien" : "different galaxies") != std::string::npos);
        p.press(ui::Key::escape);
        REQUIRE(p.top() == "rules");
        p.press(ui::Key::escape);
        REQUIRE(p.top() == "new-game-options");
        CHECK(settings().players == 8);  // the choice is as it was
        take(3);                         // as many as both hold: the same rules go through
        switch_rule(p, "opt.galaxy.half_stars");
        p.press(ui::Key::enter);
        CHECK(p.top() == "race-select");
    }
}

// A rule table with fewer races than empires: the refusal names the table, not the number that was drawn (#2637).
TEST_CASE("campaign start: a refused start does not name the drawn number either (#2637, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path folder = new_folder("campaign-start-refused");
    fs::create_directories(folder);
    Changes drawn = all_open();
    const std::string ask = R"("players": "ask")";
    drawn[2].second.replace(drawn[2].second.find(ask), ask.size(),
                            R"("players": { "from": 3, "to": 6, "drawn": true })");
    test::log_to(folder / "x.log");
    std::string error;
    {
        Program p{dir};
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        rules->new_game.races = 2;
        p.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        error = p.start_with("one-map", drawn, "race=1");
        CHECK_FALSE(p.session.save);
    }
    int named = 0;
    std::vector<std::string> told;
    std::vector<std::string> lines = test::end_log(folder / "x.log");
    lines.push_back(error);
    for (const std::string& line : lines) {
        if (line.find("DEBUG") != std::string::npos || line.find("TRACE") != std::string::npos) {
            continue;
        }
        named += line.find("newgame.races") != std::string::npos ? 1 : 0;
        for (int n = 3; n <= 6; ++n) {
            if (line.find(std::format("{} players", n)) != std::string::npos) {
                told.push_back(line);
            }
        }
    }
    CAPTURE(told);
    CHECK(told.empty());
    CHECK(named > 0);
    fs::remove_all(folder);
}

TEST_CASE("campaign start: --empires leaves the map of a campaign alone (#2669, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.options.empires = 9;
    const std::string error = p.start_with("one-map", {});
    INFO(error);
    REQUIRE(error.empty());
    REQUIRE(p.session.save);
    CHECK(p.session.save->player_count == 2);
}
