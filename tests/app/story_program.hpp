// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A program with the player's data and a save folder of its own that plays a sample campaign (#2017, #2103): boxes are
// read with Enter, a map ends as the test says it. Letting it go without closing it is a crash: nothing is written.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "settings_trip.hpp"

namespace openmoo2::test {

// In a file of a sample the first `before` becomes `after`.
struct Replaced {
    std::string file, before, after;
};
inline std::shared_ptr<const campaign::Package> sample_campaign(const std::string& folder = "three-endings",
                                                                const std::vector<Replaced>& changes = {}) {
    auto files =
        campaign::read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / folder);
    REQUIRE(files.has_value());
    for (const Replaced& change : changes) {
        const auto file = std::ranges::find_if(files->files, [&](const auto& f) { return f.first == change.file; });
        REQUIRE(file != files->files.end());
        const std::size_t at = file->second.find(change.before);
        INFO(change.file << ": " << change.before);
        REQUIRE(at != std::string::npos);
        file->second.replace(at, change.before.size(), change.after);
    }
    auto package = campaign::open_package(std::move(*files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// A file as if it had been written so much earlier: two writes of a test may have one time.
inline void make_older(const std::filesystem::path& file, std::chrono::minutes by) {
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) - by);
}

struct StoryProgram {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    std::string read_all{};  // every word that was shown, a line for each box

    StoryProgram(const std::string& data, const std::filesystem::path& saves, Language language = Language::english,
                 DataLanguage texts = DataLanguage::automatic) {
        session.data_language = texts;
        options.headless = true;
        options.data_dir = data;
        options.seed = 1207;
        options.campaign_dir = (saves.parent_path() / "campaigns").string();
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language = language;
        session.language_chosen = true;
        session.save_dir = saves;
        // The answers of the player stand in a settings file, here beside the saves: the next program knows them.
        const std::filesystem::path settings = saves / "openmoo2.ini";
        session.options.declined_states = read_answers(settings);
        session.remember_options = [settings](const GameOptions& values) {
            write_answers(settings, values.declined_states);
        };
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
    void start(const std::shared_ptr<const campaign::Package>& package,
               campaign::Level level = campaign::Level::normal) {
        auto started = app::start_campaign(options, session, package, level);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        stack.request(std::move(*started));
    }
    // CONTINUE of the main menu.
    void go_on() {
        REQUIRE(top() == "main-menu");
        REQUIRE(app::main_menu_saves(session).can_continue);
        stack.request(app::continue_game(options, session));
        for (int n = 0; n < 5 && top() == "galaxy-map"; ++n) {
            stack.tick();  // a window that opens over the loaded map
        }
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void press(ui::Key k, char character = 0) {
        for (int n = 0; n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = character;
        stack.handle(e);
    }
    // Reads until the choice, a question, the map or the main menu is the player's, `most` boxes at most.
    void read(int most = 100) {
        int still = 0;
        for (int guard = 0, boxes = 0; guard < 400 && still < 5 && boxes < most; ++guard) {
            const std::string name = top();
            const auto* const page = dynamic_cast<const ui::CampaignPage*>(stack.top());
            const bool asks = page != nullptr && name == "campaign-result" && page->buttons().count() > 1;
            if (name == "main-menu" || name == "choice-box" || name == "confirm-box" || asks) {
                return;
            }
            if (name == "galaxy-map") {
                ++still;
                stack.tick();
                continue;
            }
            still = 0;
            ++boxes;
            read_all += box() + "\n";
            press(ui::Key::enter);
        }
    }
    // The words of the box on top; empty when it is another window.
    [[nodiscard]] std::string box() {
        if (const auto* page = dynamic_cast<const ui::CampaignPage*>(stack.top())) {  // "Victory: Map ..."
            std::string words = page->words();
            return words.replace(words.find('\n'), 1, ": ");
        }
        const auto* titled = dynamic_cast<const ui::TitledBoxScreen*>(stack.top());
        return titled == nullptr ? std::string{} : titled->title() + ": " + titled->text();
    }
    // A window of the story that only tells something: a box, the page after a map, the card.
    [[nodiscard]] bool tells() { return !box().empty(); }
    void choose(std::size_t option) {
        REQUIRE(top() == "choice-box");
        const ui::Screen* const question = stack.top();
        press(ui::Key::character, static_cast<char>('1' + option));
        for (int n = 0; n < 20 && stack.top() == question; ++n) {
            stack.tick();  // the answer counts with the next picture
        }
    }
    // The running map ends so, and its end is shown as after the last turn.
    void end_map(const std::string& result, bool chest = false) {
        end_map_as([&](sim::MissionState& state) {
            state.result = result;
            state.variables[1] = chest ? 1 : state.variables[1];
        });
    }
    void end_map_as(const std::function<void(sim::MissionState&)>& end) {
        REQUIRE(session.campaign);
        auto game = std::make_shared<app::CampaignGame>(*session.campaign);
        end(game->state);
        session.campaign = game;
        show_end();
    }
    // The map has ended: its end is shown as after the last turn.
    void show_end() {
        auto map = app::build_galaxy_map(session, "test");
        REQUIRE(map.has_value());
        app::arm_campaign_end(session, **map);
        stack.reset(std::move(*map));
        for (int n = 0; n < 10 && top() == "galaxy-map"; ++n) {
            stack.tick();
        }
    }
};

}  // namespace openmoo2::test
