// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of the campaign editor's guide with the player's own pictures and fonts (#1638): every word has room in
// both languages, also on the fullest page. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/editor_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

TEST_CASE("editor: every word has room on every page (needs MOO2_LBX_DIR)", "[ui][editor][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    auto loaded = load_editor_art(assets);
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    // The labels of the buttons are heard where they are drawn.
    std::vector<std::string> tight;
    auto art = std::make_shared<EditorArt>(**loaded);
    auto metal = std::make_shared<MetalArt>(*art->metal);
    metal->button.drawn = [&](std::string_view label, render::Rect button, std::int32_t width) {
        if (width > button.w - 6) {
            tight.push_back(std::format("button {}: {} of {}", label, width, button.w));
        }
    };
    art->metal = metal;
    auto names = std::make_shared<EditorNames>();
    for (std::size_t r = 0; r < kEditorRaces; ++r) {
        names->races[r] = "Wwwwwwwwwww";  // wider than any of the game
        names->about[r] =
            "+50 xxxxxxxxxxxxxx, +1 xxxxxxxxxxxxxx, +20 xxxxxxxxxxxxxxxx, xxxxxxxxxxxxx, xxxxxxxxxxxx "
            "xxxxxxxxxx, xxxxxxxxxxxxxx xxxxxxxxx, xxxxxxxxxx";
    }
    const auto press = [](Key what) { return InputEvent{.key = what}; };
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        auto desk = std::make_shared<EditorDesk>();
        auto work = editor::Work::begin(german ? "de" : "en", {}, 100, test::made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        editor::Plan full = desk->work->plan();
        full.rivals.push_back({.id = "b", .race = 1, .strength = editor::Strength::strong});
        full.rivals.push_back({.id = "c", .race = 2});
        for (const auto card : {editor::Card::settle, editor::Card::ally, editor::Card::destroy, editor::Card::hold}) {
            auto task = editor::new_task(card, full, desk->work->galaxy(), german);
            REQUIRE(task.has_value());
            task->until = 999;
            task->treaty = sim::TreatyKind::non_aggression;
            full.tasks.push_back(*task);
        }
        REQUIRE(desk->work->change("full", full).empty());
        EditorScreen screen(art, names, desk, language, {});
        screen.set_canvas({640, 480});
        screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
            if (width > room) {
                tight.push_back(std::format("{}: {} of {}", text, width, room));
            }
        });
        Surface surface;
        for (std::size_t page = 0; page < kEditorPages; ++page) {
            screen.draw(surface);
            // Every spot once with the brackets, and what it opens.
            for (std::size_t n = 0; n < screen.spots().size() + 3; ++n) {
                (void)screen.handle(press(Key::tab));
                (void)screen.tick();
                screen.draw(surface);
            }
            (void)screen.handle(press(Key::page_down));
        }
        // Each repair has a sentence and a button of its own.
        (void)screen.handle(press(Key::page_up));
        REQUIRE(screen.page() == EditorPage::tasks);
        const editor::Plan good = desk->work->plan();
        const auto with = [&](auto&& spoil) {
            editor::Plan bad = good;
            spoil(bad);
            (void)desk->work->change("bad", bad);
            CHECK(desk->work->advice().kind != editor::Advice::Kind::fine);
            screen.draw(surface);
        };
        with([](editor::Plan& p) { p.tasks[0].count = 70; });
        with([](editor::Plan& p) { p.tasks[0].until = 2; });
        with([](editor::Plan& p) { p.tasks[1].until = 1; });
        with([](editor::Plan& p) { p.tasks[1].star = 7; });
        with([](editor::Plan& p) { p.tasks[1].name.clear(); });
        with([](editor::Plan& p) { p.title.clear(); });
        with([](editor::Plan& p) { p.race = 11; });  // no treaties with anybody
        with([](editor::Plan& p) { p.tasks.clear(); });
    }
    std::ranges::sort(tight);
    tight.erase(std::ranges::unique(tight).begin(), tight.end());
    for (const std::string& t : tight) {
        UNSCOPED_INFO(t);
    }
    CHECK(tight.empty());
}
