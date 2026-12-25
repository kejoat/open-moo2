// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tutorial, or a changed copy of it, played without a window: what the tests of the guide share (#532). Needs the
// player's data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/campaign_guide.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::test::tutorial {

namespace fs = std::filesystem;

inline constexpr int kMostTicks = 60'000;

// The folder of the tutorial.
inline fs::path shipped() {
    return fs::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial";
}

// A copy of it in `root` with parts of its file replaced.
using Change = std::pair<std::string, std::string>;
inline fs::path changed_copy(const fs::path& root, const std::vector<Change>& changes) {
    const fs::path to = root / "campaign";
    fs::copy(shipped(), to, fs::copy_options::recursive);
    std::string text;
    {
        std::ifstream in(to / "campaign.json", std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    for (const auto& [from, with] : changes) {
        const std::size_t at = text.find(from);
        INFO("not in the file: " << from);
        REQUIRE(at != std::string::npos);
        text.replace(at, from.size(), with);
    }
    std::ofstream(to / "campaign.json", std::ios::binary | std::ios::trunc) << text;
    return to;
}

// The program around the tutorial as run() makes it, without a window.
struct Play {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;
    ui::Surface surface;
    ComfortSettings settings;
    std::unique_ptr<app::CampaignGuide> guide;
    int ticks = 0;

    // `campaign`: its folder, empty = the tutorial that comes with the program.
    Play(const std::string& dir, const fs::path& root, int choice, int every, const fs::path& campaign = {}) {
        options.headless = true;
        options.data_dir = dir;
        options.campaign = content::to_utf8(campaign.empty() ? shipped() : campaign);
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.save_dir = root / "saves";
        session.turn_save_dir = session.save_dir;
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
        guide = std::make_unique<app::CampaignGuide>(
            session, stack, settings, [this](const ui::InputEvent& e) { stack.handle(e); }, every, choice);
        auto start = app::start_campaign_folder(options, session);
        INFO((start ? std::string{} : start.error()));
        REQUIRE(start.has_value());
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
        stack.request(std::move(*start));
    }
    void step() {
        stack.tick();
        guide->tick();
        if (++ticks % 4 == 0) {
            surface.set_size(stack.picture_size());  // every screen has the size it asks for
            stack.draw(surface);
            guide->draw(surface);
        }
    }
    [[nodiscard]] bool over() {
        return stack.top()->name() == "main-menu" && !session.campaign && !session.campaign_start;
    }
};

inline ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

}  // namespace openmoo2::test::tutorial
