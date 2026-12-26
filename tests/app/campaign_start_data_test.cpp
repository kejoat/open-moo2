// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows before the first map of a campaign (#994) with the player's own data: the sample "three ways" from the
// first window to the map, the way back, an own race, the save, and a campaign with nothing open. Needs MOO2_LBX_DIR,
// the data folder; writes into a folder of its own only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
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
    void start(const std::string& folder, campaign::Level level = campaign::Level::normal,
               const std::pair<std::string, std::string>& change = {}) {
        auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / folder);
        REQUIRE(files.has_value());
        for (auto& [name, text] : files->files) {
            if (name == "campaign.json" && !change.first.empty()) {
                const std::size_t at = text.find(change.first);
                REQUIRE(at != std::string::npos);
                text.replace(at, change.first.size(), change.second);
            }
        }
        auto package = campaign::open_package(std::move(*files));
        INFO((package ? std::string{} : campaign::sentences_of(package.error())));
        REQUIRE(package.has_value());
        auto next = app::start_campaign(options, session, *package, level);
        INFO((next ? std::string{} : next.error()));
        REQUIRE(next.has_value());
        stack.request(std::move(*next));
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void key(ui::Key k) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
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
        p.key(ui::Key::escape);
        REQUIRE(p.top() == "new-game-options");
        CHECK(settings() == before);
    }
    const render::Point events{ui::kOptionSwitchAt[1].x + 10, ui::kOptionSwitchAt[1].y + 10};
    p.click(events);
    CHECK(p.top() == "help-box");
    p.key(ui::Key::escape);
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
    p.key(ui::Key::space);
    CHECK(rules().enabled.size() == before.size() + 1);
    p.key(ui::Key::home);
    p.key(ui::Key::tab);
    p.key(ui::Key::down);
    p.key(ui::Key::space);  // a repair the campaign has set
    CHECK(rules().enabled.size() == before.size() + 1);
    CHECK(rules().note == "Set by the campaign");
    // The steps of one setting of the galaxy are open together.
    CHECK((on("opt.galaxy.more_space_monsters") || on("opt.galaxy.no_space_monsters")));
    p.key(ui::Key::enter);

    // The race: 2, 4, 9 and an own one.
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(5);
    CHECK(p.top() == "race-select");
    CHECK_FALSE(p.screen<ui::RaceSelectScreen>().state().lit);
    p.click_race(9);
    REQUIRE(p.top() == "ruler-name");
    p.key(ui::Key::escape);
    REQUIRE(p.top() == "race-select");
    p.key(ui::Key::escape);
    REQUIRE(p.top() == "new-game-options");
    CHECK(settings().players == 3);
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    CHECK(rules().enabled.size() == before.size() + 1);  // what was chosen is still there
    p.key(ui::Key::enter);
    p.stack.tick();
    p.click_race(9);
    REQUIRE(p.top() == "ruler-name");
    p.key(ui::Key::enter);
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

TEST_CASE("campaign start: an own race within the limits of the sample (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir};
    p.start("three-ways", campaign::Level::easy);
    p.click(kAcceptOptions);
    p.key(ui::Key::enter);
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
    CHECK(race().picks_left(p.session.rules.race()) == 6);
    // Pick 17 is the ability 8 of the sheet, and the third step of the industry is pick 3.
    for (const ui::CustomOption& o : ui::custom_options()) {
        const bool closed = (o.kind == ui::CustomOptionKind::ability && o.index == 8) ||
                            (o.kind == ui::CustomOptionKind::stat && o.group == 2 && o.index == 2);
        if (closed) {
            p.click({o.box.x + 5, o.box.y + 5});
            CHECK_FALSE(p.screen<ui::CustomRaceScreen>().state().warning.empty());
            p.key(ui::Key::escape);
            REQUIRE(p.top() == "custom-race");
        }
    }
    CHECK(race().picks_left(p.session.rules.race()) == 6);
    p.key(ui::Key::escape);  // back to the pictures, then to the races
    REQUIRE(p.top() == "race-select");
    CHECK(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.key(ui::Key::escape);
    CHECK_FALSE(p.screen<ui::RaceSelectScreen>().state().picture_mode);
    p.click_race(13);
    p.click_race(6);
    p.stack.handle(clear);
    p.click({ui::kCustomAcceptAt.x + 10, ui::kCustomAcceptAt.y + 8});
    REQUIRE(p.top() == "ruler-name");
    p.key(ui::Key::enter);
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
            p.options.campaign = "three-ways";
            p.options.campaign_choices = std::string{"players=5,race="} + race;
            p.start("three-ways", campaign::Level::easy);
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
    p.options.campaign_choices = "race=7";
    const auto refused = app::start_campaign(p.options, p.session, *package, campaign::Level::easy);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().find("race cannot be 7") != std::string::npos);
    p.options.campaign_choices.clear();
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
    p.start("one-map", campaign::Level::normal, {"\"banner\": 2", "\"banner\": 2, \"screens\": \"new_game\""});
    REQUIRE(p.top() == "new-game-options");
    p.click_option(sim::OptionKind::galaxy_size);
    CHECK(p.top() == "help-box");
    p.key(ui::Key::escape);
    p.click(kCancelOptions);
    CHECK(p.top() == "main-menu");
    p.start("one-map", campaign::Level::normal, {"\"banner\": 2", "\"banner\": 2, \"screens\": \"new_game\""});
    p.click(kAcceptOptions);
    REQUIRE(p.top() == "rules");
    p.key(ui::Key::enter);
    REQUIRE(p.top() == "race-select");
    p.stack.tick();
    p.click_race(4);
    CHECK(p.top() == "race-select");
    p.click_race(3);
    REQUIRE(p.top() == "ruler-name");
    p.key(ui::Key::enter);
    REQUIRE(p.top() == "banner-select");
    p.click({ui::kBannerAt[6].x + 20, ui::kBannerAt[6].y + 20});
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.save->players.front().raw[0x26] == 6);
}
