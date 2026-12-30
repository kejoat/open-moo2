// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of mistakes and gaps of the campaign editor (#2491) with the player's own data: every word has room on every
// canvas, in English and German, with large and small letters. Behaviour: editor_check_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/editor_check.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using editor::StationKind;

TEST_CASE("editor, list of mistakes: every word has room (needs MOO2_LBX_DIR)", "[ui][editor][showme][native][data]") {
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
    std::vector<std::string> tight;
    std::string where;
    auto art = std::make_shared<EditorArt>(**loaded);
    auto metal = std::make_shared<MetalArt>(*art->metal);
    metal->button.drawn = [&](std::string_view label, render::Rect button, std::int32_t width) {
        if (width > button.w - 6) {
            tight.push_back(std::format("{}: button {}: {} of {}", where, label, width, button.w));
        }
    };
    art->metal = metal;
    constexpr std::array<render::Size, 8> kCanvases{
        {{640, 480}, {854, 480}, {960, 540}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 720}}};
    std::size_t rows = 0;
    for (const bool german : {false, true}) {
        const auto desk = std::make_shared<EditorDesk>();
        auto work = editor::Work::begin(german ? "de" : "en", test::unique_root("editor-check-data"), 100,
                                        test::made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        // A story without its endings: ways that lead nowhere, each with a repair.
        REQUIRE(desk->work->tell_story("s", editor::Story::choice).fault.en.empty());
        std::vector<std::string> endings;
        for (const editor::ChartStation& s : desk->work->chart().stations) {
            if (s.kind == StationKind::ending) {
                endings.push_back(s.id);
            }
        }
        for (const std::string& id : endings) {
            (void)desk->work->change_chart("r", [&](const editor::ChartEdit& e) { return e.remove(id); });
        }
        REQUIRE_FALSE(desk->work->points().empty());
        for (const bool large : {false, true}) {
            AccessSettings access;
            access.large_boxes = large;
            set_access_look(access);
            for (const render::Size canvas : kCanvases) {
                where = std::format("{} x {}{}{}", canvas.w, canvas.h, german ? " de" : " en", large ? " large" : "");
                desk->place.focus = 0;
                desk->place.page = EditorPage::check;
                CheckScreen screen(art, nullptr, desk, german ? Language::german : Language::english, {});
                screen.set_canvas(canvas);
                screen.own_size_room(true, true, 0);
                screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                    if (width > room) {
                        tight.push_back(std::format("{}: {}: {} of {}", where, text, width, room));
                    }
                });
                Surface surface;
                surface.set_size(canvas);
                for (std::size_t n = 0; n < desk->work->points().size(); ++n) {
                    screen.draw(surface);
                    (void)screen.handle({.key = Key::function, .number = 8});
                    ++rows;
                }
                (void)screen.handle({.key = Key::character, .character = 'z', .ctrl = true});  // what a step says
                screen.draw(surface);
                (void)screen.handle({.key = Key::character, .character = 'y', .ctrl = true});
            }
        }
    }
    set_access_look({});
    std::ranges::sort(tight);
    tight.erase(std::ranges::unique(tight).begin(), tight.end());
    for (const std::string& t : tight) {
        UNSCOPED_INFO(t);
    }
    CHECK(tight.empty());
    CHECK(rows > kCanvases.size());
}
