// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A game on the map with mods of our own, for the tests of their windows with the player's data (#2804, #2846).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/game_menu.hpp"

namespace mod_window_walk {

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

constexpr std::array<render::Size, 3> kCanvases{{{640, 480}, {960, 720}, {1280, 540}}};
constexpr std::string_view kMain =
    "on('turn_start', function(e) act.show(1, 'owed', 180) act.show(1, 'loan', 200) end)";

// `also`: more entries of its mod.json, ", ..." each.
inline test::ModFiles sample(const std::string& id, const std::string& window, const std::string& also = {}) {
    test::ModFiles files = test::mod_files(id, "", window.empty() ? also : R"("shown": ["owed", "loan"])" + also);
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "The Loan", "debt.head": "Your debt",
"debt.text": "You still owe {1} {money} to the traders of the rim. At the end of every turn they take {2} {money} until nothing is left.",
"debt.bar": "still to pay", "empire.head": "Your empire", "turn": "Turn", "income": "Income", "production": "Industry",
"research": "Research", "food": "Food", "income.head": "Income of the last 50 turns", "income.turn": "Turn {1}",
"colonies.head": "Your colonies", "colony": "Colony", "people": "People"})";
        } else if (name == "text/de.json") {
            text = R"({"title": "Der Kredit", "debt.head": "Deine Schulden",
"debt.text": "Du schuldest den Händlern am Rand noch {1} {money}. Am Ende jedes Spielzugs nehmen sie sich {2} {money}, bis nichts mehr offen ist.",
"debt.bar": "noch zu zahlen", "empire.head": "Dein Reich", "turn": "Spielzug", "income": "Einnahmen",
"production": "Industrie", "research": "Forschung", "food": "Nahrung",
"income.head": "Einnahmen der letzten 50 Spielzüge", "income.turn": "Spielzug {1}", "colonies.head": "Deine Kolonien",
"colony": "Kolonie", "people": "Bewohner"})";
        }
    }
    files.emplace_back("script/main.lua", window.empty() ? "on('turn_end', function() end)" : std::string{kMain});
    if (!window.empty()) {
        files.emplace_back("script/window.lua", window);
    }
    return files;
}

inline ui::Surface shown(ui::ScreenStack& stack, render::Size canvas) {
    ui::Surface surface;
    surface.set_size(canvas);
    stack.draw(surface);
    return surface;
}

// Keeps the picture of what is on the screen for a person to look at.
inline void picture(ui::ScreenStack& stack, render::Size canvas, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    if (folder.empty()) {
        return;
    }
    const ui::Surface surface = shown(stack, canvas);
    const formats::Palette palette = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(canvas.w), static_cast<std::uint32_t>(canvas.h), rgb);
    std::ofstream(fs::path{folder} / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

// A game on the map with these mods, its record as after `turns` turns of ups and downs.
struct OnMap {
    fs::path root;
    Menu game;
    app::Session& s = game.session;
    ComfortSettings settings{};
    std::unique_ptr<app::Comforts> comforts;

    OnMap(const std::string& dir, const std::vector<test::ModFiles>& mods, int turns)
        : root(test::unique_root("openmoo2-mod-window")), game(dir, save::SidecarMode::modern) {
        game.options.mods_dir = (root / "mods").string();
        fs::create_directories(root / "mods");
        for (std::size_t i = 0; i < mods.size(); ++i) {
            test::write_mod(root / "mods" / std::format("{}.ommod", i), mods[i]);
        }
        for (const app::ModFile& f : app::look_at_mods(game.options, s).files) {
            s.mods.push_back(f.id() + ":" + f.digits());
            app::allow_script_mark(s, mods::script_mark(*f.read.mod), false);
        }
        s.open_mods = [this] {
            auto window = app::open_mods(game.options, s);
            REQUIRE(window.has_value());
            return ui::Transition::push(std::move(*window));
        };
        s.game_menu = [this]() -> ui::Transition {
            auto menu = app::open_game_menu(game.options, s, {});
            REQUIRE(menu.has_value());
            return ui::Transition::push(std::move(*menu));
        };
        press(game.stack, ui::Key::character, 'n');
        click(game.stack, {480, 403});
        REQUIRE(game.stack.top()->name() == "rules");
        press(game.stack, ui::Key::enter);
        click(game.stack, {400, 158});
        press(game.stack, ui::Key::enter);
        click(game.stack, {140, 180});
        REQUIRE(s.save != nullptr);
        press(game.stack, ui::Key::enter);  // the name of the home star
        for (int n = 0; n < 5 && game.stack.top()->name() != "galaxy-map"; ++n) {
            press(game.stack, ui::Key::escape);
        }
        REQUIRE(game.stack.top()->name() == "galaxy-map");
        // A game of this length without playing it: the date, and the numbers the record would have noted.
        save::SaveFile later = *s.save;
        later.header.stardate_x10 = static_cast<decltype(later.header.stardate_x10)>(later.header.stardate_x10 + turns);
        auto records = std::make_shared<sim::EmpireRecords>();
        sim::EmpireRecord& mine = records->at(s.viewer);
        mine.since = 0;
        for (int t = 0; t < turns; ++t) {
            const int wave = (t * 7) % 23 - 6;
            mine.turns.push_back({.turn = t,
                                  .income = t + wave - (t > 30 && t < 36 ? 50 : 0),
                                  .production = 12 + 2 * t,
                                  .research = 5 + t,
                                  .food = wave,
                                  .population = 8 + t,
                                  .command_used = 3,
                                  .command_points = 5});
        }
        s.records = std::move(records);
        s.save = std::make_shared<const save::SaveFile>(std::move(later));
        comforts = std::make_unique<app::Comforts>(game.options, s, game.stack, settings);
    }
    OnMap(const OnMap&) = delete;
    OnMap& operator=(const OnMap&) = delete;
    ~OnMap() {
        std::error_code gone;
        fs::remove_all(root, gone);
    }

    // A letter as the program hands it on: first to the extra keys, then to the screen.
    void letter(char c) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = c;
        if (!comforts->key(e)) {
            game.stack.handle(e);
        }
        settle(game.stack);
    }
    [[nodiscard]] std::string_view top() { return game.stack.top()->name(); }
};

}  // namespace mod_window_walk
